// SPDX-License-Identifier: MPL-2.0

#include "objects/native_object.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "objects/native_object_wire.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "property/properties.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-object";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::string_view GClassPath = "/Script/CoreUObject.Class";
constexpr std::string_view GFieldPath = "/Script/CoreUObject.Field";
constexpr std::string_view GStructPath = "/Script/CoreUObject.ScriptStruct";
constexpr std::string_view GFunctionPath = "/Script/CoreUObject.Function";
constexpr std::string_view GBlueprintGeneratedClassPath = "/Script/Engine.BlueprintGeneratedClass";
constexpr std::string_view GEnginePackagePath = "/Script/Engine";
constexpr std::string_view GClassObjectName = "Class";
constexpr std::string_view GFieldObjectName = "Field";
constexpr std::string_view GScriptStructObjectName = "ScriptStruct";
constexpr std::string_view GFunctionObjectName = "Function";
constexpr std::string_view GBlueprintGeneratedClassObjectName = "BlueprintGeneratedClass";

/** Maps an internal native decode error category to a structured failure. */
NativeDecodeFailure failure_from_error(const Error& error) noexcept {
    switch (error.category) {
    case ErrorCategory::invalid_argument:
        return NativeDecodeFailure::invalid_argument;
    case ErrorCategory::unsupported_version:
        return NativeDecodeFailure::unsupported_version;
    case ErrorCategory::unsupported_operation:
        return NativeDecodeFailure::unsupported_class;
    case ErrorCategory::internal_error:
        return NativeDecodeFailure::internal;
    default:
        return NativeDecodeFailure::malformed;
    }
}

/** Builds the unsupported result for an unverified native class dispatch. */
ValueResult<NativeObjectKind> unsupported_native_class() {
    return std::unexpected(make_error(
        ErrorCategory::unsupported_operation,
        "Export class does not have a verified supported native object layout", GSection));
}

/** Determines native object kind and exact-UClass status from class identity. */
ValueResult<NativeObjectKind> classify_export(const Package& package, const ExportEntry& entry,
                                              bool& exact_uclass) {
    exact_uclass = false;
    if (entry.class_index == 0) {
        exact_uclass = true;
        return NativeObjectKind::class_type;
    }
    const ValueResult<std::string> path = resolve_object_path(package, entry.class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    if (package_ascii_name_equal(*path, GClassPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GClassObjectName)) {
            return unsupported_native_class();
        }
        exact_uclass = true;
        return NativeObjectKind::class_type;
    }
    if (package_ascii_name_equal(*path, GFieldPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFieldObjectName)) {
            return unsupported_native_class();
        }
        return NativeObjectKind::field;
    }
    if (package_ascii_name_equal(*path, GStructPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GScriptStructObjectName)) {
            return unsupported_native_class();
        }
        return NativeObjectKind::struct_type;
    }
    if (package_ascii_name_equal(*path, GFunctionPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFunctionObjectName)) {
            return unsupported_native_class();
        }
        return NativeObjectKind::function;
    }
    if (package_ascii_name_equal(*path, GBlueprintGeneratedClassPath)) {
        if (!is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                   GBlueprintGeneratedClassObjectName)) {
            return unsupported_native_class();
        }
        return NativeObjectKind::class_type;
    }
    return unsupported_native_class();
}

/** Hooks used by the lazy marker decoder. */
struct MarkerDecodeHooks {
    /** Maps a malformed lazy marker bool32 to the original diagnostic. */
    Status marker_bool_failed(const Status& /*status*/, std::uint64_t offset) const {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or malformed lazy GUID marker", GSection,
                                          offset));
    }

    /** No load-side pre-GUID validation is required. */
    Status before_marker_guid(const native_wire::LazyMarkerWire& /*marker*/,
                              std::uint64_t /*offset*/) const {
        return {};
    }

    /** Maps a truncated lazy GUID read to the original diagnostic. */
    Status marker_guid_failed(const Status& /*status*/, std::uint64_t offset) const {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated lazy GUID annotation", GSection, offset));
    }

    /** Rejects a zero lazy GUID annotation after it is read. */
    Status after_marker_guid(const native_wire::LazyMarkerWire& marker,
                             std::uint64_t offset) const {
        if (marker.guid.is_zero()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Lazy GUID annotation is zero", GSection, offset));
        }
        return {};
    }
};

/** Hooks used by shared load-direction native layout codecs. */
struct DecodeWireHooks {
    /** Logical section recorded on errors. */
    static constexpr const char* section = GSection;
    /** Package supplying tables and versions. */
    const Package& package;
    /** Optional external schema registry. */
    const SchemaRegistry* registry = nullptr;
    /** Full export payload for schema-list decoding. */
    std::span<const std::uint8_t> payload;
    /** Snapshot receiving decoded schema state. */
    NativeObjectSnapshot& snapshot;
    /** Receives a structured gate failure when set by a hook. */
    NativeDecodeFailure* base_failure = nullptr;

    /** Builds the pre-UE5 rejection and records its structured failure. */
    Status pre_ue5_struct_base_error() {
        if (base_failure != nullptr) {
            *base_failure = NativeDecodeFailure::unsupported_version;
        }
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Pre-UE5 UStruct native layout requires an unspecified FFrameworkObjectVersion gate",
            GSection));
    }

    /** Decodes the embedded schema list after the child references. */
    Status serialize_schema(LoadArchive& archive, NativeObjectInfo& info) {
        if (native_wire::legacy_schema_layout(archive)) {
            if (base_failure != nullptr) {
                *base_failure = NativeDecodeFailure::legacy_layout;
            }
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Legacy pre-FProperties UStruct schema layout is unsupported", GSection));
        }
        if (archive.position() > payload.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Schema list starts beyond payload", GSection));
        }
        const std::span<const std::uint8_t> remaining =
            payload.subspan(static_cast<std::size_t>(archive.position()));
        ValueResult<ParsedSchemaList> schema =
            decode_schema_list(package, remaining, true, registry);
        if (!schema) {
            return std::unexpected(schema.error());
        }
        info.has_schema_list = true;
        info.property_count = static_cast<std::uint32_t>(
            schema->nodes.size() > 0U ? schema->nodes[0].info.property_count : 0U);
        const Status skip = archive.skip(schema->consumed);
        if (!skip) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Schema list exceeds payload", GSection));
        }
        snapshot.schema = std::move(*schema);
        return {};
    }
};

/** Decodes the lazy marker at an explicit payload offset. */
Status decode_lazy_marker(LoadArchive& archive, std::span<const std::uint8_t> payload,
                          std::uint64_t offset, native_wire::LazyMarkerWire& marker) {
    if (offset > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Lazy GUID marker starts beyond payload", GSection));
    }
    const Status seek = archive.seek(offset);
    if (!seek) {
        return std::unexpected(seek.error());
    }
    MarkerDecodeHooks hooks{};
    return native_wire::serialize_lazy_marker(archive, marker, hooks);
}

} // namespace

ValueResult<NativeObjectSnapshot> decode_native_object_classified(const Package& package,
                                                                  std::uint32_t export_index,
                                                                  NativeDecodeFailure& out_failure,
                                                                  const SchemaRegistry* registry,
                                                                  bool duplicate_archive) {
    out_failure = NativeDecodeFailure::none;
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        out_failure = NativeDecodeFailure::invalid_argument;
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    if ((entry.object_flags & GClassDefaultObjectFlag) != 0U) {
        out_failure = NativeDecodeFailure::cdo;
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "CDO bodies do not use the UStruct-family native object layout", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        out_failure = NativeDecodeFailure::malformed;
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    bool exact_uclass = false;
    const ValueResult<NativeObjectKind> class_kind = classify_export(package, entry, exact_uclass);
    if (!class_kind) {
        out_failure = failure_from_error(class_kind.error());
        return std::unexpected(class_kind.error());
    }
    if (!package.summary.versions.ue5_at_least(ue5_version::kInitial)) {
        out_failure = NativeDecodeFailure::unsupported_version;
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Native UStruct-family decoding requires a supported UE5 package", GSection));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    native_wire::ReferenceResolverContext resolver_context{&package, false};
    const ArchiveReferenceResolver resolver{&resolver_context,
                                            &native_wire::validate_name_reference,
                                            &native_wire::validate_package_index_reference};
    SerializationContext context(versions, package.limits);
    context.set_references(&resolver);
    BinaryReader reader(payload, package.byte_swapped);
    LoadArchive archive(reader, context);

    std::uint64_t native_offset = 0U;
    native_wire::LazyMarkerWire lazy_marker{};
    std::span<const std::uint8_t> script_stream_bytes;
    if (exact_uclass) {
        const bool has_offsets =
            package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
        if (entry.has_script_offsets != has_offsets ||
            entry.script_serialization_start_offset != 0 ||
            entry.script_serialization_end_offset != 0) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Exact UClass export has unexpected script bounds",
                                              GSection));
        }
        const Status marker_status = decode_lazy_marker(archive, payload, 0U, lazy_marker);
        if (!marker_status) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(marker_status.error());
        }
        native_offset = archive.position();
    } else {
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
            !entry.has_script_offsets) {
            out_failure = NativeDecodeFailure::missing_script_offsets;
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Native object decoding requires authoritative UE5 script offsets", GSection));
        }
        const std::int64_t start = entry.script_serialization_start_offset;
        const std::int64_t end = entry.script_serialization_end_offset;
        if (start < 0 || end <= start || static_cast<std::uint64_t>(end) > payload.size()) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export script offsets are out of range", GSection));
        }
        script_stream_bytes =
            payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(script_stream_bytes, true, versions, package.names,
                                         package.limits, diagnostics, package.byte_swapped, false);
        if (!parsed) {
            out_failure = failure_from_error(parsed.error());
            return std::unexpected(parsed.error());
        }
        if (parsed->consumed_size != script_stream_bytes.size()) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export script stream does not end at None",
                                              GSection));
        }
        const Status marker_status =
            decode_lazy_marker(archive, payload, static_cast<std::uint64_t>(end), lazy_marker);
        if (!marker_status) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(marker_status.error());
        }
        native_offset = archive.position();
    }
    NativeObjectSnapshot result;
    result.exact_uclass = exact_uclass;
    if (!exact_uclass) {
        result.script_stream.assign(script_stream_bytes.begin(), script_stream_bytes.end());
    }

    result.info.kind = *class_kind;
    result.info.native_tail_offset = native_offset;
    result.info.has_lazy_guid = lazy_marker.present;
    result.info.lazy_guid_words[0] = lazy_marker.guid.a;
    result.info.lazy_guid_words[1] = lazy_marker.guid.b;
    result.info.lazy_guid_words[2] = lazy_marker.guid.c;
    result.info.lazy_guid_words[3] = lazy_marker.guid.d;
    const Status seek = archive.seek(native_offset);
    if (!seek) {
        out_failure = NativeDecodeFailure::malformed;
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native field offset is beyond payload", GSection));
    }
    NativeDecodeFailure base_failure = NativeDecodeFailure::malformed;
    DecodeWireHooks hooks{package, registry, payload, result, &base_failure};
    if (*class_kind != NativeObjectKind::field) {
        const Status base_status = native_wire::serialize_uobject_struct_base(
            archive, result.info, result.children, result.bytecode, hooks);
        if (!base_status) {
            out_failure = base_failure == NativeDecodeFailure::malformed
                              ? failure_from_error(base_status.error())
                              : base_failure;
            return std::unexpected(base_status.error());
        }
    }
    Status status;
    switch (*class_kind) {
    case NativeObjectKind::field:
        break;
    case NativeObjectKind::struct_type: {
        const std::uint64_t offset = archive.position();
        std::uint32_t struct_flags = 0U;
        const Status flags_status = archive.u32(struct_flags);
        if (!flags_status) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UScriptStruct StructFlags is truncated", GSection,
                                              offset));
        }
        result.info.struct_flags = struct_flags;
        result.info.has_struct_flags = true;
        break;
    }
    case NativeObjectKind::class_type:
        status =
            native_wire::serialize_class_fields(archive, result.info, result.func_map,
                                                result.interfaces, result.uclass_dummy_name, hooks);
        if (!status) {
            out_failure = failure_from_error(status.error());
            return std::unexpected(status.error());
        }
        break;
    case NativeObjectKind::function:
        status =
            native_wire::serialize_function_fields(archive, result.info, duplicate_archive, hooks);
        if (!status) {
            out_failure = failure_from_error(status.error());
            return std::unexpected(status.error());
        }
        break;
    case NativeObjectKind::unknown:
        out_failure = NativeDecodeFailure::unsupported_class;
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unknown native object kind", GSection));
    }
    result.info.trailing_offset = archive.position();
    result.info.trailing_size = archive.remaining();
    if (result.info.trailing_size != 0U) {
        const std::size_t start = static_cast<std::size_t>(result.info.trailing_offset);
        result.trailing_bytes.assign(payload.begin() + static_cast<std::ptrdiff_t>(start),
                                     payload.end());
    }
    return result;
}

ValueResult<NativeObjectSnapshot> decode_native_object(const Package& package,
                                                       std::uint32_t export_index,
                                                       const SchemaRegistry* registry,
                                                       bool duplicate_archive) {
    NativeDecodeFailure failure = NativeDecodeFailure::none;
    return decode_native_object_classified(package, export_index, failure, registry,
                                           duplicate_archive);
}

} // namespace libuasset

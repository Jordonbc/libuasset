// SPDX-License-Identifier: MPL-2.0

#include "objects/native_object.h"

#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

#include "format/binary_io.h"
#include "package/package_export_metadata.h"
#include "package/package_object_class.h"
#include "property/properties.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-object";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::uint32_t GFunctionFlagNet = 0x00000040U;
constexpr std::size_t GNameBytes = 8U;
constexpr std::size_t GCountMinimumBytes = 4U;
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

/** Reads a signed count and bounds it against remaining bytes. */
ValueResult<std::int32_t> read_count(BinaryReader& reader, const ParseLimits& limits,
                                     std::uint64_t minimum_bytes, const char* field) {
    const std::uint64_t offset = reader.position();
    std::int32_t count = 0;
    const Status read = reader.read_i32(count);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is truncated", GSection, offset));
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is negative", GSection, offset));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
    if (unsigned_count > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " exceeds configured limits",
                                          GSection, offset));
    }
    if (minimum_bytes != 0U && unsigned_count > reader.remaining() / minimum_bytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " exceeds remaining bytes", GSection,
                                          offset));
    }
    return count;
}

/** Reads and validates one package index field. */
Status read_package_ref(const Package& package, BinaryReader& reader, const char* field,
                        std::int32_t& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_i32(out);
    if (!read) {
        Error error = make_error(ErrorCategory::malformed_property,
                                 std::string(field) + " is truncated", GSection, offset);
        error.path = field;
        return std::unexpected(error);
    }
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(out, export_count, import_count);
    if (!classified.valid) {
        Error error =
            make_error(ErrorCategory::malformed_property,
                       std::string(field) + " package index is out of range", GSection, offset);
        error.path = field;
        return std::unexpected(error);
    }
    return {};
}

/** Reads and validates one FName reference field. */
Status read_name_field(const Package& package, BinaryReader& reader, const char* field,
                       NameRef& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_name_ref(out);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is truncated", GSection, offset));
    }
    const Status valid = package.names.validate_reference(out, package.limits);
    if (!valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " name index is out of range",
                                          GSection, offset));
    }
    return {};
}

/** Reads a strict 32-bit archive boolean field. */
Status read_bool_field(BinaryReader& reader, const char* field, bool& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_bool32(out);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is malformed", GSection, offset));
    }
    return {};
}

/** Reads the lazy GUID marker and returns its offset and optional GUID words. */
ValueResult<LazyObjectMarker> read_lazy_marker(std::span<const std::uint8_t> payload,
                                               std::uint64_t start_offset, bool byte_swapped) {
    constexpr LazyMarkerMessages kMessages{GSection,
                                           "Lazy GUID marker starts beyond payload",
                                           "Missing or malformed lazy GUID marker",
                                           "Truncated lazy GUID annotation",
                                           "Lazy GUID annotation is zero",
                                           false};
    return read_lazy_object_marker(payload, start_offset, byte_swapped, kMessages);
}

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

/** Reads a count of package-index child references into the snapshot. */
Status read_children(const Package& package, BinaryReader& reader, const ParseLimits& limits,
                     NativeObjectSnapshot& out) {
    const ValueResult<std::int32_t> count =
        read_count(reader, limits, GCountMinimumBytes, "UStruct Children count");
    if (!count) {
        return std::unexpected(count.error());
    }
    out.children.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        std::int32_t reference = 0;
        const Status status =
            read_package_ref(package, reader, "UStruct Children reference", reference);
        if (!status) {
            return status;
        }
        out.children.push_back(reference);
    }
    return {};
}

/** Reads UStruct base fields shared by structs, classes and functions. */
Status read_uobject_struct_base(const Package& package, BinaryReader& reader,
                                const ParseLimits& limits, const VersionView& versions,
                                NativeObjectSnapshot& out, std::span<const std::uint8_t> payload,
                                const SchemaRegistry* registry, NativeDecodeFailure& out_failure) {
    if (!versions.ue5_at_least(ue5_version::kInitial)) {
        out_failure = NativeDecodeFailure::unsupported_version;
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Pre-UE5 UStruct native layout requires an unspecified FFrameworkObjectVersion gate",
            GSection));
    }
    Status status = read_package_ref(package, reader, "UStruct SuperStruct", out.info.super_struct);
    if (!status) {
        return status;
    }
    status = read_children(package, reader, limits, out);
    if (!status) {
        return status;
    }
    out.info.child_count = static_cast<std::uint32_t>(out.children.size());

    const std::optional<std::int32_t> core_version = versions.custom_version(kCoreObjectVersionKey);
    if (core_version.has_value() && *core_version < custom_version::kCoreFProperties) {
        out_failure = NativeDecodeFailure::legacy_layout;
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Legacy pre-FProperties UStruct schema layout is unsupported", GSection));
    }
    if (reader.position() > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Schema list starts beyond payload", GSection));
    }
    const std::span<const std::uint8_t> remaining =
        payload.subspan(static_cast<std::size_t>(reader.position()));
    ValueResult<ParsedSchemaList> schema = decode_schema_list(package, remaining, true, registry);
    if (!schema) {
        return std::unexpected(schema.error());
    }
    out.info.has_schema_list = true;
    out.info.property_count = static_cast<std::uint32_t>(
        schema->nodes.size() > 0U ? schema->nodes[0].info.property_count : 0U);
    const Status skip = reader.skip(schema->consumed);
    if (!skip) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property, "Schema list exceeds payload", GSection));
    }
    out.schema = std::move(*schema);

    const std::uint64_t sizes_offset = reader.position();
    std::int32_t bytecode_size = 0;
    std::int32_t serialized_size = 0;
    if (!reader.read_i32(bytecode_size) || !reader.read_i32(serialized_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated UStruct script size fields", GSection,
                                          sizes_offset));
    }
    if (bytecode_size < 0 || serialized_size < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UStruct script size field is negative", GSection,
                                          sizes_offset));
    }
    const std::uint64_t unsigned_serialized = static_cast<std::uint64_t>(serialized_size);
    if (unsigned_serialized > reader.remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UStruct script bytecode exceeds payload", GSection,
                                          reader.position()));
    }
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(unsigned_serialized);
    if (!bytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated UStruct script bytecode", GSection,
                                          reader.position()));
    }
    out.bytecode.assign(bytes->begin(), bytes->end());
    out.info.has_script_bytecode = true;
    out.info.script_bytecode_size = static_cast<std::uint32_t>(bytecode_size);
    out.info.serialized_script_size = static_cast<std::uint32_t>(serialized_size);
    return {};
}

/** Reads UFunction-specific fields after the UStruct base. */
Status read_function_fields(const Package& package, BinaryReader& reader,
                            const VersionView& versions, NativeObjectSnapshot& out,
                            bool duplicate_archive) {
    const std::uint64_t flags_offset = reader.position();
    std::uint32_t function_flags = 0U;
    const Status flags_read = reader.read_u32(function_flags);
    if (!flags_read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UFunction FunctionFlags is truncated", GSection,
                                          flags_offset));
    }
    out.info.has_function_flags = true;
    out.info.function_flags = function_flags;
    if ((function_flags & GFunctionFlagNet) != 0U) {
        std::int16_t rep_offset = 0;
        const std::uint64_t offset = reader.position();
        if (!reader.read_i16(rep_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UFunction RepOffset is truncated", GSection,
                                              offset));
        }
        out.info.has_rep_offset = true;
        out.info.rep_offset = rep_offset;
    }
    if (versions.ue4_at_least(ue4_version::kSerializeBlueprintEventGraphFastCallsInUFunction)) {
        std::int32_t event_function = 0;
        Status status =
            read_package_ref(package, reader, "UFunction EventGraphFunction", event_function);
        if (!status) {
            return status;
        }
        std::int32_t call_offset = 0;
        const std::uint64_t offset = reader.position();
        if (!reader.read_i32(call_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UFunction EventGraphCallOffset is truncated",
                                              GSection, offset));
        }
        out.info.has_event_graph = true;
        out.info.event_graph_function = event_function;
        out.info.event_graph_call_offset = call_offset;
    }
    if (duplicate_archive) {
        const std::uint64_t duplicate_offset = reader.position();
        if (!reader.read_i32(out.info.num_parms) || !reader.read_i32(out.info.parms_size) ||
            !reader.read_i32(out.info.return_value_offset)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "UFunction duplication-only integer fields are truncated", GSection,
                           duplicate_offset));
        }
        Status status = read_package_ref(package, reader, "UFunction FirstPropertyToInit",
                                         out.info.first_property_to_init);
        if (!status) {
            return status;
        }
        out.info.has_duplicate_fields = true;
    }
    return {};
}

/** Reads UClass-specific fields after the UStruct base. */
Status read_class_fields(const Package& package, BinaryReader& reader, const ParseLimits& limits,
                         const VersionView& versions, NativeObjectSnapshot& out) {
    const ValueResult<std::int32_t> func_count =
        read_count(reader, limits, GNameBytes + 4U, "UClass FuncMap count");
    if (!func_count) {
        return std::unexpected(func_count.error());
    }
    out.func_map.reserve(static_cast<std::size_t>(*func_count));
    for (std::int32_t index = 0; index < *func_count; ++index) {
        NameRef function_name;
        Status status = read_name_field(package, reader, "UClass FuncMap name", function_name);
        if (!status) {
            return status;
        }
        std::int32_t function_ref = 0;
        status =
            read_package_ref(package, reader, "UClass FuncMap function reference", function_ref);
        if (!status) {
            return status;
        }
        out.func_map.push_back({function_name, function_ref});
    }
    out.info.func_map_count = static_cast<std::uint32_t>(out.func_map.size());

    const std::uint64_t class_flags_offset = reader.position();
    if (!reader.read_u32(out.info.class_flags)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UClass ClassFlags is truncated", GSection,
                                          class_flags_offset));
    }
    Status status = read_package_ref(package, reader, "UClass ClassWithin", out.info.class_within);
    if (!status) {
        return status;
    }
    NameRef config_name;
    status = read_name_field(package, reader, "UClass ClassConfigName", config_name);
    if (!status) {
        return status;
    }
    out.info.class_config_name = config_name;

    if (versions.ue4_at_least(ue4_version::kSerializeInterfacesAfterLinking)) {
        const ValueResult<std::int32_t> interface_count =
            read_count(reader, limits, 12U, "UClass Interfaces count");
        if (!interface_count) {
            return std::unexpected(interface_count.error());
        }
        out.interfaces.reserve(static_cast<std::size_t>(*interface_count));
        for (std::int32_t index = 0; index < *interface_count; ++index) {
            NativeObjectInterfaceEntry entry{};
            status = read_package_ref(package, reader, "UClass interface class",
                                      entry.interface_class_ref);
            if (!status) {
                return status;
            }
            const std::uint64_t offset = reader.position();
            if (!reader.read_i32(entry.pointer_offset)) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "UClass interface pointer offset is truncated",
                                                  GSection, offset));
            }
            bool implemented = false;
            status = read_bool_field(reader, "UClass interface bImplementedByK2", implemented);
            if (!status) {
                return status;
            }
            entry.implemented_by_k2 = implemented;
            out.interfaces.push_back(entry);
        }
    }
    out.info.interface_count = static_cast<std::uint32_t>(out.interfaces.size());

    status =
        read_package_ref(package, reader, "UClass ClassGeneratedBy", out.info.class_generated_by);
    if (!status) {
        return status;
    }
    out.info.has_class_generated_by = true;

    bool deprecated_flag = false;
    status = read_bool_field(reader, "UClass bDeprecatedForceScriptOrder", deprecated_flag);
    if (!status) {
        return status;
    }
    out.info.has_deprecated_force_script_order = true;
    out.info.deprecated_force_script_order = deprecated_flag;
    NameRef dummy_name;
    status = read_name_field(package, reader, "UClass dummy FName", dummy_name);
    if (!status) {
        return status;
    }
    out.uclass_dummy_name = dummy_name;
    if (versions.ue4_at_least(ue4_version::kAddedCookedToUClass)) {
        bool cooked = false;
        status = read_bool_field(reader, "UClass bCooked", cooked);
        if (!status) {
            return status;
        }
        out.info.has_is_cooked = true;
        out.info.is_cooked = cooked;
    }
    status = read_package_ref(package, reader, "UClass ClassDefaultObject",
                              out.info.class_default_object);
    if (!status) {
        return status;
    }
    out.info.has_class_default_object = true;
    out.info.has_cdo_body = reader.remaining() != 0U;
    return {};
}

} // namespace

ValueResult<NativeObjectSnapshot> decode_native_object_classified(const Package& package,
                                                                  std::uint32_t export_index,
                                                                  NativeDecodeFailure& out_failure,
                                                                  const SchemaRegistry* registry,
                                                                  bool duplicate_archive) {
    out_failure = NativeDecodeFailure::none;
    const std::vector<ExportEntry>& exports = package.exports.entries();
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
    std::uint64_t native_offset = 0U;
    LazyObjectMarker lazy_marker;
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
        const ValueResult<LazyObjectMarker> marker =
            read_lazy_marker(payload, 0U, package.byte_swapped);
        if (!marker) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(marker.error());
        }
        lazy_marker = *marker;
        native_offset = lazy_marker.end_offset;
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
        const std::span<const std::uint8_t>& script_bytes = script_stream_bytes;
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(script_bytes, true, versions, package.names,
                                         package.limits, diagnostics, package.byte_swapped, false);
        if (!parsed) {
            out_failure = failure_from_error(parsed.error());
            return std::unexpected(parsed.error());
        }
        if (parsed->consumed_size != script_bytes.size()) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export script stream does not end at None",
                                              GSection));
        }
        const ValueResult<LazyObjectMarker> marker =
            read_lazy_marker(payload, static_cast<std::uint64_t>(end), package.byte_swapped);
        if (!marker) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(marker.error());
        }
        lazy_marker = *marker;
        native_offset = lazy_marker.end_offset;
    }
    NativeObjectSnapshot result;
    result.exact_uclass = exact_uclass;
    if (!exact_uclass) {
        result.script_stream.assign(script_stream_bytes.begin(), script_stream_bytes.end());
    }

    result.info.kind = *class_kind;
    result.info.native_tail_offset = native_offset;
    result.info.has_lazy_guid = lazy_marker.has_guid;
    for (std::size_t index = 0U; index < 4U; ++index) {
        result.info.lazy_guid_words[index] = lazy_marker.words[index];
    }
    BinaryReader reader(payload, package.byte_swapped);
    const Status seek = reader.seek(native_offset);
    if (!seek) {
        out_failure = NativeDecodeFailure::malformed;
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native field offset is beyond payload", GSection));
    }
    if (*class_kind != NativeObjectKind::field) {
        NativeDecodeFailure base_failure = NativeDecodeFailure::malformed;
        Status status = read_uobject_struct_base(package, reader, package.limits, versions, result,
                                                 payload, registry, base_failure);
        if (!status) {
            out_failure = base_failure == NativeDecodeFailure::malformed
                              ? failure_from_error(status.error())
                              : base_failure;
            return std::unexpected(status.error());
        }
    }
    Status status;
    switch (*class_kind) {
    case NativeObjectKind::field:
        break;
    case NativeObjectKind::struct_type: {
        const std::uint64_t offset = reader.position();
        if (!reader.read_u32(result.info.struct_flags)) {
            out_failure = NativeDecodeFailure::malformed;
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UScriptStruct StructFlags is truncated", GSection,
                                              offset));
        }
        result.info.has_struct_flags = true;
        break;
    }
    case NativeObjectKind::class_type:
        status = read_class_fields(package, reader, package.limits, versions, result);
        if (!status) {
            out_failure = failure_from_error(status.error());
            return std::unexpected(status.error());
        }
        break;
    case NativeObjectKind::function:
        status = read_function_fields(package, reader, versions, result, duplicate_archive);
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
    result.info.trailing_offset = reader.position();
    result.info.trailing_size = reader.remaining();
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

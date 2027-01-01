// SPDX-License-Identifier: MPL-2.0

#include "objects/native_object.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "objects/native_object_wire.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "property/properties.h"
#include "schema/schema_list.h"
#include "schema/schema_list_legacy.h"
#include "schema/schema_list_wire.h"
#include "schema/schema_registry.h"

namespace libuasset {

/** Shared recursion guard for legacy UProperty child export decoding. */
struct LegacyDecodeState {
    /** Active export indices on the current decode path. */
    std::set<std::uint32_t> active;
    /** Current nested decode depth. */
    std::size_t depth = 0U;
};

/** Forward declaration for legacy schema child export recursion. */
ValueResult<NativeObjectSnapshot>
decode_native_object_recursive(const Package& package, std::uint32_t export_index,
                               NativeDecodeFailure& out_failure, const SchemaRegistry* registry,
                               bool duplicate_archive, LegacyDecodeState& state);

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

/** Result of class-based native object classification. */
struct ExportClassification {
    NativeObjectKind kind = NativeObjectKind::unknown;
    bool exact_uclass = false;
    const LegacyPropertyClassSpec* legacy_property = nullptr;
};

/** Builds the unsupported result for an unverified native class dispatch. */
ValueResult<ExportClassification> unsupported_native_class() {
    return std::unexpected(make_error(
        ErrorCategory::unsupported_operation,
        "Export class does not have a verified supported native object layout", GSection));
}

/** Determines native object kind and exact-UClass status from class identity. */
ValueResult<ExportClassification> classify_export(const Package& package,
                                                  const ExportEntry& entry) {
    ExportClassification classification;
    if (entry.class_index == 0) {
        classification.exact_uclass = true;
        classification.kind = NativeObjectKind::class_type;
        return classification;
    }
    const ValueResult<std::string> path = resolve_object_path(package, entry.class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    if (package_ascii_name_equal(*path, GClassPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GClassObjectName)) {
            return unsupported_native_class();
        }
        classification.exact_uclass = true;
        classification.kind = NativeObjectKind::class_type;
        return classification;
    }
    if (package_ascii_name_equal(*path, GFieldPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFieldObjectName)) {
            return unsupported_native_class();
        }
        classification.kind = NativeObjectKind::field;
        return classification;
    }
    if (package_ascii_name_equal(*path, GStructPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GScriptStructObjectName)) {
            return unsupported_native_class();
        }
        classification.kind = NativeObjectKind::struct_type;
        return classification;
    }
    if (package_ascii_name_equal(*path, GFunctionPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFunctionObjectName)) {
            return unsupported_native_class();
        }
        classification.kind = NativeObjectKind::function;
        return classification;
    }
    if (package_ascii_name_equal(*path, GBlueprintGeneratedClassPath)) {
        if (!is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                   GBlueprintGeneratedClassObjectName)) {
            return unsupported_native_class();
        }
        classification.kind = NativeObjectKind::class_type;
        return classification;
    }
    if (legacy_property_schema_gate(package)) {
        const std::string_view full(*path);
        const std::size_t separator = full.find_last_of(".");
        const std::string_view suffix =
            separator == std::string_view::npos ? full : full.substr(separator + 1U);
        const LegacyPropertyClassSpec* spec = legacy_property_class_by_name(suffix);
        if (spec != nullptr &&
            is_exact_core_uobject_class(package, entry.class_index, spec->class_name)) {
            classification.kind = NativeObjectKind::property;
            classification.legacy_property = spec;
            return classification;
        }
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

/** Builds synthesized schema nodes from legacy UProperty child exports. */
struct LegacySchemaBuilder {
    /** Package supplying exports, names and bounds. */
    const Package& package;
    /** Optional external field registry forwarded to child decodes. */
    const SchemaRegistry* registry = nullptr;
    /** Recursion state shared with child export decodes. */
    LegacyDecodeState& state;
    /** Depth-first schema node storage. */
    std::vector<SchemaNodeRecord> nodes;
    /** Last child index per parent for sibling linking. */
    std::vector<std::uint32_t> last_child;

    /** Appends one node under parent and links sibling chain. */
    Status add_node(std::uint32_t parent, SchemaNodeRecord record, std::uint32_t& out) {
        if (nodes.size() >= schema_wire::GMaxSchemaNodes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Legacy schema node budget exceeded", GSection));
        }
        record.info.parent_index = parent;
        record.info.first_child = GSchemaNoIndex;
        record.info.next_sibling = GSchemaNoIndex;
        record.info.child_count = 0U;
        const std::uint32_t index = static_cast<std::uint32_t>(nodes.size());
        nodes.push_back(std::move(record));
        last_child.push_back(GSchemaNoIndex);
        if (parent != GSchemaNoIndex) {
            if (parent >= nodes.size()) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Legacy schema parent is out of range",
                                                  GSection));
            }
            if (nodes[parent].info.child_count == 0U) {
                nodes[parent].info.first_child = index;
            } else {
                nodes[last_child[parent]].info.next_sibling = index;
            }
            last_child[parent] = index;
            nodes[parent].info.child_count += 1U;
        }
        out = index;
        return {};
    }

    /** Decodes one referenced UProperty export snapshot with cycle/bounds checks. */
    Status decode_export(std::int32_t reference, NativeObjectSnapshot& out) {
        if (reference <= 0) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "Legacy UProperty child reference is not a positive export index", GSection));
        }
        const std::uint32_t export_index = static_cast<std::uint32_t>(reference - 1);
        if (export_index >= package.exports.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Legacy UProperty child export index is out of range",
                                              GSection));
        }
        NativeDecodeFailure failure = NativeDecodeFailure::none;
        ValueResult<NativeObjectSnapshot> decoded =
            decode_native_object_recursive(package, export_index, failure, registry, false, state);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (decoded->info.kind != NativeObjectKind::property || decoded->schema.nodes.size() < 2U) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Legacy UStruct child export is not a decoded UProperty", GSection));
        }
        out = std::move(*decoded);
        return {};
    }

    /** Copies one decoded property field subtree under parent with the given role. */
    Status append_snapshot(const NativeObjectSnapshot& snapshot, std::uint32_t role,
                           std::uint32_t parent, std::uint32_t& out) {
        const std::vector<SchemaNodeRecord>& source = snapshot.schema.nodes;
        if (source.size() < 2U) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Decoded legacy UProperty has no field node",
                                              GSection));
        }
        std::vector<std::uint32_t> mapping(source.size(), GSchemaNoIndex);
        out = GSchemaNoIndex;
        for (std::size_t local = 1U; local < source.size(); ++local) {
            const SchemaNodeRecord& item = source[local];
            std::uint32_t target_parent = GSchemaNoIndex;
            std::uint32_t target_role = item.info.role;
            if (local == 1U) {
                target_parent = parent;
                target_role = role;
            } else {
                const std::uint32_t local_parent = item.info.parent_index;
                if (local_parent >= local || mapping[local_parent] == GSchemaNoIndex) {
                    return std::unexpected(
                        make_error(ErrorCategory::malformed_property,
                                   "Decoded legacy UProperty child chain is invalid", GSection));
                }
                target_parent = mapping[local_parent];
            }
            SchemaNodeRecord copy = item;
            copy.info.role = target_role;
            std::uint32_t added = 0U;
            const Status status = add_node(target_parent, std::move(copy), added);
            if (!status) {
                return status;
            }
            mapping[local] = added;
            if (local == 1U) {
                out = added;
            }
        }
        return {};
    }
};

/** Synthesizes the legacy UStruct schema from its UProperty child exports. */
Status synthesize_legacy_struct_schema(const Package& package, NativeObjectInfo& info,
                                       NativeObjectSnapshot& snapshot,
                                       const SchemaRegistry* registry, LegacyDecodeState& state) {
    LegacySchemaBuilder builder{package, registry, state, {}, {}};
    SchemaNodeRecord root{};
    root.info.kind = GSchemaKindRoot;
    root.info.role = GSchemaRoleRoot;
    root.info.property_kind = GSchemaPropertyUnknown;
    std::uint32_t root_index = 0U;
    const Status root_status = builder.add_node(GSchemaNoIndex, root, root_index);
    if (!root_status) {
        return root_status;
    }
    std::uint32_t field_count = 0U;
    if (info.has_legacy_children_head) {
        std::vector<std::int32_t> chain;
        std::set<std::int32_t> seen;
        std::int32_t reference = info.legacy_children_head;
        while (reference != 0) {
            if (!seen.insert(reference).second) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Legacy UStruct child chain is cyclic",
                                                  GSection));
            }
            NativeObjectSnapshot child;
            const Status decoded = builder.decode_export(reference, child);
            if (!decoded) {
                return decoded;
            }
            std::uint32_t field_index = GSchemaNoIndex;
            const Status appended =
                builder.append_snapshot(child, GSchemaRoleProperty, root_index, field_index);
            if (!appended) {
                return appended;
            }
            (void)field_index;
            chain.push_back(reference);
            ++field_count;
            reference = child.info.has_legacy_field_next ? child.info.legacy_field_next : 0;
        }
        snapshot.children = std::move(chain);
        info.child_count = static_cast<std::uint32_t>(snapshot.children.size());
    } else {
        for (const std::int32_t reference : snapshot.children) {
            if (reference == 0) {
                continue;
            }
            NativeObjectSnapshot child;
            const Status decoded = builder.decode_export(reference, child);
            if (!decoded) {
                return decoded;
            }
            std::uint32_t field_index = GSchemaNoIndex;
            const Status appended =
                builder.append_snapshot(child, GSchemaRoleProperty, root_index, field_index);
            if (!appended) {
                return appended;
            }
            (void)field_index;
            ++field_count;
        }
    }
    builder.nodes[root_index].info.property_count = field_count;
    builder.nodes[root_index].info.child_count = field_count;
    snapshot.schema.nodes = std::move(builder.nodes);
    snapshot.schema.consumed = 0U;
    info.has_schema_list = true;
    info.property_count = field_count;
    info.legacy_property_schema = true;
    return {};
}

/** Builds the snapshot schema for one decoded legacy UProperty export. */
Status build_legacy_property_schema(const Package& package, const SchemaNodeRecord& field,
                                    const std::vector<LegacyPropertyChildRef>& children,
                                    const SchemaRegistry* registry, LegacyDecodeState& state,
                                    NativeObjectSnapshot& snapshot) {
    LegacySchemaBuilder builder{package, registry, state, {}, {}};
    SchemaNodeRecord root{};
    root.info.kind = GSchemaKindRoot;
    root.info.role = GSchemaRoleRoot;
    root.info.property_kind = GSchemaPropertyUnknown;
    std::uint32_t root_index = 0U;
    const Status root_status = builder.add_node(GSchemaNoIndex, root, root_index);
    if (!root_status) {
        return root_status;
    }
    std::uint32_t field_index = GSchemaNoIndex;
    const Status field_status = builder.add_node(root_index, field, field_index);
    if (!field_status) {
        return field_status;
    }
    for (const LegacyPropertyChildRef& child : children) {
        if (child.package_index == 0) {
            continue;
        }
        NativeObjectSnapshot child_snapshot;
        const Status decoded = builder.decode_export(child.package_index, child_snapshot);
        if (!decoded) {
            return decoded;
        }
        std::uint32_t child_index = GSchemaNoIndex;
        const Status appended =
            builder.append_snapshot(child_snapshot, child.role, field_index, child_index);
        if (!appended) {
            return appended;
        }
        (void)child_index;
    }
    builder.nodes[root_index].info.property_count = 1U;
    builder.nodes[root_index].info.child_count = 1U;
    snapshot.schema.nodes = std::move(builder.nodes);
    snapshot.schema.consumed = 0U;
    return {};
}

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
    /** Shared legacy child recursion state. */
    LegacyDecodeState* legacy_state = nullptr;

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
            if (legacy_state == nullptr) {
                return std::unexpected(make_error(ErrorCategory::internal_error,
                                                  "Legacy schema synthesis state is unavailable",
                                                  GSection));
            }
            return synthesize_legacy_struct_schema(package, info, snapshot, registry,
                                                   *legacy_state);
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

/** Removes an active export from recursion state on scope exit. */
struct ActiveExportGuard {
    /** Shared recursion state. */
    LegacyDecodeState& state;
    /** Export index removed on destruction. */
    std::uint32_t export_index;
    /** Restores depth and active-set membership. */
    ~ActiveExportGuard() {
        state.active.erase(export_index);
        --state.depth;
    }
};

} // namespace

ValueResult<NativeObjectSnapshot>
decode_native_object_recursive(const Package& package, std::uint32_t export_index,
                               NativeDecodeFailure& out_failure, const SchemaRegistry* registry,
                               bool duplicate_archive, LegacyDecodeState& state) {
    out_failure = NativeDecodeFailure::none;
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        out_failure = NativeDecodeFailure::invalid_argument;
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    if (state.depth >= schema_wire::GMaxNestingDepth) {
        out_failure = NativeDecodeFailure::malformed;
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native object nesting exceeds limit", GSection));
    }
    if (!state.active.insert(export_index).second) {
        out_failure = NativeDecodeFailure::malformed;
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native object child reference is cyclic", GSection));
    }
    ++state.depth;
    const ActiveExportGuard active_guard{state, export_index};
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
    const ValueResult<ExportClassification> classification = classify_export(package, entry);
    if (!classification) {
        out_failure = failure_from_error(classification.error());
        return std::unexpected(classification.error());
    }
    const bool exact_uclass = classification->exact_uclass;
    const NativeObjectKind class_kind = classification->kind;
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

    result.info.kind = class_kind;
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
    DecodeWireHooks hooks{package, registry, payload, result, &base_failure, &state};
    if (class_kind == NativeObjectKind::struct_type || class_kind == NativeObjectKind::class_type ||
        class_kind == NativeObjectKind::function) {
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
    switch (class_kind) {
    case NativeObjectKind::field:
        break;
    case NativeObjectKind::property: {
        if (classification->legacy_property == nullptr) {
            out_failure = NativeDecodeFailure::unsupported_class;
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Legacy UProperty class descriptor is missing",
                                              GSection));
        }
        const LegacyPropertyClassSpec& spec = *classification->legacy_property;
        LegacyPropertyBaseInfo base{};
        SchemaNodeRecord field{};
        std::vector<LegacyPropertyChildRef> child_refs;
        const Status decoded =
            decode_legacy_property_body(package, archive.reader(), spec, base, field, child_refs);
        if (!decoded) {
            out_failure = failure_from_error(decoded.error());
            return std::unexpected(decoded.error());
        }
        result.info.has_legacy_field_next = base.has_next;
        result.info.legacy_field_next = base.next;
        result.info.has_schema_list = true;
        result.info.property_count = 1U;
        const Status schema_status =
            build_legacy_property_schema(package, field, child_refs, registry, state, result);
        if (!schema_status) {
            out_failure = failure_from_error(schema_status.error());
            return std::unexpected(schema_status.error());
        }
        break;
    }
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

ValueResult<NativeObjectSnapshot> decode_native_object_classified(const Package& package,
                                                                  std::uint32_t export_index,
                                                                  NativeDecodeFailure& out_failure,
                                                                  const SchemaRegistry* registry,
                                                                  bool duplicate_archive) {
    LegacyDecodeState state;
    return decode_native_object_recursive(package, export_index, out_failure, registry,
                                          duplicate_archive, state);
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

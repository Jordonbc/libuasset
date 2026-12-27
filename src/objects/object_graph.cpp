// SPDX-License-Identifier: MPL-2.0

#include "objects/object_graph.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "objects/native_object.h"
#include "objects/object_payload.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace libuasset {
namespace {

constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::uint32_t GNoExplicitCdo = UINT32_MAX;
constexpr std::uint32_t GNativePropertyOrdinal = UINT32_MAX;
constexpr std::size_t GReferenceValueBytes = 4U;

/** Maps a plain top-level reference tag type name to its edge kind. */
ObjectGraphRefKind raw_reference_kind(std::string_view type_name) noexcept {
    if (type_name == "ObjectProperty") {
        return ObjectGraphRefKind::object;
    }
    if (type_name == "ClassProperty") {
        return ObjectGraphRefKind::class_reference;
    }
    if (type_name == "InterfaceProperty") {
        return ObjectGraphRefKind::interface;
    }
    if (type_name == "WeakObjectProperty") {
        return ObjectGraphRefKind::weak_object;
    }
    if (type_name == "LazyObjectProperty") {
        return ObjectGraphRefKind::lazy_object;
    }
    return ObjectGraphRefKind::unknown;
}

/** Returns true for a tag that carries one plain four-byte package index. */
bool is_plain_reference_tag(const TaggedPropertyTag& tag) {
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes || tag.array_index < 0 ||
        tag.value_size != GReferenceValueBytes ||
        raw_reference_kind(tag.root_type_name) == ObjectGraphRefKind::unknown) {
        return false;
    }
    if (tag.modern) {
        if (tag.type_tree.size() != 1U) {
            return false;
        }
        const TypeNameNode& root = tag.type_tree.front();
        return root.name.number == 0 && root.children.empty();
    }
    return tag.legacy_type.number == 0;
}

/** Returns true when a package index is meaningful and within table bounds. */
bool valid_package_index(const Package& package, std::int32_t index) {
    const PackageIndexClassification classification =
        classify_package_index(index, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    return classification.valid;
}

/** Reads the stored outer index of any package index, rejecting invalid refs. */
bool outer_of(const Package& package, std::int32_t package_index, std::int32_t& out_outer) {
    const PackageIndexClassification classification =
        classify_package_index(package_index, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    if (!classification.valid || classification.kind == PackageIndexKind::null_reference) {
        return false;
    }
    if (classification.kind == PackageIndexKind::local_export) {
        out_outer = package.exports.entries()[classification.resolved_index].outer_index;
        return true;
    }
    out_outer = package.imports.entries()[classification.resolved_index].outer_index;
    return true;
}

/** Returns true when the outer chain starting at index cycles or hits a bad ref. */
bool outer_chain_has_problem(const Package& package, std::int32_t index);

/** Classifies an import target by walking its outer chain without external loading. */
ObjectGraphResolution resolve_import_resolution(const Package& package, std::size_t import_index) {
    const std::vector<ImportEntry>& imports = package.imports.entries();
    if (import_index >= imports.size() || import_index >= static_cast<std::size_t>(INT32_MAX / 2)) {
        return ObjectGraphResolution::invalid;
    }
    const std::int32_t reference = -static_cast<std::int32_t>(import_index) - 1;
    if (outer_chain_has_problem(package, reference)) {
        return ObjectGraphResolution::invalid;
    }
    std::int32_t current = reference;
    while (current < 0) {
        const std::size_t index = static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
        if (index >= imports.size()) {
            return ObjectGraphResolution::invalid;
        }
        const ImportEntry& entry = imports[index];
        if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
            return ObjectGraphResolution::external_import;
        }
        if (entry.outer_index == 0) {
            return ObjectGraphResolution::external_import;
        }
        if (entry.outer_index > 0) {
            return ObjectGraphResolution::local_import;
        }
        current = entry.outer_index;
    }
    return ObjectGraphResolution::invalid;
}

/** Resolves one raw package index using precomputed per-import resolution states. */
ObjectGraphResolution
resolve_reference_resolution(const Package& package,
                             const std::vector<ObjectGraphResolution>& import_resolutions,
                             std::int32_t raw_index) {
    const PackageIndexClassification classification =
        classify_package_index(raw_index, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    if (!classification.valid) {
        return ObjectGraphResolution::invalid;
    }
    switch (classification.kind) {
    case PackageIndexKind::null_reference:
        return ObjectGraphResolution::null_reference;
    case PackageIndexKind::local_export:
        return ObjectGraphResolution::local_export;
    case PackageIndexKind::imported_reference: {
        const std::size_t index = static_cast<std::size_t>(classification.resolved_index);
        if (index >= import_resolutions.size()) {
            return ObjectGraphResolution::invalid;
        }
        return import_resolutions[index];
    }
    default:
        return ObjectGraphResolution::invalid;
    }
}

/** Returns true when the outer chain starting at index cycles or hits a bad ref. */
bool outer_chain_has_problem(const Package& package, std::int32_t index) {
    if (index == 0) {
        return false;
    }
    std::vector<std::uint32_t> visited;
    std::int32_t current = index;
    while (current != 0) {
        if (!valid_package_index(package, current)) {
            return true;
        }
        const PackageIndexClassification classification =
            classify_package_index(current, static_cast<std::int32_t>(package.export_count()),
                                   static_cast<std::int32_t>(package.import_count()));
        if (classification.kind == PackageIndexKind::null_reference) {
            return false;
        }
        const std::uint32_t node_id =
            classification.kind == PackageIndexKind::local_export
                ? static_cast<std::uint32_t>(classification.resolved_index)
                : static_cast<std::uint32_t>(package.export_count() +
                                             classification.resolved_index);
        if (std::find(visited.begin(), visited.end(), node_id) != visited.end()) {
            return true;
        }
        visited.push_back(node_id);
        if (!outer_of(package, current, current)) {
            return true;
        }
    }
    return false;
}

/** Maps a decoded value kind to the private graph edge kind. */
ObjectGraphRefKind map_ref_kind(std::uint32_t value_kind) noexcept {
    switch (value_kind) {
    case GValueKindObjectRef:
        return ObjectGraphRefKind::object;
    case GValueKindClassRef:
        return ObjectGraphRefKind::class_reference;
    case GValueKindInterfaceRef:
        return ObjectGraphRefKind::interface;
    case GValueKindWeakObjectRef:
        return ObjectGraphRefKind::weak_object;
    case GValueKindLazyObjectRef:
        return ObjectGraphRefKind::lazy_object;
    case GValueKindDelegate:
    case GValueKindMulticastInlineDelegate:
    case GValueKindMulticastSparseDelegate:
        return ObjectGraphRefKind::delegate;
    case GValueKindFieldPath:
        return ObjectGraphRefKind::field_path_owner;
    case GValueKindSoftObjectRef:
        return ObjectGraphRefKind::soft_object;
    case GValueKindSoftClassRef:
        return ObjectGraphRefKind::soft_class;
    default:
        return ObjectGraphRefKind::unknown;
    }
}

/** Copies one decoded text span from the snapshot pool. */
std::string span_text(const DecodedPropertyValue& document, const ValueTextSpan& span) {
    if (span.length == 0U || span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return {};
    }
    return std::string(document.text_pool.data() + span.offset, span.length);
}

/** Copies validated lazy-object GUID annotation fields when payload framing resolves. */
void fill_lazy_guid_fields(const ObjectPayloadSnapshot* payload, ObjectGraphNodeRecord& node) {
    if (payload == nullptr) {
        node.lazy_guid_state = ObjectGraphLazyGuidState::unavailable;
        return;
    }
    node.lazy_guid_state = payload->info.has_lazy_guid ? ObjectGraphLazyGuidState::present
                                                       : ObjectGraphLazyGuidState::absent;
    node.has_lazy_guid_marker = payload->info.has_lazy_marker;
    node.has_lazy_guid = payload->info.has_lazy_guid;
    for (std::size_t word = 0U; word < 4U; ++word) {
        node.lazy_guid_words[word] = payload->info.lazy_guid_words[word];
    }
    node.lazy_guid_marker_offset = payload->info.marker_offset;
    node.lazy_guid_marker_size = payload->info.marker_size;
    const std::uint64_t payload_size = static_cast<std::uint64_t>(payload->payload_bytes.size());
    if (payload->info.marker_size != 0U && payload->info.marker_offset <= payload_size &&
        payload->info.marker_size <= payload_size - payload->info.marker_offset) {
        const std::size_t begin = static_cast<std::size_t>(payload->info.marker_offset);
        const std::size_t count = static_cast<std::size_t>(payload->info.marker_size);
        node.lazy_guid_annotation.assign(payload->payload_bytes.begin() + begin,
                                         payload->payload_bytes.begin() + begin + count);
    }
}

/** Copies GUID words into the little-endian property GUID bytes. */
void copy_property_guid(const Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

/** Appends an edge for a plain reference tag whose value could not resolve semantically. */
void append_raw_reference_edge(const Package& package, std::uint32_t export_index,
                               std::uint32_t ordinal, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes,
                               const std::vector<ObjectGraphResolution>& import_resolutions,
                               ObjectGraphSnapshot& out) {
    BinaryReader reader(value_bytes, package.byte_swapped);
    std::int32_t index = 0;
    if (!reader.read_i32(index)) {
        return;
    }
    ObjectGraphEdgeRecord edge;
    edge.source_export_index = export_index;
    edge.property_ordinal = ordinal;
    edge.value_node_index = 0U;
    edge.kind = raw_reference_kind(tag.root_type_name);
    edge.target_package_index = index;
    edge.target_is_valid = valid_package_index(package, index);
    edge.target_resolution = resolve_reference_resolution(package, import_resolutions, index);
    edge.soft_path_table_index = -1;
    edge.property_name = tag.name;
    if (tag.has_property_guid) {
        edge.has_property_guid = true;
        copy_property_guid(tag.property_guid, edge.property_guid);
    }
    out.edges.push_back(std::move(edge));
}

/**
 * Locates the validated script-property stream span for one export.
 *
 * Object-payload framing is authoritative for both offset-bearing UE5 packages
 * and legacy offsetless packages. Only exports whose framing decodes a
 * complete script block contribute script edges; exact UClass frames, malformed
 * frames and unsupported native layouts expose no script block.
 */
std::optional<std::span<const std::uint8_t>> locate_script_stream(const Package& package,
                                                                  std::uint32_t export_index) {
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::nullopt;
    }
    const ValueResult<ObjectPayloadSnapshot> frame = decode_object_payload(package, export_index);
    if (!frame || !frame->info.has_script_block) {
        return std::nullopt;
    }
    const std::uint64_t offset = frame->info.script_offset;
    const std::uint64_t size = frame->info.script_size;
    if (offset > static_cast<std::uint64_t>(payload.size()) ||
        size > static_cast<std::uint64_t>(payload.size()) - offset) {
        return std::nullopt;
    }
    return payload.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
}

/** Decodes one export's script-property reference edges. */
void scan_export_edges(const Package& package, std::uint32_t export_index,
                       const std::vector<ObjectGraphResolution>& import_resolutions,
                       ObjectGraphSnapshot& out) {
    out.export_edge_ranges.push_back({static_cast<std::uint32_t>(out.edges.size()), 0U});
    const std::uint32_t start_slot = static_cast<std::uint32_t>(out.export_edge_ranges.size() - 1U);
    const std::optional<std::span<const std::uint8_t>> script =
        locate_script_stream(package, export_index);
    if (!script) {
        return;
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(*script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed || parsed->consumed_size != script->size()) {
        return;
    }
    out.exports[export_index].script_scanned = true;
    std::uint32_t property_ordinal = 0U;
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            break;
        }
        const std::uint32_t ordinal = property_ordinal++;
        if (!tag.has_value_bytes || tag.value_offset > script->size() ||
            tag.value_size > script->size() - tag.value_offset) {
            continue;
        }
        const std::span<const std::uint8_t> value_bytes = script->subspan(
            static_cast<std::size_t>(tag.value_offset), static_cast<std::size_t>(tag.value_size));
        ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(package, tag, value_bytes, package.limits);
        if (!decoded) {
            if (is_plain_reference_tag(tag)) {
                append_raw_reference_edge(package, export_index, ordinal, tag, value_bytes,
                                          import_resolutions, out);
            }

            continue;
        }
        for (std::size_t node_index = 0U; node_index < decoded->nodes.size(); ++node_index) {
            const DecodedValueNode& node = decoded->nodes[node_index];
            const ObjectGraphRefKind ref_kind = map_ref_kind(node.kind);
            if (ref_kind == ObjectGraphRefKind::unknown) {
                continue;
            }
            const bool is_soft = ref_kind == ObjectGraphRefKind::soft_object ||
                                 ref_kind == ObjectGraphRefKind::soft_class;
            if (!is_soft && !node.has_package_index) {
                continue;
            }
            ObjectGraphEdgeRecord edge;
            edge.source_export_index = export_index;
            edge.property_ordinal = ordinal;
            edge.value_node_index = static_cast<std::uint32_t>(node_index);
            edge.kind = ref_kind;
            edge.soft_path_table_index = -1;
            if (is_soft) {
                edge.target_package_index = 0;
                edge.target_is_valid = true;
                edge.target_resolution = ObjectGraphResolution::soft_path;
                edge.soft_path_table_index = node.table_index;
                edge.has_soft_path_table_index = node.table_index >= 0;
                edge.has_soft_path_names = node.has_soft_path_names;
                if (node.has_soft_path_names) {
                    edge.soft_package_name = node.soft_package_name;
                    edge.soft_asset_name = node.soft_asset_name;
                }
            } else {
                edge.target_package_index = node.package_index;
                edge.target_is_valid = valid_package_index(package, node.package_index);
                edge.target_resolution =
                    resolve_reference_resolution(package, import_resolutions, node.package_index);
            }
            edge.property_name = tag.name;
            edge.reference_path = span_text(*decoded, node.reference_path);
            if (tag.has_property_guid) {
                edge.has_property_guid = true;
                copy_property_guid(tag.property_guid, edge.property_guid);
            }
            out.edges.push_back(std::move(edge));
        }
    }
    out.export_edge_ranges[start_slot].second =
        static_cast<std::uint32_t>(out.edges.size()) - out.export_edge_ranges[start_slot].first;
}

/** Appends one edge for a native UStruct-family package-index field. */
void append_native_edge(const Package& package, std::uint32_t export_index,
                        const std::vector<ObjectGraphResolution>& import_resolutions,
                        ObjectGraphNativeField native_field, std::uint32_t entry_index,
                        ObjectGraphRefKind kind, std::int32_t target_index,
                        ObjectGraphSnapshot& out) {
    ObjectGraphEdgeRecord edge;
    edge.source_export_index = export_index;
    edge.property_ordinal = GNativePropertyOrdinal;
    edge.value_node_index = 0U;
    edge.native_field = native_field;
    edge.native_entry_index = entry_index;
    edge.kind = kind;
    edge.target_package_index = target_index;
    edge.target_is_valid = valid_package_index(package, target_index);
    edge.target_resolution =
        resolve_reference_resolution(package, import_resolutions, target_index);
    edge.soft_path_table_index = -1;
    out.edges.push_back(std::move(edge));
}

/** Extracts native UStruct-family and schema descriptor references and CDO links. */
void scan_native_object_edges(const Package& package, std::uint32_t export_index,
                              const std::vector<ObjectGraphResolution>& import_resolutions,
                              bool duplicate_archive, ObjectGraphSnapshot& out) {
    const ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(package, export_index, nullptr, duplicate_archive);
    if (!decoded) {
        return;
    }
    const NativeObjectSnapshot& native = *decoded;
    const NativeObjectInfo& info = native.info;
    if (info.kind == NativeObjectKind::class_type && info.has_class_default_object &&
        info.class_default_object > 0) {
        const std::uint32_t target = static_cast<std::uint32_t>(info.class_default_object - 1);
        if (target < out.exports.size()) {
            out.explicit_cdo_by_export[export_index] = target;
        }
    }
    if (info.kind == NativeObjectKind::struct_type || info.kind == NativeObjectKind::class_type ||
        info.kind == NativeObjectKind::function) {
        append_native_edge(package, export_index, import_resolutions,
                           ObjectGraphNativeField::super_struct, 0U, ObjectGraphRefKind::object,
                           info.super_struct, out);
        for (std::size_t index = 0U; index < native.children.size(); ++index) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::child, static_cast<std::uint32_t>(index),
                               ObjectGraphRefKind::object, native.children[index], out);
        }
    }
    if (info.kind == NativeObjectKind::class_type) {
        for (std::size_t index = 0U; index < native.func_map.size(); ++index) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::func_map_function,
                               static_cast<std::uint32_t>(index), ObjectGraphRefKind::object,
                               native.func_map[index].function_ref, out);
        }
        append_native_edge(package, export_index, import_resolutions,
                           ObjectGraphNativeField::class_within, 0U,
                           ObjectGraphRefKind::class_reference, info.class_within, out);
        for (std::size_t index = 0U; index < native.interfaces.size(); ++index) {
            append_native_edge(
                package, export_index, import_resolutions, ObjectGraphNativeField::interface_class,
                static_cast<std::uint32_t>(index), ObjectGraphRefKind::class_reference,
                native.interfaces[index].interface_class_ref, out);
        }
        if (info.has_class_generated_by) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::class_generated_by, 0U,
                               ObjectGraphRefKind::object, info.class_generated_by, out);
        }
        if (info.has_class_default_object) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::class_default_object, 0U,
                               ObjectGraphRefKind::object, info.class_default_object, out);
        }
    }
    if (info.kind == NativeObjectKind::function) {
        if (info.has_event_graph) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::event_graph_function, 0U,
                               ObjectGraphRefKind::object, info.event_graph_function, out);
        }
        if (info.has_duplicate_fields) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::first_property_to_init, 0U,
                               ObjectGraphRefKind::object, info.first_property_to_init, out);
        }
    }
    for (std::size_t index = 0U; index < native.schema.nodes.size(); ++index) {
        const SchemaNodeDescriptor& node = native.schema.nodes[index].info;
        if (node.has_object_ref != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::schema_object,
                               static_cast<std::uint32_t>(index), ObjectGraphRefKind::object,
                               node.object_ref, out);
        }
        if (node.has_secondary_object_ref != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               ObjectGraphNativeField::schema_secondary_object,
                               static_cast<std::uint32_t>(index), ObjectGraphRefKind::object,
                               node.secondary_object_ref, out);
        }
    }
}

} // namespace

ValueResult<ObjectGraphSnapshot> build_object_graph(const Package& package,
                                                    bool duplicate_archive) {
    ObjectGraphSnapshot result;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    const std::vector<ImportEntry>& imports = package.imports.entries();
    result.exports.reserve(exports.size());
    result.imports.reserve(imports.size());
    std::vector<ObjectGraphResolution> import_resolutions;
    import_resolutions.reserve(imports.size());
    for (std::size_t index = 0U; index < imports.size(); ++index) {
        import_resolutions.push_back(resolve_import_resolution(package, index));
    }

    for (std::size_t index = 0U; index < exports.size(); ++index) {
        const ExportEntry& entry = exports[index];
        ObjectGraphNodeRecord node;
        node.is_export = true;
        node.table_index = static_cast<std::uint32_t>(index);
        node.package_index = static_cast<std::int32_t>(index + 1U);
        node.class_ref = entry.class_index;
        node.super_ref = entry.super_index;
        node.template_ref = entry.template_index;
        node.outer_ref = entry.outer_index;
        node.class_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.class_index);
        node.super_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.super_index);
        node.template_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.template_index);
        node.outer_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.outer_index);
        node.object_flags = entry.object_flags;
        std::span<const std::uint8_t> payload;
        if (package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            node.payload_size = payload.size();
        } else {
            node.payload_size = static_cast<std::uint64_t>(entry.serial_size);
        }
        node.object_name = entry.object_name;
        node.is_subobject = entry.outer_index != 0;
        node.outer_chain_cycle = outer_chain_has_problem(package, node.package_index);
        node.is_class_default_object = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
        ValueResult<ObjectPayloadSnapshot> frame =
            decode_object_payload(package, static_cast<std::uint32_t>(index));
        fill_lazy_guid_fields(frame ? &*frame : nullptr, node);
        result.exports.push_back(std::move(node));
        if (frame) {
            result.export_payload_infos.push_back(frame->info);
            result.export_payload_info_present.push_back(1U);
        } else {
            ObjectPayloadInfo empty{};

            result.export_payload_infos.push_back(empty);
            result.export_payload_info_present.push_back(0U);
        }
        ValueResult<std::string> path =
            resolve_object_path(package, result.exports.back().package_index, {});
        const bool resolved = static_cast<bool>(path);
        result.exports.back().object_path_resolved = resolved;
        result.export_paths.push_back(path ? std::move(*path) : std::string());
    }
    for (std::size_t index = 0U; index < imports.size(); ++index) {
        const ImportEntry& entry = imports[index];
        ObjectGraphNodeRecord node;
        node.is_export = false;
        node.table_index = static_cast<std::uint32_t>(index);
        node.package_index = -static_cast<std::int32_t>(index + 1U);
        node.outer_ref = entry.outer_index;
        node.outer_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.outer_index);
        node.object_name = entry.object_name;
        node.import_class_package = entry.class_package;
        node.import_class_name = entry.class_name;
        node.outer_chain_cycle = outer_chain_has_problem(package, node.package_index);
        result.imports.push_back(std::move(node));
        ValueResult<std::string> path =
            resolve_object_path(package, result.imports.back().package_index, {});
        const bool resolved = static_cast<bool>(path);
        result.imports.back().object_path_resolved = resolved;
        result.import_paths.push_back(path ? std::move(*path) : std::string());
    }
    result.export_edge_ranges.reserve(exports.size());
    result.explicit_cdo_by_export.assign(result.exports.size(), GNoExplicitCdo);
    for (std::size_t index = 0U; index < exports.size(); ++index) {
        scan_export_edges(package, static_cast<std::uint32_t>(index), import_resolutions, result);
        if (!result.exports[index].is_class_default_object) {
            scan_native_object_edges(package, static_cast<std::uint32_t>(index), import_resolutions,
                                     duplicate_archive, result);
        }
        if (index < result.export_edge_ranges.size()) {
            result.export_edge_ranges[index].second =
                static_cast<std::uint32_t>(result.edges.size()) -
                result.export_edge_ranges[index].first;
        }
    }
    return result;
}

const ObjectGraphNodeRecord* find_object_graph_node(const ObjectGraphSnapshot& snapshot,
                                                    std::int32_t package_index) noexcept {
    if (package_index == 0) {
        return nullptr;
    }
    if (package_index > 0) {
        const std::uint32_t slot = static_cast<std::uint32_t>(package_index - 1);
        return slot < snapshot.exports.size() ? &snapshot.exports[slot] : nullptr;
    }
    const std::uint32_t slot =
        static_cast<std::uint32_t>(-static_cast<std::int64_t>(package_index) - 1);
    return slot < snapshot.imports.size() ? &snapshot.imports[slot] : nullptr;
}

ValueResult<std::vector<std::int32_t>> resolve_outer_chain(const ObjectGraphSnapshot& snapshot,
                                                           std::int32_t package_index) {
    std::vector<std::int32_t> chain;
    if (package_index == 0) {
        return chain;
    }
    if (find_object_graph_node(snapshot, package_index) == nullptr) {
        return propagate_error<std::vector<std::int32_t>>(make_error(
            ErrorCategory::invalid_argument, "Package index is out of range", "object-graph"));
    }
    std::vector<std::int32_t> visited;
    std::int32_t current = package_index;
    while (current != 0) {
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
            return propagate_error<std::vector<std::int32_t>>(
                make_error(ErrorCategory::malformed_structure, "Outer chain contains a cycle",
                           "object-graph"));
        }
        visited.push_back(current);
        chain.push_back(current);
        const ObjectGraphNodeRecord* node = find_object_graph_node(snapshot, current);
        if (node == nullptr) {
            return propagate_error<std::vector<std::int32_t>>(
                make_error(ErrorCategory::malformed_structure,
                           "Outer chain references an unknown node", "object-graph"));
        }
        current = node->outer_ref;
    }
    return chain;
}

std::uint32_t count_child_exports(const ObjectGraphSnapshot& snapshot,
                                  std::int32_t outer_package_index) noexcept {
    std::uint32_t count = 0U;
    for (const ObjectGraphNodeRecord& node : snapshot.exports) {
        if (node.outer_ref == outer_package_index) {
            ++count;
        }
    }
    return count;
}

ValueResult<std::uint32_t> find_child_export(const ObjectGraphSnapshot& snapshot,
                                             std::int32_t outer_package_index,
                                             std::uint32_t ordinal) {
    std::uint32_t seen = 0U;
    for (std::size_t index = 0U; index < snapshot.exports.size(); ++index) {
        if (snapshot.exports[index].outer_ref != outer_package_index) {
            continue;
        }
        if (seen == ordinal) {
            return static_cast<std::uint32_t>(index);
        }
        ++seen;
    }
    return propagate_error<std::uint32_t>(make_error(
        ErrorCategory::invalid_argument, "Child ordinal is out of range", "object-graph"));
}

std::uint32_t find_class_default_object(const ObjectGraphSnapshot& snapshot,
                                        std::int32_t class_package_index) noexcept {
    if (class_package_index > 0) {
        const std::uint32_t class_export = static_cast<std::uint32_t>(class_package_index - 1);
        if (class_export < snapshot.explicit_cdo_by_export.size()) {
            const std::uint32_t linked = snapshot.explicit_cdo_by_export[class_export];
            if (linked < snapshot.exports.size()) {
                return linked;
            }
        }
    }
    for (std::uint32_t index = 0U; index < snapshot.exports.size(); ++index) {
        const ObjectGraphNodeRecord& node = snapshot.exports[index];
        if (node.is_class_default_object && node.class_ref == class_package_index) {
            return index;
        }
    }
    return GNoExplicitCdo;
}

ValueResult<std::int32_t> default_object_class(const ObjectGraphSnapshot& snapshot,
                                               std::uint32_t cdo_export_index) {
    if (cdo_export_index >= snapshot.exports.size()) {
        return propagate_error<std::int32_t>(make_error(ErrorCategory::invalid_argument,
                                                        "Invalid default object export or output",
                                                        "object-graph"));
    }
    return snapshot.exports[cdo_export_index].class_ref;
}

ValueResult<std::string> object_path_for(const ObjectGraphSnapshot& snapshot,
                                         std::int32_t package_index) {
    if (package_index == 0) {
        return std::string();
    }
    const ObjectGraphNodeRecord* node = find_object_graph_node(snapshot, package_index);
    if (node == nullptr) {
        return propagate_error<std::string>(make_error(
            ErrorCategory::invalid_argument, "Package index is out of range", "object-graph"));
    }
    if (node->outer_chain_cycle) {
        return propagate_error<std::string>(make_error(ErrorCategory::malformed_structure,
                                                       "Object outer chain is invalid or cyclic",
                                                       "object-graph"));
    }
    if (!node->object_path_resolved) {
        return propagate_error<std::string>(make_error(ErrorCategory::malformed_structure,
                                                       "Object path could not be resolved",
                                                       "object-graph"));
    }
    return package_index > 0 ? snapshot.export_paths[static_cast<std::size_t>(package_index - 1)]
                             : snapshot.import_paths[static_cast<std::size_t>(
                                   -static_cast<std::int64_t>(package_index) - 1)];
}

} // namespace libuasset

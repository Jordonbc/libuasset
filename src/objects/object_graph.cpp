#include "objects/object_graph.h"
#include <libuasset/advanced/package/name_types.h>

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
#include <libuasset/advanced/property/values.h>

namespace libuasset {
namespace {

constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::uint32_t GNoExplicitCdo = UINT32_MAX;
constexpr std::uint32_t GNativePropertyOrdinal = UINT32_MAX;
constexpr std::size_t GReferenceValueBytes = 4U;

/** Maps a plain top-level reference tag type name to its edge kind. */
uasset_object_graph_ref_kind raw_reference_kind(std::string_view type_name) noexcept {
    if (type_name == "ObjectProperty") {
        return UASSET_OBJECT_GRAPH_REF_OBJECT;
    }
    if (type_name == "ClassProperty") {
        return UASSET_OBJECT_GRAPH_REF_CLASS;
    }
    if (type_name == "InterfaceProperty") {
        return UASSET_OBJECT_GRAPH_REF_INTERFACE;
    }
    if (type_name == "WeakObjectProperty") {
        return UASSET_OBJECT_GRAPH_REF_WEAK_OBJECT;
    }
    if (type_name == "LazyObjectProperty") {
        return UASSET_OBJECT_GRAPH_REF_LAZY_OBJECT;
    }
    return UASSET_OBJECT_GRAPH_REF_UNKNOWN;
}

/** Returns true for a tag that carries one plain four-byte package index. */
bool is_plain_reference_tag(const TaggedPropertyTag& tag) {
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes || tag.array_index < 0 ||
        tag.value_size != GReferenceValueBytes ||
        raw_reference_kind(tag.root_type_name) == UASSET_OBJECT_GRAPH_REF_UNKNOWN) {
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

/** Converts NameRef to its public representation. */
uasset_name_ref public_name(const NameRef& reference) noexcept {
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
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
std::uint32_t resolve_import_resolution(const Package& package, std::size_t import_index) {
    const std::vector<ImportEntry>& imports = package.imports.entries();
    if (import_index >= imports.size() || import_index >= static_cast<std::size_t>(INT32_MAX / 2)) {
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    }
    const std::int32_t reference = -static_cast<std::int32_t>(import_index) - 1;
    if (outer_chain_has_problem(package, reference)) {
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    }
    std::int32_t current = reference;
    while (current < 0) {
        const std::size_t index = static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
        if (index >= imports.size()) {
            return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
        }
        const ImportEntry& entry = imports[index];
        if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
            return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
        }
        if (entry.outer_index == 0) {
            return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
        }
        if (entry.outer_index > 0) {
            return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_LOCAL_IMPORT);
        }
        current = entry.outer_index;
    }
    return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
}

/** Resolves one raw package index using precomputed per-import resolution states. */
std::uint32_t resolve_reference_resolution(const Package& package,
                                           const std::vector<std::uint32_t>& import_resolutions,
                                           std::int32_t raw_index) {
    const PackageIndexClassification classification =
        classify_package_index(raw_index, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    if (!classification.valid) {
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    }
    switch (classification.kind) {
    case PackageIndexKind::null_reference:
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    case PackageIndexKind::local_export:
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_LOCAL_EXPORT);
    case PackageIndexKind::imported_reference: {
        const std::size_t index = static_cast<std::size_t>(classification.resolved_index);
        if (index >= import_resolutions.size()) {
            return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
        }
        return import_resolutions[index];
    }
    default:
        return static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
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

/** Maps a decoded value kind to the public graph edge kind. */
uasset_object_graph_ref_kind map_ref_kind(std::uint32_t value_kind) noexcept {
    switch (value_kind) {
    case UASSET_VALUE_OBJECT_REF:
        return UASSET_OBJECT_GRAPH_REF_OBJECT;
    case UASSET_VALUE_CLASS_REF:
        return UASSET_OBJECT_GRAPH_REF_CLASS;
    case UASSET_VALUE_INTERFACE_REF:
        return UASSET_OBJECT_GRAPH_REF_INTERFACE;
    case UASSET_VALUE_WEAK_OBJECT_REF:
        return UASSET_OBJECT_GRAPH_REF_WEAK_OBJECT;
    case UASSET_VALUE_LAZY_OBJECT_REF:
        return UASSET_OBJECT_GRAPH_REF_LAZY_OBJECT;
    case UASSET_VALUE_DELEGATE:
    case UASSET_VALUE_MULTICAST_INLINE_DELEGATE:
    case UASSET_VALUE_MULTICAST_SPARSE_DELEGATE:
        return UASSET_OBJECT_GRAPH_REF_DELEGATE;
    case UASSET_VALUE_FIELD_PATH:
        return UASSET_OBJECT_GRAPH_REF_FIELD_PATH_OWNER;
    case UASSET_VALUE_SOFT_OBJECT_REF:
        return UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT;
    case UASSET_VALUE_SOFT_CLASS_REF:
        return UASSET_OBJECT_GRAPH_REF_SOFT_CLASS;
    default:
        return UASSET_OBJECT_GRAPH_REF_UNKNOWN;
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
        node.info.lazy_guid_state =
            static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE);
        return;
    }
    node.info.lazy_guid_state = payload->info.has_lazy_guid != 0U
                                    ? static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_PRESENT)
                                    : static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_ABSENT);
    node.info.has_lazy_guid_marker = payload->info.has_lazy_marker;
    node.info.has_lazy_guid = payload->info.has_lazy_guid;
    for (std::size_t word = 0U; word < 4U; ++word) {
        node.info.lazy_guid_words[word] = payload->info.lazy_guid_words[word];
    }
    node.info.lazy_guid_marker_offset = payload->info.marker_offset;
    node.info.lazy_guid_marker_size = payload->info.marker_size;
    const std::uint64_t payload_size = static_cast<std::uint64_t>(payload->payload_bytes.size());
    if (payload->info.marker_size != 0U && payload->info.marker_offset <= payload_size &&
        payload->info.marker_size <= payload_size - payload->info.marker_offset) {
        const std::size_t begin = static_cast<std::size_t>(payload->info.marker_offset);
        const std::size_t count = static_cast<std::size_t>(payload->info.marker_size);
        node.lazy_guid_annotation.assign(payload->payload_bytes.begin() + begin,
                                         payload->payload_bytes.begin() + begin + count);
    }
}

/** Copies GUID words into the public little-endian property GUID bytes. */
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
                               const std::vector<std::uint32_t>& import_resolutions,
                               ObjectGraphSnapshot& out) {
    BinaryReader reader(value_bytes, package.byte_swapped);
    std::int32_t index = 0;
    if (!reader.read_i32(index)) {
        return;
    }
    ObjectGraphEdgeRecord edge;
    edge.info.struct_size = static_cast<std::uint32_t>(sizeof(edge.info));
    edge.info.source_export_index = export_index;
    edge.info.property_ordinal = ordinal;
    edge.info.value_node_index = 0U;
    edge.info.kind = static_cast<std::uint32_t>(raw_reference_kind(tag.root_type_name));
    edge.info.target_package_index = index;
    edge.info.target_is_valid = valid_package_index(package, index) ? 1U : 0U;
    edge.info.target_resolution = resolve_reference_resolution(package, import_resolutions, index);
    edge.info.soft_path_table_index = -1;
    edge.info.property_name = public_name(tag.name);
    if (tag.has_property_guid) {
        edge.info.has_property_guid = 1U;
        copy_property_guid(tag.property_guid, edge.info.property_guid);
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
    if (!frame || frame->info.has_script_block == 0U) {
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
                       const std::vector<std::uint32_t>& import_resolutions,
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
    out.exports[export_index].info.script_scanned = 1U;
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
            const uasset_object_graph_ref_kind ref_kind = map_ref_kind(node.kind);
            if (ref_kind == UASSET_OBJECT_GRAPH_REF_UNKNOWN) {
                continue;
            }
            const bool is_soft = ref_kind == UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT ||
                                 ref_kind == UASSET_OBJECT_GRAPH_REF_SOFT_CLASS;
            if (!is_soft && !node.has_package_index) {
                continue;
            }
            ObjectGraphEdgeRecord edge;
            edge.info.struct_size = static_cast<std::uint32_t>(sizeof(edge.info));
            edge.info.source_export_index = export_index;
            edge.info.property_ordinal = ordinal;
            edge.info.value_node_index = static_cast<std::uint32_t>(node_index);
            edge.info.kind = static_cast<std::uint32_t>(ref_kind);
            edge.info.soft_path_table_index = -1;
            if (is_soft) {
                edge.info.target_package_index = 0;
                edge.info.target_is_valid = 1U;
                edge.info.target_resolution =
                    static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_SOFT_PATH);
                edge.info.soft_path_table_index = node.table_index;
                edge.info.has_soft_path_table_index = node.table_index >= 0 ? 1U : 0U;
                edge.info.has_soft_path_names = node.has_soft_path_names ? 1U : 0U;
                if (node.has_soft_path_names) {
                    edge.info.soft_package_name = public_name(node.soft_package_name);
                    edge.info.soft_asset_name = public_name(node.soft_asset_name);
                }
            } else {
                edge.info.target_package_index = node.package_index;
                edge.info.target_is_valid =
                    valid_package_index(package, node.package_index) ? 1U : 0U;
                edge.info.target_resolution =
                    resolve_reference_resolution(package, import_resolutions, node.package_index);
            }
            edge.info.property_name = public_name(tag.name);
            edge.reference_path = span_text(*decoded, node.reference_path);
            if (tag.has_property_guid) {
                edge.info.has_property_guid = 1U;
                copy_property_guid(tag.property_guid, edge.info.property_guid);
            }
            out.edges.push_back(edge);
        }
    }
    out.export_edge_ranges[start_slot].second =
        static_cast<std::uint32_t>(out.edges.size()) - out.export_edge_ranges[start_slot].first;
}

/** Appends one edge for a native UStruct-family package-index field. */
void append_native_edge(const Package& package, std::uint32_t export_index,
                        const std::vector<std::uint32_t>& import_resolutions,
                        std::uint32_t native_field, std::uint32_t entry_index,
                        uasset_object_graph_ref_kind kind, std::int32_t target_index,
                        ObjectGraphSnapshot& out) {
    ObjectGraphEdgeRecord edge;
    edge.info.struct_size = static_cast<std::uint32_t>(sizeof(edge.info));
    edge.info.source_export_index = export_index;
    edge.info.property_ordinal = GNativePropertyOrdinal;
    edge.info.value_node_index = 0U;
    edge.info.native_field = native_field;
    edge.info.native_entry_index = entry_index;
    edge.info.kind = static_cast<std::uint32_t>(kind);
    edge.info.target_package_index = target_index;
    edge.info.target_is_valid = valid_package_index(package, target_index) ? 1U : 0U;
    edge.info.target_resolution =
        resolve_reference_resolution(package, import_resolutions, target_index);
    edge.info.soft_path_table_index = -1;
    out.edges.push_back(std::move(edge));
}

/** Extracts native UStruct-family and schema descriptor references and CDO links. */
void scan_native_object_edges(const Package& package, std::uint32_t export_index,
                              const std::vector<std::uint32_t>& import_resolutions,
                              bool duplicate_archive, ObjectGraphSnapshot& out) {
    const ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(package, export_index, nullptr, duplicate_archive);
    if (!decoded) {
        return;
    }
    const NativeObjectSnapshot& native = *decoded;
    const uasset_native_object_info& info = native.info;
    if (info.kind == UASSET_NATIVE_OBJECT_CLASS && info.has_class_default_object != 0U &&
        info.class_default_object > 0) {
        const std::uint32_t target = static_cast<std::uint32_t>(info.class_default_object - 1);
        if (target < out.exports.size()) {
            out.explicit_cdo_by_export[export_index] = target;
        }
    }
    if (info.kind == UASSET_NATIVE_OBJECT_STRUCT || info.kind == UASSET_NATIVE_OBJECT_CLASS ||
        info.kind == UASSET_NATIVE_OBJECT_FUNCTION) {
        append_native_edge(package, export_index, import_resolutions,
                           UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT, 0U,
                           UASSET_OBJECT_GRAPH_REF_OBJECT, info.super_struct, out);
        for (std::size_t index = 0U; index < native.children.size(); ++index) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_CHILD,
                               static_cast<std::uint32_t>(index), UASSET_OBJECT_GRAPH_REF_OBJECT,
                               native.children[index], out);
        }
    }
    if (info.kind == UASSET_NATIVE_OBJECT_CLASS) {
        for (std::size_t index = 0U; index < native.func_map.size(); ++index) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_FUNC_MAP_FUNCTION,
                               static_cast<std::uint32_t>(index), UASSET_OBJECT_GRAPH_REF_OBJECT,
                               native.func_map[index].function_ref, out);
        }
        append_native_edge(package, export_index, import_resolutions,
                           UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_WITHIN, 0U, UASSET_OBJECT_GRAPH_REF_CLASS,
                           info.class_within, out);
        for (std::size_t index = 0U; index < native.interfaces.size(); ++index) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_INTERFACE_CLASS,
                               static_cast<std::uint32_t>(index), UASSET_OBJECT_GRAPH_REF_CLASS,
                               native.interfaces[index].interface_class_ref, out);
        }
        if (info.has_class_generated_by != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_GENERATED_BY, 0U,
                               UASSET_OBJECT_GRAPH_REF_OBJECT, info.class_generated_by, out);
        }
        if (info.has_class_default_object != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_DEFAULT_OBJECT, 0U,
                               UASSET_OBJECT_GRAPH_REF_OBJECT, info.class_default_object, out);
        }
    }
    if (info.kind == UASSET_NATIVE_OBJECT_FUNCTION) {
        if (info.has_event_graph != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_EVENT_GRAPH_FUNCTION, 0U,
                               UASSET_OBJECT_GRAPH_REF_OBJECT, info.event_graph_function, out);
        }
        if (info.has_duplicate_fields != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT, 0U,
                               UASSET_OBJECT_GRAPH_REF_OBJECT, info.first_property_to_init, out);
        }
    }
    for (std::size_t index = 0U; index < native.schema.nodes.size(); ++index) {
        const uasset_schema_node_info& node = native.schema.nodes[index].info;
        if (node.has_object_ref != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_OBJECT,
                               static_cast<std::uint32_t>(index), UASSET_OBJECT_GRAPH_REF_OBJECT,
                               node.object_ref, out);
        }
        if (node.has_secondary_object_ref != 0U) {
            append_native_edge(package, export_index, import_resolutions,
                               UASSET_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_SECONDARY_OBJECT,
                               static_cast<std::uint32_t>(index), UASSET_OBJECT_GRAPH_REF_OBJECT,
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
    std::vector<std::uint32_t> import_resolutions;
    import_resolutions.reserve(imports.size());
    for (std::size_t index = 0U; index < imports.size(); ++index) {
        import_resolutions.push_back(resolve_import_resolution(package, index));
    }

    for (std::size_t index = 0U; index < exports.size(); ++index) {
        const ExportEntry& entry = exports[index];
        ObjectGraphNodeRecord node;
        node.info.struct_size = static_cast<std::uint32_t>(sizeof(node.info));
        node.info.is_export = 1U;
        node.info.table_index = static_cast<std::uint32_t>(index);
        node.info.package_index = static_cast<std::int32_t>(index + 1U);
        node.info.class_ref = entry.class_index;
        node.info.super_ref = entry.super_index;
        node.info.template_ref = entry.template_index;
        node.info.outer_ref = entry.outer_index;
        node.info.class_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.class_index);
        node.info.super_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.super_index);
        node.info.template_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.template_index);
        node.info.outer_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.outer_index);
        node.info.object_flags = entry.object_flags;
        std::span<const std::uint8_t> payload;
        if (package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            node.info.payload_size = payload.size();
        } else {
            node.info.payload_size = static_cast<std::uint64_t>(entry.serial_size);
        }
        node.info.object_name = public_name(entry.object_name);
        node.info.has_outer = entry.outer_index != 0 ? 1U : 0U;
        node.info.is_subobject = entry.outer_index != 0 ? 1U : 0U;
        node.info.outer_chain_cycle =
            outer_chain_has_problem(package, node.info.package_index) ? 1U : 0U;
        node.info.is_class_default_object =
            (entry.object_flags & GClassDefaultObjectFlag) != 0U ? 1U : 0U;
        ValueResult<ObjectPayloadSnapshot> frame =
            decode_object_payload(package, static_cast<std::uint32_t>(index));
        fill_lazy_guid_fields(frame ? &*frame : nullptr, node);
        result.exports.push_back(node);
        if (frame) {
            result.export_payload_infos.push_back(frame->info);
            result.export_payload_info_present.push_back(1U);
        } else {
            uasset_object_payload_info empty{};
            empty.struct_size = static_cast<std::uint32_t>(sizeof(empty));
            result.export_payload_infos.push_back(empty);
            result.export_payload_info_present.push_back(0U);
        }
        ValueResult<std::string> path = resolve_object_path(package, node.info.package_index, {});
        result.exports.back().info.object_path_resolved = path ? 1U : 0U;
        result.export_paths.push_back(path ? std::move(*path) : std::string());
    }
    for (std::size_t index = 0U; index < imports.size(); ++index) {
        const ImportEntry& entry = imports[index];
        ObjectGraphNodeRecord node;
        node.info.struct_size = static_cast<std::uint32_t>(sizeof(node.info));
        node.info.is_export = 0U;
        node.info.table_index = static_cast<std::uint32_t>(index);
        node.info.package_index = -static_cast<std::int32_t>(index + 1U);
        node.info.outer_ref = entry.outer_index;
        node.info.outer_ref_resolution =
            resolve_reference_resolution(package, import_resolutions, entry.outer_index);
        node.info.object_name = public_name(entry.object_name);
        node.info.import_class_package = public_name(entry.class_package);
        node.info.import_class_name = public_name(entry.class_name);
        node.info.has_outer = entry.outer_index != 0 ? 1U : 0U;
        node.info.outer_chain_cycle =
            outer_chain_has_problem(package, node.info.package_index) ? 1U : 0U;
        result.imports.push_back(node);
        ValueResult<std::string> path = resolve_object_path(package, node.info.package_index, {});
        result.imports.back().info.object_path_resolved = path ? 1U : 0U;
        result.import_paths.push_back(path ? std::move(*path) : std::string());
    }
    result.export_edge_ranges.reserve(exports.size());
    result.explicit_cdo_by_export.assign(result.exports.size(), GNoExplicitCdo);
    for (std::size_t index = 0U; index < exports.size(); ++index) {
        scan_export_edges(package, static_cast<std::uint32_t>(index), import_resolutions, result);
        if (result.exports[index].info.is_class_default_object == 0U) {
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
        current = node->info.outer_ref;
    }
    return chain;
}

std::uint32_t count_child_exports(const ObjectGraphSnapshot& snapshot,
                                  std::int32_t outer_package_index) noexcept {
    std::uint32_t count = 0U;
    for (const ObjectGraphNodeRecord& node : snapshot.exports) {
        if (node.info.outer_ref == outer_package_index) {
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
        if (snapshot.exports[index].info.outer_ref != outer_package_index) {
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
        const uasset_object_graph_node_info& info = snapshot.exports[index].info;
        if (info.is_class_default_object != 0U && info.class_ref == class_package_index) {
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
    const uasset_object_graph_node_info& info = snapshot.exports[cdo_export_index].info;
    return info.class_ref;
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
    if (node->info.outer_chain_cycle != 0U) {
        return propagate_error<std::string>(make_error(ErrorCategory::malformed_structure,
                                                       "Object outer chain is invalid or cyclic",
                                                       "object-graph"));
    }
    if (node->info.object_path_resolved == 0U) {
        return propagate_error<std::string>(make_error(ErrorCategory::malformed_structure,
                                                       "Object path could not be resolved",
                                                       "object-graph"));
    }
    return package_index > 0 ? snapshot.export_paths[static_cast<std::size_t>(package_index - 1)]
                             : snapshot.import_paths[static_cast<std::size_t>(
                                   -static_cast<std::int64_t>(package_index) - 1)];
}

} // namespace libuasset

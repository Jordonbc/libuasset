#include "object_graph.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "libuasset/libuasset_values.h"
#include "native_object.h"
#include "object_payload.h"
#include "package_tables.h"
#include "properties.h"
#include "property_values.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "object-graph";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::uint32_t GNoExplicitCdo = UINT32_MAX;

/** Converts NameRef to its public representation. */
lu_name_ref public_name(const NameRef& reference) noexcept {
    lu_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Returns true when a package index is meaningful and within table bounds. */
bool valid_package_index(const Package& package, std::int32_t index) {
    const PackageIndexClassification classification = classify_package_index(
        index, static_cast<std::int32_t>(package.export_count()),
        static_cast<std::int32_t>(package.import_count()));
    return classification.valid;
}

/** Reads the stored outer index of any package index, rejecting invalid refs. */
bool outer_of(const Package& package, std::int32_t package_index, std::int32_t& out_outer) {
    const PackageIndexClassification classification = classify_package_index(
        package_index, static_cast<std::int32_t>(package.export_count()),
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
        const PackageIndexClassification classification = classify_package_index(
            current, static_cast<std::int32_t>(package.export_count()),
            static_cast<std::int32_t>(package.import_count()));
        if (classification.kind == PackageIndexKind::null_reference) {
            return false;
        }
        const std::uint32_t node_id =
            classification.kind == PackageIndexKind::local_export
                ? static_cast<std::uint32_t>(classification.resolved_index)
                : static_cast<std::uint32_t>(package.export_count() + classification.resolved_index);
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
lu_object_graph_ref_kind map_ref_kind(std::uint32_t value_kind) noexcept {
    switch (value_kind) {
    case LU_VALUE_OBJECT_REF:
        return LU_OBJECT_GRAPH_REF_OBJECT;
    case LU_VALUE_CLASS_REF:
        return LU_OBJECT_GRAPH_REF_CLASS;
    case LU_VALUE_INTERFACE_REF:
        return LU_OBJECT_GRAPH_REF_INTERFACE;
    case LU_VALUE_WEAK_OBJECT_REF:
        return LU_OBJECT_GRAPH_REF_WEAK_OBJECT;
    case LU_VALUE_LAZY_OBJECT_REF:
        return LU_OBJECT_GRAPH_REF_LAZY_OBJECT;
    case LU_VALUE_DELEGATE:
    case LU_VALUE_MULTICAST_INLINE_DELEGATE:
    case LU_VALUE_MULTICAST_SPARSE_DELEGATE:
        return LU_OBJECT_GRAPH_REF_DELEGATE;
    case LU_VALUE_FIELD_PATH:
        return LU_OBJECT_GRAPH_REF_FIELD_PATH_OWNER;
    case LU_VALUE_SOFT_OBJECT_REF:
        return LU_OBJECT_GRAPH_REF_SOFT_OBJECT;
    case LU_VALUE_SOFT_CLASS_REF:
        return LU_OBJECT_GRAPH_REF_SOFT_CLASS;
    default:
        return LU_OBJECT_GRAPH_REF_UNKNOWN;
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
void fill_lazy_guid_fields(const Package& package, std::uint32_t export_index,
                           ObjectGraphNodeRecord& node) {
    ValueResult<ObjectPayloadSnapshot> payload = decode_object_payload(package, export_index);
    if (!payload) {
        return;
    }
    node.info.has_lazy_guid_marker = payload->info.has_lazy_marker;
    node.info.has_lazy_guid = payload->info.has_lazy_guid;
    for (std::size_t word = 0U; word < 4U; ++word) {
        node.info.lazy_guid_words[word] = payload->info.lazy_guid_words[word];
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

/** Decodes one export's script-property reference edges. */
void scan_export_edges(const Package& package, std::uint32_t export_index,
                       const ExportEntry& entry, ObjectGraphSnapshot& out) {
    out.export_edge_ranges.push_back({static_cast<std::uint32_t>(out.edges.size()), 0U});
    const std::uint32_t start_slot = static_cast<std::uint32_t>(out.export_edge_ranges.size() - 1U);
    if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
        !entry.has_script_offsets) {
        return;
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start < 0 || end <= start) {
        return;
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload) ||
        static_cast<std::uint64_t>(end) > payload.size()) {
        return;
    }
    const std::span<const std::uint8_t> script = payload.subspan(
        static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        script, true, versions, package.names, ParseLimits{}, diagnostics,
        package.byte_swapped, false);
    if (!parsed || parsed->consumed_size != script.size()) {
        return;
    }
    out.exports[export_index].info.script_scanned = 1U;
    std::uint32_t property_ordinal = 0U;
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            break;
        }
        const std::uint32_t ordinal = property_ordinal++;
        if (!tag.has_value_bytes || tag.value_offset > script.size() ||
            tag.value_size > script.size() - tag.value_offset) {
            continue;
        }
        const std::span<const std::uint8_t> value_bytes = script.subspan(
            static_cast<std::size_t>(tag.value_offset), static_cast<std::size_t>(tag.value_size));
        ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(package, tag, value_bytes, ParseLimits{});
        if (!decoded) {
            continue;
        }
        for (std::size_t node_index = 0U; node_index < decoded->nodes.size(); ++node_index) {
            const DecodedValueNode& node = decoded->nodes[node_index];
            const lu_object_graph_ref_kind ref_kind = map_ref_kind(node.kind);
            if (ref_kind == LU_OBJECT_GRAPH_REF_UNKNOWN) {
                continue;
            }
            const bool is_soft = ref_kind == LU_OBJECT_GRAPH_REF_SOFT_OBJECT ||
                                 ref_kind == LU_OBJECT_GRAPH_REF_SOFT_CLASS;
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

/** Records explicit UClass ClassDefaultObject links when native decoding succeeds. */
void scan_explicit_cdo_links(const Package& package, ObjectGraphSnapshot& out) {
    out.explicit_cdo_by_export.assign(out.exports.size(), GNoExplicitCdo);
    for (std::uint32_t index = 0U; index < out.exports.size(); ++index) {
        if (out.exports[index].info.is_class_default_object != 0U) {
            continue;
        }
        ValueResult<NativeObjectSnapshot> decoded = decode_native_object(package, index);
        if (!decoded || decoded->info.kind != LU_NATIVE_OBJECT_CLASS ||
            decoded->info.has_class_default_object == 0U ||
            decoded->info.class_default_object <= 0) {
            continue;
        }
        const std::uint32_t target =
            static_cast<std::uint32_t>(decoded->info.class_default_object - 1);
        if (target < out.exports.size()) {
            out.explicit_cdo_by_export[index] = target;
        }
    }
}

} // namespace

ValueResult<ObjectGraphSnapshot> build_object_graph(const Package& package) {
    ObjectGraphSnapshot result;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    const std::vector<ImportEntry>& imports = package.imports.entries();
    result.exports.reserve(exports.size());
    result.imports.reserve(imports.size());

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
        fill_lazy_guid_fields(package, static_cast<std::uint32_t>(index), node);
        result.exports.push_back(node);
        ValueResult<std::string> path =
            resolve_object_path(package, node.info.package_index, {});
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
        node.info.object_name = public_name(entry.object_name);
        node.info.import_class_package = public_name(entry.class_package);
        node.info.import_class_name = public_name(entry.class_name);
        node.info.has_outer = entry.outer_index != 0 ? 1U : 0U;
        node.info.outer_chain_cycle =
            outer_chain_has_problem(package, node.info.package_index) ? 1U : 0U;
        result.imports.push_back(node);
        ValueResult<std::string> path =
            resolve_object_path(package, node.info.package_index, {});
        result.import_paths.push_back(path ? std::move(*path) : std::string());
    }
    result.export_edge_ranges.reserve(exports.size());
    for (std::size_t index = 0U; index < exports.size(); ++index) {
        scan_export_edges(package, static_cast<std::uint32_t>(index), exports[index], result);
    }
    scan_explicit_cdo_links(package, result);
    return result;
}

} // namespace libuasset

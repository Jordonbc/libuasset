#include "property/property_values_detail.h"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace libuasset::value_detail {
namespace {

constexpr std::int32_t GDelegatePayloadVersion = 262;
constexpr std::int32_t GDelegateCompactVersion = 263;
constexpr std::string_view GDelegatePayloadSuffix = "[bHasPayload]";
constexpr std::size_t GNameWireBytes = 8U;
constexpr std::uint64_t GDelegateMinWireBytes = 12U;

/** Fills a soft path node from one parsed SoftObjectPath entry. */
Status fill_soft_path_node(DecodeState& state, DecodedValueNode& node, const SoftObjectPath& path,
                           int32_t table_index) {
    node.table_index = table_index;
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        node.has_soft_path_names = true;
        node.soft_package_name = path.package_name;
        node.soft_asset_name = path.asset_name;
        const bool package_none = state.package.names.is_none(path.package_name);
        const bool asset_none = state.package.names.is_none(path.asset_name);
        std::string rendered;
        if (!package_none) {
            const ValueResult<std::string> part =
                state.package.names.resolve_utf8(path.package_name);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            rendered = *part;
        }
        if (!asset_none) {
            const ValueResult<std::string> part = state.package.names.resolve_utf8(path.asset_name);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            if (!rendered.empty()) {
                rendered.push_back('.');
            }
            rendered += *part;
        }
        if (!path.sub_path.bytes.empty()) {
            rendered.push_back(':');
            rendered += path.sub_path.bytes;
        }
        const Status ref = state.set_text(node.reference_path, rendered);
        if (!ref) {
            return ref;
        }
        return state.set_text(node.sub_path, path.sub_path.bytes);
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        const ValueResult<std::string> base =
            state.package.names.resolve_utf8(path.legacy_asset_path);
        if (!base) {
            return std::unexpected(value_error(base.error()));
        }
        const std::string sub = path.legacy_sub_path.to_utf8();
        std::string rendered = *base;
        if (!sub.empty()) {
            rendered.push_back(':');
            rendered += sub;
        }
        const Status ref = state.set_text(node.reference_path, rendered);
        if (!ref) {
            return ref;
        }
        return state.set_text(node.sub_path, sub);
    }
    const std::string rendered = path.legacy_full_path.to_utf8();
    const Status ref = state.set_text(node.reference_path, rendered);
    if (!ref) {
        return ref;
    }
    return state.set_text(node.sub_path, rendered);
}

/** Decodes one FScriptDelegate record; payloads remain schema-dependent. */
ValueResult<std::uint32_t> decode_delegate_record(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset, std::uint32_t parent,
                                                  std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, UASSET_VALUE_DELEGATE, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    const Status type_text = state.set_type_text(*created, "ScriptDelegate");
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    std::int32_t object_index = 0;
    const Status object_read = reader.read_i32(object_index);
    if (!object_read) {
        return std::unexpected(value_error(object_read.error()));
    }
    std::string path;
    const Status object_status = decode_package_reference(state, object_index, start, node, path);
    if (!object_status) {
        return std::unexpected(object_status.error());
    }
    const Status path_text = state.set_text(node.reference_path, path);
    if (!path_text) {
        return std::unexpected(path_text.error());
    }
    const ValueResult<NameRef> function = read_name_ref_checked(state, reader);
    if (!function) {
        return std::unexpected(function.error());
    }
    node.has_name_ref = true;
    node.name_ref = *function;
    const Status name_text = assign_name_text(state, node.name_text, *function);
    if (!name_text) {
        return std::unexpected(name_text.error());
    }
    const std::int32_t version = state.versions.delegate_payload_version();
    if (version == GDelegatePayloadVersion) {
        bool has_payload = false;
        const Status marker = reader.read_bool32(has_payload);
        if (!marker) {
            return std::unexpected(value_error(marker.error()));
        }
        if (has_payload) {
            return std::unexpected(
                unresolved_error("Delegate payload bytes require the delegate signature schema",
                                 base_offset + reader.position()));
        }
    } else if (version >= GDelegateCompactVersion) {
        const NameEntry* entry = state.package.names.get(node.name_ref.index);
        if (entry == nullptr) {
            return std::unexpected(state.malformed("Delegate function FName entry is missing",
                                                   base_offset + reader.position()));
        }
        const std::string base = entry->name.to_utf8();
        if (base.size() >= GDelegatePayloadSuffix.size() &&
            base.compare(base.size() - GDelegatePayloadSuffix.size(), GDelegatePayloadSuffix.size(),
                         GDelegatePayloadSuffix) == 0) {
            return std::unexpected(
                unresolved_error("Delegate payload bytes require the delegate signature schema",
                                 base_offset + reader.position()));
        }
    }
    const std::uint64_t end = base_offset + reader.position();
    node.value_offset = start;
    node.value_size = end - start;
    return *created;
}

} // namespace

/** Decodes a SoftObjectPath value using the package summary count and parsed table entries
 * to decide between indexed and inline encoding (08-Object-References §6.3). Table presence
 * is package data; the summary count already matches the parsed table size, so decoding does
 * not re-apply a separate FileVersionUE5 gate. */
ValueResult<std::uint32_t> decode_soft_path_value(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset,
                                                  std::uint32_t node_kind, std::uint32_t parent,
                                                  std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const int32_t declared = state.package.summary.soft_object_paths_count;
    const std::vector<SoftObjectPath>& entries = state.package.soft_object_paths.entries;
    if (declared < 0 || static_cast<std::size_t>(declared) != entries.size()) {
        return std::unexpected(
            state.malformed("Soft object path table count is inconsistent", start));
    }
    SoftObjectPath path;
    int32_t table_index = -1;
    if (declared > 0) {
        std::int32_t index = 0;
        const Status read = reader.read_i32(index);
        if (!read) {
            return std::unexpected(value_error(read.error()));
        }
        if (index < 0 || index >= declared) {
            return std::unexpected(state.malformed("Soft path index is outside the table", start));
        }
        path = entries[static_cast<std::size_t>(index)];
        table_index = index;
    } else {
        const ValueResult<SoftObjectPath> inline_path = read_soft_object_path(
            reader, state.versions, state.package.names, state.limits, state.diagnostics);
        if (!inline_path) {
            return std::unexpected(value_error(inline_path.error()));
        }
        path = *inline_path;
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status filled = fill_soft_path_node(state, state.doc.nodes[*created], path, table_index);
    if (!filled) {
        return std::unexpected(filled.error());
    }
    return *created;
}

ValueResult<std::uint32_t> decode_delegate_value(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& type, std::uint32_t parent,
                                                 std::uint32_t role, std::size_t depth) {
    if (type.name == "DelegateProperty") {
        return decode_delegate_record(state, reader, base_offset, parent, role);
    }
    const std::uint32_t node_kind = type.name == "MulticastSparseDelegateProperty"
                                        ? UASSET_VALUE_MULTICAST_SPARSE_DELEGATE
                                        : UASSET_VALUE_MULTICAST_INLINE_DELEGATE;
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("Multicast delegate count is negative", start));
    }
    if (static_cast<std::uint64_t>(count) > state.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GDelegateMinWireBytes) {
        return std::unexpected(
            state.malformed("Multicast delegate count exceeds remaining bytes", start));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(count);
    for (std::int32_t index = 0; index < count; ++index) {
        const ValueResult<std::uint32_t> child =
            decode_delegate_record(state, reader, base_offset, *created, UASSET_VALUE_ROLE_ELEMENT);
        if (!child) {
            return std::unexpected(child.error());
        }
        state.attach_child(*created, *child);
    }
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(state.malformed("Delegate nesting exceeds the depth limit", start));
    }
    return *created;
}

ValueResult<std::uint32_t> decode_field_path_value(DecodeState& state, BinaryReader& reader,
                                                   std::uint64_t base_offset, std::uint32_t parent,
                                                   std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("FieldPath path count is negative", start));
    }
    if (static_cast<std::uint64_t>(count) > state.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GNameWireBytes) {
        return std::unexpected(state.malformed("FieldPath count exceeds remaining bytes", start));
    }
    struct Segment {
        NameRef reference{};
        std::uint64_t offset = 0;
    };
    std::vector<Segment> segments;
    segments.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::uint64_t offset = base_offset + reader.position();
        const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
        if (!reference) {
            return std::unexpected(reference.error());
        }
        segments.push_back({*reference, offset});
    }
    const bool owner_gate = state.versions.field_path_owner_serialized();
    std::int32_t owner = 0;
    if (owner_gate) {
        const Status owner_read = reader.read_i32(owner);
        if (!owner_read) {
            return std::unexpected(value_error(owner_read.error()));
        }
    }
    std::uint32_t flags =
        owner_gate ? static_cast<std::uint32_t>(UASSET_VALUE_FLAG_OWNER_SERIALIZED) : 0U;
    if (segments.size() == 1U && state.package.names.is_none(segments[0].reference)) {
        segments.clear();
        flags |= UASSET_VALUE_FLAG_NORMALIZED_EMPTY;
    }
    if (owner_gate && owner == 0) {
        segments.clear();
        flags |= UASSET_VALUE_FLAG_NORMALIZED_EMPTY;
    }
    const std::uint64_t required_nodes = 1U + static_cast<std::uint64_t>(segments.size());
    if (required_nodes > effective_max_value_nodes(state.limits)) {
        return std::unexpected(value_node_limit_error(
            "FieldPath segment count exceeds the decoded value node budget", "property-value"));
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, UASSET_VALUE_FIELD_PATH, role, flags);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& root = state.doc.nodes[*created];
    root.element_count = segments.size();
    if (owner_gate) {
        const std::int32_t export_count =
            static_cast<std::int32_t>(state.package.exports.entries().size());
        const std::int32_t import_count =
            static_cast<std::int32_t>(state.package.imports.entries().size());
        const PackageIndexClassification classified =
            classify_package_index(owner, export_count, import_count);
        if (!classified.valid) {
            return std::unexpected(state.malformed("FieldPath owner index is out of range", start));
        }
        root.has_package_index = true;
        root.package_index = owner;
        if (owner != 0) {
            const ValueResult<std::string> path = resolve_object_path(state.package, owner, {});
            if (!path) {
                return std::unexpected(value_error(path.error()));
            }
            const Status text = state.set_text(root.reference_path, *path);
            if (!text) {
                return std::unexpected(text.error());
            }
        }
    } else if (!segments.empty()) {
        std::string joined;
        for (std::size_t index = 0; index < segments.size(); ++index) {
            if (index != 0U) {
                joined.push_back('.');
            }
            const ValueResult<std::string> part =
                state.package.names.resolve_utf8(segments[index].reference);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            joined += *part;
        }
        const Status text = state.set_text(root.reference_path, joined);
        if (!text) {
            return std::unexpected(text.error());
        }
    }
    for (const Segment& segment : segments) {
        const ValueResult<std::uint32_t> child =
            state.create_node(*created, UASSET_VALUE_NAME, UASSET_VALUE_ROLE_PATH_SEGMENT, 0);
        if (!child) {
            return std::unexpected(child.error());
        }
        DecodedValueNode& node = state.doc.nodes[*child];
        node.has_name_ref = true;
        node.name_ref = segment.reference;
        node.value_offset = segment.offset;
        node.value_size = GNameWireBytes;
        const Status type_text = state.set_type_text(*child, "FName");
        if (!type_text) {
            return std::unexpected(type_text.error());
        }
        const Status name_text = assign_name_text(state, node.name_text, segment.reference);
        if (!name_text) {
            return std::unexpected(name_text.error());
        }
        state.attach_child(*created, *child);
    }
    return *created;
}

} // namespace libuasset::value_detail

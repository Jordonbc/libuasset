// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_detail.h"

#include "property/delegate_codec.h"
#include "property/soft_path_decoded_internal.h"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace libuasset::value_detail {
namespace {

constexpr std::size_t GNameWireBytes = 8U;
constexpr std::size_t GMulticastCountBytes = 4U;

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
ValueResult<std::uint32_t>
decode_delegate_node(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                     std::uint32_t parent, std::uint32_t role,
                     const delegate_detail::DecodedDelegateRecord* predecoded) {
    std::uint64_t start = base_offset + reader.position();
    if (predecoded == nullptr) {
        delegate_detail::DelegateErrorContext context;
        context.section = "property-value";
        context.offset = start;
        ValueResult<delegate_detail::DecodedDelegateRecord> decoded =
            delegate_detail::decode_delegate_record(state.package, reader, state.versions, nullptr,
                                                    context);
        if (!decoded)
            return std::unexpected(value_error(decoded.error()));
        return decode_delegate_node(state, reader, base_offset, parent, role, &*decoded);
    }
    const delegate_detail::DecodedDelegateRecord& record = *predecoded;
    const std::uint64_t end = start + record.wire_size;
    start = end - record.wire_size;
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, GValueKindDelegate, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    const Status type_text = state.set_type_text(*created, "ScriptDelegate");
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    std::string path;
    const Status object_status =
        decode_package_reference(state, record.package_index, start, node, path);
    if (!object_status) {
        return std::unexpected(object_status.error());
    }
    const Status path_text = state.set_text(node.reference_path, path);
    if (!path_text) {
        return std::unexpected(path_text.error());
    }
    node.has_name_ref = true;
    node.name_ref = record.function;
    const Status name_text = assign_name_text(state, node.name_text, record.function);
    if (!name_text) {
        return std::unexpected(name_text.error());
    }
    node.value_offset = start;
    node.value_size = end - start;
    return *created;
}

} // namespace

/** Decodes a SoftObjectPath value using the shared package selection rules
 * (08-Object-References §6.3). Indexed and inline storage and table-count
 * validation stay in one private codec; this adapter only maps the selected
 * path into a decoded value node. */
ValueResult<std::uint32_t> decode_soft_path_value(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset,
                                                  std::uint32_t node_kind, std::uint32_t parent,
                                                  std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    soft_path_detail::SoftPathReadOptions options;
    options.error.section = "property-value";
    options.error.offset = start;
    const ValueResult<soft_path_detail::SoftPathSelection> selected =
        soft_path_detail::read_soft_path_selection(state.package, reader, state.versions,
                                                   state.limits, state.diagnostics, options);
    if (!selected) {
        return std::unexpected(value_error(selected.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status filled = fill_soft_path_node(state, state.doc.nodes[*created], selected->path,
                                              selected->table_index);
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
        return decode_delegate_node(state, reader, base_offset, parent, role, nullptr);
    }
    const std::uint32_t node_kind = type.name == "MulticastSparseDelegateProperty"
                                        ? GValueKindMulticastSparseDelegate
                                        : GValueKindMulticastInlineDelegate;
    const std::uint64_t start = base_offset + reader.position();
    const std::uint64_t count_start = reader.position();
    const std::size_t available = static_cast<std::size_t>(reader.remaining());
    delegate_detail::DelegateErrorContext context;
    context.section = "property-value";
    context.offset = start;
    const std::uint8_t* raw = reader.data() + count_start;
    ValueResult<std::vector<delegate_detail::DecodedMulticastEntry>> decoded =
        delegate_detail::decode_multicast_delegate(
            state.package, std::span<const std::uint8_t>(raw, available), state.versions, nullptr,
            {false, false, context});
    if (!decoded)
        return std::unexpected(value_error(decoded.error()));
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created)
        return std::unexpected(created.error());
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(decoded->size());
    const Status counted = reader.skip(GMulticastCountBytes);
    if (!counted)
        return std::unexpected(value_error(counted.error()));
    std::uint64_t cursor = reader.position();
    for (const delegate_detail::DecodedMulticastEntry& entry : *decoded) {
        const std::uint64_t target = count_start + entry.wire_offset;
        if (target < cursor || target > count_start + available) {
            return std::unexpected(
                state.malformed("Delegate count exceeds remaining bytes", start));
        }
        if (target > cursor) {
            const Status skipped = reader.skip(target - cursor);
            if (!skipped)
                return std::unexpected(value_error(skipped.error()));
            cursor = target;
        }
        const ValueResult<std::uint32_t> child = decode_delegate_node(
            state, reader, base_offset, *created, GValueRoleElement, &entry.record);
        if (!child)
            return std::unexpected(child.error());
        state.attach_child(*created, *child);
        if (entry.record.wire_size != 0U) {
            const Status advanced = reader.skip(entry.record.wire_size);
            if (!advanced)
                return std::unexpected(value_error(advanced.error()));
        }
        cursor = reader.position();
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
    std::uint32_t flags = owner_gate ? static_cast<std::uint32_t>(GValueFlagOwnerSerialized) : 0U;
    if (segments.size() == 1U && state.package.names.is_none(segments[0].reference)) {
        segments.clear();
        flags |= GValueFlagNormalizedEmpty;
    }
    if (owner_gate && owner == 0) {
        segments.clear();
        flags |= GValueFlagNormalizedEmpty;
    }
    const std::uint64_t required_nodes = 1U + static_cast<std::uint64_t>(segments.size());
    if (required_nodes > effective_max_value_nodes(state.limits)) {
        return std::unexpected(value_node_limit_error(
            "FieldPath segment count exceeds the decoded value node budget", "property-value"));
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, GValueKindFieldPath, role, flags);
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
            state.create_node(*created, GValueKindName, GValueRolePathSegment, 0);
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

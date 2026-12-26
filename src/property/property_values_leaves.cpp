#include "property/ftext_value_internal.h"
#include "property/property_values_detail.h"

#include <span>
#include <string_view>

namespace libuasset::value_detail {
namespace {

constexpr std::size_t GCountWireBytes = 4U;

} // namespace

ValueResult<std::uint32_t> decode_name_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset, std::uint32_t parent,
                                             std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, UASSET_VALUE_NAME, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.has_name_ref = true;
    node.name_ref = *reference;
    const Status text = assign_name_text(state, node.name_text, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    (void)start;
    return *created;
}

ValueResult<std::uint32_t> decode_fstring_value(DecodeState& state, BinaryReader& reader,
                                                std::uint64_t base_offset, std::uint32_t parent,
                                                std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<FString> parsed = reader.read_fstring(state.limits);
    if (!parsed) {
        return std::unexpected(value_error(parsed.error()));
    }
    if (state.string_bytes > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Decoded string byte budget exceeded", start));
    }
    const std::uint64_t consumed = reader.position() - (start - base_offset);
    const ValueResult<std::uint32_t> created = state.create_node(parent, UASSET_VALUE_FSTRING, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.string_form = parsed->encoded_as_zero_length ? UASSET_VALUE_STRING_FORM_EMPTY
                       : parsed->is_wide()            ? UASSET_VALUE_STRING_FORM_UTF16
                                                      : UASSET_VALUE_STRING_FORM_ANSI;
    const std::uint64_t units = parsed->is_wide() ? parsed->utf16.size() : parsed->ansi.size();
    node.string_units = units;
    node.string_swapped = parsed->is_wide() && state.byte_swapped ? 1U : 0U;
    node.payload_offset = start + GCountWireBytes;
    node.payload_size = consumed > GCountWireBytes ? consumed - GCountWireBytes : 0U;
    if (parsed->is_wide()) {
        state.string_bytes += parsed->utf16.size() * sizeof(char16_t);
    } else {
        state.string_bytes += parsed->ansi.size();
    }
    if (state.string_bytes > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Decoded string byte budget exceeded", start));
    }
    const Status string_text = state.set_text(node.string_text, parsed->to_utf8());
    if (!string_text) {
        return std::unexpected(string_text.error());
    }
    return *created;
}

ValueResult<std::uint32_t> decode_compact_string_value(DecodeState& state, BinaryReader& reader,
                                                       std::uint64_t base_offset,
                                                       std::uint32_t node_kind,
                                                       std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("Compact string length is negative", start));
    }
    const std::uint64_t length = static_cast<std::uint64_t>(count);
    if (length > state.limits.max_string_characters ||
        state.string_bytes + length > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Compact string exceeds configured limits", start));
    }
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(length);
    if (!bytes) {
        return std::unexpected(value_error(bytes.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.string_form = node_kind == UASSET_VALUE_UTF8_STRING ? UASSET_VALUE_STRING_FORM_UTF8
                                                         : UASSET_VALUE_STRING_FORM_ANSI_COMPACT;
    node.string_units = length;
    node.string_swapped = 0U;
    node.payload_offset = start + GCountWireBytes;
    node.payload_size = length;
    state.string_bytes += static_cast<std::size_t>(length);
    const std::string_view raw(reinterpret_cast<const char*>(bytes->data()),
                               static_cast<std::size_t>(bytes->size()));
    const Status string_text = state.set_text(node.string_text, raw);
    if (!string_text) {
        return std::unexpected(string_text.error());
    }
    return *created;
}

ValueResult<std::uint32_t> decode_text_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role, std::size_t depth) {
    return ftext_detail::decode_text_value_with_gates(state, reader, base_offset, type, parent,
                                                      role, depth, ftext_detail::DecodeGates{});
}

} // namespace libuasset::value_detail

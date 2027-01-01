// SPDX-License-Identifier: MPL-2.0

#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace libuasset::ftext_detail {

namespace {

constexpr std::uint64_t GMinNamedFormatPairBytes = 3U;

struct DecodedPair {
    std::uint32_t node = 0U;
    std::string key;
};

} // namespace

Status decode_named_format_arguments(DecodeState& state, BinaryReader& reader,
                                     std::uint64_t base_offset, std::uint32_t root,
                                     std::size_t depth, const DecodeGates& gates) {
    const std::uint64_t count_start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_read = reader.read_i32(count);
    if (!count_read)
        return std::unexpected(normalized(count_read.error()));
    if (count < 0 || static_cast<std::uint64_t>(count) > GValueMaxTextArguments ||
        static_cast<std::uint64_t>(count) > state.limits.max_container_elements)
        return std::unexpected(malformed("NamedFormat argument count is invalid", count_start));
    if (static_cast<std::uint64_t>(count) > reader.remaining() / GMinNamedFormatPairBytes)
        return std::unexpected(
            malformed("NamedFormat argument count exceeds remaining bytes", count_start));

    const ValueResult<std::uint32_t> args =
        create_named_node(state, root, GValueKindArray, GValueRoleTextField, "Arguments", "Array");
    if (!args)
        return std::unexpected(args.error());
    state.doc.nodes[*args].element_count = static_cast<std::uint64_t>(count);
    std::vector<DecodedPair> pairs;
    pairs.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::uint64_t pair_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> pair =
            state.create_node(*args, GValueKindStruct, GValueRoleElement, 0);
        if (!pair)
            return std::unexpected(pair.error());
        const Status pair_type = state.set_type_text(*pair, "NamedFormatArgument");
        if (!pair_type)
            return std::unexpected(pair_type.error());

        const std::uint64_t key_start = base_offset + reader.position();
        std::string key_text;
        std::size_t consumed = 0U;
        if (gates.named_format_key_decoder.present()) {
            const std::size_t available = static_cast<std::size_t>(reader.remaining());
            const Status hook_status = gates.named_format_key_decoder.callback(
                gates.named_format_key_decoder.user_data,
                std::span<const std::uint8_t>(
                    available == 0U ? nullptr : reader.data() + reader.position(), available),
                key_text, consumed, GTextSection, key_start);
            if (!hook_status)
                return std::unexpected(hook_status.error());
            if (consumed == 0U || consumed > available)
                return std::unexpected(malformed(
                    "NamedFormat key decoder returned an invalid byte extent", key_start));
            const ValueResult<std::span<const std::uint8_t>> key_wire = reader.read_span(consumed);
            if (!key_wire)
                return std::unexpected(normalized(key_wire.error()));
        } else {
            const ValueResult<FString> parsed = reader.read_fstring(state.limits);
            if (!parsed)
                return std::unexpected(normalized(parsed.error()));
            consumed = static_cast<std::size_t>(reader.position() - (key_start - base_offset));
            key_text = parsed->to_utf8();
        }
        const ValueResult<std::uint32_t> key_node = create_named_node(
            state, *pair, GValueKindUtf8String, GValueRoleField, "Key", "NamedFormatKey");
        if (!key_node)
            return std::unexpected(key_node.error());
        DecodedValueNode& key_doc = state.doc.nodes[*key_node];
        key_doc.string_form = GValueStringFormUtf8;
        key_doc.string_swapped = 0U;
        key_doc.string_units = key_text.size();
        key_doc.payload_offset = key_start;
        key_doc.payload_size = consumed;
        const Status key_set = state.set_text(key_doc.string_text, key_text);
        if (!key_set)
            return std::unexpected(key_set.error());
        state.finish_value(*key_node, key_start, consumed);
        state.attach_child(*pair, *key_node);

        const ValueResult<std::uint32_t> value = decode_format_argument_value(
            state, reader, base_offset, *pair, GValueRoleField, depth, gates);
        if (!value)
            return std::unexpected(value.error());
        const Status value_name =
            state.set_text(state.doc.nodes[*value].property_name_text, "Value");
        if (!value_name)
            return std::unexpected(value_name.error());
        state.finish_value(*pair, pair_start, base_offset + reader.position() - pair_start);
        pairs.push_back({*pair, std::move(key_text)});
    }
    std::stable_sort(
        pairs.begin(), pairs.end(),
        [](const DecodedPair& left, const DecodedPair& right) { return left.key < right.key; });
    for (const DecodedPair& entry : pairs) {
        state.attach_child(*args, entry.node);
    }
    state.finish_value(*args, count_start, base_offset + reader.position() - count_start);
    state.attach_child(root, *args);
    return {};
}

} // namespace libuasset::ftext_detail

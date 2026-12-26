#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

#include <string>
#include <string_view>

#include "api/common/c_api_hook_error.h"

namespace libuasset::ftext_detail {

namespace {

constexpr std::uint64_t GMinNamedFormatPairBytes = 3U;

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
    if (count != 0 &&
        (gates.named_format_hook == nullptr || gates.named_format_hook->decode == nullptr)) {
        return std::unexpected(unresolved(
            "NamedFormat argument key string encoding is unresolved (U-001)", count_start));
    }
    if (static_cast<std::uint64_t>(count) > reader.remaining() / GMinNamedFormatPairBytes)
        return std::unexpected(
            malformed("NamedFormat argument count exceeds remaining bytes", count_start));

    const ValueResult<std::uint32_t> args = create_named_node(
        state, root, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_TEXT_FIELD, "Arguments", "Array");
    if (!args)
        return std::unexpected(args.error());
    state.doc.nodes[*args].element_count = static_cast<std::uint64_t>(count);
    for (std::int32_t index = 0; index < count; ++index) {
        if (gates.named_format_hook->struct_size != 0U &&
            gates.named_format_hook->struct_size < sizeof(uasset_ftext_named_format_hook))
            return std::unexpected(malformed("NamedFormat hook struct_size is too small",
                                             base_offset + reader.position()));
        const std::uint64_t pair_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> pair =
            state.create_node(*args, UASSET_VALUE_STRUCT, UASSET_VALUE_ROLE_ELEMENT, 0);
        if (!pair)
            return std::unexpected(pair.error());
        const Status pair_type = state.set_type_text(*pair, "NamedFormatArgument");
        if (!pair_type)
            return std::unexpected(pair_type.error());

        const std::uint64_t key_start = base_offset + reader.position();
        const std::size_t available = static_cast<std::size_t>(reader.remaining());
        uasset_string key_text{};
        struct KeyTextGuard {
            uasset_string* value;
            ~KeyTextGuard() {
                uasset_string_release(value);
            }
        } key_guard{&key_text};
        uasset_error hook_error{};
        size_t consumed = 0;
        const uasset_status hook_status = gates.named_format_hook->decode(
            gates.named_format_hook->user_data,
            available == 0U ? nullptr : reader.data() + reader.position(), available, &consumed,
            &key_text, &hook_error);
        if (hook_status != UASSET_OK) {
            uasset_string_release(&key_text);
            return std::unexpected(c_api_detail::hook_error_from_status(hook_status, hook_error,
                                                                        GTextSection, key_start));
        }
        if (consumed == 0U || consumed > available ||
            (key_text.length != 0U && key_text.data == nullptr)) {
            uasset_string_release(&key_text);
            return std::unexpected(
                malformed("NamedFormat key decoder returned an invalid byte extent", key_start));
        }
        const ValueResult<std::span<const std::uint8_t>> key_wire = reader.read_span(consumed);
        if (!key_wire) {
            uasset_string_release(&key_text);
            return std::unexpected(normalized(key_wire.error()));
        }
        const ValueResult<std::uint32_t> key_node = create_named_node(
            state, *pair, UASSET_VALUE_UTF8_STRING, UASSET_VALUE_ROLE_FIELD, "Key", "NamedFormatKey");
        if (!key_node) {
            uasset_string_release(&key_text);
            return std::unexpected(key_node.error());
        }
        DecodedValueNode& key_doc = state.doc.nodes[*key_node];
        key_doc.string_form = UASSET_VALUE_STRING_FORM_UTF8;
        key_doc.string_swapped = 0U;
        key_doc.string_units = key_text.length;
        key_doc.payload_offset = key_start;
        key_doc.payload_size = consumed;
        const Status key_set = state.set_text(
            key_doc.string_text,
            std::string_view(key_text.data == nullptr ? "" : key_text.data, key_text.length));
        uasset_string_release(&key_text);
        if (!key_set)
            return std::unexpected(key_set.error());
        state.finish_value(*key_node, key_start, consumed);
        state.attach_child(*pair, *key_node);

        const ValueResult<std::uint32_t> value = decode_format_argument_value(
            state, reader, base_offset, *pair, UASSET_VALUE_ROLE_FIELD, depth, gates);
        if (!value)
            return std::unexpected(value.error());
        const Status value_name =
            state.set_text(state.doc.nodes[*value].property_name_text, "Value");
        if (!value_name)
            return std::unexpected(value_name.error());
        state.finish_value(*pair, pair_start, base_offset + reader.position() - pair_start);
        state.attach_child(*args, *pair);
    }
    state.finish_value(*args, count_start, base_offset + reader.position() - count_start);
    state.attach_child(root, *args);
    return {};
}

} // namespace libuasset::ftext_detail

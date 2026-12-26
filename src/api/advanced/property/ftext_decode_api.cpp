#include <libuasset/advanced/property/ftext.h>

#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/advanced/property/ftext_decode_internal.h"
#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "core/versioning.h"
#include "property/ftext_decode_internal.h"
#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;
using libuasset::value_detail::DecodeState;

constexpr const char* GSection = "ftext-decode";

bool parse_gates(const uasset_ftext_decode_gates* source, ftext_detail::DecodeGates& gates,
                 uasset_error* error) {
    if (source == nullptr)
        return true;
    if (source->struct_size != 0U && source->struct_size < sizeof(uasset_ftext_decode_gates)) {
        tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                     "uasset_ftext_decode_gates.struct_size is too small", GSection);
        return false;
    }
    for (std::uint8_t index = 0; index < 7U; ++index) {
        if (source->reserved[index] != 0U) {
            tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                         "uasset_ftext_decode_gates.reserved bytes must be zero", GSection);
            return false;
        }
    }
    const std::uint8_t values[] = {source->legacy_namespace_key,
                                   source->argument_name_is_fstring,
                                   source->argument_data_has_variant_type,
                                   source->argument_data_int64_support,
                                   source->options_always_sign,
                                   source->currency_code_present,
                                   source->argument_data_uint64_support};
    for (const std::uint8_t value : values) {
        if (value > ftext_detail::kGatePresent) {
            tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                         "uasset_ftext_decode_gates values must be 0, 1 or 2", GSection);
            return false;
        }
    }
    if (source->named_format_hook != nullptr) {
        const uasset_ftext_named_format_hook* hook = source->named_format_hook;
        if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_ftext_named_format_hook)) {
            tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                         "uasset_ftext_named_format_hook.struct_size is too small", GSection);
            return false;
        }
        if (hook->decode == nullptr) {
            tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                         "uasset_ftext_named_format_hook.decode callback is required", GSection);
            return false;
        }
    }
    gates.legacy_namespace_key = source->legacy_namespace_key;
    gates.argument_name_is_fstring = source->argument_name_is_fstring;
    gates.argument_data_has_variant_type = source->argument_data_has_variant_type;
    gates.argument_data_int64_support = source->argument_data_int64_support;
    gates.options_always_sign = source->options_always_sign;
    gates.currency_code_present = source->currency_code_present;
    gates.argument_data_uint64_support = source->argument_data_uint64_support;
    gates.named_format_key_decoder = bind_named_format_key_decoder(source->named_format_hook);
    return true;
}

void publish_document(DecodeState& state, const std::uint8_t* data, size_t consumed,
                      uasset_property_value** out_value) {
    state.doc.diagnostics = state.diagnostics.items();
    state.doc.value_bytes.assign(data, data + consumed);
    std::unique_ptr<uasset_property_value> snapshot = std::make_unique<uasset_property_value>();
    snapshot->document = std::move(state.doc);
    *out_value = snapshot.release();
}

uasset_status decode_ftext_buffer(const Package& source, bool byte_swapped, const uint8_t* data,
                                  size_t size, const uasset_ftext_decode_gates* gates_in,
                                  const std::string* property_name,
                                  uasset_property_value** out_value, size_t* consumed,
                                  uasset_error* error) {
    ftext_detail::DecodeGates gates{};
    if (!parse_gates(gates_in, gates, error))
        return UASSET_ERROR_INVALID_ARGUMENT;
    std::size_t used = 0U;
    const ValueResult<DecodedPropertyValue> decoded = ftext_detail::decode_ftext_buffer(
        source, byte_swapped, std::span<const std::uint8_t>(data, size), gates,
        property_name == nullptr ? std::string_view{} : std::string_view(*property_name), used);
    if (!decoded)
        return set_error(error, decoded.error());
    std::unique_ptr<uasset_property_value> snapshot = std::make_unique<uasset_property_value>();
    snapshot->document = std::move(*decoded);
    *out_value = snapshot.release();
    *consumed = used;
    return UASSET_OK;
}
} // namespace

uasset_status uasset_package_decode_ftext_value(const uasset_package* package, const uint8_t* data,
                                                size_t size,
                                                const uasset_ftext_decode_gates* gates_in,
                                                uasset_property_value** out_value, size_t* consumed,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            return decode_ftext_buffer(package->package, package->package.byte_swapped, data, size,
                                       gates_in, nullptr, out_value, consumed, error);
        },
        GSection, "Unexpected FText value decode error");
}

uasset_status uasset_package_get_ftext_property_value(uasset_package* package,
                                                      const uasset_tagged_stream_range* range,
                                                      uint32_t ordinal,
                                                      const uasset_ftext_decode_gates* gates,
                                                      uasset_property_value** out_value,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_value == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and snapshot output are required", GSection);
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed)
                return set_error(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "FText property ordinal is out of range", GSection);
            const TaggedPropertyTag& tag = tags[ordinal];
            if (tag.has_unknown_flags || tag.has_binary_or_native_serialize ||
                tag.skipped_serialize || tag.bool_true || !tag.has_value_bytes)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "FText tag has unsupported flags or no value bytes", GSection);
            if (tag.array_index < 0)
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "FText tag array index is negative", GSection);
            if (tag.modern) {
                if (tag.type_tree.size() != 1U || tag.type_tree.front().name.number != 0 ||
                    !tag.type_tree.front().children.empty())
                    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                        "Modern FText tag has unsupported type parameters",
                                        GSection);
            }
            if (tag.root_type_name != "TextProperty")
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Tag is not a TextProperty", GSection);
            const std::uint64_t absolute = range->offset + tag.value_offset;
            if (absolute > parsed->payload.size() ||
                tag.value_size > parsed->payload.size() - absolute)
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "FText value exceeds the parsed payload", GSection);
            const std::span<const std::uint8_t> value = parsed->payload.subspan(
                static_cast<std::size_t>(absolute), static_cast<std::size_t>(tag.value_size));
            const std::string tag_name = tag.name_text;
            size_t consumed = 0;
            uasset_property_value* decoded_value = nullptr;
            const uasset_status status = decode_ftext_buffer(
                package->package, package->package.byte_swapped, value.data(), value.size(), gates,
                &tag_name, &decoded_value, &consumed, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (consumed != value.size()) {
                delete decoded_value;
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "FText property does not consume its exact Size", GSection);
            }
            *out_value = decoded_value;
            return UASSET_OK;
        },
        GSection, "Unexpected tagged FText value decode error");
}

uasset_status uasset_package_decode_ftext_argument_value(const uasset_package* package,
                                                         const uint8_t* data, size_t size,
                                                         const uasset_ftext_decode_gates* gates_in,
                                                         uasset_property_value** out_value,
                                                         size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            ftext_detail::DecodeGates gates{};
            if (!parse_gates(gates_in, gates, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            const Package& source = package->package;
            BinaryReader reader(std::span<const std::uint8_t>(data, size), source.byte_swapped);
            DecodeState state(source, source.limits);
            state.doc.byte_swapped = source.byte_swapped;
            const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_value(
                state, reader, 0U, GValueNoIndex, GValueRoleRoot, 0U, gates);
            if (!root)
                return set_error(error, root.error());
            const size_t used = static_cast<size_t>(reader.position());
            publish_document(state, data, used, out_value);
            *consumed = used;
            return UASSET_OK;
        },
        GSection, "Unexpected FFormatArgumentValue decode error");
}

uasset_status uasset_package_decode_ftext_argument_data(const uasset_package* package,
                                                        const uint8_t* data, size_t size,
                                                        const uasset_ftext_decode_gates* gates_in,
                                                        uasset_property_value** out_value,
                                                        size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            ftext_detail::DecodeGates gates{};
            if (!parse_gates(gates_in, gates, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            const Package& source = package->package;
            BinaryReader reader(std::span<const std::uint8_t>(data, size), source.byte_swapped);
            DecodeState state(source, source.limits);
            state.doc.byte_swapped = source.byte_swapped;
            const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_data(
                state, reader, 0U, GValueNoIndex, GValueRoleRoot, 0U, gates);
            if (!root)
                return set_error(error, root.error());
            const size_t used = static_cast<size_t>(reader.position());
            publish_document(state, data, used, out_value);
            *consumed = used;
            return UASSET_OK;
        },
        GSection, "Unexpected FFormatArgumentData decode error");
}

namespace libuasset::c_api_detail {

ftext_detail::NamedFormatKeyDecoder
bind_named_format_key_decoder(const uasset_ftext_named_format_hook* hook) {
    if (hook == nullptr || hook->decode == nullptr)
        return {};
    ftext_detail::NamedFormatKeyDecoder decoder{};
    decoder.user_data = const_cast<void*>(static_cast<const void*>(hook));
    decoder.callback = [](void* user_data, std::span<const std::uint8_t> wire,
                          std::string& key_text, std::size_t& consumed, const char* section,
                          std::uint64_t offset) -> Status {
        const auto* source = static_cast<const uasset_ftext_named_format_hook*>(user_data);
        uasset_string public_key{};
        uasset_error hook_error{};
        std::size_t used = 0U;
        const uasset_status status =
            source->decode(source->user_data, wire.empty() ? nullptr : wire.data(), wire.size(),
                           &used, &public_key, &hook_error);
        Status result =
            status == UASSET_OK
                ? Status{}
                : std::unexpected(hook_error_from_status(status, hook_error, section, offset));
        if (status == UASSET_OK) {
            consumed = used;
            if (public_key.length != 0U && public_key.data == nullptr) {
                result = std::unexpected(ftext_detail::malformed(
                    "NamedFormat key decoder returned an invalid key text", offset));
            } else {
                key_text.assign(public_key.data == nullptr ? "" : public_key.data,
                                public_key.length);
            }
        }
        uasset_string_release(&public_key);
        return result;
    };
    return decoder;
}

uasset_status decode_ftext_buffer_for_blueprint(const Package& source, bool byte_swapped,
                                                const std::uint8_t* data, std::size_t size,
                                                const uasset_ftext_decode_gates* gates,
                                                const std::string* property_name,
                                                uasset_property_value** out_value,
                                                std::size_t* consumed, uasset_error* error) {
    if (data == nullptr || out_value == nullptr || consumed == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Input FText bytes, snapshot and consumed outputs are required",
                            "ftext-decode");
    }
    return decode_ftext_buffer(source, byte_swapped, data, size, gates, property_name, out_value,
                               consumed, error);
}

} // namespace libuasset::c_api_detail

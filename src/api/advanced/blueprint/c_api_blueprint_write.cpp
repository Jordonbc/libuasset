// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/objects/object_payload.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_encode_convert.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::ValueResult;
using libuasset::blueprint_encode::encode_pin;
using libuasset::blueprint_encode::encode_pin_array;
using libuasset::blueprint_encode::encode_pin_ref;
using libuasset::blueprint_encode::encode_pin_ref_array;
using libuasset::blueprint_encode::encode_pin_type;
using libuasset::blueprint_encode::encode_terminal_type;
using libuasset::blueprint_encode::PinArrayEntry;
using libuasset::blueprint_encode::PinDesc;
using libuasset::blueprint_encode::PinRef;

using libuasset::c_api_blueprint_detail::parse_blueprint_format;
using libuasset::c_api_blueprint_detail::pin_desc;
using libuasset::c_api_blueprint_detail::pin_ref;
using libuasset::c_api_blueprint_detail::pin_type_desc;
using libuasset::c_api_blueprint_detail::terminal_type_desc;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "blueprint-write";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_status publish(const std::vector<std::uint8_t>& bytes, std::uint8_t** out_data,
                      std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Blueprint output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_encode_terminal_type(
    const uasset_package* package, const uasset_blueprint_terminal_type_desc* terminal,
    const uasset_blueprint_format* format, std::uint8_t** out_data, std::size_t* out_size,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || terminal == nullptr || format == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, terminal descriptor, format and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_terminal_type(package->package, terminal_type_desc(*terminal), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint terminal encode failure");
}

uasset_status uasset_blueprint_encode_pin_type(const uasset_package* package,
                                               const uasset_blueprint_pin_type_desc* pin_type,
                                               const uasset_blueprint_format* format,
                                               std::uint8_t** out_data, std::size_t* out_size,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || pin_type == nullptr || format == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, pin type descriptor, format and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_pin_type(package->package, pin_type_desc(*pin_type), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin type encode failure");
}

uasset_status uasset_blueprint_encode_pin_ref(const uasset_package* package,
                                              const uasset_blueprint_pin_ref* reference,
                                              const uasset_blueprint_format* format,
                                              std::uint8_t** out_data, std::size_t* out_size,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || reference == nullptr || format == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, pin reference, format and outputs are required");
            }
            if (reference->struct_size != 0U &&
                reference->struct_size < sizeof(uasset_blueprint_pin_ref)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Pin reference struct_size is too small");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_pin_ref(package->package, pin_ref(*reference), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin reference encode failure");
}

uasset_status uasset_blueprint_encode_pin_ref_array(const uasset_package* package,
                                                    const uasset_blueprint_pin_ref* entries,
                                                    std::size_t entry_count,
                                                    const uasset_blueprint_format* format,
                                                    std::uint8_t** out_data, std::size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out_data == nullptr ||
                out_size == nullptr || (entry_count > 0U && entries == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, entries and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<PinRef> refs;
            if (entry_count > libuasset::c_api_blueprint_detail::GPinRefEntryCap) {
                refs.resize(libuasset::c_api_blueprint_detail::GPinRefEntryCap + 1U);
            } else {
                refs.reserve(entry_count);
                for (std::size_t index = 0U; index < entry_count; ++index) {
                    refs.push_back(pin_ref(entries[index]));
                }
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_pin_ref_array(package->package, std::span<const PinRef>(refs), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin reference array encode failure");
}

uasset_status uasset_blueprint_encode_pin(const uasset_package* package,
                                          const uasset_blueprint_pin_desc* pin,
                                          const uasset_blueprint_format* format,
                                          std::uint8_t** out_data, std::size_t* out_size,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || pin == nullptr || format == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, pin descriptor, format and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            if (pin->linked_to_count > 0U && pin->linked_to == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing LinkedTo entries");
            }
            if (pin->sub_pins_count > 0U && pin->sub_pins == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing SubPins entries");
            }
            std::vector<PinRef> linked;
            std::vector<PinRef> sub_pins;
            const PinDesc converted = pin_desc(*pin, linked, sub_pins);
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_pin(package->package, converted, *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin encode failure");
}

uasset_status uasset_blueprint_encode_pin_array(const uasset_package* package,
                                                const uasset_blueprint_pin_array_entry* entries,
                                                std::size_t entry_count,
                                                const uasset_blueprint_format* format,
                                                std::uint8_t** out_data, std::size_t* out_size,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out_data == nullptr ||
                out_size == nullptr || (entry_count > 0U && entries == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, pin entries and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<PinDesc> pins;
            std::vector<std::vector<PinRef>> linked;
            std::vector<std::vector<PinRef>> sub_pins;
            std::vector<PinArrayEntry> converted;
            if (entry_count > libuasset::c_api_blueprint_detail::GPinArrayEntryCap) {
                converted.resize(libuasset::c_api_blueprint_detail::GPinArrayEntryCap + 1U);
            } else {
                pins.resize(entry_count);
                linked.resize(entry_count);
                sub_pins.resize(entry_count);
                converted.resize(entry_count);
                for (std::size_t index = 0U; index < entry_count; ++index) {
                    converted[index].reserved[0] = entries[index].reserved[0];
                    converted[index].reserved[1] = entries[index].reserved[1];
                    converted[index].reserved[2] = entries[index].reserved[2];
                    if (entries[index].is_null != 0U) {
                        converted[index].is_null = true;
                        continue;
                    }
                    if (entries[index].pin != nullptr) {
                        if (entries[index].pin->linked_to_count > 0U &&
                            entries[index].pin->linked_to == nullptr) {
                            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Missing LinkedTo entries");
                        }
                        if (entries[index].pin->sub_pins_count > 0U &&
                            entries[index].pin->sub_pins == nullptr) {
                            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Missing SubPins entries");
                        }
                        pins[index] = pin_desc(*entries[index].pin, linked[index], sub_pins[index]);
                        converted[index].pin = &pins[index];
                    }
                }
            }
            const ValueResult<std::vector<std::uint8_t>> encoded = encode_pin_array(
                package->package, std::span<const PinArrayEntry>(converted), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin array encode failure");
}
namespace {

bool valid_marker_words(const std::uint32_t* words) noexcept {
    return words != nullptr &&
           (words[0] != 0U || words[1] != 0U || words[2] != 0U || words[3] != 0U);
}

} // namespace

uasset_status uasset_blueprint_encode_graph_payload(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_field_value* fields, std::size_t field_count, const std::uint8_t* prefix,
    std::size_t prefix_size, const std::uint8_t* tail, std::size_t tail_size,
    std::uint8_t include_marker, const std::uint32_t* marker_guid_words, std::uint8_t** out_data,
    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out_data == nullptr ||
                out_size == nullptr || (field_count > 0U && fields == nullptr) ||
                (prefix_size > 0U && prefix == nullptr) || (tail_size > 0U && tail == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, fields, native bytes and outputs are required");
            }
            if (include_marker > 1U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "include_marker must be 0 or 1");
            }
            if (marker_guid_words != nullptr && !valid_marker_words(marker_guid_words)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Marker GUID words must be nonzero when supplied");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<uasset_property_stream_entry> entries;
            entries.reserve(field_count);
            std::vector<std::uint32_t> seen_ids;
            seen_ids.reserve(field_count);
            for (std::size_t index = 0U; index < field_count; ++index) {
                const uasset_blueprint_field_value& field = fields[index];
                if (field.tag == nullptr || (field.value == nullptr && field.value_size != 0U)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Reflected field tag or value bytes are missing");
                }
                if (field.field_id == UASSET_BLUEPRINT_FIELD_UNKNOWN) {
                    /* Unknown or unrelated properties remain caller-ordered. */
                } else {
                    if (field.field_id > UASSET_BLUEPRINT_FIELD_NODE_GUID) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Unknown reflected graph/node field id");
                    }
                    for (std::uint32_t existing : seen_ids) {
                        if (existing == field.field_id) {
                            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Duplicate reflected graph/node field id");
                        }
                    }
                    seen_ids.push_back(field.field_id);
                }
                uasset_property_stream_entry entry;
                entry.tag = field.tag;
                entry.value = field.value;
                entry.value_size = field.value_size;
                entries.push_back(entry);
            }
            uasset_property_stream_desc stream{};
            stream.struct_size = static_cast<std::uint32_t>(sizeof(stream));
            stream.class_stream = 1U;
            stream.entries = entries.empty() ? nullptr : entries.data();
            stream.entry_count = entries.size();
            std::uint8_t* script = nullptr;
            std::size_t script_size = 0U;
            const uasset_status encoded_script = uasset_package_encode_property_stream(
                package, &stream, &script, &script_size, error);
            if (encoded_script != UASSET_OK) {
                return encoded_script;
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> script_owner(
                script, uasset_buffer_release);
            uasset_object_payload_compose_desc compose{};
            compose.struct_size = static_cast<std::uint32_t>(sizeof(compose));
            compose.has_script = 2U;
            compose.preencoded_script = script;
            compose.preencoded_script_size = script_size;
            compose.include_marker = include_marker;
            compose.has_lazy_guid = marker_guid_words != nullptr ? 1U : 0U;
            if (marker_guid_words != nullptr) {
                for (std::size_t word = 0U; word < 4U; ++word) {
                    compose.lazy_guid_words[word] = marker_guid_words[word];
                }
            }
            compose.prefix = prefix;
            compose.prefix_size = prefix_size;
            compose.tail = tail;
            compose.tail_size = tail_size;
            return uasset_package_encode_object_payload(package, &compose, out_data, out_size,
                                                        error);
        },
        GSection, "Unexpected Blueprint graph payload encode failure");
}

uasset_status uasset_blueprint_rebuild_graph_payload(
    const uasset_package* package, std::uint8_t include_marker,
    const std::uint32_t* marker_guid_words, const std::uint8_t* prefix, std::size_t prefix_size,
    const std::uint8_t* script, std::size_t script_size, const std::uint8_t* pins_codec,
    std::size_t pins_size, const std::uint8_t* tail, std::size_t tail_size, std::uint8_t** out_data,
    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr ||
                script == nullptr || script_size == 0U || (prefix_size > 0U && prefix == nullptr) ||
                (pins_size > 0U && pins_codec == nullptr) || (tail_size > 0U && tail == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, script bytes, native regions and outputs are required");
            }
            if (include_marker > 1U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "include_marker must be 0 or 1");
            }
            if (marker_guid_words != nullptr && !valid_marker_words(marker_guid_words)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Marker GUID words must be nonzero when supplied");
            }
            std::vector<std::uint8_t> combined_tail;
            combined_tail.reserve(pins_size + tail_size);
            if (pins_size > 0U) {
                combined_tail.insert(combined_tail.end(), pins_codec, pins_codec + pins_size);
            }
            if (tail_size > 0U) {
                combined_tail.insert(combined_tail.end(), tail, tail + tail_size);
            }
            uasset_object_payload_compose_desc compose{};
            compose.struct_size = static_cast<std::uint32_t>(sizeof(compose));
            compose.has_script = 2U;
            compose.preencoded_script = script;
            compose.preencoded_script_size = script_size;
            compose.include_marker = include_marker;
            compose.has_lazy_guid = marker_guid_words != nullptr ? 1U : 0U;
            if (marker_guid_words != nullptr) {
                for (std::size_t word = 0U; word < 4U; ++word) {
                    compose.lazy_guid_words[word] = marker_guid_words[word];
                }
            }
            compose.prefix = prefix;
            compose.prefix_size = prefix_size;
            compose.tail = combined_tail.empty() ? nullptr : combined_tail.data();
            compose.tail_size = combined_tail.size();
            return uasset_package_encode_object_payload(package, &compose, out_data, out_size,
                                                        error);
        },
        GSection, "Unexpected Blueprint graph payload rebuild failure");
}

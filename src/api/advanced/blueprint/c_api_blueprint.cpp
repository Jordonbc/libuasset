// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_pin_adapter.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"

/**
 * Owned C ABI decoded pin list.
 */
struct uasset_blueprint_pin_list {
    /** Decoded pin entries in wire order. */
    std::vector<uasset_blueprint_pin> entries;
};

namespace {

using libuasset::BlueprintFormat;
using libuasset::DecodedBlueprintPin;
using libuasset::DecodedBlueprintPinEntry;
using libuasset::DecodedBlueprintPinList;
using libuasset::DecodedBlueprintPinRef;
using libuasset::DecodedBlueprintPinRefList;
using libuasset::DecodedBlueprintPinType;
using libuasset::DecodedBlueprintTextSpan;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::c_api_blueprint_detail::PinListDeleter;
using libuasset::c_api_blueprint_detail::PinReleaseGuard;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Section name shared by Blueprint C ABI errors. */
constexpr const char* GSection = "blueprint";

/**
 * Reports an error without allocating across the C boundary.
 */
uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

} // namespace

uasset_status uasset_blueprint_decode_pin_type(const uasset_package* package, const uint8_t* data,
                                               size_t size, const uasset_blueprint_format* format,
                                               uasset_blueprint_pin_type* out, size_t* out_consumed,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedBlueprintPinType> decoded = libuasset::decode_blueprint_pin_type(
                package->package, std::span<const std::uint8_t>(data, size), *parsed_format,
                consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_blueprint_pin_type result{};
            const uasset_status filled =
                libuasset::c_api_blueprint_detail::fill_pin_type(*decoded, result, error);
            if (filled != UASSET_OK) {
                return filled;
            }
            *out = result;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint pin type decode failure");
}

void uasset_blueprint_pin_type_release(uasset_blueprint_pin_type* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->pin_category);
    uasset_string_release(&value->pin_category_normalized);
    uasset_string_release(&value->pin_sub_category);
    uasset_string_release(&value->terminal_category);
    uasset_string_release(&value->terminal_category_normalized);
    uasset_string_release(&value->terminal_sub_category);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_decode_pin_ref(const uasset_package* package, const uint8_t* data,
                                              size_t size, const uasset_blueprint_format* format,
                                              uasset_blueprint_pin_ref* out, size_t* out_consumed,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedBlueprintPinRef> decoded = libuasset::decode_blueprint_pin_ref(
                package->package, std::span<const std::uint8_t>(data, size), *parsed_format,
                consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_blueprint_pin_ref result{};
            libuasset::c_api_blueprint_detail::copy_pin_ref(*decoded, result);
            *out = result;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint pin reference decode failure");
}

uasset_status uasset_blueprint_decode_pin_ref_array(const uasset_package* package,
                                                    const uint8_t* data, size_t size,
                                                    const uasset_blueprint_format* format,
                                                    uasset_blueprint_pin_ref_list** out,
                                                    size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedBlueprintPinRefList> decoded =
                libuasset::decode_blueprint_pin_ref_array(package->package,
                                                          std::span<const std::uint8_t>(data, size),
                                                          *parsed_format, consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            const uasset_status allocated =
                libuasset::c_api_blueprint_detail::allocate_ref_list(*decoded, out, error);
            if (allocated != UASSET_OK) {
                return allocated;
            }
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint pin reference array decode failure");
}

uint32_t uasset_blueprint_pin_ref_list_count(const uasset_blueprint_pin_ref_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->entries.size());
}

uasset_status uasset_blueprint_pin_ref_list_get(const uasset_blueprint_pin_ref_list* list,
                                                uint32_t index, uasset_blueprint_pin_ref* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= list->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Pin reference list, index or output is invalid");
            }
            *out = list->entries[static_cast<std::size_t>(index)];
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint pin reference list access failure");
}

void uasset_blueprint_pin_ref_list_release(uasset_blueprint_pin_ref_list* list) {
    delete list;
}

uasset_status uasset_blueprint_decode_pin(const uasset_package* package, const uint8_t* data,
                                          size_t size, const uasset_blueprint_format* format,
                                          uasset_blueprint_pin* out, size_t* out_consumed,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedBlueprintPin> decoded = libuasset::decode_blueprint_pin(
                package->package, std::span<const std::uint8_t>(data, size), *parsed_format,
                consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_blueprint_pin result{};
            PinReleaseGuard result_guard(result);
            const uasset_status filled =
                libuasset::c_api_blueprint_detail::fill_pin(*decoded, result, error);
            if (filled != UASSET_OK) {
                return filled;
            }
            *out = result;
            *out_consumed = consumed;
            result_guard.dismiss();
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint pin decode failure");
}

void uasset_blueprint_pin_release(uasset_blueprint_pin* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->pin_name);
    uasset_string_release(&value->pin_tool_tip);
    uasset_string_release(&value->default_value);
    uasset_string_release(&value->autogenerated_default_value);
    uasset_blueprint_pin_type_release(&value->pin_type);
    uasset_blueprint_pin_ref_list_release(value->linked_to);
    uasset_blueprint_pin_ref_list_release(value->sub_pins);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_decode_pin_array(const uasset_package* package, const uint8_t* data,
                                                size_t size, const uasset_blueprint_format* format,
                                                uasset_blueprint_pin_list** out,
                                                size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedBlueprintPinList> decoded = libuasset::decode_blueprint_pin_array(
                package->package, std::span<const std::uint8_t>(data, size), *parsed_format,
                consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_blueprint_pin_list, PinListDeleter> result;
            try {
                result.reset(new uasset_blueprint_pin_list());
                result->entries.reserve(decoded->entries.size());
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate pin list");
            }
            for (const DecodedBlueprintPinEntry& entry : decoded->entries) {
                uasset_blueprint_pin converted{};
                converted.struct_size = static_cast<std::uint32_t>(sizeof(converted));
                PinReleaseGuard converted_guard(converted);
                if (entry.is_null) {
                    converted.is_null = 1U;
                } else {
                    const uasset_status filled =
                        libuasset::c_api_blueprint_detail::fill_pin(entry.pin, converted, error);
                    if (filled != UASSET_OK) {
                        return filled;
                    }
                }
                result->entries.push_back(converted);
                converted_guard.dismiss();
            }
            *out = result.release();
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint pin array decode failure");
}

uint32_t uasset_blueprint_pin_list_count(const uasset_blueprint_pin_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->entries.size());
}

const uasset_blueprint_pin* uasset_blueprint_pin_list_get(const uasset_blueprint_pin_list* list,
                                                          uint32_t index) {
    if (list == nullptr || static_cast<std::size_t>(index) >= list->entries.size()) {
        return nullptr;
    }
    return &list->entries[static_cast<std::size_t>(index)];
}

uasset_status uasset_blueprint_decode_node_pins_explicit(const uasset_package* package,
                                                         uint32_t export_index, uint64_t offset,
                                                         const uasset_blueprint_format* format,
                                                         uasset_blueprint_pin_list** out,
                                                         size_t* out_consumed,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, output and consumed count are required");
            }
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(export_index, payload)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index does not identify an available payload");
            }
            if (offset > payload.size()) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Pins offset lies beyond the export payload");
            }
            const std::uint8_t* start = payload.data() + static_cast<std::size_t>(offset);
            const size_t size = payload.size() - static_cast<std::size_t>(offset);
            return uasset_blueprint_decode_pin_array(package, start, size, format, out,
                                                     out_consumed, error);
        },
        GSection, "Unexpected blueprint node pins explicit decode failure");
}

void uasset_blueprint_pin_list_release(uasset_blueprint_pin_list* list) {
    if (list == nullptr) {
        return;
    }
    for (uasset_blueprint_pin& entry : list->entries) {
        uasset_blueprint_pin_release(&entry);
    }
    delete list;
}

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
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"

/**
 * Owned C ABI pin reference list.
 */
struct uasset_blueprint_pin_ref_list {
    /** Decoded pin reference entries in wire order. */
    std::vector<uasset_blueprint_pin_ref> entries;
};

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
using libuasset::c_api_blueprint_detail::PinTypeReleaseGuard;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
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

/**
 * Allocates all owned pin type strings, releasing partial results on failure.
 */
uasset_status allocate_pin_type_strings(const DecodedBlueprintPinType& decoded,
                                        uasset_blueprint_pin_type& target, uasset_error* error) {
    PinTypeReleaseGuard guard(target);
    const std::string* const sources[6] = {&decoded.pin_category,
                                           &decoded.pin_category_normalized,
                                           &decoded.pin_sub_category,
                                           &decoded.terminal.category,
                                           &decoded.terminal.category_normalized,
                                           &decoded.terminal.sub_category};
    uasset_string* const targets[6] = {&target.pin_category,
                                       &target.pin_category_normalized,
                                       &target.pin_sub_category,
                                       &target.terminal_category,
                                       &target.terminal_category_normalized,
                                       &target.terminal_sub_category};
    for (std::size_t index = 0; index < 6U; ++index) {
        const uasset_status status = make_uasset_string(*sources[index], targets[index], error);
        if (status != UASSET_OK) {
            return status;
        }
    }
    guard.dismiss();
    return UASSET_OK;
}

/**
 * Copies decoded scalar fields and GUID bytes into an output structure.
 */
void copy_pin_type_scalars(const DecodedBlueprintPinType& source,
                           uasset_blueprint_pin_type& target) {
    target.pin_sub_category_object = source.pin_sub_category_object;
    target.has_pin_sub_category_object = source.has_pin_sub_category_object ? 1U : 0U;
    target.container_type = source.container_type;
    target.has_terminal_type = source.has_terminal_type ? 1U : 0U;
    target.pin_category_is_fname = source.pin_category_is_fname ? 1U : 0U;
    target.terminal_sub_category_object = source.terminal.sub_category_object;
    target.has_terminal_sub_category_object = source.terminal.has_sub_category_object ? 1U : 0U;
    target.terminal_is_const = source.terminal.is_const ? 1U : 0U;
    target.terminal_is_weak_pointer = source.terminal.is_weak_pointer ? 1U : 0U;
    target.terminal_is_uobject_wrapper = source.terminal.is_uobject_wrapper ? 1U : 0U;
    target.pin_is_reference = source.is_reference ? 1U : 0U;
    target.pin_is_weak_pointer = source.is_weak_pointer ? 1U : 0U;
    target.pin_is_const = source.is_const ? 1U : 0U;
    target.pin_is_uobject_wrapper = source.is_uobject_wrapper ? 1U : 0U;
    target.pin_is_single_precision = source.is_single_precision ? 1U : 0U;
    target.has_member_reference = source.has_member_reference ? 1U : 0U;
    target.member_parent_ref = source.member_parent_ref;
    target.member_name.index = source.member_name.index;
    target.member_name.number = source.member_name.number;
    store_guid_bytes(source.member_guid, target.member_guid);
}

/**
 * Fills a public pin reference from a decoded internal reference.
 */
void copy_pin_ref(const DecodedBlueprintPinRef& source, uasset_blueprint_pin_ref& target) {
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.kind = static_cast<std::uint32_t>(source.kind);
    target.owning_node = source.owning_node;
    store_guid_bytes(source.pin_id, target.pin_id);
}

/** Copies one internal FText span record into the public structure. */
void copy_text_span(const DecodedBlueprintTextSpan& source, uasset_blueprint_text_span& target) {
    target = {};
    target.offset = source.offset;
    target.size = source.size;
    target.flags = source.flags;
    target.history = source.history;
    target.present = source.present ? 1U : 0U;
}

/** Builds an owned pin reference list from internal decoded entries. */
uasset_status allocate_ref_list(const DecodedBlueprintPinRefList& source,
                                uasset_blueprint_pin_ref_list** out, uasset_error* error) {
    try {
        std::unique_ptr<uasset_blueprint_pin_ref_list> list =
            std::make_unique<uasset_blueprint_pin_ref_list>();
        list->entries.reserve(source.entries.size());
        for (const DecodedBlueprintPinRef& entry : source.entries) {
            uasset_blueprint_pin_ref converted{};
            copy_pin_ref(entry, converted);
            list->entries.push_back(converted);
        }
        *out = list.release();
        return UASSET_OK;
    } catch (const std::bad_alloc&) {
        return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate pin reference list");
    }
}

/** Fills an owned public pin from internal decoded fields. */
uasset_status fill_pin(const DecodedBlueprintPin& source, uasset_blueprint_pin& target,
                       uasset_error* error) {
    target = {};
    PinReleaseGuard guard(target);
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.pin_name_is_fname = source.pin_name_is_fname ? 1U : 0U;
    target.has_friendly_name = source.friendly_name.present ? 1U : 0U;
    target.has_source_index = source.has_source_index ? 1U : 0U;
    target.has_default_object = source.has_default_object ? 1U : 0U;
    target.has_persistent_guid = source.has_persistent_guid ? 1U : 0U;
    target.has_flags = source.has_flags ? 1U : 0U;
    target.direction = source.direction;
    target.owning_node = source.owning_node;
    store_guid_bytes(source.pin_id, target.pin_id);
    target.pin_name_ref.index = source.pin_name_ref.index;
    target.pin_name_ref.number = source.pin_name_ref.number;
    target.source_index = source.source_index;
    target.default_object = source.default_object;
    copy_text_span(source.friendly_name, target.friendly_name);
    copy_text_span(source.default_text_value, target.default_text_value);
    copy_pin_ref(source.parent_pin, target.parent_pin);
    copy_pin_ref(source.reference_pass_through, target.reference_pass_through_connection);
    store_guid_bytes(source.persistent_guid, target.persistent_guid);
    target.flags = source.flags;
    target.is_hidden = source.is_hidden ? 1U : 0U;
    target.is_not_connectable = source.is_not_connectable ? 1U : 0U;
    target.is_default_value_read_only = source.is_default_value_read_only ? 1U : 0U;
    target.is_default_value_ignored = source.is_default_value_ignored ? 1U : 0U;
    target.is_advanced_view = source.is_advanced_view ? 1U : 0U;
    target.is_orphaned_pin = source.is_orphaned_pin ? 1U : 0U;
    target.has_snapped_child = source.has_snapped_child ? 1U : 0U;
    target.has_snapped_parent = source.has_snapped_parent ? 1U : 0U;

    uasset_status status = make_uasset_string(source.pin_name, &target.pin_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = make_uasset_string(source.pin_tool_tip, &target.pin_tool_tip, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = make_uasset_string(source.default_value, &target.default_value, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = make_uasset_string(source.autogenerated_default_value,
                                &target.autogenerated_default_value, error);
    if (status != UASSET_OK) {
        return status;
    }
    const uasset_status type_status =
        allocate_pin_type_strings(source.pin_type, target.pin_type, error);
    if (type_status != UASSET_OK) {
        return type_status;
    }
    copy_pin_type_scalars(source.pin_type, target.pin_type);
    target.pin_type.struct_size = static_cast<std::uint32_t>(sizeof(target.pin_type));
    status = allocate_ref_list(source.linked_to, &target.linked_to, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = allocate_ref_list(source.sub_pins, &target.sub_pins, error);
    if (status != UASSET_OK) {
        return status;
    }
    guard.dismiss();
    return UASSET_OK;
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
            PinTypeReleaseGuard result_guard(result);
            const uasset_status allocated = allocate_pin_type_strings(*decoded, result, error);
            if (allocated != UASSET_OK) {
                return allocated;
            }
            copy_pin_type_scalars(*decoded, result);
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            *out = result;
            *out_consumed = consumed;
            result_guard.dismiss();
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
            copy_pin_ref(*decoded, result);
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
            std::unique_ptr<uasset_blueprint_pin_ref_list> result =
                std::make_unique<uasset_blueprint_pin_ref_list>();
            result->entries.reserve(decoded->entries.size());
            for (const DecodedBlueprintPinRef& entry : decoded->entries) {
                uasset_blueprint_pin_ref converted{};
                copy_pin_ref(entry, converted);
                result->entries.push_back(converted);
            }
            *out = result.release();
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
            const uasset_status filled = fill_pin(*decoded, result, error);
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
                    const uasset_status filled = fill_pin(entry.pin, converted, error);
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

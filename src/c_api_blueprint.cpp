#include "libuasset/libuasset_blueprint.h"

#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <utility>
#include <vector>

#include "blueprint_decode.h"
#include "c_api_tagged_internal.h"

/**
 * Owned C ABI pin reference list.
 */
struct lu_blueprint_pin_ref_list {
    /** Decoded pin reference entries in wire order. */
    std::vector<lu_blueprint_pin_ref> entries;
};

/**
 * Owned C ABI decoded pin list.
 */
struct lu_blueprint_pin_list {
    /** Decoded pin entries in wire order. */
    std::vector<lu_blueprint_pin> entries;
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
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Section name shared by Blueprint C ABI errors. */
constexpr const char* GSection = "blueprint";

/**
 * Reports an error without allocating across the C boundary.
 */
lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/**
 * Stores FGuid words A, B, C, D as little-endian bytes per word.
 */
void store_guid_bytes(const Guid& guid, std::uint8_t out[16]) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

/**
 * Allocates all owned pin type strings, releasing partial results on failure.
 */
lu_status allocate_pin_type_strings(const DecodedBlueprintPinType& decoded,
                                    lu_blueprint_pin_type& target, lu_error* error) {
    const std::string* const sources[4] = {&decoded.pin_category, &decoded.pin_sub_category,
                                           &decoded.terminal.category,
                                           &decoded.terminal.sub_category};
    lu_string* const targets[4] = {&target.pin_category, &target.pin_sub_category,
                                   &target.terminal_category, &target.terminal_sub_category};
    for (std::size_t index = 0; index < 4U; ++index) {
        const lu_status status = make_lu_string(*sources[index], targets[index], error);
        if (status != LU_OK) {
            lu_blueprint_pin_type_release(&target);
            return status;
        }
    }
    return LU_OK;
}

/**
 * Copies decoded scalar fields and GUID bytes into an output structure.
 */
void copy_pin_type_scalars(const DecodedBlueprintPinType& source, lu_blueprint_pin_type& target) {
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
void copy_pin_ref(const DecodedBlueprintPinRef& source, lu_blueprint_pin_ref& target) {
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.kind = source.kind;
    target.owning_node = source.owning_node;
    store_guid_bytes(source.pin_id, target.pin_id);
}

/** Copies one internal FText span record into the public structure. */
void copy_text_span(const DecodedBlueprintTextSpan& source, lu_blueprint_text_span& target) {
    target = {};
    target.offset = source.offset;
    target.size = source.size;
    target.flags = source.flags;
    target.history = source.history;
    target.present = source.present ? 1U : 0U;
}

/** Builds an owned pin reference list from internal decoded entries. */
lu_status allocate_ref_list(const DecodedBlueprintPinRefList& source,
                            lu_blueprint_pin_ref_list** out, lu_error* error) {
    try {
        std::unique_ptr<lu_blueprint_pin_ref_list> list =
            std::make_unique<lu_blueprint_pin_ref_list>();
        list->entries.reserve(source.entries.size());
        for (const DecodedBlueprintPinRef& entry : source.entries) {
            lu_blueprint_pin_ref converted{};
            copy_pin_ref(entry, converted);
            list->entries.push_back(converted);
        }
        *out = list.release();
        return LU_OK;
    } catch (const std::bad_alloc&) {
        return fail(error, LU_ERROR_INTERNAL, "Failed to allocate pin reference list");
    }
}

/** Fills an owned public pin from internal decoded fields. */
lu_status fill_pin(const DecodedBlueprintPin& source, lu_blueprint_pin& target, lu_error* error) {
    target = {};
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

    lu_status status = make_lu_string(source.pin_name, &target.pin_name, error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    status = make_lu_string(source.pin_tool_tip, &target.pin_tool_tip, error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    status = make_lu_string(source.default_value, &target.default_value, error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    status = make_lu_string(source.autogenerated_default_value, &target.autogenerated_default_value,
                            error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    const lu_status type_status =
        allocate_pin_type_strings(source.pin_type, target.pin_type, error);
    if (type_status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return type_status;
    }
    copy_pin_type_scalars(source.pin_type, target.pin_type);
    target.pin_type.struct_size = static_cast<std::uint32_t>(sizeof(target.pin_type));
    status = allocate_ref_list(source.linked_to, &target.linked_to, error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    status = allocate_ref_list(source.sub_pins, &target.sub_pins, error);
    if (status != LU_OK) {
        lu_blueprint_pin_release(&target);
        return status;
    }
    return LU_OK;
}

} // namespace

lu_status lu_blueprint_decode_pin_type(const lu_package* package, const uint8_t* data, size_t size,
                                       const lu_blueprint_format* format,
                                       lu_blueprint_pin_type* out, size_t* out_consumed,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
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
            lu_blueprint_pin_type result{};
            const lu_status allocated = allocate_pin_type_strings(*decoded, result, error);
            if (allocated != LU_OK) {
                return allocated;
            }
            copy_pin_type_scalars(*decoded, result);
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            *out = result;
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin type decode failure");
}

void lu_blueprint_pin_type_release(lu_blueprint_pin_type* value) {
    if (value == nullptr) {
        return;
    }
    lu_string_release(&value->pin_category);
    lu_string_release(&value->pin_sub_category);
    lu_string_release(&value->terminal_category);
    lu_string_release(&value->terminal_sub_category);
    std::memset(value, 0, sizeof(*value));
}

lu_status lu_blueprint_decode_pin_ref(const lu_package* package, const uint8_t* data, size_t size,
                                      const lu_blueprint_format* format, lu_blueprint_pin_ref* out,
                                      size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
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
            lu_blueprint_pin_ref result{};
            copy_pin_ref(*decoded, result);
            *out = result;
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin reference decode failure");
}

lu_status lu_blueprint_decode_pin_ref_array(const lu_package* package, const uint8_t* data,
                                            size_t size, const lu_blueprint_format* format,
                                            lu_blueprint_pin_ref_list** out, size_t* out_consumed,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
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
            std::unique_ptr<lu_blueprint_pin_ref_list> result =
                std::make_unique<lu_blueprint_pin_ref_list>();
            result->entries.reserve(decoded->entries.size());
            for (const DecodedBlueprintPinRef& entry : decoded->entries) {
                lu_blueprint_pin_ref converted{};
                copy_pin_ref(entry, converted);
                result->entries.push_back(converted);
            }
            *out = result.release();
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin reference array decode failure");
}

uint32_t lu_blueprint_pin_ref_list_count(const lu_blueprint_pin_ref_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->entries.size());
}

lu_status lu_blueprint_pin_ref_list_get(const lu_blueprint_pin_ref_list* list, uint32_t index,
                                        lu_blueprint_pin_ref* out, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (list == nullptr || out == nullptr ||
        static_cast<std::size_t>(index) >= list->entries.size()) {
        return fail(error, LU_ERROR_INVALID_ARGUMENT,
                    "Pin reference list, index or output is invalid");
    }
    *out = list->entries[static_cast<std::size_t>(index)];
    return LU_OK;
}

void lu_blueprint_pin_ref_list_release(lu_blueprint_pin_ref_list* list) {
    delete list;
}

lu_status lu_blueprint_decode_pin(const lu_package* package, const uint8_t* data, size_t size,
                                  const lu_blueprint_format* format, lu_blueprint_pin* out,
                                  size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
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
            lu_blueprint_pin result{};
            const lu_status filled = fill_pin(*decoded, result, error);
            if (filled != LU_OK) {
                return filled;
            }
            *out = result;
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin decode failure");
}

void lu_blueprint_pin_release(lu_blueprint_pin* value) {
    if (value == nullptr) {
        return;
    }
    lu_string_release(&value->pin_name);
    lu_string_release(&value->pin_tool_tip);
    lu_string_release(&value->default_value);
    lu_string_release(&value->autogenerated_default_value);
    lu_blueprint_pin_type_release(&value->pin_type);
    lu_blueprint_pin_ref_list_release(value->linked_to);
    lu_blueprint_pin_ref_list_release(value->sub_pins);
    std::memset(value, 0, sizeof(*value));
}

lu_status lu_blueprint_decode_pin_array(const lu_package* package, const uint8_t* data, size_t size,
                                        const lu_blueprint_format* format,
                                        lu_blueprint_pin_list** out, size_t* out_consumed,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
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
            std::unique_ptr<lu_blueprint_pin_list> result;
            try {
                result = std::make_unique<lu_blueprint_pin_list>();
                result->entries.reserve(decoded->entries.size());
            } catch (const std::bad_alloc&) {
                return fail(error, LU_ERROR_INTERNAL, "Failed to allocate pin list");
            }
            for (const DecodedBlueprintPinEntry& entry : decoded->entries) {
                lu_blueprint_pin converted{};
                converted.struct_size = static_cast<std::uint32_t>(sizeof(converted));
                if (entry.is_null) {
                    converted.is_null = 1U;
                } else {
                    const lu_status filled = fill_pin(entry.pin, converted, error);
                    if (filled != LU_OK) {
                        lu_blueprint_pin_list_release(result.release());
                        return filled;
                    }
                }
                result->entries.push_back(converted);
            }
            *out = result.release();
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin array decode failure");
}

uint32_t lu_blueprint_pin_list_count(const lu_blueprint_pin_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->entries.size());
}

const lu_blueprint_pin* lu_blueprint_pin_list_get(const lu_blueprint_pin_list* list,
                                                  uint32_t index) {
    if (list == nullptr || static_cast<std::size_t>(index) >= list->entries.size()) {
        return nullptr;
    }
    return &list->entries[static_cast<std::size_t>(index)];
}

lu_status lu_blueprint_pin_text_materialize(const lu_package* package, const uint8_t* body,
                                            size_t body_size, const lu_blueprint_format* format,
                                            const lu_blueprint_text_span* span, lu_string* out,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || body == nullptr || format == nullptr || span == nullptr ||
                out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, body, format, span and output are required");
            }
            ValueResult<BlueprintFormat> parsed_format = libuasset::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            libuasset::DecodedBlueprintTextSpan decoded_span;
            decoded_span.offset = span->offset;
            decoded_span.size = span->size;
            decoded_span.flags = span->flags;
            decoded_span.history = span->history;
            decoded_span.present = span->present != 0U;
            ValueResult<std::string> text =
                libuasset::materialize_blueprint_pin_text(package->package,
                                                          std::span<const std::uint8_t>(body, body_size),
                                                          decoded_span, *parsed_format);
            if (!text) {
                return set_error(error, text.error());
            }
            lu_string result{};
            const lu_status made = make_lu_string(*text, &result, error);
            if (made != LU_OK) {
                return made;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin text materialization failure");
}

lu_status lu_blueprint_decode_node_pins_explicit(const lu_package* package, uint32_t export_index,
                                                 uint64_t offset,
                                                 const lu_blueprint_format* format,
                                                 lu_blueprint_pin_list** out,
                                                 size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, format, output and consumed count are required");
            }
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(export_index, payload)) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Export index does not identify an available payload");
            }
            if (offset > payload.size()) {
                return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Pins offset lies beyond the export payload");
            }
            const std::uint8_t* start = payload.data() + static_cast<std::size_t>(offset);
            const size_t size = payload.size() - static_cast<std::size_t>(offset);
            return lu_blueprint_decode_pin_array(package, start, size, format, out, out_consumed,
                                                 error);
        },
        GSection, "Unexpected blueprint node pins explicit decode failure");
}

void lu_blueprint_pin_list_release(lu_blueprint_pin_list* list) {
    if (list == nullptr) {
        return;
    }
    for (lu_blueprint_pin& entry : list->entries) {
        lu_blueprint_pin_release(&entry);
    }
    delete list;
}

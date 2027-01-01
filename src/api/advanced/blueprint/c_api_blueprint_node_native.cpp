// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_node_native.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_encode_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_node_native.h"
#include "package/package_lookup.h"

/** Owned C ABI user pin list. */
struct uasset_blueprint_user_pin_list {
    /** Decoded internal entries. */
    std::vector<libuasset::blueprint_native::DecodedUserPinInfo> entries;
};

/** Owned C ABI native node payload snapshot. */
struct uasset_blueprint_node_native {
    /** Decoded private native model. */
    libuasset::blueprint_native::DecodedNodeNative data;
    /** Owned public Pins list. */
    uasset_blueprint_pin_list* pins = nullptr;
};

namespace {

using libuasset::BlueprintFormat;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::blueprint_native::ClassFamily;
using libuasset::blueprint_native::ClassResolution;
using libuasset::blueprint_native::DecodedClassPayload;
using libuasset::blueprint_native::DecodedNodeNative;
using libuasset::blueprint_native::DecodedUserPinInfo;
using libuasset::blueprint_native::EncUserPinInfo;
using libuasset::blueprint_native::PayloadKind;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::load_guid_bytes;
using libuasset::c_api_blueprint_detail::parse_blueprint_format;
using libuasset::c_api_blueprint_detail::pin_type_desc;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_strings_stack;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

using libuasset::c_api_blueprint_detail::fill_class_fields;
using libuasset::c_api_blueprint_detail::fill_class_info;
using libuasset::c_api_blueprint_detail::fill_pin_type;

/** Fills one public user pin info from a decoded internal entry. */
uasset_status fill_user_pin_info(const DecodedUserPinInfo& source,
                                 uasset_blueprint_user_pin_info& target, uasset_error* error) {
    target = {};
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.pin_name_is_fname = source.pin_name_is_fname ? 1U : 0U;
    target.direction = source.direction;
    target.pin_name_ref.index = source.pin_name_ref.index;
    target.pin_name_ref.number = source.pin_name_ref.number;
    const uasset_status strings =
        make_uasset_strings_stack({{&source.pin_name, &target.pin_name},
                                   {&source.pin_default_value, &target.pin_default_value}},
                                  error);
    if (strings != UASSET_OK) {
        target = {};
        return strings;
    }
    const uasset_status type = fill_pin_type(source.pin_type, target.pin_type, error);
    if (type != UASSET_OK) {
        uasset_string_release(&target.pin_name);
        uasset_string_release(&target.pin_default_value);
        target = {};
        return type;
    }
    return UASSET_OK;
}

/** Resolves a name-table reference from a stored reference or UTF-8 text fallback. */
bool lookup_name_ref(const libuasset::Package& package, const uasset_string& text,
                     const uasset_name_ref& existing, libuasset::NameRef& out) {
    if (existing.index != 0 || existing.number != 0) {
        if (existing.index < 0) {
            return false;
        }
        out = {existing.index, existing.number};
        return true;
    }
    if (text.data == nullptr || text.length == 0U) {
        out = {0, 0};
        return true;
    }
    const std::optional<std::size_t> index =
        libuasset::find_name_index(package, std::string_view(text.data, text.length));
    if (!index.has_value()) {
        return false;
    }
    out = {static_cast<std::int32_t>(*index), 0};
    return true;
}

/** Resolves a name reference from plain UTF-8 text (no stored reference field). */
bool lookup_text_ref(const libuasset::Package& package, const uasset_string& text,
                     libuasset::NameRef& out) {
    return lookup_name_ref(package, text, {0, 0}, out);
}

/** Converts one public user pin descriptor into the private encoder descriptor. */
uasset_status enc_user_pin_info(const libuasset::Package& package,
                                const uasset_blueprint_user_pin_info& source, EncUserPinInfo& out,
                                uasset_error* error) {
    out = EncUserPinInfo{};
    out.pin_name_text = {source.pin_name.data, source.pin_name.length};
    out.pin_default_value = {source.pin_default_value.data, source.pin_default_value.length};
    if (!lookup_name_ref(package, source.pin_name, source.pin_name_ref, out.pin_name)) {
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "User pin PinName does not resolve in the package name table");
    }
    const uasset_blueprint_pin_type& type = source.pin_type;
    if (!lookup_text_ref(package, type.pin_category, out.pin_type.pin_category) ||
        !lookup_text_ref(package, type.pin_sub_category, out.pin_type.pin_sub_category)) {
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "User pin PinType category does not resolve in the package name table");
    }
    out.pin_type.pin_category_text = {type.pin_category.data, type.pin_category.length};
    out.pin_type.pin_sub_category_text = {type.pin_sub_category.data, type.pin_sub_category.length};
    out.pin_type.pin_sub_category_object = type.pin_sub_category_object;
    out.pin_type.container_type = type.container_type;
    out.pin_type.is_reference = type.pin_is_reference;
    out.pin_type.is_weak_pointer = type.pin_is_weak_pointer;
    out.pin_type.is_const = type.pin_is_const;
    out.pin_type.is_uobject_wrapper = type.pin_is_uobject_wrapper;
    out.pin_type.is_single_precision = type.pin_is_single_precision;
    out.pin_type.member_parent = type.member_parent_ref;
    out.pin_type.member_name = {type.member_name.index, type.member_name.number};
    out.pin_type.member_guid = load_guid_bytes(type.member_guid);
    if (type.has_terminal_type != 0U &&
        (!lookup_text_ref(package, type.terminal_category, out.pin_type.terminal.category) ||
         !lookup_text_ref(package, type.terminal_sub_category,
                          out.pin_type.terminal.sub_category))) {
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "User pin terminal category does not resolve in the package name table");
    }
    out.pin_type.terminal.sub_category_object = type.terminal_sub_category_object;
    out.pin_type.terminal.is_const = type.terminal_is_const;
    out.pin_type.terminal.is_weak_pointer = type.terminal_is_weak_pointer;
    out.pin_type.terminal.is_uobject_wrapper = type.terminal_is_uobject_wrapper;
    out.direction = source.direction;
    return UASSET_OK;
}

} // namespace

uasset_status
uasset_blueprint_classify_graph_node_class(const uasset_package* package, int32_t class_index,
                                           uasset_blueprint_graph_node_class_info* out,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            const ClassResolution classification =
                libuasset::blueprint_native::classify_class(package->package, class_index, nullptr);
            if (classification.error.category != libuasset::ErrorCategory::none) {
                return set_error(error, classification.error);
            }
            uasset_blueprint_graph_node_class_info info{};
            const uasset_status status = fill_class_info(classification, info, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph/node classification failure");
}

uasset_status
uasset_blueprint_classify_graph_node_export(const uasset_package* package, uint32_t export_index,
                                            uasset_blueprint_graph_node_class_info* out,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (export_index >= package->package.exports.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            return uasset_blueprint_classify_graph_node_class(
                package, package->package.exports[export_index].class_index, out, error);
        },
        GSection, "Unexpected Blueprint graph/node export classification failure");
}

uint32_t uasset_blueprint_node_payload_kind_for_class_path(const char* class_path) {
    if (class_path == nullptr) {
        return UASSET_BLUEPRINT_NODE_PAYLOAD_NONE;
    }
    return libuasset::c_api_blueprint_detail::public_payload_kind(
        libuasset::blueprint_native::payload_kind_for_class(class_path));
}

uasset_status uasset_blueprint_decode_user_pin_infos(const uasset_package* package,
                                                     const uint8_t* data, size_t size,
                                                     const uasset_blueprint_format* format,
                                                     uasset_blueprint_user_pin_list** out,
                                                     size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::size_t consumed = 0U;
            ValueResult<std::vector<DecodedUserPinInfo>> decoded =
                libuasset::blueprint_native::decode_user_pin_infos(
                    package->package, std::span<const std::uint8_t>(data, size), *parsed, consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_blueprint_user_pin_list> list =
                std::make_unique<uasset_blueprint_user_pin_list>();
            list->entries = std::move(*decoded);
            *out = list.release();
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint user pin array decode failure");
}

uasset_status uasset_blueprint_encode_user_pin_infos(const uasset_package* package,
                                                     const uasset_blueprint_user_pin_info* entries,
                                                     size_t count,
                                                     const uasset_blueprint_format* format,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out_data == nullptr ||
                out_size == nullptr || (count > 0U && entries == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, entries and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<EncUserPinInfo> converted;
            converted.reserve(count);
            for (std::size_t index = 0U; index < count; ++index) {
                if (entries[index].struct_size != 0U &&
                    entries[index].struct_size < sizeof(uasset_blueprint_user_pin_info)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "User pin info struct_size is too small");
                }
                EncUserPinInfo converted_entry;
                const uasset_status converted_status =
                    enc_user_pin_info(package->package, entries[index], converted_entry, error);
                if (converted_status != UASSET_OK) {
                    return converted_status;
                }
                converted.push_back(converted_entry);
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::blueprint_native::encode_user_pin_infos(
                    package->package, std::span<const EncUserPinInfo>(converted), *parsed);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(encoded->size()));
            if (buffer == nullptr) {
                return fail(error, UASSET_ERROR_INTERNAL, "User pin output allocation failed");
            }
            std::memcpy(buffer, encoded->data(), encoded->size());
            *out_data = buffer;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint user pin array encode failure");
}

uint32_t uasset_blueprint_user_pin_list_count(const uasset_blueprint_user_pin_list* list) {
    return list == nullptr ? 0U : static_cast<uint32_t>(list->entries.size());
}

uasset_status uasset_blueprint_user_pin_list_get(const uasset_blueprint_user_pin_list* list,
                                                 uint32_t index,
                                                 uasset_blueprint_user_pin_info* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= list->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "User pin list, index or output is invalid");
            }
            uasset_blueprint_user_pin_info info{};
            const uasset_status status = fill_user_pin_info(list->entries[index], info, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint user pin list access failure");
}

void uasset_blueprint_user_pin_info_release(uasset_blueprint_user_pin_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->pin_name);
    uasset_blueprint_pin_type_release(&value->pin_type);
    uasset_string_release(&value->pin_default_value);
    std::memset(value, 0, sizeof(*value));
}

void uasset_blueprint_user_pin_list_release(uasset_blueprint_user_pin_list* list) {
    delete list;
}

uasset_status uasset_blueprint_decode_dynamic_cast_payload(const uint8_t* data, size_t size,
                                                           const uasset_blueprint_format* format,
                                                           uint8_t* out_pure_state,
                                                           size_t* out_consumed,
                                                           uasset_error* error) {
    return uasset_blueprint_decode_dynamic_cast_payload_form(
        data, size, format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE, out_pure_state,
        out_consumed, error);
}

uasset_status uasset_blueprint_encode_dynamic_cast_payload(uint8_t pure_state,
                                                           const uasset_blueprint_format* format,
                                                           uint8_t** out_data, size_t* out_size,
                                                           uasset_error* error) {
    return uasset_blueprint_encode_dynamic_cast_payload_form(
        pure_state, format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE, out_data, out_size,
        error);
}

uasset_status uasset_blueprint_decode_dynamic_cast_payload_form(
    const uint8_t* data, size_t size, const uasset_blueprint_format* format, uint32_t form,
    uint8_t* out_pure_state, size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || format == nullptr || out_pure_state == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Data, format and outputs are required");
            }
            if (form != UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE &&
                form != UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Dynamic cast payload form is invalid");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            if (form == UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE) {
                if (size == 0U) {
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "UK2Node_DynamicCast PureState byte is missing");
                }
                if (size != 1U) {
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "UK2Node_DynamicCast PureState byte has trailing bytes");
                }
                *out_pure_state = data[0];
                *out_consumed = 1U;
                return UASSET_OK;
            }
            if (size < 4U) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "UK2Node_DynamicCast legacy bool is truncated");
            }
            if (size != 4U) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "UK2Node_DynamicCast legacy bool has trailing bytes");
            }
            const std::uint32_t raw = parsed->swapped
                                          ? (static_cast<std::uint32_t>(data[0]) << 24U) |
                                                (static_cast<std::uint32_t>(data[1]) << 16U) |
                                                (static_cast<std::uint32_t>(data[2]) << 8U) |
                                                static_cast<std::uint32_t>(data[3])
                                          : static_cast<std::uint32_t>(data[0]) |
                                                (static_cast<std::uint32_t>(data[1]) << 8U) |
                                                (static_cast<std::uint32_t>(data[2]) << 16U) |
                                                (static_cast<std::uint32_t>(data[3]) << 24U);
            if (raw > 1U) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "UK2Node_DynamicCast legacy bool value is invalid");
            }
            *out_pure_state = static_cast<std::uint8_t>(raw);
            *out_consumed = 4U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint dynamic cast payload decode failure");
}

uasset_status uasset_blueprint_encode_dynamic_cast_payload_form(
    uint8_t pure_state, const uasset_blueprint_format* format, uint32_t form, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (format == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Format and outputs are required");
            }
            if (form != UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE &&
                form != UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Dynamic cast payload form is invalid");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const bool legacy = form == UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32;
            if (legacy && pure_state > 1U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Dynamic cast legacy bool accepts only PureState 0 or 1");
            }
            const size_t size = legacy ? 4U : 1U;
            std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(size));
            if (buffer == nullptr) {
                return fail(error, UASSET_ERROR_INTERNAL, "Dynamic cast output allocation failed");
            }
            if (!legacy) {
                buffer[0] = pure_state;
            } else if (parsed->swapped) {
                buffer[0] = 0U;
                buffer[1] = 0U;
                buffer[2] = 0U;
                buffer[3] = pure_state;
            } else {
                buffer[0] = pure_state;
                buffer[1] = 0U;
                buffer[2] = 0U;
                buffer[3] = 0U;
            }
            *out_data = buffer;
            *out_size = size;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint dynamic cast payload encode failure");
}

uasset_status uasset_blueprint_decode_node_native(const uasset_package* package,
                                                  uint32_t export_index,
                                                  const uasset_blueprint_format* format,
                                                  uasset_blueprint_node_native** out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format and output are required");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            ValueResult<DecodedNodeNative> decoded =
                libuasset::blueprint_native::decode_node_native(package->package, export_index,
                                                                *parsed, nullptr);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_blueprint_node_native> snapshot =
                std::make_unique<uasset_blueprint_node_native>();
            snapshot->data = std::move(*decoded);
            uasset_blueprint_pin_list* pins = nullptr;
            std::size_t consumed = 0U;
            const uasset_status pins_status = uasset_blueprint_decode_node_pins_explicit(
                package, export_index, snapshot->data.pins_offset, format, &pins, &consumed, error);
            if (pins_status != UASSET_OK) {
                return pins_status;
            }
            if (consumed != snapshot->data.pins_size) {
                uasset_blueprint_pin_list_release(pins);
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Native Pins array extent changed during native decode");
            }
            snapshot->pins = pins;
            *out = snapshot.release();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint native node payload decode failure");
}

uasset_status uasset_blueprint_node_native_get_info(const uasset_blueprint_node_native* node,
                                                    uasset_blueprint_node_native_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (node == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Node snapshot and output are required");
            }
            const DecodedNodeNative& data = node->data;
            uasset_blueprint_node_native_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            fill_class_fields(data.classification, info.family, info.payload_kind, info.exact,
                              info.derived, info.documented_native);
            info.has_pure_state = data.class_payload.has_pure_state ? 1U : 0U;
            info.pure_state = data.class_payload.pure_state;
            info.pin_count = static_cast<std::uint32_t>(data.pins.entries.size());
            info.user_pin_count = static_cast<std::uint32_t>(data.class_payload.user_pins.size());
            info.pins_offset = data.pins_offset;
            info.pins_size = data.pins_size;
            info.class_payload_offset = data.class_payload_offset;
            info.class_payload_size = data.class_payload_size;
            info.opaque_tail_size = data.opaque_tail.size();
            const uasset_status status =
                copy_string(data.classification.class_path, &info.class_path, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint node native info failure");
}

uint32_t uasset_blueprint_node_native_pin_count(const uasset_blueprint_node_native* node) {
    return node == nullptr ? 0U : uasset_blueprint_pin_list_count(node->pins);
}

const uasset_blueprint_pin*
uasset_blueprint_node_native_get_pin(const uasset_blueprint_node_native* node, uint32_t index) {
    return node == nullptr ? nullptr : uasset_blueprint_pin_list_get(node->pins, index);
}

uint32_t uasset_blueprint_node_native_user_pin_count(const uasset_blueprint_node_native* node) {
    return node == nullptr ? 0U : static_cast<uint32_t>(node->data.class_payload.user_pins.size());
}

uasset_status uasset_blueprint_node_native_get_user_pin(const uasset_blueprint_node_native* node,
                                                        uint32_t index,
                                                        uasset_blueprint_user_pin_info* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (node == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= node->data.class_payload.user_pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Node snapshot, user pin index or output is invalid");
            }
            uasset_blueprint_user_pin_info info{};
            const uasset_status status =
                fill_user_pin_info(node->data.class_payload.user_pins[index], info, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint node native user pin failure");
}

uasset_status uasset_blueprint_node_native_get_opaque_tail(const uasset_blueprint_node_native* node,
                                                           const uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (node == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Node snapshot and outputs are required");
            }
            const std::vector<std::uint8_t>& tail = node->data.opaque_tail;
            *out_data = tail.empty() ? nullptr : tail.data();
            *out_size = tail.size();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint node native opaque tail failure");
}

void uasset_blueprint_node_native_release(uasset_blueprint_node_native* node) {
    if (node == nullptr) {
        return;
    }
    uasset_blueprint_pin_list_release(node->pins);
    delete node;
}

uasset_status uasset_blueprint_encode_node_payload(const uasset_package* package,
                                                   const uasset_blueprint_format* format,
                                                   const uasset_blueprint_node_payload_desc* desc,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, descriptor and outputs are required");
            }
            if (desc->struct_size != 0U &&
                desc->struct_size < static_cast<std::uint32_t>(sizeof(*desc))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Node payload descriptor struct_size is too small");
            }
            if ((desc->field_count > 0U && desc->fields == nullptr) ||
                (desc->pin_count > 0U && desc->pins == nullptr) ||
                (desc->user_pin_count > 0U && desc->user_pins == nullptr) ||
                (desc->opaque_class_tail_size > 0U && desc->opaque_class_tail == nullptr) ||
                (desc->prefix_size > 0U && desc->prefix == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing descriptor field, pin, payload or byte pointer");
            }
            const ValueResult<BlueprintFormat> parsed = parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const ClassResolution classification = libuasset::blueprint_native::classify_class(
                package->package, desc->class_index, nullptr);
            if (classification.error.category != libuasset::ErrorCategory::none) {
                return set_error(error, classification.error);
            }
            if (classification.family != ClassFamily::node) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Node payload encode requires a proven UEdGraphNode family class");
            }
            const PayloadKind kind = classification.payload;
            const bool has_user_payload =
                kind == PayloadKind::editable_pin_base || kind == PayloadKind::cast_patch_to_type;
            const bool has_dynamic_payload = kind == PayloadKind::dynamic_cast_node;
            const bool has_no_payload =
                kind == PayloadKind::bitmask_literal || kind == PayloadKind::gameplay_cue_event;
            if (classification.exact) {
                if (desc->user_pin_count > 0U || desc->has_dynamic_cast_pure_state != 0U ||
                    desc->opaque_class_tail_size > 0U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Exact UEdGraphNode rejects class payloads and opaque tails");
                }
            } else if (has_user_payload) {
                if (desc->has_dynamic_cast_pure_state != 0U || desc->opaque_class_tail_size > 0U) {
                    return fail(
                        error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Editable-pin pinfo class rejects dynamic cast fields and opaque tail");
                }
            } else if (has_dynamic_payload) {
                if (desc->has_dynamic_cast_pure_state != 1U || desc->user_pin_count > 0U ||
                    desc->opaque_class_tail_size > 0U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Dynamic cast class requires PureState and rejects other payloads");
                }
            } else if (has_no_payload) {
                if (desc->user_pin_count > 0U || desc->has_dynamic_cast_pure_state != 0U ||
                    desc->opaque_class_tail_size > 0U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Documented no-payload class rejects class payloads and tails");
                }
            } else {
                if (desc->user_pin_count > 0U || desc->has_dynamic_cast_pure_state != 0U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Undocumented class tail rejects class payloads");
                }
            }

            std::vector<std::uint8_t> class_bytes;
            if (has_user_payload) {
                std::vector<EncUserPinInfo> converted;
                converted.reserve(desc->user_pin_count);
                for (std::size_t index = 0U; index < desc->user_pin_count; ++index) {
                    if (desc->user_pins[index].struct_size != 0U &&
                        desc->user_pins[index].struct_size <
                            sizeof(uasset_blueprint_user_pin_info)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "User pin info struct_size is too small");
                    }
                    EncUserPinInfo converted_entry;
                    const uasset_status converted_status = enc_user_pin_info(
                        package->package, desc->user_pins[index], converted_entry, error);
                    if (converted_status != UASSET_OK) {
                        return converted_status;
                    }
                    converted.push_back(converted_entry);
                }
                ValueResult<std::vector<std::uint8_t>> encoded =
                    libuasset::blueprint_native::encode_user_pin_infos(
                        package->package, std::span<const EncUserPinInfo>(converted), *parsed);
                if (!encoded) {
                    return set_error(error, encoded.error());
                }
                class_bytes = std::move(*encoded);
            } else if (has_dynamic_payload) {
                class_bytes.push_back(desc->dynamic_cast_pure_state);
            }

            std::uint8_t* pins_data = nullptr;
            std::size_t pins_size = 0U;
            const uasset_status pins_status = uasset_blueprint_encode_pin_array(
                package, desc->pins, desc->pin_count, format, &pins_data, &pins_size, error);
            if (pins_status != UASSET_OK) {
                return pins_status;
            }
            std::vector<std::uint8_t> tail;
            if (pins_data != nullptr) {
                tail.insert(tail.end(), pins_data, pins_data + pins_size);
                uasset_buffer_release(pins_data);
            }
            tail.insert(tail.end(), class_bytes.begin(), class_bytes.end());
            if (desc->opaque_class_tail_size > 0U) {
                tail.insert(tail.end(), desc->opaque_class_tail,
                            desc->opaque_class_tail + desc->opaque_class_tail_size);
            }
            return uasset_blueprint_encode_graph_payload(
                package, format, desc->fields, desc->field_count, desc->prefix, desc->prefix_size,
                tail.empty() ? nullptr : tail.data(), tail.size(), desc->include_marker,
                desc->marker_guid_words, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint node payload encode failure");
}

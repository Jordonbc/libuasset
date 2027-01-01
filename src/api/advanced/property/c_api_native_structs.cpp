// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_structs.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_property_adapter_internal.h"
#include "api/common/c_api_error_guard.h"
#include "core/parse_limits.h"
#include "property/native_struct_serializers.h"

/** Owned decoded handle: input wire is copied so borrowed views stay valid. */
struct uasset_native_struct {
    std::vector<std::uint8_t> wire;
    libuasset::NativeStructValue value;
    std::vector<uasset_native_struct_entry> entries;
};

namespace {

constexpr const char* GSection = "native-structs";

using libuasset::Error;
using libuasset::NativeStructArchiveFlags;
using libuasset::NativeStructEntry;
using libuasset::NativeStructFormat;
using libuasset::NativeStructKind;
using libuasset::NativeStructSelection;
using libuasset::NativeStructSelectionInfo;
using libuasset::NativeStructValue;

uasset_status native_error(uasset_error* error, uasset_status status,
                           std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

uasset_status map_error(uasset_error* error, const Error& source) {
    return libuasset::c_api_detail::set_error(error, source);
}

bool valid_kind(std::uint32_t kind) noexcept {
    return kind >= static_cast<std::uint32_t>(NativeStructKind::instanced_struct) &&
           kind <= static_cast<std::uint32_t>(NativeStructKind::soft_class_path);
}

uasset_status translate_format(const uasset_native_struct_format* format, NativeStructFormat& out,
                               uasset_error* error) {
    if (format == nullptr || (format->struct_size != 0U && format->struct_size < sizeof(*format)) ||
        format->swapped > 1U || !valid_kind(format->kind) ||
        (format->flags & ~(UASSET_NATIVE_STRUCT_FLAG_COUNTING_OR_REF_COLLECTOR |
                           UASSET_NATIVE_STRUCT_FLAG_NON_SEEKABLE |
                           UASSET_NATIVE_STRUCT_FLAG_LEGACY_COLOR_MATERIAL_INPUT |
                           UASSET_NATIVE_STRUCT_FLAG_STATE_TREE_TASKS_INLINE |
                           UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER |
                           UASSET_NATIVE_STRUCT_FLAG_MATERIAL_INPUT_CORE_GATE_OFF |
                           UASSET_NATIVE_STRUCT_FLAG_LEGACY_INPUT_NAME_FSTRING |
                           UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS |
                           UASSET_NATIVE_STRUCT_FLAG_LEGACY_INSTANCED_STRUCT |
                           UASSET_NATIVE_STRUCT_FLAG_FONT_DATA_GATE_OFF |
                           UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_INDEXED |
                           UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_LEGACY_SUBPATH |
                           UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_UNMAINTAINED_TRAILING_NULS)) != 0U) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid native struct format, kind, flags or byte order");
    }
    out.kind = static_cast<NativeStructKind>(format->kind);
    out.ue4 = format->file_version_ue4;
    out.ue5 = format->file_version_ue5;
    out.swapped = format->swapped != 0U;
    out.archive.counting_or_ref_collector =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_COUNTING_OR_REF_COLLECTOR) != 0U;
    out.archive.non_seekable = (format->flags & UASSET_NATIVE_STRUCT_FLAG_NON_SEEKABLE) != 0U;
    out.archive.legacy_color_material_input =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_LEGACY_COLOR_MATERIAL_INPUT) != 0U;
    out.state_tree_tasks_inline =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_STATE_TREE_TASKS_INLINE) != 0U;
    out.field_path_owner = (format->flags & UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER) != 0U;
    out.core_material_input_native =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_MATERIAL_INPUT_CORE_GATE_OFF) == 0U;
    out.framework_pins_store_fname =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_LEGACY_INPUT_NAME_FSTRING) == 0U;
    out.field_path_historical_ownerless =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS) != 0U;
    if (out.field_path_owner && out.field_path_historical_ownerless) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "FieldPath owner-present and historical-ownerless flags are exclusive");
    }
    out.archive.instanced_struct_legacy =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_LEGACY_INSTANCED_STRUCT) != 0U;
    out.font_data_native = (format->flags & UASSET_NATIVE_STRUCT_FLAG_FONT_DATA_GATE_OFF) == 0U;
    out.soft_object_path_indexed =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_INDEXED) != 0U;
    out.soft_object_path_legacy_subpath =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_LEGACY_SUBPATH) != 0U;
    out.soft_object_path_unmaintained_trailing_nuls =
        (format->flags & UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_UNMAINTAINED_TRAILING_NULS) != 0U;
    return UASSET_OK;
}

uasset_status apply_options(const uasset_native_struct_options* options, NativeStructFormat& out,
                            uasset_error* error) {
    if (options == nullptr) {
        return UASSET_OK;
    }
    if (options->struct_size != 0U &&
        options->struct_size < static_cast<uint32_t>(sizeof(*options))) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Native struct options structure is too small");
    }
    if ((options->flags & ~(UASSET_NATIVE_STRUCT_OPTION_MATERIAL_INPUT_CORE_GATE_OFF |
                            UASSET_NATIVE_STRUCT_OPTION_LEGACY_INPUT_NAME_FSTRING |
                            UASSET_NATIVE_STRUCT_OPTION_FIELD_PATH_HISTORICAL_OWNERLESS |
                            UASSET_NATIVE_STRUCT_OPTION_LEGACY_INSTANCED_STRUCT |
                            UASSET_NATIVE_STRUCT_OPTION_FONT_DATA_GATE_OFF |
                            UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_INDEXED |
                            UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_LEGACY_SUBPATH |
                            UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_UNMAINTAINED_TRAILING_NULS)) !=
        0U) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Unknown native struct option flags");
    }
    out.data_cache_latest_version = options->data_cache_latest_version;
    out.overridden_node_id_size = options->overridden_node_id_size;
    out.property_bag_desc_size = options->property_bag_desc_size;
    out.property_bag_version = options->property_bag_version;
    out.property_bag_inspector = options->property_bag_inspector != 0U;
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_MATERIAL_INPUT_CORE_GATE_OFF) != 0U) {
        out.core_material_input_native = false;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_LEGACY_INPUT_NAME_FSTRING) != 0U) {
        out.framework_pins_store_fname = false;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_FIELD_PATH_HISTORICAL_OWNERLESS) != 0U) {
        out.field_path_historical_ownerless = true;
    }
    if (out.field_path_owner && out.field_path_historical_ownerless) {
        return native_error(
            error, UASSET_ERROR_INVALID_ARGUMENT,
            "FieldPath owner-present and historical-ownerless options are exclusive");
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_LEGACY_INSTANCED_STRUCT) != 0U) {
        out.archive.instanced_struct_legacy = true;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_FONT_DATA_GATE_OFF) != 0U) {
        out.font_data_native = false;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_INDEXED) != 0U) {
        out.soft_object_path_indexed = true;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_LEGACY_SUBPATH) != 0U) {
        out.soft_object_path_legacy_subpath = true;
    }
    if ((options->flags & UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_UNMAINTAINED_TRAILING_NULS) != 0U) {
        out.soft_object_path_unmaintained_trailing_nuls = true;
    }
    return UASSET_OK;
}

/** Translates the public value into the private codec representation. */
uasset_status translate_value(const uasset_native_struct_value* source, NativeStructValue& out,
                              std::vector<NativeStructEntry>& entries, uasset_error* error) {
    if (source == nullptr || (source->struct_size != 0U && source->struct_size < sizeof(*source)) ||
        (source->entry_count > 0U && source->entries == nullptr) ||
        (source->payload_size > 0U && source->payload == nullptr) ||
        (source->text_wire_size > 0U && source->text_wire == nullptr)) {
        return native_error(
            error, UASSET_ERROR_INVALID_ARGUMENT,
            "Native struct value has missing pointers, an invalid size or entry count");
    }
    if (!valid_kind(source->kind)) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Unknown native struct value kind");
    }
    out.kind = static_cast<NativeStructKind>(source->kind);
    out.flags = source->flags;
    out.object_ref = source->object_ref;
    out.serial_size = source->serial_size;
    out.cooked = source->cooked != 0U;
    out.legacy_header = source->legacy_header != 0U;
    out.legacy_version = source->legacy_version;
    out.default_bits = source->default_bits;
    for (std::size_t index = 0; index < out.int_values.size(); ++index) {
        out.int_values[index] = source->int_values[index];
    }
    for (std::size_t index = 0; index < out.float_bits.size(); ++index) {
        out.float_bits[index] = source->float_bits[index];
    }
    for (std::size_t index = 0; index < out.byte_values.size(); ++index) {
        out.byte_values[index] = source->byte_values[index];
    }
    out.name_value = {source->name_value.index, source->name_value.number};
    out.payload = std::span<const std::uint8_t>(source->payload, source->payload_size);
    out.text_wire = std::span<const std::uint8_t>(source->text_wire, source->text_wire_size);
    entries.clear();
    entries.reserve(source->entry_count);
    std::size_t entry_stride = 0U;
    for (std::uint32_t index = 0; index < source->entry_count; ++index) {
        uasset_native_struct_entry item{};
        const libuasset::Status read = libuasset::c_api_detail::read_public_record(
            reinterpret_cast<const std::byte*>(source->entries), index, entry_stride,
            "uasset_native_struct_entry", item);
        if (!read) {
            return map_error(error, read.error());
        }
        if (item.payload_size > 0U && item.payload == nullptr) {
            return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Native struct entry has a missing payload pointer");
        }
        NativeStructEntry entry{};
        entry.name_key = {item.name_key.index, item.name_key.number};
        entry.int_key = item.int_key;
        entry.value_bits = item.value_bits;
        entry.serial_size = item.serial_size;
        entry.payload = std::span<const std::uint8_t>(item.payload, item.payload_size);
        entries.push_back(entry);
    }
    out.entries = entries;
    return UASSET_OK;
}

/** Fills the public view from an owned handle's private value. */
void export_value(const uasset_native_struct& handle, uasset_native_struct_value& out) noexcept {
    const NativeStructValue& value = handle.value;
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.kind = static_cast<std::uint32_t>(value.kind);
    out.flags = value.flags;
    out.object_ref = value.object_ref;
    out.serial_size = value.serial_size;
    out.default_bits = value.default_bits;
    for (std::size_t index = 0; index < value.int_values.size(); ++index) {
        out.int_values[index] = value.int_values[index];
    }
    for (std::size_t index = 0; index < value.float_bits.size(); ++index) {
        out.float_bits[index] = value.float_bits[index];
    }
    for (std::size_t index = 0; index < value.byte_values.size(); ++index) {
        out.byte_values[index] = value.byte_values[index];
    }
    out.cooked = value.cooked ? 1U : 0U;
    out.legacy_header = value.legacy_header ? 1U : 0U;
    out.legacy_version = value.legacy_version;
    out.name_value.index = value.name_value.index;
    out.name_value.number = value.name_value.number;
    out.entry_count = static_cast<std::uint32_t>(handle.entries.size());
    out.entries = handle.entries.empty() ? nullptr : handle.entries.data();
    out.payload = value.payload.empty() ? nullptr : value.payload.data();
    out.payload_size = value.payload.size();
    out.text_wire = value.text_wire.empty() ? nullptr : value.text_wire.data();
    out.text_wire_size = value.text_wire.size();
}

} // namespace

uasset_status uasset_native_struct_select(const char* struct_name,
                                          uasset_native_struct_selection_info* out,
                                          uasset_error* error) {
    if (struct_name == nullptr || out == nullptr) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct name and output are required");
    }
    const NativeStructSelectionInfo info = libuasset::native_struct_selection(struct_name);
    uasset_native_struct_selection_info result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.kind = static_cast<std::uint32_t>(info.kind);
    switch (info.selection) {
    case NativeStructSelection::structured_serializer:
        result.form = UASSET_NATIVE_STRUCT_FORM_STRUCTURED_SERIALIZER;
        break;
    case NativeStructSelection::archive_serializer:
        result.form = UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER;
        break;
    case NativeStructSelection::archive_fallthrough:
        result.form = UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH;
        break;
    case NativeStructSelection::tagged_only:
        result.form = UASSET_NATIVE_STRUCT_FORM_TAGGED_ONLY;
        break;
    case NativeStructSelection::none:
        result.form = UASSET_NATIVE_STRUCT_FORM_NONE;
        break;
    }
    result.has_post_serialize = info.has_post_serialize ? 1U : 0U;
    result.has_wire_codec = info.supported ? 1U : 0U;
    *out = result;
    return UASSET_OK;
}

uasset_status decode_impl(const uasset_native_struct_format* format,
                          const uasset_native_struct_options* options, const uint8_t* data,
                          size_t size, uasset_native_struct** out, uasset_error* error) {
    if (format == nullptr || out == nullptr || (size > 0U && data == nullptr)) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Format, input bytes and output are required");
    }
    NativeStructFormat translated{};
    const uasset_status status = translate_format(format, translated, error);
    if (status != UASSET_OK) {
        return status;
    }
    const uasset_status option_status = apply_options(options, translated, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    std::unique_ptr<uasset_native_struct> handle;
    try {
        handle = std::make_unique<uasset_native_struct>();
        handle->wire.assign(data, data + size);
    } catch (const std::bad_alloc&) {
        return native_error(error, UASSET_ERROR_INTERNAL, "Native struct decode allocation failed");
    }
    const libuasset::ParseLimits limits{};
    libuasset::ValueResult<NativeStructValue> decoded =
        libuasset::decode_native_struct(translated, handle->wire, limits);
    if (!decoded) {
        return map_error(error, decoded.error());
    }
    if (decoded->consumed != size) {
        return map_error(error, libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                      "Trailing bytes after native struct value",
                                                      GSection));
    }
    handle->value = std::move(*decoded);
    try {
        handle->entries.reserve(handle->value.entries.size());
    } catch (const std::bad_alloc&) {
        return native_error(error, UASSET_ERROR_INTERNAL, "Native struct entry allocation failed");
    }
    for (const NativeStructEntry& entry : handle->value.entries) {
        uasset_native_struct_entry item{};
        item.struct_size = static_cast<std::uint32_t>(sizeof(item));
        item.name_key.index = entry.name_key.index;
        item.name_key.number = entry.name_key.number;
        item.int_key = entry.int_key;
        item.value_bits = entry.value_bits;
        item.serial_size = entry.serial_size;
        item.payload = entry.payload.empty() ? nullptr : entry.payload.data();
        item.payload_size = entry.payload.size();
        handle->entries.push_back(item);
    }
    *out = handle.release();
    return UASSET_OK;
}

uasset_status uasset_native_struct_decode(const uasset_native_struct_format* format,
                                          const uint8_t* data, size_t size,
                                          uasset_native_struct** out, uasset_error* error) {
    return decode_impl(format, nullptr, data, size, out, error);
}

uasset_status uasset_native_struct_decode_with_options(const uasset_native_struct_format* format,
                                                       const uasset_native_struct_options* options,
                                                       const uint8_t* data, size_t size,
                                                       uasset_native_struct** out,
                                                       uasset_error* error) {
    return decode_impl(format, options, data, size, out, error);
}

uasset_status uasset_native_struct_get_value(const uasset_native_struct* decoded,
                                             uasset_native_struct_value* out, uasset_error* error) {
    if (decoded == nullptr || out == nullptr) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Decoded handle and output are required");
    }
    uasset_native_struct_value result{};
    export_value(*decoded, result);
    *out = result;
    return UASSET_OK;
}

uasset_status encode_impl(const uasset_native_struct_format* format,
                          const uasset_native_struct_options* options,
                          const uasset_native_struct_value* value, uint8_t** out_data,
                          size_t* out_size, uasset_error* error) {
    if (format == nullptr || value == nullptr || out_data == nullptr || out_size == nullptr) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Format, value and output pointers are required");
    }
    NativeStructFormat translated{};
    const uasset_status status = translate_format(format, translated, error);
    if (status != UASSET_OK) {
        return status;
    }
    const uasset_status option_status = apply_options(options, translated, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    NativeStructValue private_value{};
    std::vector<NativeStructEntry> private_entries;
    const uasset_status translated_value =
        translate_value(value, private_value, private_entries, error);
    if (translated_value != UASSET_OK) {
        return translated_value;
    }
    if (private_value.kind != translated.kind) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Native struct value kind does not match format kind");
    }
    const libuasset::ParseLimits limits{};
    libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
        libuasset::encode_native_struct(translated, private_value, limits);
    if (!encoded) {
        return map_error(error, encoded.error());
    }
    if (!encoded->empty()) {
        std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(encoded->size()));
        if (buffer == nullptr) {
            return native_error(error, UASSET_ERROR_INTERNAL,
                                "Native struct encode allocation failed");
        }
        std::memcpy(buffer, encoded->data(), encoded->size());
        *out_data = buffer;
        *out_size = encoded->size();
    } else {
        *out_data = nullptr;
        *out_size = 0U;
    }
    return UASSET_OK;
}

uasset_status uasset_native_struct_encode(const uasset_native_struct_format* format,
                                          const uasset_native_struct_value* value,
                                          uint8_t** out_data, size_t* out_size,
                                          uasset_error* error) {
    return encode_impl(format, nullptr, value, out_data, out_size, error);
}

uasset_status uasset_native_struct_encode_with_options(const uasset_native_struct_format* format,
                                                       const uasset_native_struct_options* options,
                                                       const uasset_native_struct_value* value,
                                                       uint8_t** out_data, size_t* out_size,
                                                       uasset_error* error) {
    return encode_impl(format, options, value, out_data, out_size, error);
}

uasset_status wire_size_impl(const uasset_native_struct_format* format,
                             const uasset_native_struct_options* options,
                             const uasset_native_struct_value* value, size_t* out_size,
                             uasset_error* error) {
    if (format == nullptr || value == nullptr || out_size == nullptr) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Format, value and output size are required");
    }
    NativeStructFormat translated{};
    const uasset_status status = translate_format(format, translated, error);
    if (status != UASSET_OK) {
        return status;
    }
    const uasset_status option_status = apply_options(options, translated, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    NativeStructValue private_value{};
    std::vector<NativeStructEntry> private_entries;
    const uasset_status translated_value =
        translate_value(value, private_value, private_entries, error);
    if (translated_value != UASSET_OK) {
        return translated_value;
    }
    if (private_value.kind != translated.kind) {
        return native_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Native struct value kind does not match format kind");
    }
    const libuasset::ParseLimits limits{};
    libuasset::ValueResult<std::size_t> size =
        libuasset::native_struct_wire_size(translated, private_value, limits);
    if (!size) {
        return map_error(error, size.error());
    }
    *out_size = *size;
    return UASSET_OK;
}

uasset_status uasset_native_struct_wire_size(const uasset_native_struct_format* format,
                                             const uasset_native_struct_value* value,
                                             size_t* out_size, uasset_error* error) {
    return wire_size_impl(format, nullptr, value, out_size, error);
}

uasset_status uasset_native_struct_wire_size_with_options(
    const uasset_native_struct_format* format, const uasset_native_struct_options* options,
    const uasset_native_struct_value* value, size_t* out_size, uasset_error* error) {
    return wire_size_impl(format, options, value, out_size, error);
}

void uasset_native_struct_release(uasset_native_struct* decoded) {
    delete decoded;
}

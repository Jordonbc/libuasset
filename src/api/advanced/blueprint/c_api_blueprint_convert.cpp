// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/blueprint/c_api_blueprint_convert.h"

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace libuasset::c_api_blueprint_detail {

ValueResult<BlueprintFormat> parse_blueprint_format(const uasset_blueprint_format& format) {
    const std::uint32_t minimum_size = static_cast<std::uint32_t>(sizeof(uasset_blueprint_format));
    if (format.struct_size != 0U && format.struct_size < minimum_size) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "uasset_blueprint_format struct_size is smaller than the structure", "blueprint"));
    }
    if (format.swapped > 1U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_blueprint_format swapped must be 0 or 1",
                                          "blueprint"));
    }
    if (format.has_editor_only_data > 1U) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "uasset_blueprint_format has_editor_only_data must be 0 or 1", "blueprint"));
    }
    BlueprintFormat result;
    result.swapped = format.swapped != 0U;
    result.file_version_ue4 = format.file_version_ue4;
    result.blueprints_object_version = format.blueprints_object_version;
    result.framework_object_version = format.framework_object_version;
    result.release_object_version = format.release_object_version;
    result.ue5_main_stream_version = format.ue5_main_stream_version;
    result.ue5_release_stream_version = format.ue5_release_stream_version;
    result.has_editor_only_data = format.has_editor_only_data != 0U;
    return result;
}

void store_guid_bytes(const Guid& guid, std::uint8_t out[16]) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

std::optional<blueprint_reflected::ReflectedField> field_from_public(std::uint32_t id) noexcept {
    if (id == UASSET_BLUEPRINT_FIELD_UNKNOWN) {
        return std::nullopt;
    }
    const std::uint32_t minimum = static_cast<std::uint32_t>(UASSET_BLUEPRINT_FIELD_BLUEPRINT_GUID);
    const std::uint32_t maximum = static_cast<std::uint32_t>(UASSET_BLUEPRINT_FIELD_NODE_GUID);
    if (id < minimum || id > maximum) {
        return std::nullopt;
    }
    return static_cast<blueprint_reflected::ReflectedField>(id);
}

Guid load_guid_bytes(const std::uint8_t in[16]) {
    Guid guid{};
    std::uint32_t* words[4] = {&guid.a, &guid.b, &guid.c, &guid.d};
    for (std::size_t index = 0; index < 4U; ++index) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(in[index * 4U + byte]) << (8U * byte);
        }
        *words[index] = value;
    }
    return guid;
}

uasset_status fill_pin_type(const DecodedBlueprintPinType& source,
                            uasset_blueprint_pin_type& target, uasset_error* error) {
    target = {};
    PinTypeReleaseGuard guard(target);
    const std::string* const strings[6] = {&source.pin_category,
                                           &source.pin_category_normalized,
                                           &source.pin_sub_category,
                                           &source.terminal.category,
                                           &source.terminal.category_normalized,
                                           &source.terminal.sub_category};
    uasset_string* const outputs[6] = {&target.pin_category,
                                       &target.pin_category_normalized,
                                       &target.pin_sub_category,
                                       &target.terminal_category,
                                       &target.terminal_category_normalized,
                                       &target.terminal_sub_category};
    for (std::size_t index = 0; index < 6U; ++index) {
        const uasset_status status = copy_string(*strings[index], outputs[index], error);
        if (status != UASSET_OK) {
            return status;
        }
    }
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
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    guard.dismiss();
    return UASSET_OK;
}

} // namespace libuasset::c_api_blueprint_detail

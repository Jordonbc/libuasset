// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_variants.h>

#include <cstring>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_value_node.h"

namespace {

using libuasset::blueprint_objects::AnimGroupEntry;
using libuasset::blueprint_objects::DecodedObject;
using libuasset::blueprint_objects::DisplayNameEntry;
using libuasset::blueprint_objects::PropertyIdEntry;
using libuasset::blueprint_reflected::ReflectedTag;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::find_field_tag;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;

constexpr const char* GSection = "blueprint";

} // namespace

uasset_status uasset_blueprint_object_field_array_count(const uasset_blueprint_object* object,
                                                        uint32_t field_id, uint32_t* out_count,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_count == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_count = 0U;
            const ReflectedTag* record = find_field_tag(object->data, field_id);
            if (record == nullptr ||
                record->state != libuasset::blueprint_reflected::ReflectedTagState::decoded ||
                record->document.nodes.empty()) {
                return UASSET_OK;
            }
            const libuasset::DecodedValueNode* root =
                libuasset::blueprint_value::node_at(record->document, 0U);
            if (root == nullptr) {
                return UASSET_OK;
            }
            if (root->kind == UASSET_VALUE_ARRAY || root->kind == UASSET_VALUE_SET ||
                root->kind == UASSET_VALUE_MAP) {
                const std::vector<std::uint32_t> children =
                    libuasset::blueprint_value::child_nodes(record->document, 0U);
                *out_count = static_cast<uint32_t>(children.size());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint field array count failure");
}

uint32_t uasset_blueprint_object_anim_group_count(const uasset_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.anim_groups.size());
}

uasset_status uasset_blueprint_object_get_anim_group(const uasset_blueprint_object* object,
                                                     uint32_t index,
                                                     uasset_blueprint_anim_group* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.anim_groups.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const AnimGroupEntry& source = object->data.anim_groups[index];
            uasset_blueprint_anim_group result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_name = source.has_name ? 1U : 0U;
            result.has_color = source.has_color ? 1U : 0U;
            for (std::size_t component = 0; component < 4U; ++component) {
                result.rgba[component] = source.rgba[component];
            }
            if (source.has_name) {
                const uasset_status status =
                    copy_string(source.name_text, &result.name_text, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint animation group failure");
}

void uasset_blueprint_anim_group_release(uasset_blueprint_anim_group* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->name_text);
    std::memset(value, 0, sizeof(*value));
}

uint32_t uasset_blueprint_object_display_name_count(const uasset_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.display_names.size());
}

uasset_status uasset_blueprint_object_get_display_name(const uasset_blueprint_object* object,
                                                       uint32_t index,
                                                       uasset_blueprint_display_name_entry* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.display_names.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const DisplayNameEntry& source = object->data.display_names[index];
            uasset_blueprint_display_name_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_value = source.has_value ? 1U : 0U;
            result.has_display_text = source.has_text ? 1U : 0U;
            uasset_status status = copy_string(source.name_text, &result.name_text, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (source.has_text) {
                status = copy_string(source.display_text, &result.display_text, error);
                if (status != UASSET_OK) {
                    uasset_string_release(&result.name_text);
                    return status;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint display name failure");
}

void uasset_blueprint_display_name_entry_release(uasset_blueprint_display_name_entry* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->name_text);
    uasset_string_release(&value->display_text);
    std::memset(value, 0, sizeof(*value));
}

uint32_t uasset_blueprint_object_property_id_count(const uasset_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.property_ids.size());
}

uasset_status uasset_blueprint_object_get_property_id(const uasset_blueprint_object* object,
                                                      uint32_t index,
                                                      uasset_blueprint_property_id_entry* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.property_ids.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const PropertyIdEntry& source = object->data.property_ids[index];
            uasset_blueprint_property_id_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_guid = source.has_guid ? 1U : 0U;
            result.has_name = source.has_name ? 1U : 0U;
            if (source.has_guid) {
                store_guid_bytes(source.guid, result.guid);
            }
            if (source.has_name) {
                const uasset_status status =
                    copy_string(source.name_text, &result.name_text, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint property id failure");
}

void uasset_blueprint_property_id_entry_release(uasset_blueprint_property_id_entry* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->name_text);
    std::memset(value, 0, sizeof(*value));
}

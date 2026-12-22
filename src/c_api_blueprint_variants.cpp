#include "libuasset/libuasset_blueprint_variants.h"

#include <cstring>
#include <string>

#include "blueprint_value_node.h"
#include "c_api_blueprint_convert.h"
#include "c_api_blueprint_internal.h"
#include "c_api_tagged_internal.h"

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

lu_status lu_blueprint_object_field_array_count(const lu_blueprint_object* object,
                                                 uint32_t field_id, uint32_t* out_count,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (object == nullptr || out_count == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_count = 0U;
            const ReflectedTag* record = find_field_tag(object->data, field_id);
            if (record == nullptr || record->decode_state != LU_BLUEPRINT_TAG_DECODED ||
                record->document.nodes.empty()) {
                return LU_OK;
            }
            const libuasset::DecodedValueNode* root =
                libuasset::blueprint_value::node_at(record->document, 0U);
            if (root == nullptr) {
                return LU_OK;
            }
            if (root->kind == LU_VALUE_ARRAY || root->kind == LU_VALUE_SET ||
                root->kind == LU_VALUE_MAP) {
                const std::vector<std::uint32_t> children =
                    libuasset::blueprint_value::child_nodes(record->document, 0U);
                *out_count = static_cast<uint32_t>(children.size());
            }
            return LU_OK;
        },
        GSection, "Unexpected Blueprint field array count failure");
}

uint32_t lu_blueprint_object_anim_group_count(const lu_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.anim_groups.size());
}

lu_status lu_blueprint_object_get_anim_group(const lu_blueprint_object* object, uint32_t index,
                                             lu_blueprint_anim_group* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.anim_groups.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const AnimGroupEntry& source = object->data.anim_groups[index];
            lu_blueprint_anim_group result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_name = source.has_name ? 1U : 0U;
            result.has_color = source.has_color ? 1U : 0U;
            for (std::size_t component = 0; component < 4U; ++component) {
                result.rgba[component] = source.rgba[component];
            }
            if (source.has_name) {
                const lu_status status = copy_string(source.name_text, &result.name_text, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected Blueprint animation group failure");
}

void lu_blueprint_anim_group_release(lu_blueprint_anim_group* value) {
    if (value == nullptr) {
        return;
    }
    lu_string_release(&value->name_text);
    std::memset(value, 0, sizeof(*value));
}

uint32_t lu_blueprint_object_display_name_count(const lu_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.display_names.size());
}

lu_status lu_blueprint_object_get_display_name(const lu_blueprint_object* object, uint32_t index,
                                               lu_blueprint_display_name_entry* out,
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.display_names.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const DisplayNameEntry& source = object->data.display_names[index];
            lu_blueprint_display_name_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_value = source.has_value ? 1U : 0U;
            result.has_display_text = source.has_text ? 1U : 0U;
            lu_status status = copy_string(source.name_text, &result.name_text, error);
            if (status != LU_OK) {
                return status;
            }
            if (source.has_text) {
                status = copy_string(source.display_text, &result.display_text, error);
                if (status != LU_OK) {
                    lu_string_release(&result.name_text);
                    return status;
                }
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected Blueprint display name failure");
}

void lu_blueprint_display_name_entry_release(lu_blueprint_display_name_entry* value) {
    if (value == nullptr) {
        return;
    }
    lu_string_release(&value->name_text);
    lu_string_release(&value->display_text);
    std::memset(value, 0, sizeof(*value));
}

uint32_t lu_blueprint_object_property_id_count(const lu_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.property_ids.size());
}

lu_status lu_blueprint_object_get_property_id(const lu_blueprint_object* object, uint32_t index,
                                              lu_blueprint_property_id_entry* out,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.property_ids.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Object, index or output is invalid");
            }
            const PropertyIdEntry& source = object->data.property_ids[index];
            lu_blueprint_property_id_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = source.name.index;
            result.name.number = source.name.number;
            result.has_guid = source.has_guid ? 1U : 0U;
            result.has_name = source.has_name ? 1U : 0U;
            if (source.has_guid) {
                store_guid_bytes(source.guid, result.guid);
            }
            if (source.has_name) {
                const lu_status status = copy_string(source.name_text, &result.name_text, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected Blueprint property id failure");
}

void lu_blueprint_property_id_entry_release(lu_blueprint_property_id_entry* value) {
    if (value == nullptr) {
        return;
    }
    lu_string_release(&value->name_text);
    std::memset(value, 0, sizeof(*value));
}

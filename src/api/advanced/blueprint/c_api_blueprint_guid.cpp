// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstring>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {

using libuasset::blueprint_objects::DecodedObject;
using libuasset::blueprint_reflected::GuidMapEntry;
using libuasset::blueprint_reflected::ReflectedObject;
using libuasset::blueprint_reflected::ReflectedTag;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::load_guid_bytes;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;

constexpr const char* GSection = "blueprint";

/** Selects one GUID map vector by public map kind. */
const std::vector<GuidMapEntry>* select_guid_map(const DecodedObject& object, uint32_t map_kind) {
    switch (map_kind) {
    case UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS:
        return &object.reflected.property_guids;
    case UASSET_BLUEPRINT_GUID_MAP_COOKED_PROPERTY_GUIDS:
        return &object.reflected.cooked_property_guids;
    case UASSET_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES:
        return &object.widget_variable_guids;
    default:
        return nullptr;
    }
}

/** Returns true when two stored GUIDs are equal. */
bool guid_equal(const libuasset::Guid& left, const libuasset::Guid& right) {
    return left == right;
}

} // namespace

uint32_t uasset_blueprint_object_guid_map_count(const uasset_blueprint_object* object,
                                                uint32_t map_kind) {
    if (object == nullptr) {
        return 0U;
    }
    const std::vector<GuidMapEntry>* entries = select_guid_map(object->data, map_kind);
    if (entries == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(entries->size());
}

uasset_status uasset_blueprint_object_get_guid_map_entry(const uasset_blueprint_object* object,
                                                         uint32_t map_kind, uint32_t index,
                                                         uasset_blueprint_guid_entry* out,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const std::vector<GuidMapEntry>* entries = select_guid_map(object->data, map_kind);
            if (entries == nullptr || static_cast<std::size_t>(index) >= entries->size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "GUID map kind or entry index is invalid");
            }
            const GuidMapEntry& entry = (*entries)[index];
            uasset_blueprint_guid_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = entry.name.index;
            result.name.number = entry.name.number;
            store_guid_bytes(entry.guid, result.guid);
            const uasset_status status = copy_string(entry.name_text, &result.name_text, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint GUID map entry failure");
}

void uasset_blueprint_guid_entry_release(uasset_blueprint_guid_entry* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->name_text);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_object_find_name_by_guid(const uasset_blueprint_object* object,
                                                        uint32_t map_kind, const uint8_t guid[16],
                                                        uasset_string* out_name, uint8_t* out_found,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || guid == nullptr || out_name == nullptr ||
                out_found == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            const std::vector<GuidMapEntry>* entries = select_guid_map(object->data, map_kind);
            if (entries == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "GUID map kind is invalid");
            }
            const libuasset::Guid wanted = load_guid_bytes(guid);
            *out_found = 0U;
            for (const GuidMapEntry& entry : *entries) {
                if (guid_equal(entry.guid, wanted)) {
                    uasset_string result{};
                    const uasset_status status = copy_string(entry.name_text, &result, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    *out_name = result;
                    *out_found = 1U;
                    return UASSET_OK;
                }
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint GUID lookup failure");
}

uasset_status uasset_blueprint_object_find_guid_by_name(const uasset_blueprint_object* object,
                                                        uint32_t map_kind, const char* name_utf8,
                                                        uint8_t out_guid[16], uint8_t* out_found,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || name_utf8 == nullptr || out_guid == nullptr ||
                out_found == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            const std::vector<GuidMapEntry>* entries = select_guid_map(object->data, map_kind);
            if (entries == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "GUID map kind is invalid");
            }
            *out_found = 0U;
            for (const GuidMapEntry& entry : *entries) {
                if (entry.name_text == name_utf8) {
                    store_guid_bytes(entry.guid, out_guid);
                    *out_found = 1U;
                    return UASSET_OK;
                }
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint name lookup failure");
}

uasset_status uasset_blueprint_object_validate_property_guids(const uasset_blueprint_object* object,
                                                              uasset_blueprint_guid_validation* out,
                                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const ReflectedObject& reflected = object->data.reflected;
            const std::vector<GuidMapEntry>& map = reflected.property_guids;
            uasset_blueprint_guid_validation result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.map_entry_count = static_cast<std::uint32_t>(map.size());
            for (std::size_t left = 0; left < map.size(); ++left) {
                for (std::size_t right = left + 1U; right < map.size(); ++right) {
                    if (map[left].name_text == map[right].name_text) {
                        ++result.duplicate_map_name_count;
                    }
                    if (guid_equal(map[left].guid, map[right].guid)) {
                        ++result.duplicate_map_guid_count;
                    }
                }
            }
            for (const ReflectedTag& tag : reflected.tags) {
                if (tag.tag.has_property_guid) {
                    ++result.tag_guid_count;
                    const GuidMapEntry* mapped = nullptr;
                    for (const GuidMapEntry& entry : map) {
                        if (guid_equal(entry.guid, tag.tag.property_guid)) {
                            mapped = &entry;
                            break;
                        }
                    }
                    if (mapped == nullptr) {
                        ++result.unknown_tag_guid_count;
                    } else {
                        ++result.matched_tag_guid_count;
                        if (mapped->name_text != tag.stored_name) {
                            ++result.redirected_tag_count;
                        }
                    }
                }
                for (const GuidMapEntry& entry : map) {
                    if (entry.name_text == tag.stored_name) {
                        if (!tag.tag.has_property_guid ||
                            !guid_equal(entry.guid, tag.tag.property_guid)) {
                            ++result.name_guid_mismatch_count;
                        }
                        break;
                    }
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint PropertyGuids validation failure");
}

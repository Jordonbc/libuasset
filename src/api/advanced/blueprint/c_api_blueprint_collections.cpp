// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_value_node.h"

namespace {

using libuasset::DecodedPropertyValue;
using libuasset::DecodedValueNode;
using libuasset::ValueResult;
using libuasset::blueprint_reflected::ReflectedTag;
using libuasset::blueprint_value::child_nodes;
using libuasset::blueprint_value::node_at;
using libuasset::blueprint_value::node_to_i64;
using libuasset::blueprint_value::node_to_name;
using libuasset::blueprint_value::node_to_string;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::find_field_tag;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

/** Returns the decoded value document of a matched tag, or nullptr. */
const DecodedPropertyValue* decoded_document(const ReflectedTag* record) {
    if (record == nullptr ||
        record->state != libuasset::blueprint_reflected::ReflectedTagState::decoded ||
        record->document.nodes.empty()) {
        return nullptr;
    }
    return &record->document;
}

/** Returns true for decoded nodes convertible to owned UTF-8 text. */
bool is_text_kind(std::uint32_t kind) noexcept {
    return kind == UASSET_VALUE_FSTRING || kind == UASSET_VALUE_UTF8_STRING ||
           kind == UASSET_VALUE_ANSI_STRING || kind == UASSET_VALUE_NAME ||
           kind == UASSET_VALUE_ENUM;
}

/** Returns direct children with the requested role in wire order. */
std::vector<std::uint32_t> children_with_role(const DecodedPropertyValue& document,
                                              std::uint32_t parent_index, std::uint32_t role) {
    std::vector<std::uint32_t> children = child_nodes(document, parent_index);
    std::vector<std::uint32_t> selected;
    selected.reserve(children.size());
    for (std::uint32_t child : children) {
        const DecodedValueNode* node = node_at(document, child);
        if (node != nullptr && node->role == role) {
            selected.push_back(child);
        }
    }
    return selected;
}

/** Returns active text elements of an array or set field, or empty when unsupported. */
std::vector<std::uint32_t> active_text_entries(const DecodedPropertyValue& document,
                                               std::uint32_t root_index,
                                               std::uint32_t& out_root_kind) {
    const DecodedValueNode* root = node_at(document, root_index);
    out_root_kind = UASSET_VALUE_UNKNOWN;
    if (root == nullptr || (root->kind != UASSET_VALUE_ARRAY && root->kind != UASSET_VALUE_SET)) {
        return {};
    }
    out_root_kind = root->kind;
    const std::uint32_t role = root->kind == UASSET_VALUE_ARRAY ? UASSET_VALUE_ROLE_ELEMENT
                                                                : UASSET_VALUE_ROLE_SET_ELEMENT;
    const std::vector<std::uint32_t> entries = children_with_role(document, root_index, role);
    std::vector<std::uint32_t> selected;
    selected.reserve(entries.size());
    for (std::uint32_t entry : entries) {
        const DecodedValueNode* node = node_at(document, entry);
        if (node != nullptr && is_text_kind(node->kind)) {
            selected.push_back(entry);
        }
    }
    return selected;
}

/** Reads the key and value node indices of one map pair node. */
bool map_pair_parts(const DecodedPropertyValue& document, std::uint32_t pair_index,
                    std::uint32_t& out_key, std::uint32_t& out_value) {
    const std::vector<std::uint32_t> key_nodes =
        children_with_role(document, pair_index, UASSET_VALUE_ROLE_MAP_KEY);
    const std::vector<std::uint32_t> value_nodes =
        children_with_role(document, pair_index, UASSET_VALUE_ROLE_MAP_VALUE);
    if (key_nodes.size() != 1U || value_nodes.size() != 1U) {
        return false;
    }
    out_key = key_nodes.front();
    out_value = value_nodes.front();
    return true;
}

/** Validates one FName-key to int32-value map entry and returns its parts. */
bool valid_name_int_entry(const DecodedPropertyValue& document, std::uint32_t entry,
                          std::uint32_t& out_key, std::uint32_t& out_value) {
    if (!map_pair_parts(document, entry, out_key, out_value)) {
        return false;
    }
    const ValueResult<libuasset::NameRef> key = node_to_name(document, out_key);
    if (!key) {
        return false;
    }
    const ValueResult<std::int64_t> value = node_to_i64(document, out_value);
    return value.has_value() &&
           *value >= static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()) &&
           *value <= static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max());
}

/** Returns active validated entries of a name/int map field. */
std::vector<std::uint32_t> active_name_int_entries(const DecodedPropertyValue& document,
                                                   std::uint32_t root_index, bool& out_is_map) {
    const DecodedValueNode* root = node_at(document, root_index);
    out_is_map = root != nullptr && root->kind == UASSET_VALUE_MAP;
    if (!out_is_map) {
        return {};
    }
    const std::vector<std::uint32_t> entries =
        children_with_role(document, root_index, UASSET_VALUE_ROLE_MAP_ENTRY);
    std::vector<std::uint32_t> selected;
    selected.reserve(entries.size());
    for (std::uint32_t entry : entries) {
        std::uint32_t key = 0U;
        std::uint32_t value = 0U;
        if (valid_name_int_entry(document, entry, key, value)) {
            selected.push_back(entry);
        }
    }
    return selected;
}

} // namespace

uasset_status uasset_blueprint_object_text_collection_count(const uasset_blueprint_object* object,
                                                            uint32_t field_id, uint32_t* out_count,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_count == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_count = 0U;
            const DecodedPropertyValue* document =
                decoded_document(find_field_tag(object->data, field_id));
            if (document == nullptr) {
                return UASSET_OK;
            }
            std::uint32_t root_kind = UASSET_VALUE_UNKNOWN;
            const std::vector<std::uint32_t> entries =
                active_text_entries(*document, 0U, root_kind);
            *out_count = static_cast<std::uint32_t>(entries.size());
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint text collection count failure");
}

uasset_status
uasset_blueprint_object_get_text_collection_entry(const uasset_blueprint_object* object,
                                                  uint32_t field_id, uint32_t index,
                                                  uasset_name_ref* out_name, uint8_t* out_has_name,
                                                  uasset_string* out_text, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_name == nullptr || out_has_name == nullptr ||
                out_text == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, index and outputs are required");
            }
            const DecodedPropertyValue* document =
                decoded_document(find_field_tag(object->data, field_id));
            std::vector<std::uint32_t> entries;
            std::uint32_t root_kind = UASSET_VALUE_UNKNOWN;
            if (document != nullptr) {
                entries = active_text_entries(*document, 0U, root_kind);
            }
            if (document == nullptr || root_kind == UASSET_VALUE_UNKNOWN) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Text collection field is not present or decoded");
            }
            if (static_cast<std::size_t>(index) >= entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Text collection index is out of range");
            }
            const std::uint32_t node_index = entries[index];
            const ValueResult<std::string> text = node_to_string(*document, node_index);
            if (!text) {
                return set_error(error, text.error());
            }
            uasset_name_ref name_ref{};
            std::uint8_t has_name = 0U;
            const ValueResult<libuasset::NameRef> name = node_to_name(*document, node_index);
            if (name) {
                name_ref.index = name->index;
                name_ref.number = name->number;
                has_name = 1U;
            }
            uasset_string result{};
            const uasset_status status = copy_string(*text, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_name = name_ref;
            *out_has_name = has_name;
            *out_text = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint text collection entry failure");
}

uasset_status uasset_blueprint_object_name_int_map_count(const uasset_blueprint_object* object,
                                                         uint32_t field_id, uint32_t* out_count,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_count == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_count = 0U;
            const DecodedPropertyValue* document =
                decoded_document(find_field_tag(object->data, field_id));
            if (document == nullptr) {
                return UASSET_OK;
            }
            bool is_map = false;
            const std::vector<std::uint32_t> entries =
                active_name_int_entries(*document, 0U, is_map);
            *out_count = static_cast<std::uint32_t>(entries.size());
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint map count failure");
}

uasset_status uasset_blueprint_object_get_name_int_map_entry(const uasset_blueprint_object* object,
                                                             uint32_t field_id, uint32_t index,
                                                             uasset_name_ref* out_key,
                                                             uasset_string* out_key_text,
                                                             int32_t* out_value,
                                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_key == nullptr || out_key_text == nullptr ||
                out_value == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, index and outputs are required");
            }
            const DecodedPropertyValue* document =
                decoded_document(find_field_tag(object->data, field_id));
            bool is_map = false;
            std::vector<std::uint32_t> entries;
            if (document != nullptr) {
                entries = active_name_int_entries(*document, 0U, is_map);
            }
            if (document == nullptr || !is_map) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Name/integer map field is not present or decoded");
            }
            if (static_cast<std::size_t>(index) >= entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Map entry index is out of range");
            }
            std::uint32_t key_node = 0U;
            std::uint32_t value_node = 0U;
            if (!valid_name_int_entry(*document, entries[index], key_node, value_node)) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Map entry changed during access");
            }
            const ValueResult<libuasset::NameRef> key = node_to_name(*document, key_node);
            const ValueResult<std::string> key_text = node_to_string(*document, key_node);
            const ValueResult<std::int64_t> value = node_to_i64(*document, value_node);
            if (!key || !key_text || !value) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY, "Map entry conversion failed");
            }
            uasset_string result{};
            const uasset_status status = copy_string(*key_text, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_key = uasset_name_ref{key->index, key->number};
            *out_key_text = result;
            *out_value = static_cast<std::int32_t>(*value);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint map entry failure");
}

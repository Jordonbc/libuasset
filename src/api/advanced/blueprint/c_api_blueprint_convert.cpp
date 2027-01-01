// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/blueprint/c_api_blueprint_convert.h"

#include "api/advanced/blueprint/c_api_blueprint_pin_adapter.h"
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

std::uint32_t public_class_family(blueprint_native::ClassFamily family) {
    switch (family) {
    case blueprint_native::ClassFamily::graph:
        return UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH;
    case blueprint_native::ClassFamily::node:
        return UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE;
    default:
        return UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN;
    }
}

std::uint32_t public_payload_kind(blueprint_native::PayloadKind kind) {
    switch (kind) {
    case blueprint_native::PayloadKind::editable_pin_base:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_K2_EDITABLE_PIN_BASE;
    case blueprint_native::PayloadKind::cast_patch_to_type:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE;
    case blueprint_native::PayloadKind::dynamic_cast_node:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_K2_DYNAMIC_CAST;
    case blueprint_native::PayloadKind::bitmask_literal:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_K2_BITMASK_LITERAL;
    case blueprint_native::PayloadKind::gameplay_cue_event:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_K2_GAMEPLAY_CUE_EVENT;
    default:
        return UASSET_BLUEPRINT_NODE_PAYLOAD_NONE;
    }
}

void fill_class_fields(const blueprint_native::ClassResolution& classification,
                       std::uint32_t& family, std::uint32_t& payload_kind, std::uint8_t& exact,
                       std::uint8_t& derived, std::uint8_t& documented_native) {
    family = public_class_family(classification.family);
    payload_kind = public_payload_kind(classification.payload);
    exact = classification.exact ? 1U : 0U;
    derived =
        (!classification.exact && classification.family != blueprint_native::ClassFamily::unknown)
            ? 1U
            : 0U;
    documented_native = classification.documented_native ? 1U : 0U;
}

uasset_status fill_class_info(const blueprint_native::ClassResolution& classification,
                              uasset_blueprint_graph_node_class_info& out, uasset_error* error) {
    out = {};
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    fill_class_fields(classification, out.family, out.payload_kind, out.exact, out.derived,
                      out.documented_native);
    const uasset_status status = copy_string(classification.class_path, &out.class_path, error);
    if (status != UASSET_OK) {
        out = {};
    }
    return status;
}

void copy_pin_ref(const DecodedBlueprintPinRef& source, uasset_blueprint_pin_ref& target) {
    target = {};
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.kind = static_cast<std::uint32_t>(source.kind);
    target.owning_node = source.owning_node;
    store_guid_bytes(source.pin_id, target.pin_id);
}

void copy_text_span(const DecodedBlueprintTextSpan& source, uasset_blueprint_text_span& target) {
    target = {};
    target.offset = source.offset;
    target.size = source.size;
    target.flags = source.flags;
    target.history = source.history;
    target.present = source.present ? 1U : 0U;
}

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

    const uasset_status strings_status = c_api_detail::make_uasset_strings_stack(
        {{&source.pin_name, &target.pin_name},
         {&source.pin_tool_tip, &target.pin_tool_tip},
         {&source.default_value, &target.default_value},
         {&source.autogenerated_default_value, &target.autogenerated_default_value}},
        error);
    if (strings_status != UASSET_OK) {
        return strings_status;
    }
    const uasset_status type_status = fill_pin_type(source.pin_type, target.pin_type, error);
    if (type_status != UASSET_OK) {
        return type_status;
    }
    uasset_status status = allocate_ref_list(source.linked_to, &target.linked_to, error);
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

} // namespace libuasset::c_api_blueprint_detail

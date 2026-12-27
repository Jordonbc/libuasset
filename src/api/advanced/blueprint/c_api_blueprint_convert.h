// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>

#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_reflected.h"
#include "format/binary_types.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

namespace libuasset::c_api_blueprint_detail {

#define LIBUASSET_BLUEPRINT_FIELD_PARITY(private_name, public_name)                                \
    static_assert(static_cast<std::uint32_t>(blueprint_reflected::ReflectedField::private_name) == \
                      static_cast<std::uint32_t>(public_name),                                     \
                  "Blueprint reflected field parity: " #private_name " vs " #public_name)

LIBUASSET_BLUEPRINT_FIELD_PARITY(unknown, UASSET_BLUEPRINT_FIELD_UNKNOWN);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_guid, UASSET_BLUEPRINT_FIELD_BLUEPRINT_GUID);
LIBUASSET_BLUEPRINT_FIELD_PARITY(parent_class, UASSET_BLUEPRINT_FIELD_PARENT_CLASS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(generated_class, UASSET_BLUEPRINT_FIELD_GENERATED_CLASS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(skeleton_generated_class,
                                 UASSET_BLUEPRINT_FIELD_SKELETON_GENERATED_CLASS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_type, UASSET_BLUEPRINT_FIELD_BLUEPRINT_TYPE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_recompile_on_load, UASSET_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_system_version,
                                 UASSET_BLUEPRINT_FIELD_BLUEPRINT_SYSTEM_VERSION);
LIBUASSET_BLUEPRINT_FIELD_PARITY(simple_construction_script,
                                 UASSET_BLUEPRINT_FIELD_SIMPLE_CONSTRUCTION_SCRIPT);
LIBUASSET_BLUEPRINT_FIELD_PARITY(ubergraph_pages, UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(function_graphs, UASSET_BLUEPRINT_FIELD_FUNCTION_GRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(delegate_signature_graphs,
                                 UASSET_BLUEPRINT_FIELD_DELEGATE_SIGNATURE_GRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(macro_graphs, UASSET_BLUEPRINT_FIELD_MACRO_GRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(component_templates, UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(timelines, UASSET_BLUEPRINT_FIELD_TIMELINES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(component_class_overrides,
                                 UASSET_BLUEPRINT_FIELD_COMPONENT_CLASS_OVERRIDES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(inheritable_component_handler,
                                 UASSET_BLUEPRINT_FIELD_INHERITABLE_COMPONENT_HANDLER);
LIBUASSET_BLUEPRINT_FIELD_PARITY(new_variables, UASSET_BLUEPRINT_FIELD_NEW_VARIABLES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(generated_variables, UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(category_sorting, UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING);
LIBUASSET_BLUEPRINT_FIELD_PARITY(imported_namespaces, UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(implemented_interfaces,
                                 UASSET_BLUEPRINT_FIELD_IMPLEMENTED_INTERFACES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(last_edited_documents,
                                 UASSET_BLUEPRINT_FIELD_LAST_EDITED_DOCUMENTS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(bookmarks, UASSET_BLUEPRINT_FIELD_BOOKMARKS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(bookmark_nodes, UASSET_BLUEPRINT_FIELD_BOOKMARK_NODES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(component_template_name_index,
                                 UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX);
LIBUASSET_BLUEPRINT_FIELD_PARITY(extensions, UASSET_BLUEPRINT_FIELD_EXTENSIONS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_status, UASSET_BLUEPRINT_FIELD_BLUEPRINT_STATUS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_display_name,
                                 UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_description,
                                 UASSET_BLUEPRINT_FIELD_BLUEPRINT_DESCRIPTION);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_namespace, UASSET_BLUEPRINT_FIELD_BLUEPRINT_NAMESPACE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(blueprint_category, UASSET_BLUEPRINT_FIELD_BLUEPRINT_CATEGORY);
LIBUASSET_BLUEPRINT_FIELD_PARITY(hide_categories, UASSET_BLUEPRINT_FIELD_HIDE_CATEGORIES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_deprecate, UASSET_BLUEPRINT_FIELD_B_DEPRECATE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(should_cook_property_guids,
                                 UASSET_BLUEPRINT_FIELD_SHOULD_COOK_PROPERTY_GUIDS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(compile_mode, UASSET_BLUEPRINT_FIELD_COMPILE_MODE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_has_been_regenerated,
                                 UASSET_BLUEPRINT_FIELD_B_HAS_BEEN_REGENERATED);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_is_regenerating_on_load,
                                 UASSET_BLUEPRINT_FIELD_B_IS_REGENERATING_ON_LOAD);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_being_compiled, UASSET_BLUEPRINT_FIELD_B_BEING_COMPILED);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_queued_for_compilation,
                                 UASSET_BLUEPRINT_FIELD_B_QUEUED_FOR_COMPILATION);
LIBUASSET_BLUEPRINT_FIELD_PARITY(intermediate_generated_graphs,
                                 UASSET_BLUEPRINT_FIELD_INTERMEDIATE_GENERATED_GRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(event_graphs, UASSET_BLUEPRINT_FIELD_EVENT_GRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(private_cached_macro_info,
                                 UASSET_BLUEPRINT_FIELD_PRIVATE_CACHED_MACRO_INFO);
LIBUASSET_BLUEPRINT_FIELD_PARITY(old_to_new_component_template_names,
                                 UASSET_BLUEPRINT_FIELD_OLD_TO_NEW_COMPONENT_TEMPLATE_NAMES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(property_guids, UASSET_BLUEPRINT_FIELD_PROPERTY_GUIDS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(cooked_property_guids,
                                 UASSET_BLUEPRINT_FIELD_COOKED_PROPERTY_GUIDS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(num_replicated_properties,
                                 UASSET_BLUEPRINT_FIELD_NUM_REPLICATED_PROPERTIES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_has_cooked_component_instancing_data,
                                 UASSET_BLUEPRINT_FIELD_B_HAS_COOKED_COMPONENT_INSTANCING_DATA);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_supports_dynamic_instanced_reference,
                                 UASSET_BLUEPRINT_FIELD_B_SUPPORTS_DYNAMIC_INSTANCED_REFERENCE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_is_sparse_class_data_serializable,
                                 UASSET_BLUEPRINT_FIELD_B_IS_SPARSE_CLASS_DATA_SERIALIZABLE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_is_internal_class, UASSET_BLUEPRINT_FIELD_B_IS_INTERNAL_CLASS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(
    b_is_native_property_init_fast_path_disabled,
    UASSET_BLUEPRINT_FIELD_B_IS_NATIVE_PROPERTY_INIT_FAST_PATH_DISABLED);
LIBUASSET_BLUEPRINT_FIELD_PARITY(dynamic_binding_objects,
                                 UASSET_BLUEPRINT_FIELD_DYNAMIC_BINDING_OBJECTS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(field_notifies, UASSET_BLUEPRINT_FIELD_FIELD_NOTIFIES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(uber_graph_function, UASSET_BLUEPRINT_FIELD_UBER_GRAPH_FUNCTION);
LIBUASSET_BLUEPRINT_FIELD_PARITY(fast_call_pairs_deprecated,
                                 UASSET_BLUEPRINT_FIELD_FAST_CALL_PAIRS_DEPRECATED);
LIBUASSET_BLUEPRINT_FIELD_PARITY(overriden_archetype_for_cdo,
                                 UASSET_BLUEPRINT_FIELD_OVERRIDEN_ARCHETYPE_FOR_CDO);
LIBUASSET_BLUEPRINT_FIELD_PARITY(called_functions, UASSET_BLUEPRINT_FIELD_CALLED_FUNCTIONS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(cooked_component_instancing_data,
                                 UASSET_BLUEPRINT_FIELD_COOKED_COMPONENT_INSTANCING_DATA);
LIBUASSET_BLUEPRINT_FIELD_PARITY(target_skeleton, UASSET_BLUEPRINT_FIELD_TARGET_SKELETON);
LIBUASSET_BLUEPRINT_FIELD_PARITY(groups, UASSET_BLUEPRINT_FIELD_GROUPS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_is_template, UASSET_BLUEPRINT_FIELD_B_IS_TEMPLATE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_use_multithreaded_animation_update,
                                 UASSET_BLUEPRINT_FIELD_B_USE_MULTITHREADED_ANIMATION_UPDATE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_warn_about_blueprint_usage,
                                 UASSET_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(
    b_enable_linked_anim_layer_instance_sharing,
    UASSET_BLUEPRINT_FIELD_B_ENABLE_LINKED_ANIM_LAYER_INSTANCE_SHARING);
LIBUASSET_BLUEPRINT_FIELD_PARITY(bindings, UASSET_BLUEPRINT_FIELD_BINDINGS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(animations, UASSET_BLUEPRINT_FIELD_ANIMATIONS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(widget_variable_name_to_guid_map,
                                 UASSET_BLUEPRINT_FIELD_WIDGET_VARIABLE_NAME_TO_GUID_MAP);
LIBUASSET_BLUEPRINT_FIELD_PARITY(palette_category, UASSET_BLUEPRINT_FIELD_PALETTE_CATEGORY);
LIBUASSET_BLUEPRINT_FIELD_PARITY(
    b_can_call_initialized_without_player_context,
    UASSET_BLUEPRINT_FIELD_B_CAN_CALL_INITIALIZED_WITHOUT_PLAYER_CONTEXT);
LIBUASSET_BLUEPRINT_FIELD_PARITY(widget_tree, UASSET_BLUEPRINT_FIELD_WIDGET_TREE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(widget_generated_class,
                                 UASSET_BLUEPRINT_FIELD_WIDGET_GENERATED_CLASS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(display_name_map, UASSET_BLUEPRINT_FIELD_DISPLAY_NAME_MAP);
LIBUASSET_BLUEPRINT_FIELD_PARITY(user_struct_guid, UASSET_BLUEPRINT_FIELD_USER_STRUCT_GUID);
LIBUASSET_BLUEPRINT_FIELD_PARITY(user_struct_status, UASSET_BLUEPRINT_FIELD_USER_STRUCT_STATUS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(property_ids, UASSET_BLUEPRINT_FIELD_PROPERTY_IDS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(editor_data, UASSET_BLUEPRINT_FIELD_EDITOR_DATA);
LIBUASSET_BLUEPRINT_FIELD_PARITY(user_struct_data, UASSET_BLUEPRINT_FIELD_USER_STRUCT_DATA);
LIBUASSET_BLUEPRINT_FIELD_PARITY(schema, UASSET_BLUEPRINT_FIELD_SCHEMA);
LIBUASSET_BLUEPRINT_FIELD_PARITY(nodes, UASSET_BLUEPRINT_FIELD_NODES);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_editable, UASSET_BLUEPRINT_FIELD_B_EDITABLE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_allow_deletion, UASSET_BLUEPRINT_FIELD_B_ALLOW_DELETION);
LIBUASSET_BLUEPRINT_FIELD_PARITY(b_allow_renaming, UASSET_BLUEPRINT_FIELD_B_ALLOW_RENAMING);
LIBUASSET_BLUEPRINT_FIELD_PARITY(subgraphs, UASSET_BLUEPRINT_FIELD_SUBGRAPHS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(graph_guid, UASSET_BLUEPRINT_FIELD_GRAPH_GUID);
LIBUASSET_BLUEPRINT_FIELD_PARITY(interface_guid, UASSET_BLUEPRINT_FIELD_INTERFACE_GUID);
LIBUASSET_BLUEPRINT_FIELD_PARITY(deprecated_pins, UASSET_BLUEPRINT_FIELD_DEPRECATED_PINS);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_pos_x, UASSET_BLUEPRINT_FIELD_NODE_POS_X);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_pos_y, UASSET_BLUEPRINT_FIELD_NODE_POS_Y);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_width, UASSET_BLUEPRINT_FIELD_NODE_WIDTH);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_height, UASSET_BLUEPRINT_FIELD_NODE_HEIGHT);
LIBUASSET_BLUEPRINT_FIELD_PARITY(advanced_pin_display, UASSET_BLUEPRINT_FIELD_ADVANCED_PIN_DISPLAY);
LIBUASSET_BLUEPRINT_FIELD_PARITY(enabled_state, UASSET_BLUEPRINT_FIELD_ENABLED_STATE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_comment, UASSET_BLUEPRINT_FIELD_NODE_COMMENT);
LIBUASSET_BLUEPRINT_FIELD_PARITY(error_type, UASSET_BLUEPRINT_FIELD_ERROR_TYPE);
LIBUASSET_BLUEPRINT_FIELD_PARITY(error_msg, UASSET_BLUEPRINT_FIELD_ERROR_MSG);
LIBUASSET_BLUEPRINT_FIELD_PARITY(node_guid, UASSET_BLUEPRINT_FIELD_NODE_GUID);

#undef LIBUASSET_BLUEPRINT_FIELD_PARITY

#define LIBUASSET_BLUEPRINT_KIND_PARITY(private_name, public_name)                                 \
    static_assert(blueprint_reflected::object_kind::private_name ==                                \
                      static_cast<std::uint32_t>(public_name),                                     \
                  "Blueprint reflected object kind parity: " #private_name " vs " #public_name)

LIBUASSET_BLUEPRINT_KIND_PARITY(unknown, UASSET_BLUEPRINT_OBJECT_UNKNOWN);
LIBUASSET_BLUEPRINT_KIND_PARITY(blueprint, UASSET_BLUEPRINT_OBJECT_BLUEPRINT);
LIBUASSET_BLUEPRINT_KIND_PARITY(blueprint_core, UASSET_BLUEPRINT_OBJECT_BLUEPRINT_CORE);
LIBUASSET_BLUEPRINT_KIND_PARITY(blueprint_generated_class,
                                UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS);
LIBUASSET_BLUEPRINT_KIND_PARITY(anim_blueprint, UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT);
LIBUASSET_BLUEPRINT_KIND_PARITY(widget_blueprint, UASSET_BLUEPRINT_OBJECT_WIDGET_BLUEPRINT);
LIBUASSET_BLUEPRINT_KIND_PARITY(interface_blueprint, UASSET_BLUEPRINT_OBJECT_INTERFACE_BLUEPRINT);
LIBUASSET_BLUEPRINT_KIND_PARITY(function_library, UASSET_BLUEPRINT_OBJECT_FUNCTION_LIBRARY);
LIBUASSET_BLUEPRINT_KIND_PARITY(user_defined_enum, UASSET_BLUEPRINT_OBJECT_USER_DEFINED_ENUM);
LIBUASSET_BLUEPRINT_KIND_PARITY(user_defined_struct, UASSET_BLUEPRINT_OBJECT_USER_DEFINED_STRUCT);
LIBUASSET_BLUEPRINT_KIND_PARITY(extension, UASSET_BLUEPRINT_OBJECT_EXTENSION);
LIBUASSET_BLUEPRINT_KIND_PARITY(ed_graph, UASSET_BLUEPRINT_OBJECT_ED_GRAPH);
LIBUASSET_BLUEPRINT_KIND_PARITY(ed_graph_node, UASSET_BLUEPRINT_OBJECT_ED_GRAPH_NODE);
LIBUASSET_BLUEPRINT_KIND_PARITY(anim_bp_generated_class,
                                UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS);
LIBUASSET_BLUEPRINT_KIND_PARITY(widget_bp_generated_class,
                                UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS);

#undef LIBUASSET_BLUEPRINT_KIND_PARITY

static_assert(static_cast<std::uint32_t>(BlueprintPinRefKind::null_reference) ==
                  static_cast<std::uint32_t>(UASSET_BLUEPRINT_PIN_REF_NULL),
              "Blueprint pin reference kind parity: null_reference");
static_assert(static_cast<std::uint32_t>(BlueprintPinRefKind::record) ==
                  static_cast<std::uint32_t>(UASSET_BLUEPRINT_PIN_REF_RECORD),
              "Blueprint pin reference kind parity: record");

static_assert(static_cast<std::uint32_t>(blueprint_reflected::ReflectedTagState::decoded) ==
                  static_cast<std::uint32_t>(UASSET_BLUEPRINT_TAG_DECODED),
              "Blueprint reflected tag state parity: decoded");
static_assert(
    static_cast<std::uint32_t>(blueprint_reflected::ReflectedTagState::opaque_unsupported) ==
        static_cast<std::uint32_t>(UASSET_BLUEPRINT_TAG_OPAQUE_UNSUPPORTED),
    "Blueprint reflected tag state parity: opaque_unsupported");
static_assert(static_cast<std::uint32_t>(blueprint_reflected::ReflectedTagState::custom) ==
                  static_cast<std::uint32_t>(UASSET_BLUEPRINT_TAG_CUSTOM),
              "Blueprint reflected tag state parity: custom");
static_assert(static_cast<std::uint32_t>(blueprint_reflected::ReflectedTagState::skipped) ==
                  static_cast<std::uint32_t>(UASSET_BLUEPRINT_TAG_SKIPPED),
              "Blueprint reflected tag state parity: skipped");

/** Validates and converts the public Blueprint format into the private decoder model. */
inline ValueResult<BlueprintFormat> parse_blueprint_format(const uasset_blueprint_format& format) {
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

/** Stores FGuid words in little-endian bytes per word. */
inline void store_guid_bytes(const Guid& guid, std::uint8_t out[16]) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

/** Maps a public field identity to the private reflected field, or nullopt when unmatched. */
inline std::optional<blueprint_reflected::ReflectedField>
field_from_public(std::uint32_t id) noexcept {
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

/** Maps a private reflected field back to the public field identity. */
inline std::uint32_t field_to_public(blueprint_reflected::ReflectedField field) noexcept {
    return static_cast<std::uint32_t>(field);
}

/** Maps the private reflected tag decode state to the public decode state. */
inline std::uint32_t tag_state_to_public(blueprint_reflected::ReflectedTagState state) noexcept {
    return static_cast<std::uint32_t>(state);
}

/** Reads FGuid words from little-endian bytes per word. */
inline Guid load_guid_bytes(const std::uint8_t in[16]) {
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

/** Allocates a public uasset_string copy of a std::string. */
inline uasset_status copy_string(const std::string& source, uasset_string* target,
                                 uasset_error* error) {
    return c_api_detail::make_uasset_string(source, target, error);
}

/** Releases an owned public string unless ownership was transferred. */
class UassetStringReleaseGuard {
  public:
    explicit UassetStringReleaseGuard(uasset_string& value) noexcept : value_(value) {}
    UassetStringReleaseGuard(const UassetStringReleaseGuard&) = delete;
    UassetStringReleaseGuard& operator=(const UassetStringReleaseGuard&) = delete;

    /** Releases the guarded string when still armed. */
    ~UassetStringReleaseGuard() {
        if (armed_) {
            uasset_string_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded string. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    uasset_string& value_;
    bool armed_ = true;
};

/** Releases a partially populated public pin type unless dismissed. */
class PinTypeReleaseGuard {
  public:
    explicit PinTypeReleaseGuard(uasset_blueprint_pin_type& value) noexcept : value_(value) {}
    PinTypeReleaseGuard(const PinTypeReleaseGuard&) = delete;
    PinTypeReleaseGuard& operator=(const PinTypeReleaseGuard&) = delete;

    /** Releases the guarded pin type when still armed. */
    ~PinTypeReleaseGuard() {
        if (armed_) {
            uasset_blueprint_pin_type_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded pin type. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    uasset_blueprint_pin_type& value_;
    bool armed_ = true;
};

/** Releases a partially populated public pin unless dismissed. */
class PinReleaseGuard {
  public:
    explicit PinReleaseGuard(uasset_blueprint_pin& value) noexcept : value_(value) {}
    PinReleaseGuard(const PinReleaseGuard&) = delete;
    PinReleaseGuard& operator=(const PinReleaseGuard&) = delete;

    /** Releases the guarded pin when still armed. */
    ~PinReleaseGuard() {
        if (armed_) {
            uasset_blueprint_pin_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded pin. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    uasset_blueprint_pin& value_;
    bool armed_ = true;
};

/** Releases a decoded Blueprint graph handle. */
struct GraphDeleter {
    void operator()(uasset_blueprint_graph* value) const noexcept {
        uasset_blueprint_graph_release(value);
    }
};

/** Releases an owned Blueprint pin list. */
struct PinListDeleter {
    void operator()(uasset_blueprint_pin_list* value) const noexcept {
        uasset_blueprint_pin_list_release(value);
    }
};

/** Releases a decoded Blueprint object handle. */
struct ObjectDeleter {
    void operator()(uasset_blueprint_object* value) const noexcept {
        uasset_blueprint_object_release(value);
    }
};

/** Releases a decoded Blueprint variable handle. */
struct VariableDeleter {
    void operator()(uasset_blueprint_variable* value) const noexcept {
        uasset_blueprint_variable_release(value);
    }
};

/** Releases a partially populated GUID map entry. */
class GuidEntryGuard {
  public:
    explicit GuidEntryGuard(uasset_blueprint_guid_entry& value) noexcept : value_(value) {}
    GuidEntryGuard(const GuidEntryGuard&) = delete;
    GuidEntryGuard& operator=(const GuidEntryGuard&) = delete;

    /** Releases the wrapped entry. */
    ~GuidEntryGuard() {
        uasset_blueprint_guid_entry_release(&value_);
    }

  private:
    uasset_blueprint_guid_entry& value_;
};

/** Releases a partially populated reflected tag record. */
class TagInfoGuard {
  public:
    explicit TagInfoGuard(uasset_blueprint_tag_info& value) noexcept : value_(value) {}
    TagInfoGuard(const TagInfoGuard&) = delete;
    TagInfoGuard& operator=(const TagInfoGuard&) = delete;

    /** Releases the wrapped tag record. */
    ~TagInfoGuard() {
        uasset_blueprint_tag_info_release(&value_);
    }

  private:
    uasset_blueprint_tag_info& value_;
};

/** Allocates strings in a public pin type and copies scalars. */
inline uasset_status fill_pin_type(const DecodedBlueprintPinType& source,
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

/** Reports an error with the blueprint section. */
inline uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return c_api_detail::tagged_error(error, code, message, "blueprint");
}

} // namespace libuasset::c_api_blueprint_detail

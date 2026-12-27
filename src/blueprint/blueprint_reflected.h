// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace libuasset::blueprint_reflected {

/** Semantic identity of a reflected Blueprint-family field shared by objects and graphs. */
enum class ReflectedField : std::uint8_t {
    unknown = 0,
    blueprint_guid,
    parent_class,
    generated_class,
    skeleton_generated_class,
    blueprint_type,
    b_recompile_on_load,
    blueprint_system_version,
    simple_construction_script,
    ubergraph_pages,
    function_graphs,
    delegate_signature_graphs,
    macro_graphs,
    component_templates,
    timelines,
    component_class_overrides,
    inheritable_component_handler,
    new_variables,
    generated_variables,
    category_sorting,
    imported_namespaces,
    implemented_interfaces,
    last_edited_documents,
    bookmarks,
    bookmark_nodes,
    component_template_name_index,
    extensions,
    blueprint_status,
    blueprint_display_name,
    blueprint_description,
    blueprint_namespace,
    blueprint_category,
    hide_categories,
    b_deprecate,
    should_cook_property_guids,
    compile_mode,
    b_has_been_regenerated,
    b_is_regenerating_on_load,
    b_being_compiled,
    b_queued_for_compilation,
    intermediate_generated_graphs,
    event_graphs,
    private_cached_macro_info,
    old_to_new_component_template_names,
    property_guids,
    cooked_property_guids,
    num_replicated_properties,
    b_has_cooked_component_instancing_data,
    b_supports_dynamic_instanced_reference,
    b_is_sparse_class_data_serializable,
    b_is_internal_class,
    b_is_native_property_init_fast_path_disabled,
    dynamic_binding_objects,
    field_notifies,
    uber_graph_function,
    fast_call_pairs_deprecated,
    overriden_archetype_for_cdo,
    called_functions,
    cooked_component_instancing_data,
    target_skeleton,
    groups,
    b_is_template,
    b_use_multithreaded_animation_update,
    b_warn_about_blueprint_usage,
    b_enable_linked_anim_layer_instance_sharing,
    bindings,
    animations,
    widget_variable_name_to_guid_map,
    palette_category,
    b_can_call_initialized_without_player_context,
    widget_tree,
    widget_generated_class,
    display_name_map,
    user_struct_guid,
    user_struct_status,
    property_ids,
    editor_data,
    user_struct_data,
    schema,
    nodes,
    b_editable,
    b_allow_deletion,
    b_allow_renaming,
    subgraphs,
    graph_guid,
    interface_guid,
    deprecated_pins,
    node_pos_x,
    node_pos_y,
    node_width,
    node_height,
    advanced_pin_display,
    enabled_state,
    node_comment,
    error_type,
    error_msg,
    node_guid
};

/** Private object-kind numeric values; public ABI parity is tested at the adapter. */
namespace object_kind {
constexpr std::uint32_t unknown = 0U;
constexpr std::uint32_t blueprint = 1U;
constexpr std::uint32_t blueprint_core = 2U;
constexpr std::uint32_t blueprint_generated_class = 3U;
constexpr std::uint32_t anim_blueprint = 4U;
constexpr std::uint32_t widget_blueprint = 5U;
constexpr std::uint32_t interface_blueprint = 6U;
constexpr std::uint32_t function_library = 7U;
constexpr std::uint32_t user_defined_enum = 8U;
constexpr std::uint32_t user_defined_struct = 9U;
constexpr std::uint32_t extension = 10U;
constexpr std::uint32_t ed_graph = 11U;
constexpr std::uint32_t ed_graph_node = 12U;
constexpr std::uint32_t anim_bp_generated_class = 13U;
constexpr std::uint32_t widget_bp_generated_class = 14U;
} // namespace object_kind

/** Semantic decode state of a reflected tag value. */
enum class ReflectedTagState : std::uint8_t {
    /** Generic property-value snapshot decoded the tag value. */
    decoded = 0,
    /** Value was bounded but unsupported by the generic decoder; bytes preserved. */
    opaque_unsupported = 1,
    /** Value was decoded by a Blueprint-specific custom decoder. */
    custom = 2,
    /** Tag was recognized but skipped by a caller-supplied version/gate context. */
    skipped = 3
};

/** One decoded Name -> FGuid map entry. */
struct GuidMapEntry {
    /** Stored Name key reference. */
    NameRef name{};
    /** Resolved key text. */
    std::string name_text;
    /** Stored GUID value. */
    Guid guid{};
};

/** One reflected tag plus optional decoded value document. */
struct ReflectedTag {
    /** Parsed tag metadata and exact wire offsets. */
    TaggedPropertyTag tag;
    /** Resolved stored property name text. */
    std::string stored_name;
    /** Effective name after PropertyGuids redirect resolution. */
    std::string effective_name;
    /** Resolved root type name text. */
    std::string root_type_name;
    /** Rendered complete type tree text. */
    std::string type_tree_text;
    /** Resolved GUID-mapped property name when present. */
    std::string guid_mapped_name;
    /** Matched Blueprint field identity. */
    ReflectedField field = ReflectedField::unknown;
    /** Semantic decode state of the tag value. */
    ReflectedTagState state = ReflectedTagState::decoded;
    /** Nonzero when a GUID map entry matched this tag's PropertyGuid. */
    bool has_guid_mapped_name = false;
    /** Nonzero when the GUID-mapped name differs from the stored name. */
    bool guid_redirected = false;
    /** Nonzero when the tag carried value bytes. */
    bool has_value_bytes = false;
    /** Nonzero when SkipSerialize was set. */
    bool skipped_serialize = false;
    /** Nonzero for modern complete-type tags. */
    bool modern = false;
    /** Decoded generic value document when state is decoded/custom. */
    DecodedPropertyValue document;
};

/** Private reflected frame projection shared by Blueprint and graph objects. */
struct ReflectedFrame {
    /** Tagged stream offset relative to the export payload. */
    std::uint64_t stream_offset = 0U;
    /** Tagged stream length including the None terminator. */
    std::uint64_t stream_length = 0U;
    /** Offset after the lazy GUID marker or CDO tagged stream. */
    std::uint64_t native_tail_offset = 0U;
    /** Lazy GUID words in native word order. */
    std::uint32_t lazy_guid_words[4] = {0U, 0U, 0U, 0U};
    /** Nonzero when this export is a class default object body. */
    bool is_class_default_object = false;
    /** Nonzero when the lazy GUID marker was present. */
    bool has_lazy_guid_marker = false;
    /** Nonzero when the lazy GUID annotation carried a GUID. */
    bool has_lazy_guid = false;
    /** Nonzero for root class streams. */
    bool class_stream = false;
};

/** Parsed reflected frame shared by Blueprint objects and graph objects. */
struct ReflectedObject {
    /** Private frame metadata for this reflected object. */
    ReflectedFrame frame{};
    /** Export table index. */
    std::uint32_t export_index = 0U;
    /** Caller-assigned classification. */
    std::uint32_t kind = 0U;
    /** Resolved export class path. */
    std::string class_path;
    /** Reflected tags in wire order (excluding None). */
    std::vector<ReflectedTag> tags;
    /** Authoritative PropertyGuids map entries. */
    std::vector<GuidMapEntry> property_guids;
    /** CookedPropertyGuids map entries. */
    std::vector<GuidMapEntry> cooked_property_guids;
    /** Exact tagged stream bytes. */
    std::vector<std::uint8_t> stream_bytes;
    /** Trailing bytes after the decoded frame. */
    std::vector<std::uint8_t> trailing_bytes;
};

/**
 * Parses one export's reflected frame into tags and decoded values.
 *
 * The caller supplies the export class path, kind and the private frame
 * derived from the authoritative export property discovery. Unknown tags and
 * unsupported values are retained with exact bytes; malformed known values fail.
 */
ValueResult<ReflectedObject> parse_reflected_object(const Package& package,
                                                    std::uint32_t export_index,
                                                    const ReflectedFrame& frame, std::uint32_t kind,
                                                    std::string class_path);

/** Finds the first tag matching a Blueprint field identity. */
const ReflectedTag* find_tag(const ReflectedObject& object, ReflectedField field);

/** Mutable first-tag-overload used internally by specialized decoders. */
ReflectedTag* find_tag_mutable(ReflectedObject& object, ReflectedField field);

/** Extracts a Name -> FGuid map document into entries. */
Status extract_guid_map(const DecodedPropertyValue& document,
                        std::vector<GuidMapEntry>& out_entries);

/** Classifies one export class path into a Blueprint-family object kind. */
std::uint32_t classify_object_path(const Package& package, std::int32_t class_index);

} // namespace libuasset::blueprint_reflected

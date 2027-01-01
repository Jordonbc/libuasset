// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_OBJECTS_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_OBJECTS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Blueprint-family object kinds classified from the export ClassIndex object
 * path. Interface and function-library blueprints are inferred from a
 * Blueprint ParentClass reference to UInterface/BlueprintFunctionLibrary.
 */
typedef enum uasset_blueprint_object_kind {
    /** Class path is not a supported Blueprint-family object. */
    UASSET_BLUEPRINT_OBJECT_UNKNOWN = 0,
    /** UBlueprint export. */
    UASSET_BLUEPRINT_OBJECT_BLUEPRINT = 1,
    /** UBlueprintCore export. */
    UASSET_BLUEPRINT_OBJECT_BLUEPRINT_CORE = 2,
    /** UBlueprintGeneratedClass export object. */
    UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS = 3,
    /** UAnimBlueprint export. */
    UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT = 4,
    /** UWidgetBlueprint export. */
    UASSET_BLUEPRINT_OBJECT_WIDGET_BLUEPRINT = 5,
    /** UBlueprint with UInterface parent class (inferred). */
    UASSET_BLUEPRINT_OBJECT_INTERFACE_BLUEPRINT = 6,
    /** UBlueprint with BlueprintFunctionLibrary parent class (inferred). */
    UASSET_BLUEPRINT_OBJECT_FUNCTION_LIBRARY = 7,
    /** UUserDefinedEnum export. */
    UASSET_BLUEPRINT_OBJECT_USER_DEFINED_ENUM = 8,
    /** UUserDefinedStruct export. */
    UASSET_BLUEPRINT_OBJECT_USER_DEFINED_STRUCT = 9,
    /** UBlueprintExtension export/subclass. */
    UASSET_BLUEPRINT_OBJECT_EXTENSION = 10,
    /** UEdGraph export. */
    UASSET_BLUEPRINT_OBJECT_ED_GRAPH = 11,
    /** UEdGraphNode export. */
    UASSET_BLUEPRINT_OBJECT_ED_GRAPH_NODE = 12,
    /** UAnimBlueprintGeneratedClass export (BGC-derived generation layout). */
    UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS = 13,
    /** UWidgetBlueprintGeneratedClass export (BGC-derived generation layout). */
    UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS = 14
} uasset_blueprint_object_kind;

/**
 * Identity role of a reflected tag matched by effective property name, type
 * tree family, optional authoritative PropertyGuids redirect and ArrayIndex.
 */
typedef enum uasset_blueprint_field_id {
    UASSET_BLUEPRINT_FIELD_UNKNOWN = 0,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_GUID,
    UASSET_BLUEPRINT_FIELD_PARENT_CLASS,
    UASSET_BLUEPRINT_FIELD_GENERATED_CLASS,
    UASSET_BLUEPRINT_FIELD_SKELETON_GENERATED_CLASS,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_TYPE,
    UASSET_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_SYSTEM_VERSION,
    UASSET_BLUEPRINT_FIELD_SIMPLE_CONSTRUCTION_SCRIPT,
    UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES,
    UASSET_BLUEPRINT_FIELD_FUNCTION_GRAPHS,
    UASSET_BLUEPRINT_FIELD_DELEGATE_SIGNATURE_GRAPHS,
    UASSET_BLUEPRINT_FIELD_MACRO_GRAPHS,
    UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATES,
    UASSET_BLUEPRINT_FIELD_TIMELINES,
    UASSET_BLUEPRINT_FIELD_COMPONENT_CLASS_OVERRIDES,
    UASSET_BLUEPRINT_FIELD_INHERITABLE_COMPONENT_HANDLER,
    UASSET_BLUEPRINT_FIELD_NEW_VARIABLES,
    UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES,
    UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING,
    UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES,
    UASSET_BLUEPRINT_FIELD_IMPLEMENTED_INTERFACES,
    UASSET_BLUEPRINT_FIELD_LAST_EDITED_DOCUMENTS,
    UASSET_BLUEPRINT_FIELD_BOOKMARKS,
    UASSET_BLUEPRINT_FIELD_BOOKMARK_NODES,
    UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX,
    UASSET_BLUEPRINT_FIELD_EXTENSIONS,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_STATUS,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_DESCRIPTION,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_NAMESPACE,
    UASSET_BLUEPRINT_FIELD_BLUEPRINT_CATEGORY,
    UASSET_BLUEPRINT_FIELD_HIDE_CATEGORIES,
    UASSET_BLUEPRINT_FIELD_B_DEPRECATE,
    UASSET_BLUEPRINT_FIELD_SHOULD_COOK_PROPERTY_GUIDS,
    UASSET_BLUEPRINT_FIELD_COMPILE_MODE,
    UASSET_BLUEPRINT_FIELD_B_HAS_BEEN_REGENERATED,
    UASSET_BLUEPRINT_FIELD_B_IS_REGENERATING_ON_LOAD,
    UASSET_BLUEPRINT_FIELD_B_BEING_COMPILED,
    UASSET_BLUEPRINT_FIELD_B_QUEUED_FOR_COMPILATION,
    UASSET_BLUEPRINT_FIELD_INTERMEDIATE_GENERATED_GRAPHS,
    UASSET_BLUEPRINT_FIELD_EVENT_GRAPHS,
    UASSET_BLUEPRINT_FIELD_PRIVATE_CACHED_MACRO_INFO,
    UASSET_BLUEPRINT_FIELD_OLD_TO_NEW_COMPONENT_TEMPLATE_NAMES,
    UASSET_BLUEPRINT_FIELD_PROPERTY_GUIDS,
    UASSET_BLUEPRINT_FIELD_COOKED_PROPERTY_GUIDS,
    UASSET_BLUEPRINT_FIELD_NUM_REPLICATED_PROPERTIES,
    UASSET_BLUEPRINT_FIELD_B_HAS_COOKED_COMPONENT_INSTANCING_DATA,
    UASSET_BLUEPRINT_FIELD_B_SUPPORTS_DYNAMIC_INSTANCED_REFERENCE,
    UASSET_BLUEPRINT_FIELD_B_IS_SPARSE_CLASS_DATA_SERIALIZABLE,
    UASSET_BLUEPRINT_FIELD_B_IS_INTERNAL_CLASS,
    UASSET_BLUEPRINT_FIELD_B_IS_NATIVE_PROPERTY_INIT_FAST_PATH_DISABLED,
    UASSET_BLUEPRINT_FIELD_DYNAMIC_BINDING_OBJECTS,
    UASSET_BLUEPRINT_FIELD_FIELD_NOTIFIES,
    UASSET_BLUEPRINT_FIELD_UBER_GRAPH_FUNCTION,
    UASSET_BLUEPRINT_FIELD_FAST_CALL_PAIRS_DEPRECATED,
    UASSET_BLUEPRINT_FIELD_OVERRIDEN_ARCHETYPE_FOR_CDO,
    UASSET_BLUEPRINT_FIELD_CALLED_FUNCTIONS,
    UASSET_BLUEPRINT_FIELD_COOKED_COMPONENT_INSTANCING_DATA,
    UASSET_BLUEPRINT_FIELD_TARGET_SKELETON,
    UASSET_BLUEPRINT_FIELD_GROUPS,
    UASSET_BLUEPRINT_FIELD_B_IS_TEMPLATE,
    UASSET_BLUEPRINT_FIELD_B_USE_MULTITHREADED_ANIMATION_UPDATE,
    UASSET_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
    UASSET_BLUEPRINT_FIELD_B_ENABLE_LINKED_ANIM_LAYER_INSTANCE_SHARING,
    UASSET_BLUEPRINT_FIELD_BINDINGS,
    UASSET_BLUEPRINT_FIELD_ANIMATIONS,
    UASSET_BLUEPRINT_FIELD_WIDGET_VARIABLE_NAME_TO_GUID_MAP,
    UASSET_BLUEPRINT_FIELD_PALETTE_CATEGORY,
    UASSET_BLUEPRINT_FIELD_B_CAN_CALL_INITIALIZED_WITHOUT_PLAYER_CONTEXT,
    UASSET_BLUEPRINT_FIELD_WIDGET_TREE,
    UASSET_BLUEPRINT_FIELD_WIDGET_GENERATED_CLASS,
    UASSET_BLUEPRINT_FIELD_DISPLAY_NAME_MAP,
    UASSET_BLUEPRINT_FIELD_USER_STRUCT_GUID,
    UASSET_BLUEPRINT_FIELD_USER_STRUCT_STATUS,
    UASSET_BLUEPRINT_FIELD_PROPERTY_IDS,
    UASSET_BLUEPRINT_FIELD_EDITOR_DATA,
    UASSET_BLUEPRINT_FIELD_USER_STRUCT_DATA,
    UASSET_BLUEPRINT_FIELD_SCHEMA,
    UASSET_BLUEPRINT_FIELD_NODES,
    UASSET_BLUEPRINT_FIELD_B_EDITABLE,
    UASSET_BLUEPRINT_FIELD_B_ALLOW_DELETION,
    UASSET_BLUEPRINT_FIELD_B_ALLOW_RENAMING,
    UASSET_BLUEPRINT_FIELD_SUBGRAPHS,
    UASSET_BLUEPRINT_FIELD_GRAPH_GUID,
    UASSET_BLUEPRINT_FIELD_INTERFACE_GUID,
    UASSET_BLUEPRINT_FIELD_DEPRECATED_PINS,
    UASSET_BLUEPRINT_FIELD_NODE_POS_X,
    UASSET_BLUEPRINT_FIELD_NODE_POS_Y,
    UASSET_BLUEPRINT_FIELD_NODE_WIDTH,
    UASSET_BLUEPRINT_FIELD_NODE_HEIGHT,
    UASSET_BLUEPRINT_FIELD_ADVANCED_PIN_DISPLAY,
    UASSET_BLUEPRINT_FIELD_ENABLED_STATE,
    UASSET_BLUEPRINT_FIELD_NODE_COMMENT,
    UASSET_BLUEPRINT_FIELD_ERROR_TYPE,
    UASSET_BLUEPRINT_FIELD_ERROR_MSG,
    UASSET_BLUEPRINT_FIELD_NODE_GUID
} uasset_blueprint_field_id;

/** Generic decoded value state for one reflected tag. */
typedef enum uasset_blueprint_tag_decode_state {
    /** Generic property-value snapshot decoded the tag value. */
    UASSET_BLUEPRINT_TAG_DECODED = 0,
    /** Value was bounded but unsupported by the generic decoder; bytes preserved. */
    UASSET_BLUEPRINT_TAG_OPAQUE_UNSUPPORTED = 1,
    /** Value was decoded by a Blueprint-specific custom decoder. */
    UASSET_BLUEPRINT_TAG_CUSTOM = 2,
    /** Tag was recognized but skipped by a caller-supplied version/gate context. */
    UASSET_BLUEPRINT_TAG_SKIPPED = 3
} uasset_blueprint_tag_decode_state;

/**
 * Caller-supplied Blueprint native-tail gate context.
 *
 * Version ordinals remain in uasset_blueprint_format (assembly/custom-version
 * streams not present in the package). This structure supplies the remaining
 * in-memory/status gates documented by the Blueprint payload contracts.
 * Zero-initialized values mean the optional native blocks/skips are absent.
 */
typedef struct uasset_blueprint_object_context {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Nonzero when loading a regenerating Blueprint (suppresses legacy GeneratedClass ref). */
    uint8_t legacy_regenerating_on_load;
    /** Nonzero when BGC sparse class data is serializable/not skipped. */
    uint8_t sparse_class_data_serializable;
    /** Nonzero when loading a skipped sparse class data block (seek to export end). */
    uint8_t sparse_class_data_skipped;
    /**
     * Nonzero when a resolved SparseClassDataStruct is missing or mismatched;
     * the loader seeks to export end without interpreting sparse class data.
     */
    uint8_t sparse_class_data_struct_unavailable;
    /** Nonzero when a UserDefinedStruct status is up to date for default-instance storage. */
    uint8_t user_defined_struct_status_up_to_date;
    /** Nonzero for CDO/duplicate UserDefinedStruct that skips default-instance Data. */
    uint8_t user_defined_struct_cdo_or_duplicate;
    /** Nonzero when the package has PKG_Cooked (sparse-data block condition). */
    uint8_t sparse_class_data_cooked;
    /**
     * Save-side decision: nonzero when the class overrides the archetype sparse
     * class data for this archive. Zero on save writes a null
     * SparseClassDataStruct reference and skips the data block.
     */
    uint8_t sparse_class_data_overrides_archetype;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** Save-side nonzero SparseClassDataStruct package reference (override path). */
    int32_t sparse_class_data_struct_ref;
} uasset_blueprint_object_context;

/** Metadata and identity of one reflected property tag in wire order. */
typedef struct uasset_blueprint_tag_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Matched uasset_blueprint_field_id (UNKNOWN when unmatched). */
    uint32_t matched_field;
    /** uasset_blueprint_tag_decode_state for the tag value. */
    uint32_t decode_state;
    /** Stored property name reference. */
    uasset_name_ref name;
    /** Stored root type name reference. */
    uasset_name_ref root_type;
    /** Resolved stored property name text. */
    uasset_string property_name;
    /** Effective name after PropertyGuids redirect matching. */
    uasset_string effective_name;
    /** Resolved root type name text. */
    uasset_string root_type_name;
    /** Rendered complete type tree text. */
    uasset_string type_tree_text;
    /** Property GUID mapped name text when has_guid_mapped_name is nonzero. */
    uasset_string guid_mapped_name;
    /** Stored array index when has_array_index is nonzero. */
    int32_t array_index;
    /** Nonzero when ArrayIndex was stored. */
    uint8_t has_array_index;
    /** Nonzero when the tag carried a PropertyGuid. */
    uint8_t has_property_guid;
    /** Stored PropertyGuid bytes in little-endian word order. */
    uint8_t property_guid[16];
    /** Nonzero when a PropertyGuid map entry matched this tag's GUID. */
    uint8_t has_guid_mapped_name;
    /** Nonzero when the GUID-mapped name differs from the stored name. */
    uint8_t guid_redirected;
    /** Nonzero when tag value bytes are present. */
    uint8_t has_value_bytes;
    /** Nonzero when SkipSerialize was set in the tag. */
    uint8_t skipped_serialize;
    /** Nonzero for a modern complete-type tag. */
    uint8_t modern;
    /** Stored modern tag flags byte (zero for legacy tags). */
    uint8_t flags;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Absolute tag offset within the export payload. */
    uint64_t tag_offset;
    /** Serialized tag header byte count. */
    uint64_t tag_size;
    /** Absolute value offset within the export payload. */
    uint64_t value_offset;
    /** Serialized value size. */
    uint64_t value_size;
} uasset_blueprint_tag_info;

/** Releases owned strings in a tag info structure and zeroes it. */
UASSET_API void uasset_blueprint_tag_info_release(uasset_blueprint_tag_info* value);

/** Opaque Blueprint-family object snapshot. */
typedef struct uasset_blueprint_object uasset_blueprint_object;

/** Opaque decoded FBPVariableDescription snapshot. */
typedef struct uasset_blueprint_variable uasset_blueprint_variable;

/** Classification of BGC CDO sparse-class-data availability. */
typedef enum uasset_blueprint_sparse_class_data_state {
    /** No sparse-class-data boundary was recognized. */
    UASSET_BLUEPRINT_SPARSE_DATA_ABSENT = 0,
    /** Byte boundary preserved but not decoded (schema required). */
    UASSET_BLUEPRINT_SPARSE_DATA_PRESENT_OPAQUE = 1,
    /** Load-side skip was active; reader advances to export end. */
    UASSET_BLUEPRINT_SPARSE_DATA_SKIPPED = 2,
    /** Resolved SparseClassDataStruct missing/mismatched or schema unavailable. */
    UASSET_BLUEPRINT_SPARSE_DATA_STRUCT_UNAVAILABLE = 3
} uasset_blueprint_sparse_class_data_state;

/** Summary of a decoded Blueprint-family object export. */
typedef struct uasset_blueprint_object_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_object_kind. */
    uint32_t kind;
    /** Export table index. */
    uint32_t export_index;
    /** Number of non-terminating reflected tags. */
    uint32_t tag_count;
    /** Number of tags with no matched Blueprint field identity. */
    uint32_t unknown_field_count;
    /** Number of tags with opaque unsupported generic values. */
    uint32_t opaque_value_count;
    /** Number of decoded NewVariables entries. */
    uint32_t variable_count;
    /** Number of decoded GeneratedVariables entries. */
    uint32_t generated_variable_count;
    /** Authoritative PropertyGuids map entry count. */
    uint32_t property_guid_count;
    /** CookedPropertyGuids map entry count. */
    uint32_t cooked_property_guid_count;
    /** Tagged stream offset relative to the export payload. */
    uint64_t stream_offset;
    /** Tagged stream length including the None terminator. */
    uint64_t stream_length;
    /** Offset after the lazy GUID marker (or after the CDO tagged stream). */
    uint64_t native_tail_offset;
    /** Export payload offset after the decoded frame. */
    uint64_t trailing_offset;
    /** Number of trailing bytes outside the decoded frame. */
    uint64_t trailing_size;
    /** Lazy-object GUID words in native word order. */
    uint32_t lazy_guid_words[4];
    /** Stored BlueprintGuid bytes when has_blueprint_guid is nonzero. */
    uint8_t blueprint_guid[16];
    /** Stored ParentClass package index. */
    int32_t parent_class_ref;
    /** Stored GeneratedClass package index. */
    int32_t generated_class_ref;
    /** Stored SkeletonGeneratedClass package index. */
    int32_t skeleton_generated_class_ref;
    /** Stored SimpleConstructionScript package index. */
    int32_t simple_construction_script_ref;
    /** Stored InheritableComponentHandler package index. */
    int32_t inheritable_component_handler_ref;
    /** Stored TargetSkeleton package index. */
    int32_t target_skeleton_ref;
    /** Stored WidgetTree package index. */
    int32_t widget_tree_ref;
    /** Stored WidgetGeneratedClass package index. */
    int32_t widget_generated_class_ref;
    /** Stored UserDefinedStruct EditorData package index. */
    int32_t editor_data_ref;
    /** Stored BlueprintSystemVersion value. */
    int32_t blueprint_system_version;
    /** Stored NumReplicatedProperties value. */
    int32_t num_replicated_properties;
    /** Stored BlueprintType byte when numeric. */
    uint8_t blueprint_type;
    /** Stored CompileMode byte when numeric. */
    uint8_t compile_mode;
    /** Nonzero when BlueprintGuid was present. */
    uint8_t has_blueprint_guid;
    /** Nonzero when the stored BlueprintGuid was all zero (invalid). */
    uint8_t blueprint_guid_is_zero;
    /** Nonzero when BlueprintGuid was stored with a non-zero value. */
    uint8_t blueprint_guid_is_valid;
    /**
     * Nonzero when a stored invalid/zero BlueprintGuid requires the editor's
     * deterministic load-time fill, which is not synthesised here because the
     * SHA1 input/algorithm is not specified ([DESGAP-027]). Stored bytes are
     * always preserved.
     */
    uint8_t blueprint_guid_fill_unavailable;
    /** Nonzero when ParentClass was present. */
    uint8_t has_parent_class;
    /** Nonzero when GeneratedClass was present. */
    uint8_t has_generated_class;
    /** Nonzero when SkeletonGeneratedClass was present. */
    uint8_t has_skeleton_generated_class;
    /** Nonzero when SimpleConstructionScript was present. */
    uint8_t has_simple_construction_script;
    /** Nonzero when InheritableComponentHandler was present. */
    uint8_t has_inheritable_component_handler;
    /** Nonzero when TargetSkeleton was present. */
    uint8_t has_target_skeleton;
    /** Nonzero when WidgetTree was present. */
    uint8_t has_widget_tree;
    /** Nonzero when WidgetGeneratedClass was present. */
    uint8_t has_widget_generated_class;
    /** Nonzero when EditorData was present. */
    uint8_t has_editor_data;
    /** Nonzero when BlueprintSystemVersion was present. */
    uint8_t has_blueprint_system_version;
    /** Nonzero when NumReplicatedProperties was present. */
    uint8_t has_num_replicated_properties;
    /** Nonzero when BlueprintType was present. */
    uint8_t has_blueprint_type;
    /** Nonzero when CompileMode was present. */
    uint8_t has_compile_mode;
    /** Nonzero when the lazy GUID marker was present (non-CDO). */
    uint8_t has_lazy_guid_marker;
    /** Nonzero when the lazy GUID annotation carried a GUID. */
    uint8_t has_lazy_guid;
    /** Nonzero when this export is a class default object body. */
    uint8_t is_class_default_object;
    /** Nonzero when trailing bytes exist after the decoded frame. */
    uint8_t has_trailing_bytes;
    /** Nonzero when trailing bytes are a CDO sparse-class-data boundary. */
    uint8_t has_sparse_class_data_trailing;
    /** Nonzero when authoritative PropertyGuids map was present. */
    uint8_t has_property_guids_map;
    /** Nonzero when CookedPropertyGuids map was present. */
    uint8_t has_cooked_property_guids_map;
    /** Number of trailing bytes consumed by recognized native legacy/sparse fields. */
    uint64_t legacy_tail_consumed;
    /** Nonzero when legacy UBlueprintCore discarded load bool was present. */
    uint8_t has_legacy_discarded_bool;
    /** Stored legacy UBlueprintCore discarded load bool value. */
    uint8_t legacy_discarded_bool;
    /** Nonzero when legacy SkeletonGeneratedClass reference was present. */
    uint8_t has_legacy_skeleton_generated_class;
    /** Legacy SkeletonGeneratedClass package reference. */
    int32_t legacy_skeleton_generated_class_ref;
    /** Nonzero when legacy GeneratedClass reference was present. */
    uint8_t has_legacy_generated_class;
    /** Legacy GeneratedClass package reference. */
    int32_t legacy_generated_class_ref;
    /** Nonzero when BGC CDO SparseClassDataStruct reference was present. */
    uint8_t has_sparse_class_struct_ref;
    /** Stored BGC CDO SparseClassDataStruct package reference. */
    int32_t sparse_class_struct_ref;
    /** Nonzero when a BGC CDO sparse class data block was recognized. */
    uint8_t has_sparse_class_data;
    /** Nonzero when sparse class data was skipped on load. */
    uint8_t sparse_class_data_skipped;
    /**
     * Nonzero when the resolved SparseClassDataStruct was missing or
     * mismatched and the loader skipped to the export end.
     */
    uint8_t sparse_class_data_struct_unavailable;
    /** Export-payload-relative start of BGC CDO sparse class data block. */
    uint64_t sparse_class_data_offset;
    /** BGC CDO sparse class data block byte length. */
    uint64_t sparse_class_data_size;
    /** uasset_blueprint_sparse_class_data_state classification. */
    uint32_t sparse_class_data_state;
    /** Nonzero when a UUserDefinedStruct Data default-instance tag was present. */
    uint8_t has_user_struct_data;
    /** Nonzero when the UserDefinedStruct Data gate was satisfied. */
    uint8_t user_struct_data_gate_satisfied;
    /** Nonzero when UserDefinedStruct Data was skipped by context. */
    uint8_t user_struct_data_skipped;
    /** Nonzero when UserDefinedStruct Data was decoded as a tagged nested stream. */
    uint8_t user_struct_data_decoded;
    /** Export-payload-relative start of UserDefinedStruct Data value bytes. */
    uint64_t user_struct_data_offset;
    /** UserDefinedStruct Data value byte length. */
    uint64_t user_struct_data_size;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_object_info;

/**
 * Decodes one Blueprint-family export's reflected tagged stream.
 *
 * Frame discovery uses the package's authoritative UE5 script offsets and
 * CDO distinction via uasset_package_read_export_properties; current UE5.9
 * UBlueprint/UBlueprintCore/BGC/extension objects carry reflected tags followed
 * by the lazy GUID marker (or just the tagged stream for a CDO body). Tags are
 * matched by name, PropertyGuid redirect, type tree and ArrayIndex, never by
 * offset. Unknown tags and unsupported values preserve exact bytes. The format
 * snapshot supplies Blueprint gate values for custom pin/variable records.
 * On failure *out is unchanged. Release with uasset_blueprint_object_release.
 * context may be NULL (zero gate context); it supplies in-memory gate flags
 * whose version ordinals are in format.
 */
UASSET_API uasset_status uasset_blueprint_decode_object(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format,
    const uasset_blueprint_object_context* context, uasset_blueprint_object** out,
    uasset_error* error);

/**
 * Package-aware variant of uasset_blueprint_decode_object.
 *
 * format_or_null may be non-NULL and behaves exactly like
 * uasset_blueprint_decode_object. When format_or_null is NULL the Blueprint
 * format is derived from the package through uasset_package_blueprint_format:
 * authoritative custom-version streams and flags come from the package, and
 * any stream whose GUID the clean-room specifications do not enumerate
 * (FFrameworkObjectVersion, FUE5MainStreamObjectVersion,
 * FUE5ReleaseStreamObjectVersion) must be supplied explicitly or
 * UASSET_ERROR_SCHEMA_UNRESOLVED is returned naming the missing stream. No
 * value is guessed. On failure *out is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_decode_object_auto(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    const uasset_blueprint_object_context* context, uasset_blueprint_object** out,
    uasset_error* error);

/** Copies the object summary. */
UASSET_API uasset_status uasset_blueprint_object_get_info(const uasset_blueprint_object* object,
                                                          uasset_blueprint_object_info* out,
                                                          uasset_error* error);

/** Copies the resolved export class path into an owned string. */
UASSET_API uasset_status uasset_blueprint_object_get_class_path(
    const uasset_blueprint_object* object, uasset_string* out, uasset_error* error);

/** Number of non-terminating reflected tags in wire order. */
UASSET_API uint32_t uasset_blueprint_object_tag_count(const uasset_blueprint_object* object);

/** Copies metadata for one reflected tag. Release with uasset_blueprint_tag_info_release. */
UASSET_API uasset_status uasset_blueprint_object_get_tag(const uasset_blueprint_object* object,
                                                         uint32_t index,
                                                         uasset_blueprint_tag_info* out,
                                                         uasset_error* error);

/** Borrows exact raw tag bytes (tag header plus value) for a tag index. */
UASSET_API uasset_status uasset_blueprint_object_get_tag_raw(const uasset_blueprint_object* object,
                                                             uint32_t index,
                                                             const uint8_t** out_data,
                                                             size_t* out_size, uasset_error* error);

/** Borrows trailing bytes after the decoded frame/native legacy/sparse blocks. */
UASSET_API uasset_status uasset_blueprint_object_get_trailing_bytes(
    const uasset_blueprint_object* object, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Borrows the recognized BGC CDO sparse class data bytes until release. */
UASSET_API uasset_status uasset_blueprint_object_get_sparse_class_data_bytes(
    const uasset_blueprint_object* object, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Borrows exact UUserDefinedStruct Data struct value bytes until release. */
UASSET_API uasset_status uasset_blueprint_object_get_user_struct_data_value(
    const uasset_blueprint_object* object, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Copies one scalar object reference field; out_present receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_get_ref(const uasset_blueprint_object* object,
                                                         uint32_t field_id, int32_t* out_ref,
                                                         uint8_t* out_present, uasset_error* error);

/** Returns the element count of a reflected reference array field. */
UASSET_API uasset_status
uasset_blueprint_object_ref_array_count(const uasset_blueprint_object* object, uint32_t field_id,
                                        uint32_t* out_count, uasset_error* error);

/** Copies one reference array entry by zero-based index. */
UASSET_API uasset_status
uasset_blueprint_object_ref_array_get(const uasset_blueprint_object* object, uint32_t field_id,
                                      uint32_t index, int32_t* out_ref, uasset_error* error);

/** Copies a scalar string/name/enum-text field into an owned string. */
UASSET_API uasset_status uasset_blueprint_object_get_string(const uasset_blueprint_object* object,
                                                            uint32_t field_id, uasset_string* out,
                                                            uasset_error* error);

/** Copies a scalar integer field into an owned int64; out_present receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_get_i64(const uasset_blueprint_object* object,
                                                         uint32_t field_id, int64_t* out_value,
                                                         uint8_t* out_present, uasset_error* error);

/** Copies a scalar unsigned integer field into an owned uint64. */
UASSET_API uasset_status uasset_blueprint_object_get_u64(const uasset_blueprint_object* object,
                                                         uint32_t field_id, uint64_t* out_value,
                                                         uint8_t* out_present, uasset_error* error);

/** Copies a scalar byte field into out_value; out_present receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_get_u8(const uasset_blueprint_object* object,
                                                        uint32_t field_id, uint8_t* out_value,
                                                        uint8_t* out_present, uasset_error* error);

/** Copies a scalar boolean field into out_value (0/1); out_present receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_get_bool(const uasset_blueprint_object* object,
                                                          uint32_t field_id, uint8_t* out_value,
                                                          uint8_t* out_present,
                                                          uasset_error* error);

/** Copies a scalar GUID struct field; out_present receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_get_guid(const uasset_blueprint_object* object,
                                                          uint32_t field_id, uint8_t out_guid[16],
                                                          uint8_t* out_present,
                                                          uasset_error* error);

/**
 * Number of active text entries in a decoded array or set field.
 *
 * Supports documented text/name collections such as CategorySorting
 * (array of FName), ImportedNamespaces (set of FString) and string/name
 * HideCategories entries. Set removal records and non-text elements are not
 * counted; when the field is absent or not an array/set, *out_count is zero.
 */
UASSET_API uasset_status uasset_blueprint_object_text_collection_count(
    const uasset_blueprint_object* object, uint32_t field_id, uint32_t* out_count,
    uasset_error* error);

/**
 * Copies one active text entry from a decoded array or set field.
 *
 * out_name receives the stored FName reference when the element is a name or
 * enum node; out_has_name is zero for FString elements. out_text receives the
 * resolved owned text released with uasset_string_release. Outputs are unchanged
 * on error.
 */
UASSET_API uasset_status uasset_blueprint_object_get_text_collection_entry(
    const uasset_blueprint_object* object, uint32_t field_id, uint32_t index,
    uasset_name_ref* out_name, uint8_t* out_has_name, uasset_string* out_text, uasset_error* error);

/**
 * Number of active entries in a decoded FName-key to integer-value map field.
 *
 * Supports documented maps such as ComponentTemplateNameIndex. Map removal
 * records and entries whose key/value types do not match are not counted;
 * when the field is absent or not a map, *out_count is zero.
 */
UASSET_API uasset_status
uasset_blueprint_object_name_int_map_count(const uasset_blueprint_object* object, uint32_t field_id,
                                           uint32_t* out_count, uasset_error* error);

/**
 * Copies one active FName-key to integer-value map entry.
 *
 * out_key receives the stored FName key reference, out_key_text its resolved
 * owned text released with uasset_string_release, and out_value the integer value.
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_blueprint_object_get_name_int_map_entry(
    const uasset_blueprint_object* object, uint32_t field_id, uint32_t index,
    uasset_name_ref* out_key, uasset_string* out_key_text, int32_t* out_value, uasset_error* error);

/** Number of decoded variables in NewVariables or GeneratedVariables. */
UASSET_API uint32_t uasset_blueprint_object_variable_count(const uasset_blueprint_object* object,
                                                           uint32_t collection_field);

/**
 * Copies one stored variable into a standalone owned variable snapshot.
 * Release with uasset_blueprint_variable_release. collection_field is
 * UASSET_BLUEPRINT_FIELD_NEW_VARIABLES or UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES.
 */
UASSET_API uasset_status uasset_blueprint_object_get_variable(const uasset_blueprint_object* object,
                                                              uint32_t collection_field,
                                                              uint32_t index,
                                                              uasset_blueprint_variable** out,
                                                              uasset_error* error);

/** Summary of one decoded FBPVariableDescription. */
typedef struct uasset_blueprint_variable_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded metadata entries. */
    uint32_t metadata_count;
    /** Number of unmatched/unknown nested tags preserved in raw bytes. */
    uint32_t unknown_property_count;
    /** Stored VarName FName reference. */
    uasset_name_ref var_name_ref;
    /** Stored RepNotifyFunc FName reference. */
    uasset_name_ref rep_notify_ref;
    /** Stored VarGuid bytes. */
    uint8_t var_guid[16];
    /** Stored PropertyFlags value. */
    uint64_t property_flags;
    /** Stored ReplicationCondition numeric byte when numeric form was used. */
    uint8_t replication_condition;
    /** Nonzero when VarName was present. */
    uint8_t has_var_name;
    /** Nonzero when VarGuid was present. */
    uint8_t has_var_guid;
    /** Nonzero when VarType was present and decoded. */
    uint8_t has_var_type;
    /** Nonzero when FriendlyName was present. */
    uint8_t has_friendly_name;
    /** Nonzero when Category FText was present. */
    uint8_t has_category;
    /** Nonzero when Category text was materialized for display. */
    uint8_t has_category_text;
    /** Nonzero when PropertyFlags was present. */
    uint8_t has_property_flags;
    /** Nonzero when RepNotifyFunc was present. */
    uint8_t has_rep_notify;
    /** Nonzero when ReplicationCondition numeric byte was present. */
    uint8_t has_replication_condition;
    /** Nonzero when ReplicationCondition stored an enum/name value. */
    uint8_t has_replication_condition_name;
    /** Nonzero when DefaultValue was present. */
    uint8_t has_default_value;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_variable_info;

/** String selector for uasset_blueprint_variable_get_string. */
typedef enum uasset_blueprint_variable_string_field {
    UASSET_BLUEPRINT_VAR_STRING_VAR_NAME = 0,
    UASSET_BLUEPRINT_VAR_STRING_FRIENDLY_NAME = 1,
    UASSET_BLUEPRINT_VAR_STRING_CATEGORY = 2,
    UASSET_BLUEPRINT_VAR_STRING_REP_NOTIFY_FUNC = 3,
    UASSET_BLUEPRINT_VAR_STRING_REPLICATION_CONDITION = 4,
    UASSET_BLUEPRINT_VAR_STRING_DEFAULT_VALUE = 5
} uasset_blueprint_variable_string_field;

/**
 * Decodes one FBPVariableDescription from its exact nested tagged struct value.
 *
 * Fields are matched by name/type tree/ArrayIndex and may appear in any order.
 * VarType uses the supplied Blueprint format snapshot for FEdGraphPinType gates.
 * Unknown fields and unexpected type mismatches are skipped by Size and kept
 * in the raw snapshot. out_consumed receives the exact struct stream bytes.
 */
UASSET_API uasset_status uasset_blueprint_decode_variable(const uasset_package* package,
                                                          const uint8_t* data, size_t size,
                                                          const uasset_blueprint_format* format,
                                                          uasset_blueprint_variable** out,
                                                          size_t* out_consumed,
                                                          uasset_error* error);

/** Copies variable summary fields. */
UASSET_API uasset_status
uasset_blueprint_variable_get_info(const uasset_blueprint_variable* variable,
                                   uasset_blueprint_variable_info* out, uasset_error* error);

/** Copies one variable string field into an owned uasset_string. */
UASSET_API uasset_status
uasset_blueprint_variable_get_string(const uasset_blueprint_variable* variable, uint32_t field,
                                     uasset_string* out, uasset_error* error);

/** Copies the decoded VarType record; release with uasset_blueprint_pin_type_release. */
UASSET_API uasset_status uasset_blueprint_variable_get_pin_type(
    const uasset_blueprint_variable* variable, uasset_blueprint_pin_type* out, uasset_error* error);

/** Copies one metadata entry key/value into owned strings. NULL outputs are skipped. */
UASSET_API uasset_status uasset_blueprint_variable_get_metadata(
    const uasset_blueprint_variable* variable, uint32_t index, uasset_string* out_key,
    uasset_string* out_value, uasset_error* error);

/** Borrows exact raw nested tagged stream bytes of the decoded variable. */
UASSET_API uasset_status
uasset_blueprint_variable_get_raw(const uasset_blueprint_variable* variable,
                                  const uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Releases a standalone variable snapshot. NULL is accepted. */
UASSET_API void uasset_blueprint_variable_release(uasset_blueprint_variable* variable);

/** Blueprint GUID map identity kind. */
typedef enum uasset_blueprint_guid_map_kind {
    /** Authoritative editor PropertyGuids map on a generated class. */
    UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS = 0,
    /** Cooked-only CookedPropertyGuids map. */
    UASSET_BLUEPRINT_GUID_MAP_COOKED_PROPERTY_GUIDS = 1,
    /** Widget blueprint WidgetVariableNameToGuidMap. */
    UASSET_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES = 2
} uasset_blueprint_guid_map_kind;

/** One decoded Name -> FGuid map entry. */
typedef struct uasset_blueprint_guid_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored Name key reference. */
    uasset_name_ref name;
    /** Resolved key name text. */
    uasset_string name_text;
    /** Stored GUID bytes in little-endian word order. */
    uint8_t guid[16];
} uasset_blueprint_guid_entry;

/** Releases owned strings in a GUID entry and zeroes it. */
UASSET_API void uasset_blueprint_guid_entry_release(uasset_blueprint_guid_entry* value);

/** Number of entries in one selected Name->FGuid map. */
UASSET_API uint32_t uasset_blueprint_object_guid_map_count(const uasset_blueprint_object* object,
                                                           uint32_t map_kind);

/** Copies one Name->FGuid map entry. Release with uasset_blueprint_guid_entry_release. */
UASSET_API uasset_status uasset_blueprint_object_get_guid_map_entry(
    const uasset_blueprint_object* object, uint32_t map_kind, uint32_t index,
    uasset_blueprint_guid_entry* out, uasset_error* error);

/** Looks up a mapped property name by GUID. out receives owned text when found. */
UASSET_API uasset_status uasset_blueprint_object_find_name_by_guid(
    const uasset_blueprint_object* object, uint32_t map_kind, const uint8_t guid[16],
    uasset_string* out_name, uint8_t* out_found, uasset_error* error);

/** Looks up a mapped GUID by property name. out_found receives 0/1. */
UASSET_API uasset_status uasset_blueprint_object_find_guid_by_name(
    const uasset_blueprint_object* object, uint32_t map_kind, const char* name_utf8,
    uint8_t out_guid[16], uint8_t* out_found, uasset_error* error);

/** Property GUID schema validation counters. */
typedef struct uasset_blueprint_guid_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Authoritative map entry count. */
    uint32_t map_entry_count;
    /** Duplicate Name keys in the map. */
    uint32_t duplicate_map_name_count;
    /** Duplicate GUID values in the map. */
    uint32_t duplicate_map_guid_count;
    /** Reflected tags carrying a PropertyGuid. */
    uint32_t tag_guid_count;
    /** Tags whose GUID matched an authoritative map entry. */
    uint32_t matched_tag_guid_count;
    /** Tags whose GUID was absent from the authoritative map. */
    uint32_t unknown_tag_guid_count;
    /** Tags whose stored name differed from the GUID-mapped property name. */
    uint32_t redirected_tag_count;
    /** Tags whose name matches a map entry but carries a different GUID. */
    uint32_t name_guid_mismatch_count;
} uasset_blueprint_guid_validation;

/** Validates per-tag PropertyGuids against the authoritative editor map. */
UASSET_API uasset_status uasset_blueprint_object_validate_property_guids(
    const uasset_blueprint_object* object, uasset_blueprint_guid_validation* out,
    uasset_error* error);

/** Context for the cooked/editor-filtered UBlueprintGeneratedClass FEditorTags body. */
typedef struct uasset_blueprint_editor_tags_context {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** FFortniteMainBranchObjectVersion value; body requires >= 57. */
    int32_t fortnite_main_branch_version;
    /** Nonzero for byte-swapped (big-endian) multi-byte fields. */
    uint8_t swapped;
    /** Nonzero when the archive is editor-only-filtered (cook path). */
    uint8_t editor_only_filtered;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
} uasset_blueprint_editor_tags_context;

/** One FEditorTags sorted-map entry (FName key, FString value). */
typedef struct uasset_blueprint_editor_tags_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored FName key reference. */
    uasset_name_ref name;
    /** Resolved owned key text. */
    uasset_string name_text;
    /** Owned value text. */
    uasset_string value;
} uasset_blueprint_editor_tags_entry;

/** Opaque decoded FEditorTags map (entries re-sorted by key on load). */
typedef struct uasset_blueprint_editor_tags uasset_blueprint_editor_tags;

/**
 * Decodes one FEditorTags body (TSortedMap<FName,FString,FNameFastLess> wire:
 * int32 Num + Num (FName, FString) records).
 *
 * Requires context with FFortniteMainBranchObjectVersion >= 57 and
 * editor_only_filtered != 0; otherwise returns UASSET_ERROR_UNSUPPORTED_OPERATION
 * because the field is absent from ordinary uncooked packages (cooked inputs
 * are not admitted). Entries are re-sorted by resolved key text after load.
 * Duplicate keys and trailing bytes are malformed. Release success with
 * uasset_blueprint_editor_tags_release; outputs are unchanged on failure.
 *
 * @param package Non-NULL package handle supplying byte order and names.
 * @param data Pointer to the FEditorTags body bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param context Non-NULL gate and archive context.
 * @param out Required output receiving the owned map handle on success.
 * @param out_consumed Required output receiving the exact bytes consumed.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_decode_editor_tags(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_blueprint_editor_tags_context* context, uasset_blueprint_editor_tags** out,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes sorted FEditorTags entries under the same gate/context rules.
 *
 * @param package Non-NULL package handle supplying byte order and names.
 * @param entries Sorted entry array; may be NULL when entry_count is zero.
 * @param entry_count Number of entries.
 * @param context Non-NULL gate and archive context.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_encode_editor_tags(
    const uasset_package* package, const uasset_blueprint_editor_tags_entry* entries,
    size_t entry_count, const uasset_blueprint_editor_tags_context* context, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Returns the number of decoded FEditorTags entries.
 *
 * @param tags Decoded editor-tags map handle, or NULL.
 * @return Entry count, or 0 for NULL.
 */
UASSET_API uint32_t uasset_blueprint_editor_tags_count(const uasset_blueprint_editor_tags* tags);

/**
 * Copies one decoded FEditorTags entry.
 *
 * The library sets struct_size on the filled record. Release owned strings
 * with uasset_blueprint_editor_tags_entry_release.
 *
 * @param tags Non-NULL decoded editor-tags map handle.
 * @param index Zero-based entry index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_editor_tags_get_entry(
    const uasset_blueprint_editor_tags* tags, uint32_t index,
    uasset_blueprint_editor_tags_entry* out, uasset_error* error);

/**
 * Releases owned strings in an editor-tags entry and zeroes it.
 *
 * @param value Entry to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void
uasset_blueprint_editor_tags_entry_release(uasset_blueprint_editor_tags_entry* value);

/**
 * Releases a decoded FEditorTags map.
 *
 * @param tags Map to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_blueprint_editor_tags_release(uasset_blueprint_editor_tags* tags);

/** Releases a Blueprint-family object snapshot. NULL is accepted. */
UASSET_API void uasset_blueprint_object_release(uasset_blueprint_object* object);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_OBJECTS_H */

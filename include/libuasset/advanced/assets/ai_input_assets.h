#ifndef LIBUASSET_ADVANCED_ASSETS_AI_INPUT_ASSETS_H
#define LIBUASSET_ADVANCED_ASSETS_AI_INPUT_ASSETS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded tagged object references on a UBehaviorTree export.
 *
 * RootNode is the instanced UBTCompositeNode subobject reference and
 * BlackboardAsset is the referenced blackboard asset. Stored package indices
 * are validated against the package tables and returned unchanged. Missing or
 * skipped fields succeed with the corresponding presence bit clear.
 */
typedef struct uasset_behavior_tree_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored RootNode package index when has_root_node is nonzero. */
    int32_t root_node_ref;
    /** Stored BlackboardAsset package index when has_blackboard_asset is nonzero. */
    int32_t blackboard_asset_ref;
    /** Nonzero when RootNode was present and decoded. */
    uint8_t has_root_node;
    /** Nonzero when BlackboardAsset was present and decoded. */
    uint8_t has_blackboard_asset;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_behavior_tree_fields_info;

/**
 * Reads documented tagged fields from a /Script/AIModule.BehaviorTree export.
 *
 * RootNode and BlackboardAsset must be ordinary ObjectProperty references
 * with valid package-table indices. Duplicate or array-indexed fields,
 * mismatched property types and malformed values fail. Outputs are unchanged
 * on failure; error may be NULL. No subobject graph traversal or class
 * default resolution is inferred.
 */
UASSET_API uasset_status uasset_package_decode_behavior_tree_fields(const uasset_package* package,
                                                        uint32_t export_index,
                                                        uasset_behavior_tree_fields_info* out,
                                                        uasset_error* error);

/**
 * Decoded tagged fields on a UBlackboardData export.
 *
 * Parent is an ordinary object reference. Keys is an array whose element
 * struct layout is not specified; its export-payload-relative value span and
 * array element count are exposed without decoding elements. The
 * bHasSynchronizedKeys tagged bool is decoded when present.
 */
typedef struct uasset_blackboard_data_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored Parent package index when has_parent is nonzero. */
    int32_t parent_ref;
    /** Export-payload offset of the opaque Keys array value when has_keys is nonzero. */
    uint64_t keys_offset;
    /** Byte length of the opaque Keys array value when has_keys is nonzero. */
    uint64_t keys_size;
    /** Declared Keys array element count when has_keys is nonzero. */
    uint32_t keys_count;
    /** Nonzero when Parent was present and decoded. */
    uint8_t has_parent;
    /** Nonzero when Keys was present and its array framing was validated. */
    uint8_t has_keys;
    /** Nonzero when bHasSynchronizedKeys was present and decoded. */
    uint8_t has_synchronized_keys_field;
    /** Decoded bHasSynchronizedKeys value when has_synchronized_keys_field is nonzero. */
    uint8_t synchronized_keys;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_blackboard_data_fields_info;

/**
 * Reads documented tagged fields from a /Script/AIModule.BlackboardData export.
 *
 * Parent must be an ordinary ObjectProperty reference with a valid package
 * index. Keys must be an ArrayProperty; its count is validated but its
 * element struct bytes are left opaque. bHasSynchronizedKeys must be a
 * BoolProperty when present. Duplicate or array-indexed fields, mismatched
 * property types and malformed values fail. Outputs are unchanged on failure;
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_blackboard_data_fields(const uasset_package* package,
                                                          uint32_t export_index,
                                                          uasset_blackboard_data_fields_info* out,
                                                          uasset_error* error);

/** Fixed counts for decoded UInputAction instanced-reference arrays. */
typedef struct uasset_input_action_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded Triggers object references. */
    uint32_t trigger_count;
    /** Number of decoded Modifiers object references. */
    uint32_t modifier_count;
    /** Nonzero when Triggers was present and decoded (even when empty). */
    uint8_t has_triggers;
    /** Nonzero when Modifiers was present and decoded (even when empty). */
    uint8_t has_modifiers;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_input_action_info;

/** Opaque decoded UInputAction Triggers and Modifiers reference arrays. */
typedef struct uasset_input_action uasset_input_action;

/**
 * Decodes tagged Triggers and Modifiers object-reference arrays from a
 * /Script/EnhancedInput.InputAction export.
 *
 * Each field must be an ArrayProperty of ordinary object references with valid
 * package-table indices. Missing or skipped fields succeed with the
 * corresponding presence bit clear. Duplicate or array-indexed fields,
 * mismatched property types and malformed values fail. Outputs are unchanged
 * on failure; release success with uasset_input_action_release. Trigger and
 * modifier subobject exports are referenced but not traversed or decoded.
 */
UASSET_API uasset_status uasset_package_decode_input_action(const uasset_package* package, uint32_t export_index,
                                                uasset_input_action** out, uasset_error* error);

/** Copies fixed input-action metadata and counts. */
UASSET_API uasset_status uasset_input_action_get_info(const uasset_input_action* action, uasset_input_action_info* out,
                                          uasset_error* error);

/** Copies one stored Triggers package index. Out unchanged on error. */
UASSET_API uasset_status uasset_input_action_get_trigger(const uasset_input_action* action, uint32_t index,
                                             int32_t* out_ref, uasset_error* error);

/** Copies one stored Modifiers package index. Out unchanged on error. */
UASSET_API uasset_status uasset_input_action_get_modifier(const uasset_input_action* action, uint32_t index,
                                              int32_t* out_ref, uasset_error* error);

/** Releases a decoded input-action handle. NULL is accepted. */
UASSET_API void uasset_input_action_release(uasset_input_action* action);

/**
 * Decoded opaque mapping fields on a UInputMappingContext export.
 *
 * Legacy Mappings and DefaultKeyMappings are reported as stored without
 * performing the post-load migration or decoding mapping struct internals.
 * Spans are export-payload-relative and element/member layouts remain opaque.
 */
typedef struct uasset_input_mapping_context_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export-payload offset of the opaque legacy Mappings array value. */
    uint64_t mappings_offset;
    /** Byte length of the opaque legacy Mappings array value. */
    uint64_t mappings_size;
    /** Export-payload offset of the opaque DefaultKeyMappings struct value. */
    uint64_t default_key_mappings_offset;
    /** Byte length of the opaque DefaultKeyMappings struct value. */
    uint64_t default_key_mappings_size;
    /** Declared legacy Mappings array element count when has_mappings is nonzero. */
    uint32_t mappings_count;
    /** Nonzero when legacy Mappings was present and its array framing was validated. */
    uint8_t has_mappings;
    /** Nonzero when DefaultKeyMappings was present. */
    uint8_t has_default_key_mappings;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_input_mapping_context_info;

/**
 * Reads opaque mapping spans from a /Script/EnhancedInput.InputMappingContext
 * export.
 *
 * Legacy Mappings must be an ArrayProperty and DefaultKeyMappings must be a
 * StructProperty when present. Mapping element and struct member layouts are
 * not decoded; only their raw export-payload spans are reported. Missing or
 * skipped fields succeed with the corresponding presence bit clear. Duplicate
 * or array-indexed fields, mismatched property types and malformed array
 * framing fail. Outputs are unchanged on failure; error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_input_mapping_context(const uasset_package* package,
                                                         uint32_t export_index,
                                                         uasset_input_mapping_context_info* out,
                                                         uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_ASSETS_AI_INPUT_ASSETS_H */

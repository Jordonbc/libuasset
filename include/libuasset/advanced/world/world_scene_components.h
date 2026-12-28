// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Stored presence state of one reflected scene component field.
 *
 * ABSENT means no matching top-level tagged property was present, PRESENT
 * means the value was decoded from its authoritative tagged property, and
 * SKIPPED means a matching tag carried the SkipSerialize flag and no value
 * bytes. Skipped and absent fields never carry fabricated values.
 */
typedef enum uasset_scene_field_state {
    UASSET_SCENE_FIELD_ABSENT = 0,
    UASSET_SCENE_FIELD_PRESENT = 1,
    UASSET_SCENE_FIELD_SKIPPED = 2
} uasset_scene_field_state;

/** Representation of a decoded RelativeRotation struct. */
typedef enum uasset_scene_rotation_representation {
    UASSET_SCENE_ROTATION_NONE = 0,
    UASSET_SCENE_ROTATION_ROTATOR = 1,
    UASSET_SCENE_ROTATION_QUATERNION = 2
} uasset_scene_rotation_representation;

/**
 * Fixed decoded summary of the documented reflected scene component profile.
 *
 * The profile covers AttachParent (ObjectProperty), AttachSocketName
 * (NameProperty), RelativeLocation (Vector), RelativeRotation (Rotator or
 * Quat), RelativeScale3D (Vector), bAbsoluteLocation, bAbsoluteRotation and
 * bAbsoluteScale (BoolProperty), and AttachChildren
 * (ArrayProperty of ObjectProperty). Every field has its own presence state;
 * flag values and numeric slots are meaningful only when the corresponding
 * field is PRESENT and its decoded flag is nonzero.
 *
 * attach_parent_ref_kind uses uasset_reference_kind values. has_attach_parent_ref
 * is nonzero only when AttachParent is PRESENT; a stored null reference reports
 * UASSET_REFERENCE_NULL with ref zero. is_socket_name_none is nonzero only when
 * AttachSocketName is PRESENT and stores the unnumbered FName "None" (name index
 * resolving to "None" and number zero); a numbered "None" is not treated as None.
 *
 * For RelativeRotation, rotation_representation is ROTATOR when the stored
 * struct is Rotator/Rotator3d/Rotator3f with rotation[0..2] holding
 * Pitch, Yaw, Roll, or QUATERNION when the stored struct is
 * Quat/Quat4d/Quat4f with rotation[0..3] holding X, Y, Z, W. Relative vectors
 * use location[0..2] and scale[0..2] for X, Y, Z.
 */
typedef struct uasset_scene_component_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Presence state of AttachParent. */
    uint32_t attach_parent_state;
    /** Presence state of AttachSocketName. */
    uint32_t attach_socket_name_state;
    /** Presence state of RelativeLocation. */
    uint32_t relative_location_state;
    /** Presence state of RelativeRotation. */
    uint32_t relative_rotation_state;
    /** Presence state of RelativeScale3D. */
    uint32_t relative_scale3d_state;
    /** Presence state of bAbsoluteLocation. */
    uint32_t absolute_location_state;
    /** Presence state of bAbsoluteRotation. */
    uint32_t absolute_rotation_state;
    /** Presence state of bAbsoluteScale. */
    uint32_t absolute_scale_state;
    /** Presence state of AttachChildren. */
    uint32_t attach_children_state;
    /** Representation of RelativeRotation (uasset_scene_rotation_representation). */
    uint32_t rotation_representation;
    /** Number of stored AttachChildren object references. */
    uint32_t attach_child_count;
    /** Stored AttachParent package index, or zero when absent/skipped/null. */
    int32_t attach_parent_ref;
    /** Classified AttachParent reference kind (uasset_reference_kind). */
    uint32_t attach_parent_ref_kind;
    /** Nonzero when AttachParent was present and its ref kind is classified. */
    uint8_t has_attach_parent_ref;
    /** Nonzero when RelativeLocation was decoded. */
    uint8_t relative_location_decoded;
    /** Nonzero when RelativeRotation was decoded. */
    uint8_t relative_rotation_decoded;
    /** Nonzero when RelativeScale3D was decoded. */
    uint8_t relative_scale3d_decoded;
    /** Nonzero when AttachSocketName stores unnumbered "None". */
    uint8_t is_socket_name_none;
    /** Decoded bAbsoluteLocation when absolute_location_decoded is set. */
    uint8_t absolute_location_value;
    /** Decoded bAbsoluteRotation when absolute_rotation_decoded is set. */
    uint8_t absolute_rotation_value;
    /** Decoded bAbsoluteScale when absolute_scale_decoded is set. */
    uint8_t absolute_scale_value;
    /** Nonzero when AttachChildren was decoded. */
    uint8_t attach_children_decoded;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Stored AttachSocketName FName reference. */
    uasset_name_ref attach_socket_name;
    /** RelativeLocation X, Y, Z. */
    double relative_location[3];
    /** RelativeScale3D X, Y, Z. */
    double relative_scale3d[3];
    /** RelativeRotation Pitch/Yaw/Roll or quaternion X/Y/Z/W. */
    double relative_rotation[4];
} uasset_scene_component_fields_info;

/** Opaque decoded reflected scene component fields (owns AttachChildren refs). */
typedef struct uasset_scene_component_fields uasset_scene_component_fields;

/**
 * Decodes the documented reflected scene component field profile.
 *
 * This is a documented reflected scene profile, not a stock-engine verified
 * schema: only the named fields above are read from the authoritative top-level
 * tagged property frame, and unknown or native field layouts fail closed
 * rather than being guessed or default-filled. Duplicate, array-indexed,
 * unknown-flag, binary/native, overridable, or nonstandard type-tree tags fail,
 * as do invalid object references, missing struct axes, and extra value bytes.
 * Missing and SkipSerialize fields succeed with their state set accordingly
 * and their value slots cleared. Outputs are unchanged on failure. Release
 * success with uasset_scene_component_fields_release.
 *
 * @param package Source package.
 * @param export_index Index of the export whose tagged frame is read.
 * @param out Receives the newly allocated handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_package_decode_scene_component_fields(
    const uasset_package* package, uint32_t export_index, uasset_scene_component_fields** out,
    uasset_error* error);

/**
 * Copies the fixed decoded scene component fields summary.
 *
 * @param fields Decoded scene component handle.
 * @param out Destination summary; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_component_fields_get_info(
    const uasset_scene_component_fields* fields, uasset_scene_component_fields_info* out,
    uasset_error* error);

/**
 * Copies one stored AttachChildren package index in array order.
 *
 * @param fields Decoded scene component handle.
 * @param index Zero-based AttachChildren element index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_component_fields_get_attach_child(
    const uasset_scene_component_fields* fields, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/**
 * Releases a decoded scene component fields handle. NULL is accepted.
 *
 * @param fields Handle to release, or NULL.
 */
UASSET_API void uasset_scene_component_fields_release(uasset_scene_component_fields* fields);

/**
 * Resolution state of one AttachParent edge or terminal attachment outcome.
 *
 * ABSENT means the source export has no AttachParent property tag. EXPLICIT_NULL
 * means AttachParent is present and stores package index zero, which is a root
 * frame. CONFIRMED means AttachParent resolved to an export whose authoritative
 * ancestry with the supplied context is confirmed compatible with
 * /Script/Engine.SceneComponent; it appears only on individual edges. UNRESOLVED
 * means the edge cannot be confirmed from available data: skipped AttachParent
 * tag, unregistered imported package, missing or ambiguous registered external
 * export, or unresolved/unsupported ancestry, or skipped AttachSocketName detail
 * when a named socket relationship would otherwise be confirmed. CONTRADICTORY
 * means the parent target exists and its authoritative ancestry is confirmed
 * incompatible with SceneComponent. CYCLE means the parent edge revisits an
 * already visited (package identity, export index) pair. LIMIT means following
 * the edge would exceed the 1024-node attachment chain bound (the requested
 * export plus at most 1023 ancestors). A named socket never changes CONFIRMED
 * into an error: attachment confirms the named socket relationship, while
 * transform reconstruction separately reports named sockets as SOCKET_UNKNOWN
 * because no socket transform semantics are defined.
 */
typedef enum uasset_scene_attachment_state {
    /** Source AttachParent property tag is absent. */
    UASSET_SCENE_ATTACHMENT_ABSENT = 1,
    /** AttachParent is present and stores an explicit null root reference. */
    UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL = 2,
    /** Parent resolved to an export proved SceneComponent with context. */
    UASSET_SCENE_ATTACHMENT_CONFIRMED = 3,
    /** Parent edge cannot be proved or disproved from available data. */
    UASSET_SCENE_ATTACHMENT_UNRESOLVED = 4,
    /** Parent target exists with confirmed incompatible class ancestry. */
    UASSET_SCENE_ATTACHMENT_CONTRADICTORY = 5,
    /** Parent edge revisits an already visited export identity. */
    UASSET_SCENE_ATTACHMENT_CYCLE = 6,
    /** Following the parent edge would exceed the 1024-node chain bound. */
    UASSET_SCENE_ATTACHMENT_LIMIT = 7
} uasset_scene_attachment_state;

/** Structured reason paired with one uasset_scene_attachment_state. */
typedef enum uasset_scene_attachment_reason {
    /** No reason recorded. */
    UASSET_SCENE_ATTACHMENT_REASON_NONE = 0,
    /** AttachParent property tag is absent. */
    UASSET_SCENE_ATTACHMENT_REASON_PARENT_ABSENT = 1,
    /** AttachParent property tag carries SkipSerialize and no value. */
    UASSET_SCENE_ATTACHMENT_REASON_PARENT_TAG_SKIPPED = 2,
    /** AttachParent stores explicit package index zero. */
    UASSET_SCENE_ATTACHMENT_REASON_EXPLICIT_NULL_ROOT = 3,
    /** Parent export is proved SceneComponent with context. */
    UASSET_SCENE_ATTACHMENT_REASON_CONFIRMED_SCENE_COMPONENT = 4,
    /** Imported parent package is not registered in the supplied context. */
    UASSET_SCENE_ATTACHMENT_REASON_IMPORT_PACKAGE_UNREGISTERED = 5,
    /** Registered imported package has no matching export. */
    UASSET_SCENE_ATTACHMENT_REASON_IMPORT_EXPORT_MISSING = 6,
    /** Registered imported package has several matching exports. */
    UASSET_SCENE_ATTACHMENT_REASON_IMPORT_EXPORT_AMBIGUOUS = 7,
    /** Parent class ancestry with context could not be proved or disproved. */
    UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_UNRESOLVED = 8,
    /** Parent class ancestry uses an unsupported layout. */
    UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_UNSUPPORTED = 9,
    /** Parent class ancestry is confirmed incompatible with SceneComponent. */
    UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_MISMATCH = 10,
    /** AttachSocketName tag was skipped so named socket detail is unknown. */
    UASSET_SCENE_ATTACHMENT_REASON_SOCKET_DETAIL_UNKNOWN = 11,
    /** Parent chain revisits an export identity. */
    UASSET_SCENE_ATTACHMENT_REASON_CYCLE = 12,
    /** Parent chain would exceed the 1024-node bound. */
    UASSET_SCENE_ATTACHMENT_REASON_LIMIT = 13
} uasset_scene_attachment_reason;

/**
 * Fixed summary of one resolved attachment chain query.
 *
 * state and reason describe the terminal edge of the chain (the last edge
 * returned by uasset_scene_attachment_chain_get_edge). edge_count is the number
 * of evaluated AttachParent edges and is at least one. start_export_index,
 * start_package_id and start_package identify the requested local export;
 * start_package_id is zero for the local package and start_package borrows the
 * caller's local package handle.
 *
 * On success struct_size is set by the library. Callers may pass zero or a size
 * at least sizeof(uasset_scene_attachment_chain_info). Outputs remain unchanged
 * on error.
 */
typedef struct uasset_scene_attachment_chain_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** Terminal uasset_scene_attachment_state value. */
    uint32_t state;
    /** Terminal uasset_scene_attachment_reason value. */
    uint32_t reason;
    /** Number of evaluated AttachParent edges. */
    uint32_t edge_count;
    /** Requested local export index. */
    uint32_t start_export_index;
    /** Reserved; zero. */
    uint32_t reserved;
    /** Start package identity; zero for the local package. */
    uint64_t start_package_id;
    /** Borrowed start package handle; the caller's local package. */
    const uasset_package* start_package;
} uasset_scene_attachment_chain_info;

/**
 * Fixed description of one resolved AttachParent edge.
 *
 * state and reason describe this edge. parent_tag_state is the stored
 * uasset_scene_field_state of AttachParent; parent_ref and parent_ref_kind
 * retain the stored reference when present. socket_state is the stored
 * uasset_scene_field_state of AttachSocketName; socket_name retains the stored
 * FName reference when present, socket_is_none is nonzero only for the
 * unnumbered FName "None", and resolved socket name text is read separately
 * with uasset_scene_attachment_chain_get_edge_socket_name. Missing or skipped
 * socket tags leave socket_name zeroed and socket_is_none zero.
 *
 * child_* identify the export whose AttachParent produced this edge.
 * parent_* identify the resolved target export when one was resolved, or the
 * borrowed searched registered package for missing/ambiguous export edges.
 * parent_export_index is UINT32_MAX when no single export resolved (absent,
 * explicit-null, unregistered, missing, or ambiguous edges). parent_package_id
 * is zero for local parent targets, the registration identity for external
 * packages, and UINT64_MAX when no package identity is available. parent_package
 * borrows the owning package handle and remains valid only while that package
 * stays alive; the library never retains or releases it. For missing,
 * ambiguous, or unregistered imported edges, parent_package is NULL for
 * unregistered packages and borrows the registered package for missing or
 * ambiguous exports. Concrete parent package and object path spellings are read
 * with the chain path getters.
 *
 * On success struct_size is set by the library. For a destination structure
 * passed to uasset_scene_attachment_chain_get_edge, struct_size may be zero or
 * at least sizeof(uasset_scene_attachment_edge_info); a nonzero smaller size is
 * rejected with UASSET_ERROR_INVALID_ARGUMENT and the destination is unchanged.
 * Outputs remain unchanged on error.
 */
typedef struct uasset_scene_attachment_edge_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** Edge uasset_scene_attachment_state value. */
    uint32_t state;
    /** Edge uasset_scene_attachment_reason value. */
    uint32_t reason;
    /** Stored AttachParent uasset_scene_field_state value. */
    uint32_t parent_tag_state;
    /** Stored AttachParent uasset_reference_kind value. */
    uint32_t parent_ref_kind;
    /** Stored AttachParent package index. */
    int32_t parent_ref;
    /** Child export index that owns this AttachParent edge. */
    uint32_t child_export_index;
    /** Parent export index when resolved, or UINT32_MAX when none. */
    uint32_t parent_export_index;
    /** Package identity owning child_export_index. */
    uint64_t child_package_id;
    /** Parent package identity, or UINT64_MAX when unavailable. */
    uint64_t parent_package_id;
    /** Borrowed package owning child_export_index. */
    const uasset_package* child_package;
    /** Borrowed parent or searched package, or NULL when unavailable. */
    const uasset_package* parent_package;
    /** Stored AttachSocketName uasset_scene_field_state value. */
    uint32_t socket_state;
    /** Stored AttachSocketName FName reference; zeroed when absent/skipped. */
    uasset_name_ref socket_name;
    /** Nonzero when AttachSocketName is present as unnumbered FName "None". */
    uint8_t socket_is_none;
    /** Nonzero when the AttachParent target is an imported reference. */
    uint8_t parent_is_external;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_scene_attachment_edge_info;

/** Opaque owned chain of resolved AttachParent edges. */
typedef struct uasset_scene_attachment_chain uasset_scene_attachment_chain;

/**
 * Queries the AttachParent attachment hierarchy of one local SceneComponent.
 *
 * The start export must be a local SceneComponent whose authoritative class
 * ancestry is confirmed compatible with /Script/Engine.SceneComponent using
 * the supplied context; a mismatch yields UASSET_ERROR_UNSUPPORTED_OPERATION,
 * unresolved ancestry yields UASSET_ERROR_SCHEMA_UNRESOLVED, and an unsupported
 * class layout yields UASSET_ERROR_UNSUPPORTED_OPERATION. The query starts at
 * the requested export and follows only stored AttachParent fields decoded by
 * the strict reflected scene component field decoder. Attachment is never
 * inferred from AttachChildren, actor root components, outer chains, or
 * ownership, and AttachChildren asymmetry is not treated as contradiction.
 *
 * Positive local AttachParent references resolve inside the current package;
 * negative imported references resolve through resolve_object_reference using
 * the optional borrowed context, recursively traversing packages already
 * registered in that context. No files are opened and no directory scanning
 * occurs; NULL context is local-only and leaves imported parents unresolved as
 * unregistered. Every resolved parent export must be proved SceneComponent
 * through the authoritative ancestry engine with the supplied context. Cycles
 * are detected across (package identity, export index) pairs and chains are
 * bounded to 1024 nodes. Malformed stored properties or references fail with a
 * structured error and leave *out unchanged.
 *
 * On success *out receives an owned chain handle released with
 * uasset_scene_attachment_chain_release. Existing AttachChildren references
 * remain available through the separate scene component fields API.
 *
 * @param package Non-NULL local package handle.
 * @param export_index Local export index of the starting scene component.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Receives the owned chain handle on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_query_scene_component_attachment_chain(
    const uasset_package* package, uint32_t export_index, uasset_external_schema_context* context,
    uasset_scene_attachment_chain** out, uasset_error* error);

/**
 * Copies the fixed attachment chain summary.
 *
 * @param chain Queried attachment chain handle.
 * @param out Destination summary; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_attachment_chain_get_info(
    const uasset_scene_attachment_chain* chain, uasset_scene_attachment_chain_info* out,
    uasset_error* error);

/**
 * Copies one fixed AttachParent edge description in start-to-root order.
 *
 * @param chain Queried attachment chain handle.
 * @param edge_index Zero-based edge index.
 * @param out Destination edge summary; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_attachment_chain_get_edge(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index,
    uasset_scene_attachment_edge_info* out, uasset_error* error);

/**
 * Copies one edge's resolved socket name text from its owning package.
 *
 * Absent or skipped AttachSocketName yields an empty owned string. The named
 * socket is reported as relationship detail only; no socket transform semantics
 * are implied.
 *
 * @param chain Queried attachment chain handle.
 * @param edge_index Zero-based edge index.
 * @param out_name Receives owned UTF-8 text released with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_attachment_chain_get_edge_socket_name(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index, uasset_string* out_name,
    uasset_error* error);

/**
 * Copies one edge's resolved or imported parent package path spelling.
 *
 * The string is empty when the edge has no parent path (absent, skipped, or
 * explicit null edges). It retains the registered spelling for externally
 * resolved packages or the canonical import-derived package path.
 *
 * @param chain Queried attachment chain handle.
 * @param edge_index Zero-based edge index.
 * @param out_path Receives owned UTF-8 path released with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_attachment_chain_get_edge_parent_package_path(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index, uasset_string* out_path,
    uasset_error* error);

/**
 * Copies one edge's canonical parent object path spelling.
 *
 * For resolved local and external parents this is the derived canonical object
 * path. For unresolved imported parents it is the canonical import-derived
 * object path. It is empty for absent, skipped, and explicit null edges.
 *
 * @param chain Queried attachment chain handle.
 * @param edge_index Zero-based edge index.
 * @param out_path Receives owned UTF-8 path released with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_attachment_chain_get_edge_parent_object_path(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index, uasset_string* out_path,
    uasset_error* error);

/**
 * Releases a queried attachment chain handle. NULL is accepted.
 *
 * @param chain Handle to release, or NULL.
 */
UASSET_API void uasset_scene_attachment_chain_release(uasset_scene_attachment_chain* chain);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H */

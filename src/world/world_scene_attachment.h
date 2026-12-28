// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "world/world_scene_semantics.h"
#include "world/world_scene_transform.h"

struct uasset_external_schema_context;

namespace libuasset {

/** Strict decoder section name shared by world scene attachment errors. */
inline constexpr const char* GWorldSceneAttachmentSection = "world-scene-attachment";

/** Resolution state of one AttachParent edge. */
enum class SceneAttachmentState : std::uint32_t {
    /** AttachParent tag is absent. */
    absent = 1,
    /** AttachParent is present and stores explicit null. */
    explicit_null = 2,
    /** Parent export is proved SceneComponent with context. */
    confirmed = 3,
    /** Edge cannot be proved or disproved from available data. */
    unresolved = 4,
    /** Parent exists with confirmed incompatible class ancestry. */
    contradictory = 5,
    /** Parent edge revisits an export identity. */
    cycle = 6,
    /** Parent edge would exceed the shared chain bound. */
    limit = 7
};

/** Structured reason paired with one SceneAttachmentState. */
enum class SceneAttachmentReason : std::uint32_t {
    /** No reason recorded. */
    none = 0,
    /** AttachParent tag is absent. */
    parent_absent = 1,
    /** AttachParent tag is skipped. */
    parent_tag_skipped = 2,
    /** AttachParent stores explicit null. */
    explicit_null_root = 3,
    /** Parent export is proved SceneComponent with context. */
    confirmed_scene_component = 4,
    /** Imported package is unregistered. */
    import_package_unregistered = 5,
    /** Registered imported package has no matching export. */
    import_export_missing = 6,
    /** Registered imported package has several matching exports. */
    import_export_ambiguous = 7,
    /** Parent ancestry could not be proved or disproved. */
    ancestry_unresolved = 8,
    /** Parent ancestry uses an unsupported layout. */
    ancestry_unsupported = 9,
    /** Parent ancestry is confirmed incompatible with SceneComponent. */
    ancestry_mismatch = 10,
    /** Skipped socket tag leaves named socket detail unknown. */
    socket_detail_unknown = 11,
    /** Chain revisits an export identity. */
    cycle = 12,
    /** Chain would exceed the shared bound. */
    limit = 13
};

/** Local ref kind mirroring uasset_reference_kind without public API dependency. */
enum class SceneReferenceKind : std::uint32_t {
    /** Package index zero. */
    null_reference = 0,
    /** Positive export reference. */
    export_reference = 1,
    /** Negative import reference. */
    import_reference = 2,
    /** Invalid or unclassified reference. */
    invalid = 3
};

/** Internal identity and provenance of one local or external package node. */
struct SceneAttachmentNodeContext {
    /** Borrowed internal package. */
    const Package* package = nullptr;
    /** Borrowed public package handle. */
    const void* handle = nullptr;
    /** Context package identity: zero local, registration id external. */
    std::uint64_t package_id = UINT64_MAX;
    /** Borrowed local export index. */
    std::uint32_t export_index = UINT32_MAX;
    /** Package path spelling used for path derivation and diagnostics. */
    std::string package_path;
    /** Canonical object path when derived. */
    std::string object_path;
};

/** One resolved parent edge classification shared by query and transform. */
struct SceneParentEdge {
    /** Edge state. */
    SceneAttachmentState state = SceneAttachmentState::unresolved;
    /** Edge reason. */
    SceneAttachmentReason reason = SceneAttachmentReason::none;
    /** Stored AttachParent presence state. */
    SceneFieldState parent_tag_state = SceneFieldState::absent;
    /** Stored AttachParent reference. */
    std::int32_t parent_ref = 0;
    /** Internal classification of parent_ref. */
    SceneReferenceKind parent_ref_kind = SceneReferenceKind::invalid;
    /** Stored AttachSocketName presence state. */
    SceneFieldState socket_state = SceneFieldState::absent;
    /** Stored AttachSocketName reference. */
    NameRef socket_name{};
    /** Resolved socket name text when present. */
    std::string socket_name_text;
    /** True for unnumbered FName "None". */
    bool socket_is_none = false;
    /** True when the parent reference is imported. */
    bool parent_is_external = false;
    /** Child export identity. */
    SceneAttachmentNodeContext child;
    /** Parent target identity when resolved or searched. */
    SceneAttachmentNodeContext parent;
    /** Parent package path spelling. */
    std::string parent_path;
    /** Canonical parent object path spelling. */
    std::string parent_object_path;
    /** True when a caller boundary frame satisfied an imported edge. */
    bool boundary_applied = false;
    /** Caller boundary frame when boundary_applied is true. */
    SceneTransformBoundaryFrame boundary;
};

/** Complete attachment chain query result. */
struct SceneAttachmentResult {
    /** Terminal chain state. */
    SceneAttachmentState state = SceneAttachmentState::unresolved;
    /** Terminal chain reason. */
    SceneAttachmentReason reason = SceneAttachmentReason::none;
    /** Start export context. */
    SceneAttachmentNodeContext start;
    /** Evaluated edges in start-to-root order. */
    std::vector<SceneParentEdge> edges;
};

/** Outcome of proving one class reference against SceneComponent with context. */
enum class SceneClassProofOutcome : std::uint32_t {
    /** Authoritative ancestry confirmed compatible. */
    proved = 1,
    /** Authoritative ancestry confirmed incompatible. */
    mismatch = 2,
    /** Authoritative ancestry could not be proved or disproved. */
    unresolved = 3,
    /** Authoritative ancestry uses an unsupported layout. */
    unsupported = 4
};

/** One visited node and edge produced by shared attachment traversal. */
struct SceneAttachmentTraversalNode {
    /** Node export identity. */
    SceneAttachmentNodeContext identity;
    /** Decoded transform/attachment fields for this export. */
    SceneTransformNode fields;
    /** Edge to its AttachParent. */
    SceneParentEdge edge;
};

/** Returns true when all three absolute flags are present and explicitly true. */
bool all_channels_absolute(const SceneTransformNode& fields) noexcept;

/** Shared attachment traversal options. */
struct SceneAttachmentTraversalOptions {
    /** Follow confirmed parent edges regardless of all-absolute flags (query mode). */
    bool follow_all_parent_edges = false;
    /** Prove confirmed parents immediately and stop on unproved ancestry. */
    bool prove_parents_immediately = false;
    /** Optional caller boundary frames applied only to unresolved imports. */
    const std::vector<SceneTransformBoundaryFrame>* boundary_frames = nullptr;
};

/**
 * Proves one live export instance against SceneComponent using authoritative ancestry.
 *
 * @param node Export identity and package.
 * @param context Optional external schema context.
 * @param out Receives the proof outcome.
 * @return Empty Status, or a structured error on malformed stored data.
 */
Status prove_scene_component_with_context(const SceneAttachmentNodeContext& node,
                                          const uasset_external_schema_context* context,
                                          SceneClassProofOutcome& out);

/**
 * Proves a start export is a live SceneComponent, mapping proofs to statuses.
 *
 * @param start Start export identity.
 * @param context Optional external schema context.
 * @return Empty Status when proved, or a classified start-proof error.
 */
Status prove_start_scene_component(const SceneAttachmentNodeContext& start,
                                   const uasset_external_schema_context* context);

/**
 * Traverses an AttachParent chain shared by attachment query and transforms.
 *
 * @param start Start export identity.
 * @param context Optional external schema context.
 * @param options Traversal policy and optional boundary frames.
 * @param out Receives visited nodes in start-to-root order.
 * @return Empty Status or a structured failure for malformed stored data.
 */
Status traverse_scene_attachment_chain(const SceneAttachmentNodeContext& start,
                                       const uasset_external_schema_context* context,
                                       const SceneAttachmentTraversalOptions& options,
                                       std::vector<SceneAttachmentTraversalNode>& out);

/**
 * Queries the resolved AttachParent chain of one local SceneComponent.
 *
 * @param package Local package handle.
 * @param export_index Starting local export index.
 * @param context Optional external schema context.
 * @param out Receives the chain result on success.
 * @return Empty Status, or a structured failure status.
 */
Status query_scene_attachment_chain(const Package& package, const void* local_handle,
                                    std::uint32_t export_index,
                                    const uasset_external_schema_context* context,
                                    SceneAttachmentResult& out);

} // namespace libuasset

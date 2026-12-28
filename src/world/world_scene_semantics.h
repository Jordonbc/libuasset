// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace libuasset {

/** Strict decoder section name shared by world scene semantics errors. */
inline constexpr const char* GWorldSceneSemanticsSection = "world-scene-semantics";

/** Tri-state outcome of a class ancestry proof. */
enum class ClassProof : std::uint32_t {
    /** The class chain contains the requested base class. */
    proved = 1U,
    /** The local class chain terminated without the base class. */
    mismatch = 2U,
    /** The chain reached an unresolved import or cycle before proving or disproving. */
    unproved = 3U
};

/** Availability of one reflected level actors array. */
enum class LevelActorListState : std::uint32_t { stored = 1U, absent = 2U, skipped = 3U };

/** Decoded reflected ULevel Actors membership snapshot. */
struct LevelActorListDecode {
    LevelActorListState state = LevelActorListState::absent;
    std::vector<std::int32_t> actor_refs;
};

/** Stored containment classification for a proved Actor export. */
enum class ActorContainmentState : std::uint32_t {
    unknown = 0U,
    local_level = 1U,
    external_package = 2U,
    other = 3U
};

/** Decoded containment query result. */
struct ActorContainmentDecode {
    ActorContainmentState state = ActorContainmentState::unknown;
    bool has_local_level_outer = false;
    std::uint32_t outer_export_index = 0U;
    std::int32_t outer_ref = 0;
};

/** Component owner classification. */
enum class ComponentOwnerState : std::uint32_t {
    not_actor = 0U,
    local_actor = 1U,
    unresolved_import = 2U,
    local_unproved = 3U
};

/** Decoded component owner query result. */
struct ComponentOwnerDecode {
    ComponentOwnerState state = ComponentOwnerState::not_actor;
    bool has_actor_export = false;
    std::uint32_t actor_export_index = 0U;
    std::int32_t actor_ref = 0;
};

/** Actor root component resolution state. */
enum class ActorRootState : std::uint32_t {
    absent = 1U,
    skipped = 2U,
    null_reference = 3U,
    import = 4U,
    local_unproved = 5U,
    confirmed = 6U
};

/** Decoded actor root resolution result. */
struct ActorRootDecode {
    ActorRootState state = ActorRootState::absent;
    bool has_root_export = false;
    std::uint32_t root_export_index = 0U;
    std::int32_t root_ref = 0;
};

/** Presence state of one reflected scene component field. */
enum class SceneFieldState : std::uint8_t { absent = 0U, present = 1U, skipped = 2U };

/** Rotation representation of one decoded relative rotation struct. */
enum class SceneRotationRepresentation : std::uint32_t { none = 0U, rotator = 1U, quaternion = 2U };

/** Fixed decoded reflected scene component profile. */
struct SceneComponentFieldsDecode {
    SceneFieldState attach_parent_state = SceneFieldState::absent;
    SceneFieldState attach_socket_name_state = SceneFieldState::absent;
    SceneFieldState relative_location_state = SceneFieldState::absent;
    SceneFieldState relative_rotation_state = SceneFieldState::absent;
    SceneFieldState relative_scale3d_state = SceneFieldState::absent;
    SceneFieldState absolute_location_state = SceneFieldState::absent;
    SceneFieldState absolute_rotation_state = SceneFieldState::absent;
    SceneFieldState absolute_scale_state = SceneFieldState::absent;
    SceneFieldState attach_children_state = SceneFieldState::absent;
    SceneRotationRepresentation rotation_representation = SceneRotationRepresentation::none;
    std::int32_t attach_parent_ref = 0;
    bool has_attach_parent_ref = false;
    NameRef attach_socket_name{};
    bool is_socket_name_none = false;
    bool relative_location_decoded = false;
    double relative_location[3] = {};
    bool relative_rotation_decoded = false;
    double relative_rotation[4] = {};
    bool relative_scale3d_decoded = false;
    double relative_scale3d[3] = {};
    bool absolute_location_decoded = false;
    bool absolute_location_value = false;
    bool absolute_rotation_decoded = false;
    bool absolute_rotation_value = false;
    bool absolute_scale_decoded = false;
    bool absolute_scale_value = false;
    bool attach_children_decoded = false;
    std::vector<std::int32_t> attach_children;
};

/** Owned authoritative tagged frame plus its export payload and parsed stream. */
struct ExportPropertyFrame {
    std::uint32_t export_index = 0U;
    std::uint64_t stream_offset = 0U;
    std::uint64_t stream_length = 0U;
    std::span<const std::uint8_t> payload;
    std::vector<TaggedPropertyTag> properties;
};

/**
 * Computes the stored super_index chain of a local class export.
 *
 * @param package Source package.
 * @param export_index Local export whose class is inspected.
 * @param base_path Expected base class object path.
 * @return proved when the class chain hits base_path, mismatch when the local
 * chain ends elsewhere, or unproved when the chain reaches an import/cycle.
 */
ClassProof export_class_proof(const Package& package, std::uint32_t export_index,
                              std::string_view base_path);

/**
 * Computes the stored super_index chain of an arbitrary class reference.
 *
 * @param package Source package.
 * @param class_ref Class package index (import or local export).
 * @param base_path Expected base class object path.
 * @return proved, mismatch, or unproved.
 */
ClassProof class_ref_proof(const Package& package, std::int32_t class_ref,
                           std::string_view base_path);

/**
 * Reads and validates the authoritative tagged frame of one export.
 *
 * @param package Source package.
 * @param export_index Export whose property frame is read.
 * @return Owned frame or a classified error.
 */
ValueResult<ExportPropertyFrame> read_authoritative_property_frame(const Package& package,
                                                                   std::uint32_t export_index);

/**
 * Decodes the reflected-level actors list through the strict decoder.
 *
 * @param package Source package.
 * @param export_index Export index expected to be a proved Level.
 * @return Decoded snapshot or a classified error.
 */
ValueResult<LevelActorListDecode> decode_level_reflected_actors(const Package& package,
                                                                std::uint32_t export_index);

/**
 * Queries the containment of a proved Actor export.
 *
 * @param package Source package.
 * @param export_index Export index expected to be a proved Actor.
 * @return Decoded containment result or a classified error.
 */
ValueResult<ActorContainmentDecode> query_actor_containment(const Package& package,
                                                            std::uint32_t export_index);

/**
 * Queries the owning Actor of a proved ActorComponent export.
 *
 * @param package Source package.
 * @param export_index Export index expected to be a proved ActorComponent.
 * @return Decoded owner result or a classified error.
 */
ValueResult<ComponentOwnerDecode> query_component_owner(const Package& package,
                                                        std::uint32_t export_index);

/**
 * Resolves the strict reflected RootComponent of a proved Actor export.
 *
 * @param package Source package.
 * @param export_index Export index expected to be a proved Actor.
 * @return Decoded root resolution or a classified error.
 */
ValueResult<ActorRootDecode> resolve_actor_root_component(const Package& package,
                                                          std::uint32_t export_index);

/**
 * Decodes the documented reflected scene component field profile.
 *
 * @param package Source package.
 * @param export_index Export whose authoritative tagged frame is read.
 * @return Decoded profile or a classified error.
 */
ValueResult<SceneComponentFieldsDecode> decode_scene_component_fields(const Package& package,
                                                                      std::uint32_t export_index);

/**
 * Classifies a raw package index against the package tables.
 *
 * @param package Source package.
 * @param raw Raw package index.
 * @return Classification result; invalid when out of table range.
 */
PackageIndexClassification classify_reference(const Package& package, std::int32_t raw);

/**
 * Classifies a package path as an OFPA external actor content bundle/EDL.
 *
 * @param package_path Stored package path text.
 * @return True when the path classifies as an OFPA external actors content
 * bundle or EDL package.
 */
bool is_external_actor_package_path(std::string_view package_path);

} // namespace libuasset

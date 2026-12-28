// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "world/class_ancestry.h"
#include "world/world_partition_ofpa_references.h"
#include "world/world_partition_versions.h"
#include "world/world_semantic_constants.h"

/** Opaque public external schema context used for optional package lookup. */
struct uasset_external_schema_context;

namespace libuasset {

/** Strict section name shared by external actor package inspection errors. */
inline constexpr const char* GWorldExternalActorSection = "world-external-actor";

/** Private package classification; translated explicitly by the C adapter. */
enum class ExternalActorPackageState {
    /** Classification could not be established from available evidence. */
    unresolved,
    /** External actor layout with one proved Actor export. */
    external_actor_package,
    /** External object layout with no proved Actor export. */
    external_object_package,
    /** Package path has no OFPA external root. */
    not_external_package,
    /** Path/content evidence contradicts the expected layout. */
    contradictory
};

/** Private ActorMetaData descriptor availability; translated explicitly by the C adapter. */
enum class ExternalActorDescriptorState {
    /** No exact ActorMetaDataClass/ActorMetaData tags are present. */
    absent,
    /** Tags are present but required descriptor gate streams are unavailable. */
    unavailable,
    /** Tag pairing, payload or descriptor decoding is malformed. */
    malformed,
    /** Descriptor payload decoded successfully. */
    decoded
};

/** Private descriptor blocker flags; translated explicitly by the C adapter. */
enum class ExternalActorDescriptorBlocker : std::uint32_t {
    /** No descriptor blocker recorded. */
    none = 0U,
    /** Neither exact tag key was present. */
    missing_tags = 1U << 0U,
    /** An exact tag key was present without its pair. */
    unpaired_tags = 1U << 1U,
    /** An exact tag key or registry match was duplicated. */
    duplicate_tags = 1U << 2U,
    /** Base64, custom-version container, tag content or descriptor fields are malformed. */
    malformed_metadata = 1U << 3U,
    /** Required descriptor gate streams were absent or incomplete. */
    missing_gates = 1U << 4U,
    /** A stored or caller gate value was negative or newer than supported. */
    unsupported_gates = 1U << 5U,
    /** A complete gate set was present but descriptor payload decoding failed. */
    decode_failure = 1U << 6U
};

/** Combines two private descriptor blocker flags. */
constexpr ExternalActorDescriptorBlocker operator|(ExternalActorDescriptorBlocker left,
                                                   ExternalActorDescriptorBlocker right) noexcept {
    return static_cast<ExternalActorDescriptorBlocker>(static_cast<std::uint32_t>(left) |
                                                       static_cast<std::uint32_t>(right));
}

/** Adds private descriptor blocker flags in place. */
inline ExternalActorDescriptorBlocker& operator|=(ExternalActorDescriptorBlocker& left,
                                                  ExternalActorDescriptorBlocker right) noexcept {
    left = left | right;
    return left;
}

/** Returns true when mask contains any bit from flag. */
constexpr bool has_descriptor_blocker(ExternalActorDescriptorBlocker mask,
                                      ExternalActorDescriptorBlocker flag) noexcept {
    return (static_cast<std::uint32_t>(mask) & static_cast<std::uint32_t>(flag)) != 0U;
}

/** One unresolved or unsupported Actor candidate export. */
struct ExternalActorCandidate {
    /** Package-local export index of the candidate. */
    std::uint32_t export_index = 0U;
    /** Authoritative class ancestry state for the candidate. */
    ClassAncestryState ancestry_state = ClassAncestryState::unresolved;
    /** Structured class ancestry reason for the candidate. */
    ClassAncestryReason ancestry_reason = ClassAncestryReason::none;
};

/** Result of inspecting one standalone package for external actor semantics. */
struct ExternalActorPackageInspection {
    /** Package classification outcome. */
    ExternalActorPackageState package_state = ExternalActorPackageState::unresolved;
    /** Classified OFPA path kind, or none. */
    OfpaPackageKind path_kind = OfpaPackageKind::none;
    /** Inferred packaging scheme value when has_path_scheme is true. */
    std::uint32_t path_scheme = 0U;
    /** True when the base filename implied a packaging scheme. */
    bool has_path_scheme = false;
    /** Package summary name text. */
    std::string package_name;
    /** Number of package-local exports inspected. */
    std::uint32_t export_count = 0U;
    /** Number of exports whose class ancestry proves Actor compatibility. */
    std::uint32_t proved_actor_count = 0U;
    /** Number of exports whose class ancestry proves Actor incompatibility. */
    std::uint32_t proved_non_actor_count = 0U;
    /** Number of unresolved or unsupported Actor candidates. */
    std::uint32_t unresolved_candidate_count = 0U;
    /** Number of unsupported Actor candidates. */
    std::uint32_t unsupported_candidate_count = 0U;
    /** Unique proved Actor export index, or the shared no-export sentinel. */
    std::uint32_t unique_actor_export_index = GWorldNoExport;
    /** Unresolved and unsupported Actor candidates in export order. */
    std::vector<ExternalActorCandidate> unresolved_candidates;
    /** True when unique Actor export identity text was resolved. */
    bool has_actor_identity = false;
    /** Canonical export object path of the unique Actor export. */
    std::string actor_object_path;
    /** Stored export object name of the unique Actor export. */
    std::string actor_object_name;
    /** Concrete canonical instance class path of the unique Actor export. */
    std::string ancestry_class_path;
    /** True when a single exact ActorMetaDataClass tag text is available. */
    bool has_metadata_class_text = false;
    /** Exact ActorMetaDataClass tag text when unambiguous. */
    std::string metadata_class_text;
    /** Descriptor availability state before any caller decode step. */
    ExternalActorDescriptorState descriptor_state = ExternalActorDescriptorState::absent;
    /** Descriptor blocker bitmask. */
    ExternalActorDescriptorBlocker descriptor_blockers = ExternalActorDescriptorBlocker::none;
    /** True when caller/public code should attempt descriptor decoding. */
    bool descriptor_decode_pending = false;
    /** Parsed descriptor payload bytes when descriptor_decode_pending is true. */
    std::vector<std::uint8_t> descriptor_payload;
    /** Effective validated gate versions when descriptor_decode_pending is true. */
    WorldPartitionVersions descriptor_versions;
};

/**
 * Inspects one standalone package for external actor/object semantics.
 *
 * The caller must validate explicit_versions before passing a non-null pointer;
 * only packages already registered in context are consulted for imported
 * class ancestry. No filesystem or package loading occurs.
 *
 * @param package Package whose summary path, exports and registry metadata are inspected.
 * @param local_handle Borrowed public package handle for ancestry provenance.
 * @param explicit_versions Optional validated explicit descriptor gate versions.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @return Inspection result or a structured fatal error for malformed stored data.
 */
ValueResult<ExternalActorPackageInspection>
inspect_external_actor_package(const Package& package, const void* local_handle,
                               const WorldPartitionVersions* explicit_versions,
                               const uasset_external_schema_context* context);

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "world/world_partition_versions.h"

namespace libuasset {

/** One decoded ActorMetaData custom-version entry. */
struct ActorMetaDataVersion {
    /** Custom-version key GUID. */
    Guid key;
    /** Stored numeric version. */
    std::int32_t version = 0;
};

/** Detailed validation classification for ActorMetaData custom-version entries. */
struct ActorMetaDataVersionReport {
    /** Total number of entries. */
    std::uint32_t total_count = 0U;
    /** Number of entries whose key has a documented gate maximum. */
    std::uint32_t known_count = 0U;
    /** Number of entries whose key has no documented gate maximum. */
    std::uint32_t unknown_count = 0U;
    /** Known entries whose version is below the documented maximum gate. */
    std::uint32_t historical_count = 0U;
    /** Documented known gate keys missing from the container. */
    std::uint32_t missing_count = 0U;
    /** Nonzero when a duplicate custom-version key was present. */
    bool duplicate_key = false;
};

/** Decoded ActorMetaData tag wrapper content. */
struct ActorMetaDataParsed {
    /** Embedded custom-version entries in wire order. */
    std::vector<ActorMetaDataVersion> versions;
    /** Opaque actor descriptor payload bytes. */
    std::vector<std::uint8_t> descriptor;
};

/**
 * Parses the Base64 ActorMetaData tag wrapper.
 *
 * @param base64 Base64 tag text.
 * @return Parsed versions and descriptor payload or error.
 */
ValueResult<ActorMetaDataParsed> parse_actor_metadata_base64(std::string_view base64);

/**
 * Validates ActorMetaData custom-version entries against documented maxima.
 *
 * @param versions Entries to validate.
 * @param out_opaque_reason Receives a human-readable classification reason.
 * @return Empty Status when structurally acceptable (including unknown keys),
 *         or unsupported_version for negative/newer-than-supported known keys
 *         and malformed_structure for duplicate keys.
 */
Status validate_actor_metadata_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        std::string& out_opaque_reason);

/**
 * Classifies ActorMetaData custom-version entries without dropping unknown keys.
 *
 * Duplicate keys are reported through duplicate_key; negative/newer versions
 * are rejected as unsupported_version.
 */
Status inspect_actor_metadata_versions(const std::vector<ActorMetaDataVersion>& versions,
                                       ActorMetaDataVersionReport& out_report,
                                       std::string& out_opaque_reason);

/** Result of checking ActorMetaData registry tags against package/descriptor data. */
struct ActorMetaDataConsistency {
    /** ActorMetaDataClass tag text is non-empty. */
    bool has_class_path = false;
    /** True when the decoded descriptor carried BaseClass. */
    bool has_descriptor_base_class = false;
    /** True when the decoded descriptor carried NativeClass. */
    bool has_descriptor_native_class = false;
    /** ActorMetaDataClass matches decoded descriptor BaseClass. */
    bool class_matches_base_class = false;
    /** ActorMetaDataClass matches decoded descriptor NativeClass. */
    bool class_matches_native_class = false;
    /** All World Partition gate streams were supplied with supported values. */
    bool descriptor_decoded = false;
};

/**
 * Checks ActorMetaDataClass against the decoded descriptor class fields.
 *
 * The descriptor payload is decoded only when all World Partition gate
 * streams are present and within supported maxima; otherwise the consistency
 * result reports only the class-path presence. Descriptor class fields are
 * never synthesized when absent from the payload.
 *
 * @param package Package supplying byte order and names for the descriptor.
 * @param class_path ActorMetaDataClass tag text.
 * @param descriptor Parsed ActorMetaData wrapper content.
 * @param versions Explicit gate values (all descriptor streams required).
 * @return Consistency result or decode error.
 */
ValueResult<ActorMetaDataConsistency>
check_actor_metadata_consistency(const Package& package, std::string_view class_path,
                                 const ActorMetaDataParsed& descriptor,
                                 const WorldPartitionVersions& versions);

/**
 * Validates explicit World Partition gate streams before descriptor branching.
 *
 * Negative present stream values are rejected. When require_descriptor_streams
 * is true, the four streams used by descriptor layout selection
 * (fortnite_main, fortnite_season, ue5_release, ue5_main) must be present and
 * within their highest documented gate values; absent streams fail closed
 * instead of guessing an older branch. Other present streams are only checked
 * for nonnegative values because their supported maxima are not enumerated.
 *
 * @param versions Explicit gate values supplied by the caller.
 * @param require_descriptor_streams True to require the four descriptor streams.
 * @return Empty Status when valid, or unsupported_version Error.
 */
Status validate_world_partition_gate_versions(const WorldPartitionVersions& versions,
                                              bool require_descriptor_streams);

} // namespace libuasset

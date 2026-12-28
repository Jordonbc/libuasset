// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "package/package_sections.h"

namespace libuasset {

/** Registry ActorMetaData tag pairing classification. */
enum class RegistryMetadataState {
    /** Neither ActorMetaDataClass nor ActorMetaData tag is present. */
    no_match = 0,
    /** Both tags are present exactly once and parsed successfully. */
    valid = 1,
    /** A metadata tag is duplicated or unpaired. */
    malformed = 2,
};

/** Structured reason for one malformed registry metadata tag pairing. */
enum class RegistryMetadataPairingReason {
    /** No malformed pairing applies. */
    none = 0,
    /** Both tag keys were duplicated. */
    duplicate_both = 1,
    /** The ActorMetaDataClass key was duplicated with metadata present. */
    duplicate_class = 2,
    /** The ActorMetaData key was duplicated with class present. */
    duplicate_metadata = 3,
    /** The ActorMetaDataClass key was duplicated with metadata absent. */
    duplicate_class_missing_metadata = 4,
    /** The ActorMetaData key was duplicated with class absent. */
    duplicate_metadata_missing_class = 5,
    /** Exactly one class tag was present without metadata. */
    class_missing_metadata = 6,
    /** Exactly one metadata tag was present without class. */
    metadata_missing_class = 7,
};

/** Shared classification result for one registry object's metadata tags. */
struct RegistryMetadataClassification {
    /** Pairing classification outcome. */
    RegistryMetadataState state = RegistryMetadataState::no_match;
    /** Structured malformed pairing reason when state is malformed. */
    RegistryMetadataPairingReason pairing_reason = RegistryMetadataPairingReason::none;
    /** First ActorMetaDataClass tag value when present. */
    std::string class_text;
    /** First ActorMetaData tag value when present. */
    std::string metadata_text;
    /** Number of exact ActorMetaDataClass tags seen. */
    std::uint32_t class_tag_count = 0U;
    /** Number of exact ActorMetaData tags seen. */
    std::uint32_t metadata_tag_count = 0U;
    /** True when at least one ActorMetaDataClass tag was seen. */
    bool has_class_tag = false;
    /** True when exactly one ActorMetaDataClass tag was seen. */
    bool has_single_class_tag = false;
    /** True when at least one ActorMetaData tag was seen. */
    bool has_metadata_tag = false;
    /** Diagnostic message for malformed pairing. */
    std::string message;
};

/**
 * Classifies the ActorMetaDataClass/ActorMetaData tag pair on one registry
 * object without aborting a caller's discovery pass.
 *
 * @param tags Tags attached to one registry object.
 * @return Pairing state plus first tag values and malformed diagnostics.
 */
RegistryMetadataClassification
classify_registry_metadata_tags(const std::vector<RegistryTag>& tags);

} // namespace libuasset

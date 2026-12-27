// SPDX-License-Identifier: MPL-2.0

#pragma once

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
    /** The ActorMetaData Base64 payload could not be parsed. */
    parse_error = 3,
};

/** Shared classification result for one registry object's metadata tags. */
struct RegistryMetadataClassification {
    /** Pairing classification outcome. */
    RegistryMetadataState state = RegistryMetadataState::no_match;
    /** First ActorMetaDataClass tag value when present. */
    std::string class_text;
    /** First ActorMetaData tag value when present. */
    std::string metadata_text;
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
RegistryMetadataClassification classify_registry_metadata_tags(
    const std::vector<RegistryTag>& tags);

} // namespace libuasset

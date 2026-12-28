// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_registry.h"

#include <cstdint>
#include <string>

namespace libuasset {
namespace {

constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";

} // namespace

RegistryMetadataClassification
classify_registry_metadata_tags(const std::vector<RegistryTag>& tags) {
    RegistryMetadataClassification result;
    std::uint32_t class_tag_count = 0U;
    std::uint32_t metadata_tag_count = 0U;
    for (const RegistryTag& tag : tags) {
        const std::string key = tag.key.to_utf8();
        if (key == GActorMetaDataClassKey) {
            ++class_tag_count;
            if (class_tag_count == 1U) {
                result.class_text = tag.value.to_utf8();
            }
        } else if (key == GActorMetaDataKey) {
            ++metadata_tag_count;
            if (metadata_tag_count == 1U) {
                result.metadata_text = tag.value.to_utf8();
            }
        }
    }
    result.class_tag_count = class_tag_count;
    result.metadata_tag_count = metadata_tag_count;
    result.has_class_tag = class_tag_count != 0U;
    result.has_single_class_tag = class_tag_count == 1U;
    result.has_metadata_tag = metadata_tag_count != 0U;
    if (!result.has_class_tag && !result.has_metadata_tag) {
        return result;
    }
    const bool duplicate_class = class_tag_count > 1U;
    const bool duplicate_metadata = metadata_tag_count > 1U;
    const bool missing_class = class_tag_count == 0U;
    const bool missing_metadata = metadata_tag_count == 0U;
    if (!duplicate_class && !duplicate_metadata && !missing_class && !missing_metadata) {
        result.state = RegistryMetadataState::valid;
        return result;
    }
    result.state = RegistryMetadataState::malformed;
    if (duplicate_class && duplicate_metadata) {
        result.pairing_reason = RegistryMetadataPairingReason::duplicate_both;
        result.message = "Actor registry metadata tag keys are duplicated";
    } else if (duplicate_class && missing_metadata) {
        result.pairing_reason = RegistryMetadataPairingReason::duplicate_class_missing_metadata;
        result.message =
            "ActorMetaDataClass tags are duplicated and the ActorMetaData tag is missing";
    } else if (duplicate_metadata && missing_class) {
        result.pairing_reason = RegistryMetadataPairingReason::duplicate_metadata_missing_class;
        result.message =
            "ActorMetaData tags are duplicated and the ActorMetaDataClass tag is missing";
    } else if (duplicate_class) {
        result.pairing_reason = RegistryMetadataPairingReason::duplicate_class;
        result.message = "ActorMetaDataClass tag is duplicated";
    } else if (duplicate_metadata) {
        result.pairing_reason = RegistryMetadataPairingReason::duplicate_metadata;
        result.message = "ActorMetaData tag is duplicated";
    } else if (missing_class) {
        result.pairing_reason = RegistryMetadataPairingReason::metadata_missing_class;
        result.message = "ActorMetaDataClass tag is missing while ActorMetaData is present";
    } else {
        result.pairing_reason = RegistryMetadataPairingReason::class_missing_metadata;
        result.message = "ActorMetaData tag is missing while ActorMetaDataClass is present";
    }
    return result;
}

} // namespace libuasset

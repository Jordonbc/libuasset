// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_registry.h"

#include <cstdint>
#include <string>

namespace libuasset {
namespace {

constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";

} // namespace

RegistryMetadataClassification classify_registry_metadata_tags(
    const std::vector<RegistryTag>& tags) {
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
    result.has_class_tag = class_tag_count != 0U;
    result.has_single_class_tag = class_tag_count == 1U;
    result.has_metadata_tag = metadata_tag_count != 0U;
    if (!result.has_class_tag && !result.has_metadata_tag) {
        return result;
    }
    if (class_tag_count > 1U || metadata_tag_count > 1U) {
        result.state = RegistryMetadataState::malformed;
        result.message = "Actor registry metadata tag key is duplicated";
        return result;
    }
    if (class_tag_count == 0U || metadata_tag_count == 0U) {
        result.state = RegistryMetadataState::malformed;
        result.message = class_tag_count == 0U
                             ? "ActorMetaDataClass tag is missing while ActorMetaData is present"
                             : "ActorMetaData tag is missing while ActorMetaDataClass is present";
        return result;
    }
    result.state = RegistryMetadataState::valid;
    return result;
}

} // namespace libuasset

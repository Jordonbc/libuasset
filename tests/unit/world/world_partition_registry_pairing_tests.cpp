// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_registry.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

libuasset::RegistryTag make_tag(const char* key, const char* value) {
    libuasset::RegistryTag tag;
    libuasset::ValueResult<libuasset::FString> parsed_key = libuasset::FString::from_ascii(key);
    libuasset::ValueResult<libuasset::FString> parsed_value = libuasset::FString::from_ascii(value);
    CHECK(parsed_key.has_value() && parsed_value.has_value());
    if (parsed_key) {
        tag.key = *parsed_key;
    }
    if (parsed_value) {
        tag.value = *parsed_value;
    }
    return tag;
}

void test_pairing_cases() {
    {
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags({});
        CHECK(result.state == libuasset::RegistryMetadataState::no_match);
        CHECK(result.pairing_reason == libuasset::RegistryMetadataPairingReason::none);
        CHECK(result.class_tag_count == 0U && result.metadata_tag_count == 0U);
        CHECK(!result.has_class_tag && !result.has_metadata_tag);
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("Other", "Value"),
            make_tag("ActorMetaDataClass", "/Script/Engine.Actor"),
            make_tag("ActorMetaData", "QUJD"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::valid);
        CHECK(result.pairing_reason == libuasset::RegistryMetadataPairingReason::none);
        CHECK(result.class_tag_count == 1U && result.metadata_tag_count == 1U);
        CHECK(result.has_class_tag && result.has_single_class_tag && result.has_metadata_tag);
        CHECK(result.class_text == "/Script/Engine.Actor" && result.metadata_text == "QUJD");
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaDataClass", "/Script/Engine.Actor"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason ==
              libuasset::RegistryMetadataPairingReason::class_missing_metadata);
        CHECK(result.class_tag_count == 1U && result.metadata_tag_count == 0U);
        CHECK(result.has_class_tag && result.has_single_class_tag && !result.has_metadata_tag);
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {make_tag("ActorMetaData", "QUJD")};
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason ==
              libuasset::RegistryMetadataPairingReason::metadata_missing_class);
        CHECK(result.class_tag_count == 0U && result.metadata_tag_count == 1U);
        CHECK(!result.has_class_tag && result.has_metadata_tag);
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaDataClass", "/First"),
            make_tag("ActorMetaDataClass", "/Second"),
            make_tag("ActorMetaData", "QUJD"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason == libuasset::RegistryMetadataPairingReason::duplicate_class);
        CHECK(result.class_tag_count == 2U && result.metadata_tag_count == 1U);
        CHECK(!result.has_single_class_tag && result.class_text == "/First");
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaDataClass", "/Script/Engine.Actor"),
            make_tag("ActorMetaData", "QUJD"),
            make_tag("ActorMetaData", "WFla"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason ==
              libuasset::RegistryMetadataPairingReason::duplicate_metadata);
        CHECK(result.class_tag_count == 1U && result.metadata_tag_count == 2U);
        CHECK(result.metadata_text == "QUJD");
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaDataClass", "/A"),
            make_tag("ActorMetaDataClass", "/B"),
            make_tag("ActorMetaData", "QUJD"),
            make_tag("ActorMetaData", "WFla"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.pairing_reason == libuasset::RegistryMetadataPairingReason::duplicate_both);
        CHECK(result.class_tag_count == 2U && result.metadata_tag_count == 2U);
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaDataClass", "/A"),
            make_tag("ActorMetaDataClass", "/B"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason ==
              libuasset::RegistryMetadataPairingReason::duplicate_class_missing_metadata);
        CHECK(result.class_tag_count == 2U && result.metadata_tag_count == 0U);
        CHECK(result.class_text == "/A" && result.metadata_text.empty());
    }
    {
        const std::vector<libuasset::RegistryTag> tags = {
            make_tag("ActorMetaData", "QUJD"),
            make_tag("ActorMetaData", "WFla"),
        };
        const libuasset::RegistryMetadataClassification result =
            libuasset::classify_registry_metadata_tags(tags);
        CHECK(result.state == libuasset::RegistryMetadataState::malformed);
        CHECK(result.pairing_reason ==
              libuasset::RegistryMetadataPairingReason::duplicate_metadata_missing_class);
        CHECK(result.class_tag_count == 0U && result.metadata_tag_count == 2U);
        CHECK(result.metadata_text == "QUJD");
    }
}

} // namespace

int main() {
    test_pairing_cases();
    return GFailures == 0 ? 0 : 1;
}

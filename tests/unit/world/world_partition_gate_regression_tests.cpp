// SPDX-License-Identifier: MPL-2.0

// Regression coverage for World Partition gate version resolution.
// Documented stream custom-version GUIDs from 04 §4.1 are mapped; a synthetic
// non-spec key made from already-documented words verifies unknown-key
// behavior without inventing an engine GUID. No guessed defaults are applied.

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_allocation_partition_fixtures.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#undef CHECK
#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t GFortniteMainVersion = 273;
constexpr std::int32_t GReleaseVersion = 32;
constexpr std::int32_t GEditorVersion = 32;
constexpr std::int32_t GBlueprintsVersion = 6;
constexpr std::int32_t GCoreVersion = 4;
constexpr std::int32_t GWorldSettingVersion = 1;
constexpr std::int32_t GFortniteReleaseVersion = 21;

// Documented GUID words from Specifications/04 §4.1, 20.2 §4 and 28 §5.
constexpr uasset_custom_version_key GFortniteMainKey{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                     0x0DEAC7D6U};
constexpr uasset_custom_version_key GReleaseKey{0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U};
constexpr uasset_custom_version_key GEditorKey{0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
constexpr uasset_custom_version_key GBlueprintsKey{0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U,
                                                   0x36FD4AA2U};
constexpr uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr uasset_custom_version_key GWorldSettingKey{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U,
                                                     0xF18F102DU};
constexpr uasset_custom_version_key GFortniteReleaseKey{0xE7086368U, 0x6B234C58U, 0x84391B70U,
                                                        0x16265E91U};
constexpr uasset_custom_version_key GFortniteSeasonKey{0x5B4C06B7U, 0x24634AF8U, 0x805BBF70U,
                                                       0xCDF5D0DDU};
constexpr uasset_custom_version_key GUe5MainKey{0x697DD581U, 0xE64F41ABU, 0xAA4A51ECU, 0xBEB7B628U};
constexpr uasset_custom_version_key GUe5ReleaseKey{0xD89B5E42U, 0x24BD4D46U, 0x8412ACA8U,
                                                   0xDF641779U};
constexpr uasset_custom_version_key GUe5SpecialKey{0x59DA5D52U, 0x12324948U, 0xB8785978U,
                                                   0x70B8E98BU};
// Synthetic non-spec combination of documented words; it is not an engine GUID.
constexpr uasset_custom_version_key GUnknownKey{0xAC644F84U, 0x601D1886U, 0xAA16D3DEU, 0x0DEAC7D6U};

struct KeyVersion {
    uasset_custom_version_key key;
    std::int32_t version;
};

constexpr KeyVersion GKnownVersions[] = {
    {GFortniteMainKey, GFortniteMainVersion},
    {GFortniteSeasonKey, 15},
    {GUe5MainKey, 127},
    {GUe5ReleaseKey, 68},
    {GUe5SpecialKey, 9},
    {GReleaseKey, GReleaseVersion},
    {GEditorKey, GEditorVersion},
    {GBlueprintsKey, GBlueprintsVersion},
    {GCoreKey, GCoreVersion},
    {GWorldSettingKey, GWorldSettingVersion},
    {GFortniteReleaseKey, GFortniteReleaseVersion},
};

std::string take_string(uasset_string& text) {
    if (text.data == nullptr) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

void check_documented_mapping(const uasset_world_partition_versions& versions, uint8_t complete) {
    CHECK(versions.struct_size == sizeof(versions));
    CHECK(versions.has_fortnite_main == 1U && versions.fortnite_main == GFortniteMainVersion);
    CHECK(versions.has_release == 1U && versions.release == GReleaseVersion);
    CHECK(versions.has_editor == 1U && versions.editor == GEditorVersion);
    CHECK(versions.has_blueprints == 1U && versions.blueprints == GBlueprintsVersion);
    CHECK(versions.has_core == 1U && versions.core == GCoreVersion);
    CHECK(versions.has_world_setting == 1U && versions.world_setting == GWorldSettingVersion);
    CHECK(versions.has_fortnite_release == 1U &&
          versions.fortnite_release == GFortniteReleaseVersion);
    CHECK(versions.has_fortnite_season == 1U && versions.fortnite_season == 15);
    CHECK(versions.has_ue5_release == 1U && versions.ue5_release == 68);
    CHECK(versions.has_ue5_main == 1U && versions.ue5_main == 127);
    CHECK(versions.has_ue5_special == 1U && versions.ue5_special == 9);
    CHECK(complete == 1U);
}

void test_package_resolver_only_maps_enumerated_keys() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_error error{};
    for (const KeyVersion& entry : GKnownVersions) {
        const uasset_status status =
            uasset_package_declare_custom_version(package, entry.key, entry.version, &error);
        if (status != UASSET_OK)
            std::fprintf(stderr, "declare key %08X failed: %s\n", entry.key.a, error.message);
        CHECK(status == UASSET_OK);
    }
    CHECK(uasset_custom_version_register(GUnknownKey, "TestUnknownKey", 0, true, nullptr) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package, GUnknownKey, 0, nullptr) == UASSET_OK);

    uasset_world_partition_versions versions{};
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_world_partition_versions(package, &versions, &complete, &error) ==
          UASSET_OK);
    check_documented_mapping(versions, complete);

    uint8_t is_complete = 0U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &is_complete, nullptr) ==
          UASSET_OK);
    CHECK(is_complete == 1U);
    versions.has_ue5_main = 0U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &is_complete, nullptr) ==
          UASSET_OK);
    CHECK(is_complete == 0U);

    // An unknown-only package stays completely unmapped.
    uasset_package* unknown_only = uasset_package_create(nullptr);
    CHECK(unknown_only != nullptr);
    if (unknown_only != nullptr) {
        CHECK(uasset_package_declare_custom_version(unknown_only, GUnknownKey, 0, nullptr) ==
              UASSET_OK);
        uasset_world_partition_versions unknown_versions{};
        uint8_t unknown_complete = 1U;
        CHECK(uasset_package_resolve_world_partition_versions(
                  unknown_only, &unknown_versions, &unknown_complete, nullptr) == UASSET_OK);
        CHECK(unknown_versions.has_fortnite_main == 0U &&
              unknown_versions.has_fortnite_season == 0U &&
              unknown_versions.has_ue5_release == 0U && unknown_versions.has_ue5_main == 0U &&
              unknown_versions.has_fortnite_release == 0U && unknown_versions.has_release == 0U &&
              unknown_versions.has_editor == 0U && unknown_versions.has_blueprints == 0U &&
              unknown_versions.has_core == 0U && unknown_versions.has_world_setting == 0U &&
              unknown_complete == 0U);
        uasset_package_release(unknown_only);
    }
    uasset_package_release(package);
}

void test_metadata_resolver_only_maps_enumerated_keys() {
    std::vector<uasset_actor_metadata_version> entries;
    for (const KeyVersion& source : GKnownVersions) {
        uasset_actor_metadata_version entry{};
        entry.struct_size = sizeof(entry);
        entry.key_words[0] = source.key.a;
        entry.key_words[1] = source.key.b;
        entry.key_words[2] = source.key.c;
        entry.key_words[3] = source.key.d;
        entry.version = source.version;
        entries.push_back(entry);
    }
    uasset_actor_metadata_version unknown{};
    unknown.struct_size = sizeof(unknown);
    unknown.key_words[0] = GUnknownKey.a;
    unknown.key_words[1] = GUnknownKey.b;
    unknown.key_words[2] = GUnknownKey.c;
    unknown.key_words[3] = GUnknownKey.d;
    unknown.version = 7;
    entries.push_back(unknown);

    const uint8_t descriptor[] = {0xAAU, 0xBBU, 0xCCU};
    uasset_string encoded{};
    CHECK(uasset_actor_metadata_encode(descriptor, sizeof(descriptor), entries.data(),
                                       static_cast<uint32_t>(entries.size()), &encoded,
                                       nullptr) == UASSET_OK);
    const std::string base64 = take_string(encoded);
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse(base64.c_str(), &metadata, nullptr) == UASSET_OK);
    CHECK(metadata != nullptr);
    if (metadata != nullptr) {
        uasset_world_partition_versions versions{};
        uint8_t complete = 1U;
        CHECK(uasset_actor_metadata_resolve_wp_versions(metadata, &versions, &complete, nullptr) ==
              UASSET_OK);
        check_documented_mapping(versions, complete);
        uasset_actor_metadata_release(metadata);
    }
}

void test_explicit_complete_versions_decode_and_missing_streams_fail_closed() {
    world_allocation::WpDescriptorFixture fixture =
        world_allocation::make_wp_descriptor_old_fixture();
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_world_partition_actor_descriptor(
              fixture.package.get(), fixture.payload.data(), fixture.payload.size(),
              &fixture.versions, &descriptor, &consumed, &error) == UASSET_OK);
    CHECK(descriptor != nullptr && consumed == fixture.payload.size());
    uasset_wp_actor_descriptor_release(descriptor);

    // Every required descriptor stream fails closed when absent or negative.
    for (int missing_index = 0; missing_index < 5; ++missing_index) {
        uasset_world_partition_versions versions = fixture.versions;
        switch (missing_index) {
        case 0:
            versions.has_fortnite_main = 0U;
            break;
        case 1:
            versions.has_fortnite_season = 0U;
            break;
        case 2:
            versions.has_ue5_release = 0U;
            break;
        case 3:
            versions.has_ue5_main = 0U;
            break;
        default:
            versions.fortnite_main = -1;
            break;
        }
        uasset_wp_actor_descriptor* sentinel =
            reinterpret_cast<uasset_wp_actor_descriptor*>(static_cast<std::uintptr_t>(1U));
        size_t sentinel_consumed = 77U;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  fixture.package.get(), fixture.payload.data(), fixture.payload.size(), &versions,
                  &sentinel, &sentinel_consumed, &error) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(sentinel ==
              reinterpret_cast<uasset_wp_actor_descriptor*>(static_cast<std::uintptr_t>(1U)));
        CHECK(sentinel_consumed == 77U);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
    }
}

} // namespace

int main() {
    test_package_resolver_only_maps_enumerated_keys();
    test_metadata_resolver_only_maps_enumerated_keys();
    test_explicit_complete_versions_decode_and_missing_streams_fail_closed();
    return GFailures == 0 ? 0 : 1;
}

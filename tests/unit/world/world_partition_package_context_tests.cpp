// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/base64.h"
#include "core/versioning.h"
#include "support/world/world_allocation_fixtures.h"
#include "support/world/world_allocation_partition_fixtures.h"

namespace {

using world_asset_fixture::PackageOwner;
using world_asset_fixture::put32;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr uasset_custom_version_key kFortniteMainKey = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                        0x0DEAC7D6U};
constexpr uasset_custom_version_key kReleaseKey = {0x9C54D522U, 0xA8264FBEU, 0x94210746U,
                                                   0x61B482D0U};
constexpr uasset_custom_version_key kEditorKey = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU,
                                                  0x2E46BB41U};
constexpr uasset_custom_version_key kBlueprintsKey = {0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U,
                                                      0x36FD4AA2U};
constexpr uasset_custom_version_key kCoreKey = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr uasset_custom_version_key kWorldSettingKey = {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U,
                                                        0xF18F102DU};
constexpr uasset_custom_version_key kFortniteReleaseKey = {0xE7086368U, 0x6B234C58U, 0x84391B70U,
                                                           0x16265E91U};

PackageOwner make_package_with_declared_versions(const std::vector<uasset_custom_version_key>& keys,
                                                 const std::vector<int32_t>& versions) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    for (std::size_t index = 0U; index < keys.size(); ++index) {
        CHECK(uasset_package_declare_custom_version(package.get(), keys[index], versions[index],
                                                    nullptr) == UASSET_OK);
    }
    return package;
}

void test_package_resolves_documented_versions() {
    PackageOwner package = make_package_with_declared_versions(
        {kFortniteMainKey, kReleaseKey, kEditorKey, kBlueprintsKey, kCoreKey, kWorldSettingKey,
         kFortniteReleaseKey},
        {273, 32, 32, 6, 4, 1, 30});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_partition_versions versions;
    std::memset(&versions, 0xAB, sizeof(versions));
    uint8_t complete = 1U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_resolve_world_partition_versions(package.get(), &versions, &complete,
                                                          &error) == UASSET_OK);
    CHECK(versions.struct_size == sizeof(versions));
    CHECK(versions.has_fortnite_main == 1U && versions.fortnite_main == 273);
    CHECK(versions.has_release == 1U && versions.release == 32);
    CHECK(versions.has_editor == 1U && versions.editor == 32);
    CHECK(versions.has_blueprints == 1U && versions.blueprints == 6);
    CHECK(versions.has_core == 1U && versions.core == 4);
    CHECK(versions.has_world_setting == 1U && versions.world_setting == 1);
    CHECK(versions.has_fortnite_release == 1U && versions.fortnite_release == 30);
    CHECK(versions.has_fortnite_season == 0U);
    CHECK(versions.has_ue5_release == 0U);
    CHECK(versions.has_ue5_main == 0U);
    CHECK(versions.has_ue5_special == 0U);
    CHECK(complete == 0U);

    uint8_t is_complete = 1U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &is_complete, nullptr) ==
          UASSET_OK);
    CHECK(is_complete == 0U);
    versions.has_fortnite_season = 1U;
    versions.has_ue5_release = 1U;
    versions.has_ue5_main = 1U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &is_complete, nullptr) ==
          UASSET_OK);
    CHECK(is_complete == 1U);
    versions.has_ue5_main = 0U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &is_complete, nullptr) ==
          UASSET_OK);
    CHECK(is_complete == 0U);
}

void test_package_without_versions_is_empty() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_partition_versions versions;
    std::memset(&versions, 0xCD, sizeof(versions));
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_world_partition_versions(package, &versions, &complete, nullptr) ==
          UASSET_OK);
    CHECK(versions.struct_size == sizeof(versions));
    CHECK(versions.has_fortnite_main == 0U && versions.has_fortnite_season == 0U &&
          versions.has_ue5_release == 0U && versions.has_ue5_main == 0U &&
          versions.has_ue5_special == 0U && versions.has_fortnite_release == 0U &&
          versions.has_release == 0U && versions.has_editor == 0U &&
          versions.has_blueprints == 0U && versions.has_core == 0U &&
          versions.has_world_setting == 0U);
    CHECK(complete == 0U);
    uasset_package_release(package);
}

void test_swapped_package_versions_still_resolve() {
    PackageOwner package = make_package_with_declared_versions({kFortniteMainKey}, {200});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.byte_swapped = true;
    package->package.summary.byte_swapped = true;
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_world_partition_versions(package.get(), &versions, &complete,
                                                          nullptr) == UASSET_OK);
    CHECK(versions.has_fortnite_main == 1U && versions.fortnite_main == 200 && complete == 0U);
}

void test_argument_validation() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    uint8_t complete = 0U;
    CHECK(uasset_package_resolve_world_partition_versions(nullptr, &versions, &complete, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_world_partition_versions(package, nullptr, &complete, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_world_partition_versions(package, &versions, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_partition_versions_is_complete(nullptr, &complete, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_partition_versions_is_complete(&versions, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    versions.struct_size = 4U;
    CHECK(uasset_world_partition_versions_is_complete(&versions, &complete, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

std::string encode_duplicate_fortnite_metadata() {
    std::vector<uint8_t> raw;
    put32(raw, 2U);
    for (unsigned copy = 0U; copy < 2U; ++copy) {
        put32(raw, kFortniteMainKey.a);
        put32(raw, kFortniteMainKey.b);
        put32(raw, kFortniteMainKey.c);
        put32(raw, kFortniteMainKey.d);
        put32(raw, 273U);
    }
    return libuasset::encode_base64(raw);
}

void test_metadata_resolver_rejects_duplicate_keys() {
    const std::string duplicate = encode_duplicate_fortnite_metadata();
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse(duplicate.c_str(), &metadata, nullptr) == UASSET_OK);
    if (metadata == nullptr) {
        return;
    }
    uasset_world_partition_versions versions;
    std::memset(&versions, 0xCD, sizeof(versions));
    uint8_t complete = 1U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_actor_metadata_resolve_wp_versions(metadata, &versions, &complete, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(complete == 1U);
    uasset_actor_metadata_release(metadata);
}

void test_package_resolver_rejects_duplicate_keys() {
    PackageOwner package = make_package_with_declared_versions({kFortniteMainKey}, {273});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    libuasset::CustomVersionEntry duplicate_entry =
        package->package.summary.custom_versions.entries()[0];
    package->package.summary.custom_versions.add(duplicate_entry);
    uasset_world_partition_versions versions;
    std::memset(&versions, 0xCD, sizeof(versions));
    uint8_t complete = 1U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_resolve_world_partition_versions(package.get(), &versions, &complete,
                                                          &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(complete == 1U);
}

void test_explicit_descriptor_decode_unchanged() {
    world_allocation::WpDescriptorFixture fixture =
        world_allocation::make_wp_descriptor_old_fixture();
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_world_partition_actor_descriptor(
              fixture.package.get(), fixture.payload.data(), fixture.payload.size(),
              &fixture.versions, &descriptor, &consumed, &error) == UASSET_OK);
    CHECK(descriptor != nullptr && consumed == fixture.payload.size());
    uasset_wp_actor_descriptor_release(descriptor);
}

} // namespace

int main() {
    test_package_resolves_documented_versions();
    test_package_without_versions_is_empty();
    test_swapped_package_versions_still_resolve();
    test_argument_validation();
    test_metadata_resolver_rejects_duplicate_keys();
    test_package_resolver_rejects_duplicate_keys();
    test_explicit_descriptor_decode_unchanged();
    if (GFailures == 0) {
        std::printf("[PASS] unit.world.partition_package_context_tests\n");
        return 0;
    }
    return 1;
}

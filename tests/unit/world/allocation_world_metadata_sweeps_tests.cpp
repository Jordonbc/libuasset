// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/world/world_allocation_fixtures.h"

using world_allocation::check_zero_alloc;
using world_allocation::make_actor_fields_package;
using world_allocation::NoopCleanup;
using world_allocation::PackageOwner;
using world_allocation::sweep_checked_case;

namespace {

constexpr const char* kMetadataBase64 = "AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw==";
constexpr const char* kExternalActorsPath =
    "/Game/__ExternalActors__/Maps/MyMap/3/QE/BH505691Z3P9SLL1LLJ95R";
constexpr const char* kActorPath = "PersistentLevel.Actor";

struct OneString {
    uasset_string value{};
};

struct Base36Buffer {
    char text[32]{};
};

struct GuidWords {
    uint32_t words[4]{};
};

struct ClassifyPathOutputs {
    uint32_t kind = 0U;
    uint32_t scheme = 0U;
    uint8_t has_scheme = 0U;
    uint8_t reserved[7]{};
    uasset_string prefix{};
    uasset_string base_filename{};
};

struct ClassifyDescriptorOutputs {
    uint8_t opaque_required = 0U;
    uint8_t reserved[7]{};
    uasset_string reason{};
};

void release_classify_path(ClassifyPathOutputs& outputs) {
    uasset_string_release(&outputs.prefix);
    uasset_string_release(&outputs.base_filename);
}

void release_classify_descriptor(ClassifyDescriptorOutputs& outputs) {
    uasset_string_release(&outputs.reason);
}

void test_ofpa_string_sweeps() {
    sweep_checked_case<Base36Buffer>(
        "uasset_ofpa_actor_key_base36",
        [](Base36Buffer& outputs, uasset_error* error) {
            return uasset_ofpa_actor_key_base36(kActorPath, outputs.text, error);
        },
        NoopCleanup{});
    sweep_checked_case<GuidWords>(
        "uasset_ofpa_actor_path_guid",
        [](GuidWords& outputs, uasset_error* error) {
            return uasset_ofpa_actor_path_guid(kActorPath, outputs.words, error);
        },
        NoopCleanup{});
    sweep_checked_case<OneString>(
        "uasset_ofpa_actor_package_path",
        [](OneString& outputs, uasset_error* error) {
            return uasset_ofpa_actor_package_path(kActorPath, "/Game/", "Maps/MyMap/", "MyMap", 0U,
                                                  0U, &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<OneString>(
        "uasset_ofpa_content_bundle_prefix",
        [](OneString& outputs, uasset_error* error) {
            return uasset_ofpa_content_bundle_prefix("/Game/__ExternalActors__",
                                                     "11111111-2222-3333-4444-555555555555",
                                                     "Maps/MyMap", &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<OneString>(
        "uasset_ofpa_edl_prefix",
        [](OneString& outputs, uasset_error* error) {
            return uasset_ofpa_edl_prefix("/Game/__ExternalActors__",
                                          "11111111-2222-3333-4444-555555555555", "Maps/MyMap",
                                          "PersistentLevel", &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<OneString>(
        "uasset_ofpa_content_bundle_actor_path",
        [](OneString& outputs, uasset_error* error) {
            return uasset_ofpa_content_bundle_actor_path(
                "/Game/__ExternalActors__", "GUID-1", "Maps/MyMap",
                "/Game/Map.Map:PersistentLevel.Actor_1", 1U, &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<OneString>(
        "uasset_ofpa_edl_actor_path",
        [](OneString& outputs, uasset_error* error) {
            return uasset_ofpa_edl_actor_path("/Game/__ExternalActors__", "GUID-2", "Maps", "MyMap",
                                              "/Game/Map.Map:PersistentLevel.Actor_1", 1U,
                                              &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<ClassifyPathOutputs>(
        "uasset_ofpa_classify_package_path",
        [](ClassifyPathOutputs& outputs, uasset_error* error) {
            return uasset_ofpa_classify_package_path(
                kExternalActorsPath, &outputs.kind, &outputs.scheme, &outputs.has_scheme,
                &outputs.prefix, &outputs.base_filename, error);
        },
        release_classify_path);
    struct MatchOutput {
        uint8_t matches = 0U;
    };
    sweep_checked_case<MatchOutput>(
        "uasset_ofpa_validate_external_package_name",
        [](MatchOutput& outputs, uasset_error* error) {
            return uasset_ofpa_validate_external_package_name(kExternalActorsPath, kActorPath,
                                                              &outputs.matches, error);
        },
        NoopCleanup{});
}

void test_world_partition_string_sweeps() {
    sweep_checked_case<OneString>(
        "uasset_world_partition_format_cell_name",
        [](OneString& outputs, uasset_error* error) {
            return uasset_world_partition_format_cell_name("Map", "MainGrid", 1, 2, 3, 1U,
                                                           0xA1B2C3D4U, 1U, 0x12345678U,
                                                           &outputs.value, error);
        },
        [](OneString& outputs) { uasset_string_release(&outputs.value); });
    sweep_checked_case<Base36Buffer>(
        "uasset_world_partition_guid_base36",
        [](Base36Buffer& outputs, uasset_error* error) {
            const uint32_t words[4] = {0x11U, 0x22U, 0x33U, 0x44U};
            return uasset_world_partition_guid_base36(words, outputs.text, error);
        },
        NoopCleanup{});
    sweep_checked_case<GuidWords>(
        "uasset_world_partition_spatial_cell_guid",
        [](GuidWords& outputs, uasset_error* error) {
            return uasset_world_partition_spatial_cell_guid("MainGrid", 1, 2, 3, 5U, 7U, 25600,
                                                            outputs.words, error);
        },
        NoopCleanup{});
    sweep_checked_case<GuidWords>(
        "uasset_world_partition_runtime_cell_guid",
        [](GuidWords& outputs, uasset_error* error) {
            const uint32_t bundle[4] = {1U, 2U, 3U, 4U};
            return uasset_world_partition_runtime_cell_guid("Cell_0_0", 0U, bundle, "MainGrid", 0,
                                                            25600, outputs.words, error);
        },
        NoopCleanup{});
    check_zero_alloc("uasset_world_partition_guid_type_hash", [](uasset_error* error) {
        const uint32_t words[4] = {1U, 2U, 3U, 4U};
        uint32_t hash = 0U;
        const uasset_status status = uasset_world_partition_guid_type_hash(words, &hash, error);
        CHECK(status == UASSET_OK && hash != 0U);
        return status;
    });
}

void test_descriptor_classification_sweeps() {
    const uint8_t descriptor[3] = {1U, 2U, 3U};
    sweep_checked_case<ClassifyDescriptorOutputs>(
        "uasset_world_partition_descriptor_classify",
        [&descriptor](ClassifyDescriptorOutputs& outputs, uasset_error* error) {
            return uasset_world_partition_descriptor_classify(descriptor, sizeof(descriptor),
                                                              nullptr, 0U, &outputs.opaque_required,
                                                              &outputs.reason, error);
        },
        release_classify_descriptor);
    struct MetadataOutput {
        uasset_actor_metadata* metadata = nullptr;
    };
    sweep_checked_case<MetadataOutput>(
        "uasset_actor_metadata_parse",
        [](MetadataOutput& outputs, uasset_error* error) {
            return uasset_actor_metadata_parse(kMetadataBase64, &outputs.metadata, error);
        },
        [](MetadataOutput& outputs) { uasset_actor_metadata_release(outputs.metadata); });

    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse(kMetadataBase64, &metadata, nullptr) == UASSET_OK);
    if (metadata != nullptr) {
        sweep_checked_case<ClassifyDescriptorOutputs>(
            "uasset_actor_metadata_classify_descriptor",
            [metadata](ClassifyDescriptorOutputs& outputs, uasset_error* error) {
                return uasset_actor_metadata_classify_descriptor(metadata, &outputs.opaque_required,
                                                                 &outputs.reason, error);
            },
            release_classify_descriptor);
        uasset_actor_metadata_release(metadata);
        metadata = nullptr;

        // Complete current gates and a minimal valid descriptor payload exercise
        // the consistency check without allocating.
        PackageOwner package = make_actor_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct VersionKey {
                uint32_t words[4];
                int32_t version;
            };
            const VersionKey keys[] = {
                {{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U}, 273},
                {{0x5B4C06B7U, 0x24634AF8U, 0x805BBF70U, 0xCDF5D0DDU}, 15},
                {{0x697DD581U, 0xE64F41ABU, 0xAA4A51ECU, 0xBEB7B628U}, 127},
                {{0xD89B5E42U, 0x24BD4D46U, 0x8412ACA8U, 0xDF641779U}, 68},
                {{0x59DA5D52U, 0x12324948U, 0xB8785978U, 0x70B8E98BU}, 9},
                {{0xE7086368U, 0x6B234C58U, 0x84391B70U, 0x16265E91U}, 21},
                {{0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U}, 44},
                {{0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U, 0x36FD4AA2U}, 10},
                {{0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U}, 40},
                {{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU}, 4},
                {{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU}, 1},
            };
            uasset_actor_metadata_version entries[sizeof(keys) / sizeof(keys[0])]{};
            for (size_t i = 0U; i < sizeof(keys) / sizeof(keys[0]); ++i) {
                entries[i].struct_size = sizeof(entries[i]);
                entries[i].key_words[0] = keys[i].words[0];
                entries[i].key_words[1] = keys[i].words[1];
                entries[i].key_words[2] = keys[i].words[2];
                entries[i].key_words[3] = keys[i].words[3];
                entries[i].version = keys[i].version;
            }
            std::vector<uint8_t> descriptor(4U + 16U + 168U + 52U + 26U, 0U);
            descriptor[4U + 16U + 168U + 0U] = 0U; // spatially loaded delta
            uasset_string encoded{};
            CHECK(uasset_actor_metadata_encode(
                      descriptor.data(), descriptor.size(), entries,
                      static_cast<uint32_t>(sizeof(entries) / sizeof(entries[0])), &encoded,
                      nullptr) == UASSET_OK);
            CHECK(uasset_actor_metadata_parse(encoded.data, &metadata, nullptr) == UASSET_OK);
            uasset_string_release(&encoded);
            uasset_world_partition_versions versions{};
            versions.struct_size = sizeof(versions);
            versions.has_fortnite_main = versions.has_fortnite_season = versions.has_ue5_release =
                versions.has_ue5_main = 1U;
            versions.fortnite_main = 273;
            versions.fortnite_season = 6;
            versions.ue5_release = 55;
            versions.ue5_main = 88;
            if (metadata != nullptr) {
                sweep_checked_case<uasset_actor_metadata_consistency>(
                    "uasset_actor_metadata_check_consistency",
                    [&package, &versions, metadata](uasset_actor_metadata_consistency& outputs,
                                                    uasset_error* error) {
                        return uasset_actor_metadata_check_consistency(
                            package.get(), "/Script/Engine.Actor", metadata, &versions, &outputs,
                            error);
                    },
                    NoopCleanup{});
                uasset_actor_metadata_release(metadata);
                metadata = nullptr;
            }
        }
    }
}

void test_actor_predicate_sweep() {
    PackageOwner package = make_actor_fields_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct MainActorOutput {
        uint8_t is_main = 0U;
    };
    sweep_checked_case<MainActorOutput>(
        "uasset_actor_is_main_package_actor",
        [&package](MainActorOutput& outputs, uasset_error* error) {
            return uasset_actor_is_main_package_actor(package.get(), 0U, 1U, &outputs.is_main,
                                                      error);
        },
        NoopCleanup{});
}

void test_scalar_exact_probes() {
    check_zero_alloc("uasset_ofpa_infer_packaging_scheme", [](uasset_error* error) {
        uint32_t scheme = UINT32_MAX;
        const uasset_status status =
            uasset_ofpa_infer_packaging_scheme("BH505691Z3P9SLL1LLJ95R", &scheme, error);
        CHECK(status == UASSET_OK);
        CHECK(scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
        return status;
    });
    check_zero_alloc("uasset_ofpa_resolve_packaging_scheme", [](uasset_error* error) {
        uint32_t scheme = UINT32_MAX;
        const uasset_status status =
            uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 16, 0U, &scheme, error);
        CHECK(status == UASSET_OK);
        CHECK(scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
        return status;
    });
    check_zero_alloc("uasset_ofpa_should_level_keep_ref_if_external", [](uasset_error* error) {
        uint8_t keep = 0U;
        const uasset_status status = uasset_ofpa_should_level_keep_ref_if_external(
            "/Script/Engine.WorldDataLayers", &keep, error);
        CHECK(status == UASSET_OK);
        CHECK(keep == 1U);
        return status;
    });
    check_zero_alloc("uasset_ofpa_loading_tags_allow_external", [](uasset_error* error) {
        const char* tags[1] = {"DontLoadExternalObjectsTag"};
        uint8_t allow_objects = 1U;
        uint8_t allow_folders = 1U;
        const uasset_status status = uasset_ofpa_loading_tags_allow_external(
            tags, 1U, &allow_objects, &allow_folders, error);
        CHECK(status == UASSET_OK);
        CHECK(allow_objects == 0U && allow_folders == 1U);
        return status;
    });
    check_zero_alloc("uasset_data_layer_runtime_state_from_cvar", [](uasset_error* error) {
        uint32_t state = UINT32_MAX;
        const uasset_status status = uasset_data_layer_runtime_state_from_cvar(1, &state, error);
        CHECK(status == UASSET_OK);
        return status;
    });
}

void test_guid_and_actor_exact_decoders() {
    std::array<uint8_t, 32U> bytes{};
    for (uint32_t index = 0U; index < bytes.size(); ++index) {
        bytes[index] = static_cast<uint8_t>(index);
    }
    check_zero_alloc("uasset_actor_instance_guid_decode", [&bytes](uasset_error* error) {
        uint32_t words[8] = {};
        size_t consumed = 0U;
        const uasset_status status = uasset_actor_instance_guid_decode(
            0U, bytes.data(), bytes.size(), words, &consumed, error);
        CHECK(status == UASSET_OK && consumed == bytes.size());
        CHECK(words[0] == 0x03020100U && words[7] == 0x1F1E1D1CU);
        return status;
    });
    check_zero_alloc("uasset_level_instance_actor_guid_decode", [&bytes](uasset_error* error) {
        uint32_t words[4] = {};
        size_t consumed = 0U;
        const uasset_status status =
            uasset_level_instance_actor_guid_decode(0U, bytes.data(), 16U, words, &consumed, error);
        CHECK(status == UASSET_OK && consumed == 16U);
        CHECK(words[0] == 0x03020100U && words[3] == 0x0F0E0D0CU);
        return status;
    });
    const uint8_t actors[12] = {2U, 0U, 0U, 0U, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 1U, 0U, 0U, 0U};
    check_zero_alloc("uasset_level_native_actors_decode", [&actors](uasset_error* error) {
        uasset_level_actors_info info{};
        size_t consumed = 0U;
        const uasset_status status = uasset_level_native_actors_decode(0U, actors, sizeof(actors),
                                                                       0U, &info, &consumed, error);
        CHECK(status == UASSET_OK && consumed == sizeof(actors));
        CHECK(info.actor_count == 2U && info.actors_offset == 4U);
        return status;
    });
    check_zero_alloc("uasset_level_native_actor_ref", [&actors](uasset_error* error) {
        int32_t ref = 0;
        const uasset_status status =
            uasset_level_native_actor_ref(actors, sizeof(actors), 0U, 1U, &ref, error);
        CHECK(status == UASSET_OK && ref == 1);
        return status;
    });
}

void test_metadata_exact_probes() {
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse(kMetadataBase64, &metadata, nullptr) == UASSET_OK);
    if (metadata == nullptr) {
        return;
    }
    check_zero_alloc("uasset_actor_metadata_get_version", [metadata](uasset_error* error) {
        uasset_actor_metadata_version version{};
        const uasset_status status =
            uasset_actor_metadata_get_version(metadata, 0U, &version, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    check_zero_alloc("uasset_actor_metadata_get_descriptor", [metadata](uasset_error* error) {
        const uint8_t* data = nullptr;
        size_t size = 0U;
        const uasset_status status =
            uasset_actor_metadata_get_descriptor(metadata, &data, &size, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    check_zero_alloc("uasset_actor_metadata_resolve_wp_versions", [metadata](uasset_error* error) {
        uasset_world_partition_versions versions{};
        uint8_t complete = 1U;
        const uasset_status status =
            uasset_actor_metadata_resolve_wp_versions(metadata, &versions, &complete, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    uasset_actor_metadata_release(metadata);
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package != nullptr) {
        check_zero_alloc(
            "uasset_package_resolve_world_partition_versions", [package](uasset_error* error) {
                uasset_world_partition_versions versions{};
                uint8_t complete = 1U;
                const uasset_status status = uasset_package_resolve_world_partition_versions(
                    package, &versions, &complete, error);
                CHECK(status == UASSET_OK && complete == 0U);
                return status;
            });
        check_zero_alloc("uasset_world_partition_versions_is_complete", [](uasset_error* error) {
            uasset_world_partition_versions versions{};
            uint8_t complete = 1U;
            const uasset_status status =
                uasset_world_partition_versions_is_complete(&versions, &complete, error);
            CHECK(status == UASSET_OK && complete == 0U);
            return status;
        });
        uasset_package_release(package);
    }
}

} // namespace

int main() {
    test_ofpa_string_sweeps();
    test_world_partition_string_sweeps();
    test_descriptor_classification_sweeps();
    test_actor_predicate_sweep();
    test_scalar_exact_probes();
    test_guid_and_actor_exact_decoders();
    test_metadata_exact_probes();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_metadata_sweeps_tests\n");
        return 0;
    }
    return 1;
}

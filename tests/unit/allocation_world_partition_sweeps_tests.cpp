#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/world_allocation_fixtures.h"
#include "support/world_allocation_partition_fixtures.h"

using world_allocation::NoopCleanup;
using world_allocation::PackageOwner;
using world_allocation::WpDescriptorFixture;
using world_allocation::check_zero_alloc;
using world_allocation::make_cell_streaming_bytes;
using world_allocation::make_cell_streaming_package;
using world_allocation::make_composition_package;
using world_allocation::make_composition_tile_bytes;
using world_allocation::make_composition_tiles_bytes;
using world_allocation::make_registry_metadata_package;
using world_allocation::make_runtime_cell_package;
using world_allocation::make_spatial_hash_grid_package;
using world_allocation::make_world_data_layers_package;
using world_allocation::make_world_partition_reflected_package;
using world_allocation::make_wp_descriptor_modern_fixture;
using world_allocation::make_wp_descriptor_old_fixture;
using world_allocation::make_wp_mapping_bytes;
using world_allocation::make_wp_mapping_package;
using world_allocation::make_wp_native_export_package;
using world_allocation::make_wp_native_normal_bytes;
using world_allocation::make_wp_native_pie_bytes;
using world_allocation::make_wp_native_plain_package;
using world_allocation::sweep_checked_case;
using world_allocation::sweep_checked_case_with;

namespace {

void test_descriptor_sweep() {
    WpDescriptorFixture fixture = make_wp_descriptor_old_fixture();
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    struct DescriptorOutputs {
        lu_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
    };
    sweep_checked_case<DescriptorOutputs>(
        "lu_package_decode_world_partition_actor_descriptor",
        [&fixture](DescriptorOutputs& outputs, lu_error* error) {
            return lu_package_decode_world_partition_actor_descriptor(
                fixture.package.get(), fixture.payload.data(), fixture.payload.size(),
                &fixture.versions, &outputs.descriptor, &outputs.consumed, error);
        },
        [](DescriptorOutputs& outputs) { lu_wp_actor_descriptor_release(outputs.descriptor); });
}

void test_native_and_reflected_sweeps() {
    {
        PackageOwner package = make_wp_native_plain_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::vector<uint8_t> data = make_wp_native_normal_bytes();
            struct NativeOutputs {
                lu_wp_native_state* state = nullptr;
                size_t consumed = 0U;
            };
            sweep_checked_case<NativeOutputs>(
                "lu_package_decode_world_partition_native",
                [&package, &data](NativeOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_native(
                        package.get(), data.data(), data.size(), LU_WP_NATIVE_ARCHIVE_NORMAL, 1U,
                        &outputs.state, &outputs.consumed, error);
                },
                [](NativeOutputs& outputs) { lu_wp_native_state_release(outputs.state); });
        }
    }
    {
        PackageOwner package = make_wp_native_export_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct NativeExportOutputs {
                lu_wp_native_state* state = nullptr;
                lu_wp_native_export_info info{};
            };
            sweep_checked_case<NativeExportOutputs>(
                "lu_package_decode_world_partition_native_export",
                [&package](NativeExportOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_native_export(
                        package.get(), 0U, LU_WP_NATIVE_ARCHIVE_NORMAL, 1U, &outputs.state,
                        &outputs.info, error);
                },
                [](NativeExportOutputs& outputs) { lu_wp_native_state_release(outputs.state); });
        }
    }
    {
        PackageOwner package = make_world_partition_reflected_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ReflectedOutputs {
                lu_world_partition_reflected_info info{};
            };
            sweep_checked_case<ReflectedOutputs>(
                "lu_package_decode_world_partition_reflected",
                [&package](ReflectedOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_reflected(
                        package.get(), 0U, &outputs.info, error);
                },
                NoopCleanup{});
        }
    }
}

void test_runtime_decoder_sweeps() {
    {
        PackageOwner package = make_runtime_cell_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct RuntimeCellOutputs {
                lu_wp_runtime_cell* cell = nullptr;
            };
            sweep_checked_case<RuntimeCellOutputs>(
                "lu_package_decode_world_partition_runtime_cell",
                [&package](RuntimeCellOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_runtime_cell(
                        package.get(), 0U, 1U, 83, &outputs.cell, error);
                },
                [](RuntimeCellOutputs& outputs) { lu_wp_runtime_cell_release(outputs.cell); });
        }
    }
    {
        PackageOwner package = make_spatial_hash_grid_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct GridOutputs {
                lu_wp_spatial_hash_grid_info info{};
            };
            sweep_checked_case<GridOutputs>(
                "lu_package_decode_world_partition_spatial_hash_grid",
                [&package](GridOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_spatial_hash_grid(
                        package.get(), 0U, 1U, 104, &outputs.info, error);
                },
                NoopCleanup{});
        }
    }
    {
        PackageOwner package = make_cell_streaming_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::vector<uint8_t> data = make_cell_streaming_bytes();
            constexpr size_t kSentinelPackageNameLength = 7U;
            constexpr size_t kSentinelWorldAssetLength = 11U;
            constexpr size_t kSentinelConsumed = 12345U;
            char sentinel_package_name = 'N';
            char sentinel_world_asset = 'A';
            struct StreamingDataOutputs {
                lu_string package_name{};
                lu_string world_asset{};
                size_t consumed = 0U;
            };
            StreamingDataOutputs initial{};
            initial.package_name.data = &sentinel_package_name;
            initial.package_name.length = kSentinelPackageNameLength;
            initial.world_asset.data = &sentinel_world_asset;
            initial.world_asset.length = kSentinelWorldAssetLength;
            initial.consumed = kSentinelConsumed;
            const size_t expected_consumed = data.size();
            sweep_checked_case_with<StreamingDataOutputs>(
                "lu_package_decode_world_partition_cell_streaming_data", initial,
                [&package, &data](StreamingDataOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_partition_cell_streaming_data(
                        package.get(), data.data(), data.size(), &outputs.package_name,
                        &outputs.world_asset, &outputs.consumed, error);
                },
                [&sentinel_package_name, &sentinel_world_asset,
                 expected_consumed](const StreamingDataOutputs& outputs) {
                    CHECK(outputs.package_name.data != &sentinel_package_name);
                    CHECK(outputs.world_asset.data != &sentinel_world_asset);
                    CHECK(outputs.consumed == expected_consumed);
                    CHECK(outputs.package_name.data != nullptr);
                    if (outputs.package_name.data != nullptr) {
                        CHECK(std::string(outputs.package_name.data,
                                          outputs.package_name.length) == "CellPkg");
                    }
                    CHECK(outputs.world_asset.data != nullptr);
                    if (outputs.world_asset.data != nullptr) {
                        CHECK(std::string(outputs.world_asset.data, outputs.world_asset.length)
                                  .find("CellAsset") != std::string::npos);
                    }
                },
                [](StreamingDataOutputs& outputs) {
                    lu_string_release(&outputs.package_name);
                    lu_string_release(&outputs.world_asset);
                });
        }
    }
    {
        std::vector<uint8_t> bytes;
        world_asset_fixture::put_fstring(bytes, std::string(64U, 'C'));
        struct CellDataOutputs {
            lu_wp_cell_data_info info{};
            lu_string debug_name{};
            size_t consumed = 0U;
        };
        sweep_checked_case<CellDataOutputs>(
            "lu_wp_runtime_cell_data_decode",
            [&bytes](CellDataOutputs& outputs, lu_error* error) {
                return lu_wp_runtime_cell_data_decode(0U, bytes.data(), bytes.size(),
                                                       &outputs.info, &outputs.debug_name,
                                                       &outputs.consumed, error);
            },
            [](CellDataOutputs& outputs) { lu_string_release(&outputs.debug_name); });
    }
    {
        std::vector<uint8_t> bytes;
        world_asset_fixture::put_bool32(bytes, true);
        world_asset_fixture::put32(bytes, 2U);
        world_asset_fixture::put_name(bytes, 3);
        world_asset_fixture::put_name(bytes, 4);
        struct NamesOutputs {
            lu_wp_data_layer_names* names = nullptr;
            size_t consumed = 0U;
        };
        sweep_checked_case<NamesOutputs>(
            "lu_wp_data_layer_names_decode",
            [&bytes](NamesOutputs& outputs, lu_error* error) {
                return lu_wp_data_layer_names_decode(0U, bytes.data(), bytes.size(),
                                                      &outputs.names, &outputs.consumed, error);
            },
            [](NamesOutputs& outputs) { lu_wp_data_layer_names_release(outputs.names); });
    }
}

void test_composition_sweeps() {
    {
        const std::vector<uint8_t> tile_bytes = make_composition_tile_bytes(1U, 2U);
        struct TileOutputs {
            lu_world_composition_tile* tile = nullptr;
            size_t consumed = 0U;
        };
        sweep_checked_case<TileOutputs>(
            "lu_world_composition_tile_decode",
            [&tile_bytes](TileOutputs& outputs, lu_error* error) {
                return lu_world_composition_tile_decode(0U, tile_bytes.data(), tile_bytes.size(),
                                                        3U, &outputs.tile, &outputs.consumed,
                                                        error);
            },
            [](TileOutputs& outputs) { lu_world_composition_tile_release(outputs.tile); });
    }
    {
        const std::vector<uint8_t> tiles_bytes = make_composition_tiles_bytes(1U, 2U);
        struct TilesOutputs {
            lu_world_composition_tiles* tiles = nullptr;
            size_t consumed = 0U;
        };
        sweep_checked_case<TilesOutputs>(
            "lu_world_composition_tiles_decode",
            [&tiles_bytes](TilesOutputs& outputs, lu_error* error) {
                return lu_world_composition_tiles_decode(0U, tiles_bytes.data(),
                                                          tiles_bytes.size(), 3U, &outputs.tiles,
                                                          &outputs.consumed, error);
            },
            [](TilesOutputs& outputs) { lu_world_composition_tiles_release(outputs.tiles); });
        lu_world_composition_tiles* tiles = nullptr;
        size_t consumed = 0U;
        CHECK(lu_world_composition_tiles_decode(0U, tiles_bytes.data(), tiles_bytes.size(), 3U,
                                                &tiles, &consumed, nullptr) == LU_OK);
        if (tiles != nullptr) {
            struct GetTileOutputs {
                lu_world_composition_tile* tile = nullptr;
            };
            sweep_checked_case<GetTileOutputs>(
                "lu_world_composition_tiles_get_tile",
                [tiles](GetTileOutputs& outputs, lu_error* error) {
                    return lu_world_composition_tiles_get_tile(tiles, 0U, &outputs.tile, error);
                },
                [](GetTileOutputs& outputs) {
                    lu_world_composition_tile_release(outputs.tile);
                });
            lu_world_composition_tiles_release(tiles);
        }
    }
    {
        PackageOwner package = make_composition_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct PackageTilesOutputs {
                lu_world_composition_tiles* tiles = nullptr;
            };
            sweep_checked_case<PackageTilesOutputs>(
                "lu_package_decode_world_composition_tiles",
                [&package](PackageTilesOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_composition_tiles(package.get(),
                                                                     &outputs.tiles, error);
                },
                [](PackageTilesOutputs& outputs) {
                    lu_world_composition_tiles_release(outputs.tiles);
                });
        }
    }
}

void test_registry_and_validation_sweeps() {
    {
        PackageOwner package = make_registry_metadata_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ValidationOutputs {
                lu_actor_registry_metadata_validation validation{};
            };
            sweep_checked_case<ValidationOutputs>(
                "lu_package_validate_actor_registry_metadata",
                [&package](ValidationOutputs& outputs, lu_error* error) {
                    return lu_package_validate_actor_registry_metadata(
                        package.get(), 0U, nullptr, &outputs.validation, error);
                },
                NoopCleanup{});
            lu_actor_registry_discovery* discovery = nullptr;
            CHECK(lu_package_discover_actor_registry_metadata(package.get(), &discovery,
                                                              nullptr) == LU_OK);
            if (discovery != nullptr) {
                struct MatchOutputs {
                    lu_actor_registry_match_info info{};
                    lu_string class_path{};
                    lu_actor_metadata* metadata = nullptr;
                    lu_error match_error{};
                };
                sweep_checked_case<MatchOutputs>(
                    "lu_actor_registry_discovery_get_match",
                    [discovery](MatchOutputs& outputs, lu_error* error) {
                        return lu_actor_registry_discovery_get_match(
                            discovery, 0U, &outputs.info, &outputs.class_path, &outputs.metadata,
                            &outputs.match_error, error);
                    },
                    [](MatchOutputs& outputs) {
                        lu_string_release(&outputs.class_path);
                        lu_actor_metadata_release(outputs.metadata);
                    });
                lu_actor_registry_discovery_release(discovery);
            }
        }
    }
    {
        PackageOwner package = make_world_data_layers_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ValidationOutputs {
                lu_world_data_layers_validation validation{};
            };
            sweep_checked_case<ValidationOutputs>(
                "lu_package_validate_world_data_layers_membership",
                [&package](ValidationOutputs& outputs, lu_error* error) {
                    return lu_package_validate_world_data_layers_membership(
                        package.get(), 0U, &outputs.validation, error);
                },
                NoopCleanup{});
        }
    }
}

void test_descriptor_exact_probes() {
    WpDescriptorFixture old_fixture = make_wp_descriptor_old_fixture();
    CHECK(old_fixture.package != nullptr);
    if (old_fixture.package == nullptr) {
        return;
    }
    lu_wp_actor_descriptor* old_descriptor = nullptr;
    size_t consumed = 0U;
    CHECK(lu_package_decode_world_partition_actor_descriptor(
              old_fixture.package.get(), old_fixture.payload.data(), old_fixture.payload.size(),
              &old_fixture.versions, &old_descriptor, &consumed, nullptr) == LU_OK);
    if (old_descriptor != nullptr) {
        check_zero_alloc("lu_wp_actor_descriptor_get_info", [old_descriptor](lu_error* error) {
            lu_wp_actor_descriptor_info info{};
            const lu_status status =
                lu_wp_actor_descriptor_get_info(old_descriptor, &info, error);
            CHECK(status == LU_OK);
            return status;
        });
        check_zero_alloc("lu_wp_actor_descriptor_get_reference",
                         [old_descriptor](lu_error* error) {
                             uint32_t words[4] = {};
                             const lu_status status = lu_wp_actor_descriptor_get_reference(
                                 old_descriptor, 0U, words, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_editor_only_reference",
                         [old_descriptor](lu_error* error) {
                             uint32_t words[4] = {};
                             const lu_status status =
                                 lu_wp_actor_descriptor_get_editor_only_reference(
                                     old_descriptor, 0U, words, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_deprecated_layer",
                         [old_descriptor](lu_error* error) {
                             lu_name_ref name{};
                             const lu_status status =
                                 lu_wp_actor_descriptor_get_deprecated_layer(old_descriptor, 0U,
                                                                             &name, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_component_init",
                         [old_descriptor](lu_error* error) {
                             lu_name_ref type_package{};
                             lu_name_ref type_asset{};
                             lu_name_ref name{};
                             const lu_status status = lu_wp_actor_descriptor_get_component_init(
                                 old_descriptor, 0U, &type_package, &type_asset, &name, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_soft_path_subpath",
                         [old_descriptor](lu_error* error) {
                             lu_string subpath{};
                             const lu_status status = lu_wp_actor_descriptor_get_soft_path_subpath(
                                 old_descriptor, 1U, &subpath, error);
                             CHECK(status == LU_OK && subpath.data != nullptr);
                             lu_string_release(&subpath);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_opaque_tail",
                         [old_descriptor](lu_error* error) {
                             const uint8_t* data = nullptr;
                             size_t size = 0U;
                             const lu_status status = lu_wp_actor_descriptor_get_opaque_tail(
                                 old_descriptor, &data, &size, error);
                             CHECK(status == LU_OK && data != nullptr && size > 0U);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_tail_reason",
                         [old_descriptor](lu_error* error) {
                             lu_string reason{};
                             const lu_status status = lu_wp_actor_descriptor_get_tail_reason(
                                 old_descriptor, &reason, error);
                             CHECK(status == LU_OK && reason.length > 0U);
                             lu_string_release(&reason);
                             return status;
                         });
        lu_wp_actor_descriptor_release(old_descriptor);
    }
    WpDescriptorFixture modern_fixture = make_wp_descriptor_modern_fixture();
    CHECK(modern_fixture.package != nullptr);
    if (modern_fixture.package == nullptr) {
        return;
    }
    lu_wp_actor_descriptor* modern_descriptor = nullptr;
    CHECK(lu_package_decode_world_partition_actor_descriptor(
              modern_fixture.package.get(), modern_fixture.payload.data(),
              modern_fixture.payload.size(), &modern_fixture.versions, &modern_descriptor,
              &consumed, nullptr) == LU_OK);
    if (modern_descriptor != nullptr) {
        check_zero_alloc("lu_wp_actor_descriptor_get_tag",
                         [modern_descriptor](lu_error* error) {
                             lu_name_ref name{};
                             const lu_status status = lu_wp_actor_descriptor_get_tag(
                                 modern_descriptor, 0U, &name, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        check_zero_alloc("lu_wp_actor_descriptor_get_data_layer",
                         [modern_descriptor](lu_error* error) {
                             lu_name_ref name{};
                             const lu_status status = lu_wp_actor_descriptor_get_data_layer(
                                 modern_descriptor, 0U, &name, error);
                             CHECK(status == LU_OK);
                             return status;
                         });
        lu_wp_actor_descriptor_release(modern_descriptor);
    }
}

void test_runtime_exact_probes() {
    PackageOwner package = make_runtime_cell_package();
    CHECK(package != nullptr);
    if (package != nullptr) {
        lu_wp_runtime_cell* cell = nullptr;
        CHECK(lu_package_decode_world_partition_runtime_cell(package.get(), 0U, 1U, 83, &cell,
                                                              nullptr) == LU_OK);
        if (cell != nullptr) {
            check_zero_alloc("lu_wp_runtime_cell_get_info", [cell](lu_error* error) {
                lu_wp_runtime_cell_info info{};
                const lu_status status = lu_wp_runtime_cell_get_info(cell, &info, error);
                CHECK(status == LU_OK);
                return status;
            });
            check_zero_alloc("lu_wp_runtime_cell_get_data_layers_flag",
                             [cell](lu_error* error) {
                                 uint8_t flag = 0U;
                                 const lu_status status =
                                     lu_wp_runtime_cell_get_data_layers_flag(cell, &flag, error);
                                 CHECK(status == LU_OK && flag == 1U);
                                 return status;
                             });
            check_zero_alloc("lu_wp_runtime_cell_get_data_layer", [cell](lu_error* error) {
                lu_name_ref name{};
                const lu_status status =
                    lu_wp_runtime_cell_get_data_layer(cell, 0U, &name, error);
                CHECK(status == LU_OK);
                return status;
            });
            check_zero_alloc("lu_wp_runtime_cell_get_debug_color_raw",
                             [cell](lu_error* error) {
                                 const uint8_t* data = nullptr;
                                 size_t size = 0U;
                                 const lu_status status =
                                     lu_wp_runtime_cell_get_debug_color_raw(cell, &data, &size,
                                                                            error);
                                 CHECK(status == LU_OK && data != nullptr && size == 4U);
                                 return status;
                             });
            lu_wp_runtime_cell_release(cell);
        }
    }
    std::vector<uint8_t> names_bytes;
    world_asset_fixture::put_bool32(names_bytes, true);
    world_asset_fixture::put32(names_bytes, 2U);
    world_asset_fixture::put_name(names_bytes, 3);
    world_asset_fixture::put_name(names_bytes, 4);
    lu_wp_data_layer_names* names = nullptr;
    size_t consumed = 0U;
    CHECK(lu_wp_data_layer_names_decode(0U, names_bytes.data(), names_bytes.size(), &names,
                                        &consumed, nullptr) == LU_OK);
    if (names != nullptr) {
        check_zero_alloc("lu_wp_data_layer_names_flag", [names](lu_error* error) {
            uint8_t flag = 0U;
            const lu_status status = lu_wp_data_layer_names_flag(names, &flag, error);
            CHECK(status == LU_OK && flag == 1U);
            return status;
        });
        check_zero_alloc("lu_wp_data_layer_names_get", [names](lu_error* error) {
            lu_name_ref name{};
            const lu_status status = lu_wp_data_layer_names_get(names, 0U, &name, error);
            CHECK(status == LU_OK);
            return status;
        });
        lu_wp_data_layer_names_release(names);
    }
}

void test_native_exact_probes() {
    PackageOwner package = make_wp_native_plain_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<uint8_t> normal = make_wp_native_normal_bytes();
    lu_wp_native_state* normal_state = nullptr;
    size_t consumed = 0U;
    CHECK(lu_package_decode_world_partition_native(
              package.get(), normal.data(), normal.size(), LU_WP_NATIVE_ARCHIVE_NORMAL, 1U,
              &normal_state, &consumed, nullptr) == LU_OK);
    if (normal_state != nullptr) {
        check_zero_alloc("lu_wp_native_state_get_info", [normal_state](lu_error* error) {
            lu_wp_native_info info{};
            const lu_status status = lu_wp_native_state_get_info(normal_state, &info, error);
            CHECK(status == LU_OK);
            return status;
        });
        lu_wp_native_state_release(normal_state);
    }
    const std::vector<uint8_t> pie = make_wp_native_pie_bytes();
    lu_wp_native_state* pie_state = nullptr;
    CHECK(lu_package_decode_world_partition_native(
              package.get(), pie.data(), pie.size(), LU_WP_NATIVE_ARCHIVE_PIE_DUPLICATE, 0U,
              &pie_state, &consumed, nullptr) == LU_OK);
    if (pie_state != nullptr) {
        check_zero_alloc("lu_wp_native_state_get_generated_package_name",
                         [pie_state](lu_error* error) {
                             lu_string name{};
                             const lu_status status =
                                 lu_wp_native_state_get_generated_package_name(pie_state, 0U,
                                                                               &name, error);
                             CHECK(status == LU_OK && name.data != nullptr);
                             lu_string_release(&name);
                             return status;
                         });
        lu_wp_native_state_release(pie_state);
    }
}

void test_composition_exact_probes() {
    const std::vector<uint8_t> tile_bytes = make_composition_tile_bytes(1U, 2U);
    lu_world_composition_tile* tile = nullptr;
    size_t consumed = 0U;
    CHECK(lu_world_composition_tile_decode(0U, tile_bytes.data(), tile_bytes.size(), 3U, &tile,
                                           &consumed, nullptr) == LU_OK);
    if (tile != nullptr) {
        check_zero_alloc("lu_world_composition_tile_package_name", [tile](lu_error* error) {
            lu_name_ref name{};
            const lu_status status = lu_world_composition_tile_package_name(tile, &name, error);
            CHECK(status == LU_OK);
            return status;
        });
        check_zero_alloc("lu_world_composition_tile_info", [tile](lu_error* error) {
            lu_world_tile_info_data info{};
            const lu_status status = lu_world_composition_tile_info(tile, &info, error);
            CHECK(status == LU_OK);
            return status;
        });
        check_zero_alloc("lu_world_composition_tile_get_lod_info", [tile](lu_error* error) {
            lu_world_tile_lod_info info{};
            const lu_status status =
                lu_world_composition_tile_get_lod_info(tile, 0U, &info, error);
            CHECK(status == LU_OK);
            return status;
        });
        check_zero_alloc("lu_world_composition_tile_layer_name", [tile](lu_error* error) {
            lu_string name{};
            const lu_status status = lu_world_composition_tile_layer_name(tile, &name, error);
            CHECK(status == LU_OK && name.data != nullptr);
            lu_string_release(&name);
            return status;
        });
        check_zero_alloc("lu_world_composition_tile_parent_name", [tile](lu_error* error) {
            lu_string name{};
            const lu_status status = lu_world_composition_tile_parent_name(tile, &name, error);
            CHECK(status == LU_OK && name.data != nullptr);
            lu_string_release(&name);
            return status;
        });
        check_zero_alloc("lu_world_composition_tile_lod_name", [tile](lu_error* error) {
            lu_name_ref name{};
            const lu_status status =
                lu_world_composition_tile_lod_name(tile, 0U, &name, error);
            CHECK(status == LU_OK);
            return status;
        });
        lu_world_composition_tile_release(tile);
    }
}

void test_mapping_and_registry_exact_probes() {
    PackageOwner mapping_package = make_wp_mapping_package();
    CHECK(mapping_package != nullptr);
    if (mapping_package != nullptr) {
        const std::vector<uint8_t> mapping = make_wp_mapping_bytes();
        check_zero_alloc("lu_package_decode_wp_runtime_cell_object_mapping",
                         [&mapping_package, &mapping](lu_error* error) {
                             lu_wp_cell_mapping_info info{};
                             size_t consumed = 0U;
                             const uint8_t* opaque = nullptr;
                             size_t opaque_size = 0U;
                             const lu_status status =
                                 lu_package_decode_wp_runtime_cell_object_mapping(
                                     mapping_package.get(), mapping.data(), mapping.size(), &info,
                                     &consumed, &opaque, &opaque_size, error);
                             CHECK(status == LU_OK && consumed == mapping.size());
                             return status;
                         });
    }
    PackageOwner registry_package = make_registry_metadata_package();
    CHECK(registry_package != nullptr);
    if (registry_package != nullptr) {
        lu_actor_registry_discovery* discovery = nullptr;
        CHECK(lu_package_discover_actor_registry_metadata(registry_package.get(), &discovery,
                                                          nullptr) == LU_OK);
        if (discovery != nullptr) {
            check_zero_alloc("lu_actor_registry_discovery_get_info",
                             [discovery](lu_error* error) {
                                 lu_actor_registry_discovery_info info{};
                                 const lu_status status =
                                     lu_actor_registry_discovery_get_info(discovery, &info, error);
                                 CHECK(status == LU_OK);
                                 return status;
                             });
            lu_actor_registry_discovery_release(discovery);
        }
    }
}

} // namespace

int main() {
    test_descriptor_sweep();
    test_native_and_reflected_sweeps();
    test_runtime_decoder_sweeps();
    test_composition_sweeps();
    test_registry_and_validation_sweeps();
    test_descriptor_exact_probes();
    test_runtime_exact_probes();
    test_native_exact_probes();
    test_composition_exact_probes();
    test_mapping_and_registry_exact_probes();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_partition_sweeps_tests\n");
        return 0;
    }
    return 1;
}

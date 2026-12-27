// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_assets_package_fixtures.h"

#include <libuasset/advanced/assets/animation_sequence_bounds.h>
#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/audio_assets.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/assets/static_mesh_reader.h>
#include <libuasset/advanced/assets/texture_readers.h>
#include <libuasset/advanced/package/compressed_buffer.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace allocation_assets_fixtures;

namespace package_fixtures = allocation_package_fixtures;

namespace {

void test_cached_stream_decodes() {
    PackageOwner package = package_fixtures::make_cached_stream_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const Bytes saved =
        package_fixtures::build_saved_stream(1U, 2U, package_fixtures::GCachedIntValue);

    struct CachedOutputs {
        uasset_material_cached_stream_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<CachedOutputs>(
        "uasset_package_decode_material_interface_cached_stream", CachedOutputs{},
        [&package, &saved](CachedOutputs& out, uasset_error* error) {
            return uasset_package_decode_material_interface_cached_stream(
                package.get(), saved.data(), saved.size(), 1U, &out.info, &out.consumed, error);
        },
        [&saved](const CachedOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_saved_cached_data == 1U && out.info.saved_cached_data == 1U);
            CHECK(out.info.has_cached_stream == 1U);
            CHECK(out.info.cached_stream_offset == 4U);
            CHECK(out.info.cached_stream_length == saved.size() - 4U);
            CHECK(out.consumed == saved.size());
        },
        [](CachedOutputs&) {}, true);
    sweep_assets_case<CachedOutputs>(
        "uasset_package_decode_material_instance_cached_stream", CachedOutputs{},
        [&package, &saved](CachedOutputs& out, uasset_error* error) {
            return uasset_package_decode_material_instance_cached_stream(
                package.get(), saved.data(), saved.size(), 1U, &out.info, &out.consumed, error);
        },
        [&saved](const CachedOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_saved_cached_data == 1U && out.info.saved_cached_data == 1U);
            CHECK(out.info.has_cached_stream == 1U);
            CHECK(out.info.cached_stream_offset == 4U);
            CHECK(out.info.cached_stream_length == saved.size() - 4U);
            CHECK(out.consumed == saved.size());
        },
        [](CachedOutputs&) {}, true);
}

void test_cached_stream_exports() {
    PackageOwner interface_package = package_fixtures::make_interface_cached_export_package();
    CHECK(interface_package != nullptr);
    if (interface_package != nullptr) {
        struct StreamOutputs {
            uasset_material_cached_stream_export_info info{};
        };
        sweep_assets_case<StreamOutputs>(
            "uasset_package_decode_material_interface_cached_stream_export", StreamOutputs{},
            [&interface_package](StreamOutputs& out, uasset_error* error) {
                return uasset_package_decode_material_interface_cached_stream_export(
                    interface_package.get(), 0U, 1U, &out.info, error);
            },
            [](const StreamOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.export_index == 0U);
                CHECK(out.info.has_saved_cached_data == 1U);
                CHECK(out.info.saved_cached_data == 1U);
                CHECK(out.info.has_cached_stream == 1U);
                CHECK(out.info.native_tail_size > 0U);
                CHECK(out.info.cached_stream_offset == out.info.native_tail_offset + 4U);
                CHECK(out.info.cached_stream_length > 0U);
                CHECK(out.info.consumed_size == 4U + out.info.cached_stream_length);
                CHECK(out.info.opaque_tail_offset ==
                      out.info.native_tail_offset + out.info.consumed_size);
                CHECK(out.info.opaque_tail_size == 1U);
            },
            [](StreamOutputs&) {}, true);
    }

    PackageOwner instance_package = package_fixtures::make_instance_cached_export_package();
    CHECK(instance_package != nullptr);
    if (instance_package != nullptr) {
        struct InstanceOutputs {
            uasset_material_instance_cached_stream_export_info info{};
        };
        sweep_assets_case<InstanceOutputs>(
            "uasset_package_decode_material_instance_cached_stream_export", InstanceOutputs{},
            [&instance_package](InstanceOutputs& out, uasset_error* error) {
                return uasset_package_decode_material_instance_cached_stream_export(
                    instance_package.get(), 0U, 1U, 1U, &out.info, error);
            },
            [](const InstanceOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.export_index == 0U);
                CHECK(out.info.has_interface_saved_cached_data == 1U);
                CHECK(out.info.interface_saved_cached_data == 1U);
                CHECK(out.info.has_interface_cached_stream == 1U);
                CHECK(out.info.has_saved_cached_data == 1U);
                CHECK(out.info.saved_cached_data == 1U);
                CHECK(out.info.has_cached_stream == 1U);
                CHECK(out.info.interface_cached_stream_length > 0U);
                CHECK(out.info.cached_stream_length > 0U);
                CHECK(out.info.consumed_size ==
                      8U + out.info.interface_cached_stream_length + out.info.cached_stream_length);
                CHECK(out.info.opaque_tail_offset ==
                      out.info.native_tail_offset + out.info.consumed_size);
                CHECK(out.info.opaque_tail_size == 2U);
            },
            [](InstanceOutputs&) {}, true);
    }
}

void test_material_packages() {
    PackageOwner shader_package = package_fixtures::make_shader_maps_package();
    CHECK(shader_package != nullptr);
    if (shader_package != nullptr) {
        struct ShaderOutputs {
            uasset_material_shader_maps_inspection info{};
            std::array<uasset_byte_range, 2> blocks{};
        };
        sweep_assets_case<ShaderOutputs>(
            "uasset_package_decode_material_shader_maps", ShaderOutputs{},
            [&shader_package](ShaderOutputs& out, uasset_error* error) {
                return uasset_package_decode_material_shader_maps(
                    shader_package.get(), 0U, out.blocks.data(),
                    static_cast<std::uint32_t>(out.blocks.size()), &out.info, error);
            },
            [](const ShaderOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.has_shader_map_blocks == 1U);
                CHECK(out.info.block_count == 2U);
                CHECK(out.info.native_tail_size > 0U);
                CHECK(out.info.opaque_tail_size == 2U);
                CHECK(out.blocks[0].size == GShaderMapBlockLengthA);
                CHECK(out.blocks[1].size == GShaderMapBlockLengthB);
                CHECK(out.blocks[0].offset == out.info.native_tail_offset + 8U);
                CHECK(out.blocks[1].offset == out.info.native_tail_offset + 15U);
            },
            [](ShaderOutputs&) {}, true);
    }

    PackageOwner subobject_package = package_fixtures::make_material_subobject_package();
    CHECK(subobject_package != nullptr);
    if (subobject_package != nullptr) {
        struct SummaryOutputs {
            uasset_material_interface_subobjects_info info{};
        };
        sweep_assets_case<SummaryOutputs>(
            "uasset_package_get_material_interface_subobjects_info", SummaryOutputs{},
            [&subobject_package](SummaryOutputs& out, uasset_error* error) {
                return uasset_package_get_material_interface_subobjects_info(
                    subobject_package.get(), 0U, &out.info, error);
            },
            [](const SummaryOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.material_export_index == 0U);
                CHECK(out.info.subobject_count == 2U);
                CHECK(out.info.editor_only_data_count == 1U);
            },
            [](SummaryOutputs&) {}, true);

        struct FindOutputs {
            std::uint8_t present = 0U;
            std::uint32_t export_index = 0U;
        };
        FindOutputs find_before{};
        find_before.present = 9U;
        find_before.export_index = 99U;
        sweep_assets_case<FindOutputs>(
            "uasset_package_find_material_editor_only_data_export", find_before,
            [&subobject_package](FindOutputs& out, uasset_error* error) {
                return uasset_package_find_material_editor_only_data_export(
                    subobject_package.get(), 0U, &out.present, &out.export_index, error);
            },
            [](const FindOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.present == 1U && out.export_index == 1U);
            },
            [](FindOutputs&) {}, true);

        struct SubobjectOutputs {
            uasset_material_interface_subobject_info info{};
        };
        sweep_assets_case<SubobjectOutputs>(
            "uasset_package_get_material_interface_subobject", SubobjectOutputs{},
            [&subobject_package](SubobjectOutputs& out, uasset_error* error) {
                return uasset_package_get_material_interface_subobject(subobject_package.get(), 0U,
                                                                       0U, &out.info, error);
            },
            [](const SubobjectOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.export_index == 1U);
                CHECK(out.info.object_name.index == 6);
                CHECK(out.info.is_editor_only_data == 1U);
                CHECK(out.info.name_text.data != nullptr);
                CHECK(std::strcmp(out.info.name_text.data, "MatAssetEditorOnlyData") == 0);
                CHECK(out.info.class_path.data != nullptr);
                CHECK(std::strcmp(out.info.class_path.data, "/Script/Engine.Material") == 0);
            },
            [](SubobjectOutputs& out) {
                if (out.info.name_text.data != nullptr) {
                    uasset_string_release(&out.info.name_text);
                }
                if (out.info.class_path.data != nullptr) {
                    uasset_string_release(&out.info.class_path);
                }
            },
            true);
    }

    PackageOwner import_package = package_fixtures::make_asset_import_data_package();
    CHECK(import_package != nullptr);
    if (import_package != nullptr) {
        struct ImportOutputs {
            uasset_package_asset_import_data_info info{};
            uasset_string json{};
        };
        sweep_assets_case<ImportOutputs>(
            "uasset_package_decode_asset_import_data_export", ImportOutputs{},
            [&import_package](ImportOutputs& out, uasset_error* error) {
                return uasset_package_decode_asset_import_data_export(import_package.get(), 0U, 1U,
                                                                      &out.info, &out.json, error);
            },
            [](const ImportOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.family == UASSET_ASSET_FAMILY_ASSET_IMPORT_DATA);
                CHECK(out.info.has_json_blob == 1U);
                CHECK(out.info.has_tagged_properties_tail == 1U);
                CHECK(out.info.payload_size > out.info.json_blob_wire_size);
                CHECK(out.info.json_blob_wire_size > 0U);
                CHECK(out.info.tagged_properties_size == 2U);
                CHECK(out.json.data != nullptr && out.json.length > 10U);
                CHECK(out.json.data[0] == '{');
            },
            [](ImportOutputs& out) {
                if (out.json.data != nullptr) {
                    uasset_string_release(&out.json);
                }
            },
            true);
    }
}

void test_animation_packages() {
    PackageOwner package = package_fixtures::make_anim_sequence_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    struct AnimOutputs {
        uasset_anim_sequence_compressed_info info{};
        uasset_anim_compressed_data* data = nullptr;
    };
    sweep_assets_case<AnimOutputs>(
        "uasset_package_decode_anim_sequence_compressed", AnimOutputs{},
        [&package](AnimOutputs& out, uasset_error* error) {
            return uasset_package_decode_anim_sequence_compressed(package.get(), 0U, 1U, 0U,
                                                                  &out.info, &out.data, error);
        },
        [](const AnimOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_compressed_data_flag == 1U);
            CHECK(out.info.has_compressed_data == 1U);
            CHECK(out.info.header.curve_name_storage == UASSET_CURVE_NAME_STORAGE_DDC_FSTRING);
            CHECK(out.info.header.track_map_count == 1U);
            CHECK(out.info.header.curve_count == 2U);
            CHECK(out.data != nullptr);
            if (out.data != nullptr) {
                CHECK(uasset_anim_compressed_data_track_count(out.data) == 1U);
                CHECK(uasset_anim_compressed_data_curve_count(out.data) == 2U);
                CHECK(uasset_anim_compressed_data_curve_name_storage(out.data) ==
                      UASSET_CURVE_NAME_STORAGE_DDC_FSTRING);
            }
        },
        [](AnimOutputs& out) {
            if (out.data != nullptr) {
                uasset_anim_compressed_data_release(out.data);
            }
        },
        true);

    struct BoundsOutputs {
        uasset_anim_sequence_compressed_bounds_info info{};
    };
    sweep_assets_case<BoundsOutputs>(
        "uasset_package_inspect_anim_sequence_compressed_bounds", BoundsOutputs{},
        [&package](BoundsOutputs& out, uasset_error* error) {
            return uasset_package_inspect_anim_sequence_compressed_bounds(package.get(), 0U, 1U, 0U,
                                                                          &out.info, error);
        },
        [](const BoundsOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_compressed_data_flag == 1U);
            CHECK(out.info.has_compressed_data == 1U);
            CHECK(out.info.has_framing == 1U);
            CHECK(out.info.flag_offset > 0U);
            CHECK(out.info.compressed_data_offset > out.info.flag_offset);
            CHECK(out.info.framing.header.curve_count == 2U);
            CHECK(out.info.framing.header.curve_name_storage ==
                  UASSET_CURVE_NAME_STORAGE_DDC_FSTRING);
            CHECK(out.info.framing.opaque_tail_size == 2U);
        },
        [](BoundsOutputs&) {}, true);
}

void test_trailer_compressed_buffer() {
    const Bytes package_bytes = package_fixtures::build_trailer_compressed_package_bytes();
    PackageOwner package(
        uasset_package_open_memory(package_bytes.data(), package_bytes.size(), nullptr, nullptr),
        uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct TrailerOutputs {
        uasset_compressed_buffer_info info{};
    };
    sweep_assets_case<TrailerOutputs>(
        "uasset_package_decode_trailer_compressed_buffer", TrailerOutputs{},
        [&package](TrailerOutputs& out, uasset_error* error) {
            return uasset_package_decode_trailer_compressed_buffer(package.get(), 0U, &out.info,
                                                                   error);
        },
        [](const TrailerOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.method == UASSET_COMPRESSED_METHOD_NONE);
            CHECK(out.info.total_raw_size == 2U);
            CHECK(out.info.total_compressed_size > 0U);
        },
        [](TrailerOutputs&) {}, false);
}

void test_export_inspections() {
    PackageOwner audio_package = package_fixtures::make_inspect_audio_package();
    CHECK(audio_package != nullptr);
    if (audio_package != nullptr) {
        struct AudioOutputs {
            uasset_audio_export_inspection info{};
        };
        sweep_assets_case<AudioOutputs>(
            "uasset_package_inspect_audio_export", AudioOutputs{},
            [&audio_package](AudioOutputs& out, uasset_error* error) {
                return uasset_package_inspect_audio_export(audio_package.get(), 0U, 0U, 0U,
                                                           &out.info, error);
            },
            [](const AudioOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.family == UASSET_ASSET_FAMILY_SOUND_WAVE);
                CHECK(out.info.has_native_tail == 1U);
                CHECK(out.info.has_sound_wave_native == 1U);
                CHECK(out.info.has_sound_cue_native == 0U);
                CHECK(out.info.sound_wave.struct_size == sizeof(out.info.sound_wave));
                CHECK(out.info.sound_wave.flags == GSoundUncookedFlags);
                CHECK(out.info.sound_wave.has_owner_loading_behavior == 1U);
            },
            [](AudioOutputs&) {}, true);
    }

    PackageOwner static_package = package_fixtures::make_inspect_static_mesh_package();
    CHECK(static_package != nullptr);
    if (static_package != nullptr) {
        struct StaticOutputs {
            uasset_static_mesh_export_inspection info{};
        };
        sweep_assets_case<StaticOutputs>(
            "uasset_package_inspect_static_mesh_export", StaticOutputs{},
            [&static_package](StaticOutputs& out, uasset_error* error) {
                return uasset_package_inspect_static_mesh_export(static_package.get(), 0U, 1U,
                                                                 &out.info, error);
            },
            [](const StaticOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.family == UASSET_ASSET_FAMILY_STATIC_MESH);
                CHECK(out.info.has_property_frame == 1U);
                CHECK(out.info.has_static_mesh_prefix == 1U);
                CHECK(out.info.global_strip_flags == GGlobalStripByte);
                CHECK(out.info.class_strip_flags == GClassStripByte);
                CHECK(out.info.b_cooked == 0U);
                CHECK(out.info.has_nav_collision_ref == 1U);
                CHECK(out.info.body_setup_ref == GBodySetupRef);
                CHECK(out.info.nav_collision_ref == GNavCollisionRef);
                CHECK(out.info.prefix_consumed_size ==
                      allocation_assets_fixtures::build_static_mesh_prefix().size());
                CHECK(out.info.opaque_tail_size == 0U);
                CHECK(out.info.tagged_property_count == 0U);
            },
            [](StaticOutputs&) {}, true);
    }

    PackageOwner texture_package = package_fixtures::make_inspect_texture_package();
    CHECK(texture_package != nullptr);
    if (texture_package != nullptr) {
        struct TextureOutputs {
            uasset_texture_export_inspection info{};
        };
        sweep_assets_case<TextureOutputs>(
            "uasset_package_inspect_texture_export", TextureOutputs{},
            [&texture_package](TextureOutputs& out, uasset_error* error) {
                return uasset_package_inspect_texture_export(texture_package.get(), 0U, 0U,
                                                             &out.info, error);
            },
            [](const TextureOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.family == UASSET_ASSET_FAMILY_TEXTURE2D);
                CHECK(out.info.is_texture2d == 1U);
                CHECK(out.info.has_property_frame == 1U);
                CHECK(out.info.has_texture_prefix == 1U);
                CHECK(out.info.global_strip_flags == GGlobalStripByte);
                CHECK(out.info.class_strip_flags == GClassStripByte);
                CHECK(out.info.b_cooked == 0U);
                CHECK(out.info.has_cooked_branch == 0U);
                CHECK(out.info.prefix_consumed_size == 6U);
                CHECK(out.info.native_tail_size == 6U);
                CHECK(out.info.opaque_tail_size == 0U);
                CHECK(out.info.tagged_property_count == 0U);
            },
            [](TextureOutputs&) {}, true);
    }
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "allocation_assets_material_package_sweeps.out";
    (void)output_path;
    test_cached_stream_decodes();
    test_cached_stream_exports();
    test_material_packages();
    test_animation_packages();
    test_trailer_compressed_buffer();
    test_export_inspections();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_assets_material_package_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", allocation_test::GFailures);
    return 1;
}

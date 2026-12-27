// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_assets_fixtures.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace allocation_assets_fixtures;

namespace {

void test_preservation_sweeps() {
    PackageOwner package = make_preservation_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }

    struct InfoOutputs {
        uasset_asset_preservation_info info{};
    };
    sweep_assets_case<InfoOutputs>(
        "uasset_asset_preservation_get_info", InfoOutputs{},
        [report](InfoOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_info(report, &out.info, error);
        },
        [](const InfoOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_property_frame == 1U);
            CHECK(out.info.payload_size > 0U);
        },
        [](InfoOutputs&) {}, false);

    struct SummaryOutputs {
        uasset_package_summary_metadata metadata{};
    };
    sweep_assets_case<SummaryOutputs>(
        "uasset_asset_preservation_get_summary_metadata", SummaryOutputs{},
        [report](SummaryOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_summary_metadata(report, &out.metadata, error);
        },
        [](const SummaryOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.metadata.struct_size == sizeof(out.metadata));
            CHECK(out.metadata.metadata_offset == GMetaOffset);
            CHECK(out.metadata.thumbnail_table_offset == GThumbnailOffset);
            CHECK(out.metadata.asset_registry_data_offset == GRegistryOffset);
            CHECK(out.metadata.world_tile_info_data_offset == GTileOffset);
        },
        [](SummaryOutputs&) {}, false);

    struct InspectionOutputs {
        uasset_asset_export_inspection inspection{};
    };
    sweep_assets_case<InspectionOutputs>(
        "uasset_asset_preservation_get_asset_inspection", InspectionOutputs{},
        [report](InspectionOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_asset_inspection(report, &out.inspection, error);
        },
        [](const InspectionOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.inspection.struct_size == sizeof(out.inspection));
            CHECK(out.inspection.has_property_frame == 1U);
            CHECK(out.inspection.has_opaque_native_block == 1U);
        },
        [](InspectionOutputs&) {}, false);

    struct PayloadOutputs {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    sweep_assets_case<PayloadOutputs>(
        "uasset_asset_preservation_get_export_payload", PayloadOutputs{},
        [report](PayloadOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_export_payload(report, &out.data, &out.size,
                                                                error);
        },
        [](const PayloadOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size > 0U);
        },
        [](PayloadOutputs&) {}, false);
    sweep_assets_case<PayloadOutputs>(
        "uasset_asset_preservation_get_tagged_stream", PayloadOutputs{},
        [report](PayloadOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_tagged_stream(report, &out.data, &out.size, error);
        },
        [](const PayloadOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size > 0U);
        },
        [](PayloadOutputs&) {}, false);
    sweep_assets_case<PayloadOutputs>(
        "uasset_asset_preservation_get_opaque_native", PayloadOutputs{},
        [report](PayloadOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_opaque_native(report, &out.data, &out.size, error);
        },
        [](const PayloadOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size > 0U);
        },
        [](PayloadOutputs&) {}, false);

    CHECK(uasset_asset_preservation_custom_version_count(report) >= 1U);
    struct CustomVersionOutputs {
        uasset_custom_version_info info{};
        uasset_string key{};
        uasset_string friendly{};
        uasset_string registered{};
    };
    sweep_assets_case<CustomVersionOutputs>(
        "uasset_asset_preservation_get_custom_version", CustomVersionOutputs{},
        [report](CustomVersionOutputs& out, uasset_error* error) {
            return uasset_asset_preservation_get_custom_version(
                report, 0U, &out.info, &out.key, &out.friendly, &out.registered, error);
        },
        [](const CustomVersionOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.key.data != nullptr && out.key.length > 0U);
            CHECK(out.registered.data != nullptr && out.registered.length > 0U);
        },
        [](CustomVersionOutputs& out) {
            uasset_string_release(&out.key);
            uasset_string_release(&out.friendly);
            uasset_string_release(&out.registered);
        },
        false);
    uasset_asset_preservation_report_release(report);
}

void test_audio_classification_sweep() {
    struct ClassifyOutputs {
        uasset_audio_asset_composition info{};
    };
    sweep_assets_case<ClassifyOutputs>(
        "uasset_audio_asset_classify", ClassifyOutputs{},
        [](ClassifyOutputs& out, uasset_error* error) {
            return uasset_audio_asset_classify("/Script/Engine.SoundWave", &out.info, error);
        },
        [](const ClassifyOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.family == UASSET_ASSET_FAMILY_SOUND_WAVE);
        },
        [](ClassifyOutputs&) {}, false);
}

void test_audio_decoder_sweeps() {
    const Bytes wave = build_sound_wave_tail();
    struct WaveOutputs {
        uasset_sound_wave_native_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<WaveOutputs>(
        "uasset_sound_wave_native_decode", WaveOutputs{},
        [&wave](WaveOutputs& out, uasset_error* error) {
            return uasset_sound_wave_native_decode(0U, wave.data(), wave.size(), 0U, &out.info,
                                                   &out.consumed, error);
        },
        [&wave](const WaveOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.flags == GSoundUncookedFlags);
            CHECK(out.info.has_owner_loading_behavior == 1U);
            CHECK(out.info.compressed_data_guid_words[0] == GGuidWords[0]);
            CHECK(out.consumed == wave.size());
        },
        [](WaveOutputs&) {}, false);

    struct WavePrefixOutputs {
        uasset_sound_wave_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<WavePrefixOutputs>(
        "uasset_sound_wave_prefix_decode", WavePrefixOutputs{},
        [&wave](WavePrefixOutputs& out, uasset_error* error) {
            return uasset_sound_wave_prefix_decode(0U, wave.data(), wave.size(), 0U, &out.info,
                                                   &out.consumed, error);
        },
        [&wave](const WavePrefixOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.flags == GSoundUncookedFlags && out.info.has_unknown_flags == 0U);
            CHECK(out.consumed == 4U && out.consumed < wave.size());
        },
        [](WavePrefixOutputs&) {}, false);

    uasset_sound_wave_native_info wave_info{};
    std::size_t wave_consumed = 0U;
    CHECK(uasset_sound_wave_native_decode(0U, wave.data(), wave.size(), 0U, &wave_info,
                                          &wave_consumed, nullptr) == UASSET_OK);
    sweep_no_outputs(
        "uasset_sound_wave_validate_uncooked",
        [&wave_info](uasset_error* error) {
            return uasset_sound_wave_validate_uncooked(&wave_info, error);
        },
        false);

    const Bytes cue = build_sound_cue_prefix();
    struct CueOutputs {
        uasset_sound_cue_native_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<CueOutputs>(
        "uasset_sound_cue_native_decode", CueOutputs{},
        [&cue](CueOutputs& out, uasset_error* error) {
            return uasset_sound_cue_native_decode(0U, cue.data(), cue.size(), 1U, &out.info,
                                                  &out.consumed, error);
        },
        [&cue](const CueOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_strip_and_graph == 1U);
            CHECK(out.info.sound_cue_graph_ref == GSoundCueGraphRef);
            CHECK(out.consumed == cue.size());
        },
        [](CueOutputs&) {}, false);

    struct CuePrefixOutputs {
        uasset_sound_cue_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<CuePrefixOutputs>(
        "uasset_sound_cue_prefix_decode", CuePrefixOutputs{},
        [&cue](CuePrefixOutputs& out, uasset_error* error) {
            return uasset_sound_cue_prefix_decode(0U, cue.data(), cue.size(), 1U, &out.info,
                                                  &out.consumed, error);
        },
        [&cue](const CuePrefixOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_strip_and_graph == 1U);
            CHECK(out.info.global_strip_flags == GGlobalStripByte);
            CHECK(out.consumed == cue.size());
        },
        [](CuePrefixOutputs&) {}, false);
}

void test_static_mesh_sweeps() {
    const Bytes prefix = build_static_mesh_prefix();
    struct PrefixOutputs {
        uasset_static_mesh_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<PrefixOutputs>(
        "uasset_static_mesh_prefix_decode", PrefixOutputs{},
        [&prefix](PrefixOutputs& out, uasset_error* error) {
            return uasset_static_mesh_prefix_decode(0U, prefix.data(), prefix.size(), 1U, &out.info,
                                                    &out.consumed, error);
        },
        [&prefix](const PrefixOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_nav_collision_ref == 1U);
            CHECK(out.info.body_setup_ref == GBodySetupRef);
            CHECK(out.info.nav_collision_ref == GNavCollisionRef);
            CHECK(out.consumed == prefix.size());
        },
        [](PrefixOutputs&) {}, false);

    struct NativeOutputs {
        uasset_static_mesh_native_info info{};
    };
    sweep_assets_case<NativeOutputs>(
        "uasset_static_mesh_native_decode", NativeOutputs{},
        [&prefix](NativeOutputs& out, uasset_error* error) {
            return uasset_static_mesh_native_decode(0U, prefix.data(), prefix.size(), 1U, &out.info,
                                                    error);
        },
        [&prefix](const NativeOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.prefix_size == prefix.size());
            CHECK(out.info.has_opaque_tail == 0U);
            CHECK(out.info.lighting_guid_words[3] == GGuidWords[3]);
        },
        [](NativeOutputs&) {}, false);

    uasset_static_mesh_native_info native{};
    CHECK(uasset_static_mesh_native_decode(0U, prefix.data(), prefix.size(), 1U, &native,
                                           nullptr) == UASSET_OK);
    sweep_no_outputs(
        "uasset_static_mesh_native_validate_uncooked",
        [&native](uasset_error* error) {
            return uasset_static_mesh_native_validate_uncooked(&native, error);
        },
        false);
}

void test_texture_sweeps() {
    const Bytes texture_prefix = build_texture_native_prefix();
    struct TextureOutputs {
        uasset_texture_native_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<TextureOutputs>(
        "uasset_texture_native_decode", TextureOutputs{},
        [&texture_prefix](TextureOutputs& out, uasset_error* error) {
            return uasset_texture_native_decode(0U, texture_prefix.data(), texture_prefix.size(),
                                                &out.info, &out.consumed, error);
        },
        [&texture_prefix](const TextureOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.global_strip_flags == GGlobalStripByte);
            CHECK(out.info.unknown_global_bits == 0U);
            CHECK(out.consumed == texture_prefix.size());
        },
        [](TextureOutputs&) {}, false);

    const Bytes prefix2d = build_texture2d_native_prefix();
    struct Prefix2dOutputs {
        uasset_texture2d_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<Prefix2dOutputs>(
        "uasset_texture2d_prefix_decode", Prefix2dOutputs{},
        [&prefix2d](Prefix2dOutputs& out, uasset_error* error) {
            return uasset_texture2d_prefix_decode(0U, prefix2d.data(), prefix2d.size(), &out.info,
                                                  &out.consumed, error);
        },
        [&prefix2d](const Prefix2dOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.b_cooked == 0U);
            CHECK(out.info.has_cooked_platform_block == 0U);
            CHECK(out.consumed == prefix2d.size());
        },
        [](Prefix2dOutputs&) {}, false);

    struct Native2dOutputs {
        uasset_texture2d_native_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<Native2dOutputs>(
        "uasset_texture2d_native_decode", Native2dOutputs{},
        [&prefix2d](Native2dOutputs& out, uasset_error* error) {
            return uasset_texture2d_native_decode(0U, prefix2d.data(), prefix2d.size(), 0U,
                                                  &out.info, &out.consumed, error);
        },
        [&prefix2d](const Native2dOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.b_cooked == 0U && out.info.has_cooked_branch == 0U);
            CHECK(out.info.opaque_tail_offset == prefix2d.size());
            CHECK(out.consumed == prefix2d.size());
        },
        [](Native2dOutputs&) {}, false);

    uasset_texture2d_prefix_info prefix_info{};
    std::size_t consumed = 0U;
    CHECK(uasset_texture2d_prefix_decode(0U, prefix2d.data(), prefix2d.size(), &prefix_info,
                                         &consumed, nullptr) == UASSET_OK);
    sweep_no_outputs(
        "uasset_texture2d_validate_uncooked",
        [&prefix_info](uasset_error* error) {
            return uasset_texture2d_validate_uncooked(&prefix_info, error);
        },
        false);

    uasset_texture2d_native_info native_info{};
    CHECK(uasset_texture2d_native_decode(0U, prefix2d.data(), prefix2d.size(), 0U, &native_info,
                                         &consumed, nullptr) == UASSET_OK);
    sweep_no_outputs(
        "uasset_texture2d_native_validate_uncooked",
        [&native_info](uasset_error* error) {
            return uasset_texture2d_native_validate_uncooked(&native_info, error);
        },
        false);
}

void test_editor_bulk_validation_sweep() {
    Bytes bytes = test_fixtures::build_f1_package();
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::array<std::uint8_t, 20> id = test_fixtures::trailer::make_identifier(0x50U);
    const Bytes record = test_fixtures::editor_bulk::build_editor_prefix(
        UASSET_EDITOR_BULK_FLAG_IS_COOKED, false, id, 0, 0);
    CHECK(record.size() == test_fixtures::editor_bulk::kEditorPrefixBytes);
    struct ValidationOutputs {
        uasset_editor_bulk_validation_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<ValidationOutputs>(
        "uasset_package_validate_editor_bulk_data", ValidationOutputs{},
        [&package, &record](ValidationOutputs& out, uasset_error* error) {
            return uasset_package_validate_editor_bulk_data(
                package.get(), 0U, record.data(), record.size(),
                test_fixtures::editor_bulk::kEditorPrefixBytes, &out.info, &out.consumed, error);
        },
        [&record](const ValidationOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.resolution == UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_EXTERNAL);
            CHECK(out.consumed == record.size());
        },
        [](ValidationOutputs&) {}, false);
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path =
        argc > 1 ? argv[1] : "allocation_assets_preservation_media_sweeps.out";
    (void)output_path;
    test_preservation_sweeps();
    test_audio_classification_sweep();
    test_audio_decoder_sweeps();
    test_static_mesh_sweeps();
    test_texture_sweeps();
    test_editor_bulk_validation_sweep();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_assets_preservation_media_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", allocation_test::GFailures);
    return 1;
}

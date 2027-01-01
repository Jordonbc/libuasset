// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_assets_fixtures.h"
#include <libuasset/advanced/package/name_types.h>

#include <libuasset/advanced/assets/animation_sequence_bounds.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace allocation_assets_fixtures;

namespace {

void test_anim_accessors() {
    const Bytes ddc_block = build_anim_ddc_block();
    uasset_anim_compressed_header_info ddc_header{};
    uasset_anim_compressed_data* ddc_data = nullptr;
    CHECK(uasset_anim_compressed_data_decode(0U, ddc_block.data(), ddc_block.size(), 1U, 0U,
                                             &ddc_header, &ddc_data, nullptr) == UASSET_OK);
    CHECK(ddc_data != nullptr);
    if (ddc_data == nullptr) {
        return;
    }

    struct StorageOutputs {
        std::uint32_t storage = 0U;
    };
    sweep_assets_case<StorageOutputs>(
        "uasset_anim_compressed_data_curve_name_storage", StorageOutputs{},
        [ddc_data](StorageOutputs& out, uasset_error*) {
            out.storage = uasset_anim_compressed_data_curve_name_storage(ddc_data);
            return UASSET_OK;
        },
        [](const StorageOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.storage == static_cast<std::uint32_t>(UASSET_CURVE_NAME_STORAGE_DDC_FSTRING));
        },
        [](StorageOutputs&) {}, false);

    struct TrackOutputs {
        uasset_anim_track_skeleton_pair pair{};
    };
    sweep_assets_case<TrackOutputs>(
        "uasset_anim_compressed_data_get_track", TrackOutputs{},
        [ddc_data](TrackOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_data_get_track(ddc_data, 0U, &out.pair, error);
        },
        [](const TrackOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.pair.track_index == static_cast<std::int32_t>(GTrackIndex));
            CHECK(out.pair.bone_tree_index == static_cast<std::int32_t>(GBoneTreeIndex));
        },
        [](TrackOutputs&) {}, false);

    struct CurveStringOutputs {
        uasset_string name{};
    };
    sweep_assets_case<CurveStringOutputs>(
        "uasset_anim_compressed_data_get_curve_string", CurveStringOutputs{},
        [ddc_data](CurveStringOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_data_get_curve_string(ddc_data, 0U, &out.name, error);
        },
        [](const CurveStringOutputs& out, const allocation_test::SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(out.name.data != nullptr && out.name.length == 6U);
                CHECK(std::memcmp(out.name.data, "curvea", 6U) == 0);
            }
        },
        [](CurveStringOutputs& out) { uasset_string_release(&out.name); }, false);
    uasset_anim_compressed_data_release(ddc_data);

    const Bytes indexed_block = build_anim_indexed_block();
    uasset_anim_compressed_header_info indexed_header{};
    uasset_anim_compressed_data* indexed_data = nullptr;
    CHECK(uasset_anim_compressed_data_decode(0U, indexed_block.data(), indexed_block.size(), 0U, 0U,
                                             &indexed_header, &indexed_data, nullptr) == UASSET_OK);
    CHECK(indexed_data != nullptr);
    if (indexed_data == nullptr) {
        return;
    }
    struct CurveRefOutputs {
        uasset_name_ref name{};
    };
    sweep_assets_case<CurveRefOutputs>(
        "uasset_anim_compressed_data_get_curve_name_ref", CurveRefOutputs{},
        [indexed_data](CurveRefOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_data_get_curve_name_ref(indexed_data, 0U, &out.name,
                                                                  error);
        },
        [](const CurveRefOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.name.index == static_cast<std::int32_t>(GCurveNameIndexA));
            CHECK(out.name.number == 0);
        },
        [](CurveRefOutputs&) {}, false);
    uasset_anim_compressed_data_release(indexed_data);
}

void test_anim_framing_sweeps() {
    const Bytes block = build_anim_ddc_block();
    struct HeaderOutputs {
        uasset_anim_compressed_header_info header{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<HeaderOutputs>(
        "uasset_anim_compressed_header_decode", HeaderOutputs{},
        [&block](HeaderOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_header_decode(0U, block.data(), block.size(), 1U, 0U,
                                                        &out.header, &out.consumed, error);
        },
        [](const HeaderOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.header.track_map_count == 1U && out.header.curve_count == 2U);
            CHECK(out.consumed == static_cast<std::size_t>(out.header.header_end_offset));
        },
        [](HeaderOutputs&) {}, true);

    struct DataOutputs {
        uasset_anim_compressed_header_info header{};
        uasset_anim_compressed_data* data = nullptr;
    };
    sweep_assets_case<DataOutputs>(
        "uasset_anim_compressed_data_decode", DataOutputs{},
        [&block](DataOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_data_decode(0U, block.data(), block.size(), 1U, 0U,
                                                      &out.header, &out.data, error);
        },
        [](const DataOutputs& out, const allocation_test::SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(out.data != nullptr && out.header.track_map_count == 1U);
            }
        },
        [](DataOutputs& out) { uasset_anim_compressed_data_release(out.data); }, true);

    struct BoundsOutputs {
        uasset_anim_compressed_bounds_info bounds{};
    };
    sweep_assets_case<BoundsOutputs>(
        "uasset_anim_compressed_inspect_bounds", BoundsOutputs{},
        [&block](BoundsOutputs& out, uasset_error* error) {
            return uasset_anim_compressed_inspect_bounds(0U, block.data(), block.size(), 1U, 0U,
                                                         &out.bounds, error);
        },
        [](const BoundsOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.bounds.header.track_map_count == 1U);
            CHECK((out.bounds.flags & UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM) != 0U);
        },
        [](BoundsOutputs&) {}, true);
}

void test_asset_classification_sweeps() {
    struct ClassOutputs {
        uasset_asset_class_info info{};
    };
    sweep_assets_case<ClassOutputs>(
        "uasset_asset_classify_class_path", ClassOutputs{},
        [](ClassOutputs& out, uasset_error* error) {
            return uasset_asset_classify_class_path("/Script/Engine.StaticMesh", &out.info, error);
        },
        [](const ClassOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.family == UASSET_ASSET_FAMILY_STATIC_MESH);
        },
        [](ClassOutputs&) {}, false);

    struct UserDataOutputs {
        uasset_asset_user_data_info info{};
    };
    sweep_assets_case<UserDataOutputs>(
        "uasset_asset_user_data_classify", UserDataOutputs{},
        [](UserDataOutputs& out, uasset_error* error) {
            return uasset_asset_user_data_classify("/Script/Engine.AssetUserData", &out.info,
                                                   error);
        },
        [](const UserDataOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.family == UASSET_ASSET_FAMILY_ASSET_USER_DATA);
            CHECK(out.info.is_documented_base_class == 1U);
        },
        [](UserDataOutputs&) {}, false);
}

void test_asset_validation_and_import_sweeps() {
    uasset_asset_export_inspection inspection{};
    inspection.struct_size = sizeof(inspection);
    inspection.payload_size = GCompressedRawLayoutBytes;
    inspection.has_property_frame = 1U;
    inspection.tagged_stream_offset = 0U;
    inspection.tagged_stream_length = 2U;
    inspection.native_tail_offset = 2U;
    inspection.has_opaque_native_block = 1U;
    inspection.opaque_native_offset = 2U;
    inspection.opaque_native_size = 2U;
    sweep_no_outputs(
        "uasset_asset_export_validate_layout",
        [&inspection](uasset_error* error) {
            return uasset_asset_export_validate_layout(&inspection, error);
        },
        false);
    sweep_no_outputs(
        "uasset_asset_export_validate_uncooked",
        [&inspection](uasset_error* error) {
            return uasset_asset_export_validate_uncooked(&inspection, error);
        },
        false);

    const Bytes json = build_import_json_bytes();
    struct ImportOutputs {
        uasset_string text{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<ImportOutputs>(
        "uasset_asset_import_data_decode", ImportOutputs{},
        [&json](ImportOutputs& out, uasset_error* error) {
            return uasset_asset_import_data_decode(0U, json.data(), json.size(), 1U, &out.text,
                                                   &out.consumed, error);
        },
        [&json](const ImportOutputs& out, const allocation_test::SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(out.text.data != nullptr && out.text.length == GJsonTextLength);
                CHECK(std::memcmp(out.text.data, GJsonText, GJsonTextLength) == 0);
                CHECK(out.consumed == json.size());
            }
        },
        [](ImportOutputs& out) { uasset_string_release(&out.text); }, true);

    struct RecordOutputs {
        uasset_asset_import_data_record_info info{};
        uasset_string text{};
    };
    sweep_assets_case<RecordOutputs>(
        "uasset_asset_import_data_record_decode", RecordOutputs{},
        [&json](RecordOutputs& out, uasset_error* error) {
            return uasset_asset_import_data_record_decode(0U, json.data(), json.size(), 1U,
                                                          &out.info, &out.text, error);
        },
        [](const RecordOutputs& out, const allocation_test::SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(out.info.has_json_blob == 1U);
                CHECK(out.text.data != nullptr && out.text.length == GJsonTextLength);
            }
        },
        [](RecordOutputs& out) { uasset_string_release(&out.text); }, true);
}

void test_material_decoder_sweeps() {
    const Bytes word_bytes = {0x11U, 0x22U, 0x33U, 0x44U};
    struct LegacyColorOutputs {
        uasset_material_expression_legacy_color_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<LegacyColorOutputs>(
        "uasset_material_expression_legacy_color_decode", LegacyColorOutputs{},
        [&word_bytes](LegacyColorOutputs& out, uasset_error* error) {
            return uasset_material_expression_legacy_color_decode(
                0U, word_bytes.data(), word_bytes.size(), 1U, &out.info, &out.consumed, error);
        },
        [](const LegacyColorOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_color_constant == 1U && out.consumed == 4U);
        },
        [](LegacyColorOutputs&) {}, false);

    Bytes bool_bytes;
    put_bool32(bool_bytes, true);
    struct NaniteOutputs {
        uasset_material_force_nanite_usage_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<NaniteOutputs>(
        "uasset_material_force_nanite_usage_decode", NaniteOutputs{},
        [&bool_bytes](NaniteOutputs& out, uasset_error* error) {
            return uasset_material_force_nanite_usage_decode(
                0U, bool_bytes.data(), bool_bytes.size(), 1U, &out.info, &out.consumed, error);
        },
        [](const NaniteOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_field == 1U && out.info.force_nanite_usage == 1U);
            CHECK(out.consumed == 4U);
        },
        [](NaniteOutputs&) {}, false);

    struct InterfaceOutputs {
        uasset_material_interface_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<InterfaceOutputs>(
        "uasset_material_interface_prefix_decode", InterfaceOutputs{},
        [&bool_bytes](InterfaceOutputs& out, uasset_error* error) {
            return uasset_material_interface_prefix_decode(0U, bool_bytes.data(), bool_bytes.size(),
                                                           1U, &out.info, &out.consumed, error);
        },
        [](const InterfaceOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.has_saved_cached_expression_data == 1U);
            CHECK(out.consumed == 4U);
        },
        [](InterfaceOutputs&) {}, false);

    struct InstanceOutputs {
        uasset_material_instance_prefix_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<InstanceOutputs>(
        "uasset_material_instance_prefix_decode", InstanceOutputs{},
        [&bool_bytes](InstanceOutputs& out, uasset_error* error) {
            return uasset_material_instance_prefix_decode(0U, bool_bytes.data(), bool_bytes.size(),
                                                          1U, &out.info, &out.consumed, error);
        },
        [](const InstanceOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.saved_cached_data == 1U && out.consumed == 4U);
        },
        [](InstanceOutputs&) {}, false);

    const Bytes shader_maps = build_shader_maps_bytes();
    struct ShaderMapsOutputs {
        uasset_byte_range blocks[2]{};
        std::uint32_t count = 0U;
        std::uint64_t consumed = 0U;
    };
    sweep_assets_case<ShaderMapsOutputs>(
        "uasset_material_shader_maps_decode", ShaderMapsOutputs{},
        [&shader_maps](ShaderMapsOutputs& out, uasset_error* error) {
            return uasset_material_shader_maps_decode(0U, shader_maps.data(), shader_maps.size(),
                                                      out.blocks, 2U, &out.count, &out.consumed,
                                                      error);
        },
        [&shader_maps](const ShaderMapsOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.count == GShaderMapBlockCount);
            CHECK(out.blocks[0].size == GShaderMapBlockLengthA);
            CHECK(out.blocks[1].size == GShaderMapBlockLengthB);
            CHECK(out.consumed == shader_maps.size());
        },
        [](ShaderMapsOutputs&) {}, true);
}

void test_bulk_sweeps() {
    const Bytes framing = build_bulk_framing_bytes();
    struct FramingOutputs {
        uasset_bulk_compressed_framing_info info{};
    };
    sweep_assets_case<FramingOutputs>(
        "uasset_bulk_compressed_framing_decode", FramingOutputs{},
        [&framing](FramingOutputs& out, uasset_error* error) {
            return uasset_bulk_compressed_framing_decode(0U, framing.data(), framing.size(),
                                                         &out.info, error);
        },
        [](const FramingOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.format == UASSET_BULK_COMPRESSED_FORMAT_LEGACY_V1);
            CHECK(out.info.chunk_size == 65536 && out.info.summary_uncompressed_size == 6 &&
                  out.info.opaque_tail_size == 0U);
        },
        [](FramingOutputs&) {}, true);

    const Bytes record_bytes = build_bulk_record_bytes();
    struct RecordOutputs {
        uasset_bulk_record_info info{};
        std::size_t consumed = 0U;
    };
    RecordOutputs decoded{};
    sweep_assets_case<RecordOutputs>(
        "uasset_bulk_record_decode", RecordOutputs{},
        [&record_bytes](RecordOutputs& out, uasset_error* error) {
            return uasset_bulk_record_decode(0U, record_bytes.data(), record_bytes.size(),
                                             &out.info, &out.consumed, error);
        },
        [&record_bytes](const RecordOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.flags == 0U && out.info.element_count == 1);
            CHECK(out.info.size_on_disk == 2 && out.consumed == record_bytes.size());
        },
        [](RecordOutputs&) {}, false);

    uasset_bulk_record_info record{};
    record.struct_size = sizeof(record);
    CHECK(uasset_bulk_record_decode(0U, record_bytes.data(), record_bytes.size(), &record,
                                    &decoded.consumed, nullptr) == UASSET_OK);
    sweep_no_outputs(
        "uasset_bulk_record_validate_payload_support",
        [&record](uasset_error* error) {
            return uasset_bulk_record_validate_payload_support(&record, error);
        },
        false);
    sweep_no_outputs(
        "uasset_bulk_record_validate_placement_support",
        [&record](uasset_error* error) {
            return uasset_bulk_record_validate_placement_support(&record, error);
        },
        false);
}

void test_compressed_buffer_sweeps() {
    const Bytes buffer = build_compressed_buffer_bytes();
    struct DecodeOutputs {
        uasset_compressed_buffer_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<DecodeOutputs>(
        "uasset_compressed_buffer_decode", DecodeOutputs{},
        [&buffer](DecodeOutputs& out, uasset_error* error) {
            return uasset_compressed_buffer_decode(buffer.data(), buffer.size(), &out.info,
                                                   &out.consumed, error);
        },
        [&buffer](const DecodeOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.method == UASSET_COMPRESSED_METHOD_NONE);
            CHECK(out.consumed == buffer.size());
        },
        [](DecodeOutputs&) {}, false);

    struct BlockOutputs {
        std::uint64_t offset = 0U;
        std::uint64_t size = 0U;
    };
    sweep_assets_case<BlockOutputs>(
        "uasset_compressed_buffer_get_block", BlockOutputs{},
        [&buffer](BlockOutputs& out, uasset_error* error) {
            return uasset_compressed_buffer_get_block(buffer.data(), buffer.size(), 0U, &out.offset,
                                                      &out.size, error);
        },
        [](const BlockOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.offset == 64U && out.size == 2U);
        },
        [](BlockOutputs&) {}, false);

    struct HashOutputs {
        std::size_t consumed = 0U;
        std::uint8_t matches = 0U;
    };
    sweep_assets_case<HashOutputs>(
        "uasset_compressed_buffer_verify_raw_hash", HashOutputs{},
        [&buffer](HashOutputs& out, uasset_error* error) {
            return uasset_compressed_buffer_verify_raw_hash(buffer.data(), buffer.size(),
                                                            &out.consumed, &out.matches, error);
        },
        [&buffer](const HashOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.matches == 1U && out.consumed == buffer.size());
        },
        [](HashOutputs&) {}, false);
}

void test_editor_bulk_sweeps() {
    const Bytes prefix = build_editor_bulk_prefix();
    struct DecodeOutputs {
        uasset_editor_bulk_data_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<DecodeOutputs>(
        "uasset_editor_bulk_data_decode", DecodeOutputs{},
        [&prefix](DecodeOutputs& out, uasset_error* error) {
            return uasset_editor_bulk_data_decode(0U, prefix.data(), prefix.size(), &out.info,
                                                  &out.consumed, error);
        },
        [](const DecodeOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.flags == 0U && out.info.has_offset_in_file == 1U);
            CHECK(out.info.payload_size == GEditorBulkPayloadSize);
            CHECK(out.consumed == GEditorBulkStreamPosition);
        },
        [](DecodeOutputs&) {}, false);

    struct ClassifyOutputs {
        uasset_editor_bulk_placement_info info{};
        std::size_t consumed = 0U;
    };
    sweep_assets_case<ClassifyOutputs>(
        "uasset_editor_bulk_classify", ClassifyOutputs{},
        [&prefix](ClassifyOutputs& out, uasset_error* error) {
            return uasset_editor_bulk_classify(0U, prefix.data(), prefix.size(),
                                               GEditorBulkStreamPosition, &out.info, &out.consumed,
                                               error);
        },
        [](const ClassifyOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.offset_in_file == GEditorBulkOffset);
            CHECK(out.consumed == GEditorBulkStreamPosition);
        },
        [](ClassifyOutputs&) {}, false);

    struct FlagsOutputs {
        std::uint32_t flags = 0U;
    };
    sweep_assets_case<FlagsOutputs>(
        "uasset_editor_bulk_legacy_conversion_flags", FlagsOutputs{},
        [](FlagsOutputs& out, uasset_error* error) {
            return uasset_editor_bulk_legacy_conversion_flags(
                UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB, 1U, &out.flags, error);
        },
        [](const FlagsOutputs& out, const allocation_test::SweepResult&) {
            CHECK((out.flags & UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE) != 0U);
            CHECK((out.flags & UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED) != 0U);
            CHECK((out.flags & UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED) != 0U);
        },
        [](FlagsOutputs&) {}, false);
}

void test_packed_sweeps() {
    // Base-128 one-byte encoding of value 1: continuation bit clear, payload 1.
    const Bytes packed = {0x02U};
    struct U32Outputs {
        std::uint32_t value = 0U;
        std::size_t consumed = 0U;
    };
    sweep_assets_case<U32Outputs>(
        "uasset_packed_u32_decode", U32Outputs{},
        [&packed](U32Outputs& out, uasset_error* error) {
            return uasset_packed_u32_decode(packed.data(), packed.size(), &out.value, &out.consumed,
                                            error);
        },
        [](const U32Outputs& out, const allocation_test::SweepResult&) {
            CHECK(out.value == 1U && out.consumed == 1U);
        },
        [](U32Outputs&) {}, false);

    struct U64Outputs {
        std::uint64_t value = 0U;
        std::size_t consumed = 0U;
    };
    sweep_assets_case<U64Outputs>(
        "uasset_packed_u64_decode", U64Outputs{},
        [&packed](U64Outputs& out, uasset_error* error) {
            return uasset_packed_u64_decode(packed.data(), packed.size(), &out.value, &out.consumed,
                                            error);
        },
        [](const U64Outputs& out, const allocation_test::SweepResult&) {
            CHECK(out.value == 1U && out.consumed == 1U);
        },
        [](U64Outputs&) {}, false);
}

void test_ftext_sweeps() {
    struct MaskOutputs {
        std::uint32_t masked = 0U;
    };
    sweep_assets_case<MaskOutputs>(
        "uasset_ftext_mask_save_only_flags", MaskOutputs{},
        [](MaskOutputs& out, uasset_error* error) {
            return uasset_ftext_mask_save_only_flags(GFtextMaskStoredFlags, &out.masked, error);
        },
        [](const MaskOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.masked == static_cast<std::uint32_t>(UASSET_FTEXT_FLAG_IMMUTABLE));
        },
        [](MaskOutputs&) {}, false);

    PackageOwner format_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(format_package != nullptr);
    const Bytes format_bytes = build_number_formatting_bytes();
    if (format_package != nullptr) {
        struct FormatOutputs {
            uasset_number_formatting_options options{};
            std::size_t consumed = 0U;
        };
        sweep_assets_case<FormatOutputs>(
            "uasset_ftext_decode_number_formatting_options", FormatOutputs{},
            [&format_package, &format_bytes](FormatOutputs& out, uasset_error* error) {
                return uasset_ftext_decode_number_formatting_options(
                    format_package.get(), format_bytes.data(), format_bytes.size(), 1U,
                    &out.options, &out.consumed, error);
            },
            [&format_bytes](const FormatOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.options.always_sign == 1U && out.options.always_sign_serialized == 1U);
                CHECK(out.options.rounding_mode == 0U);
                CHECK(out.consumed == format_bytes.size());
            },
            [](FormatOutputs&) {}, false);
    }

    FtextFixture base_fixture = make_ftext_base_fixture();
    CHECK(base_fixture.package != nullptr);
    if (base_fixture.package != nullptr) {
        uasset_ftext_base_value* base = nullptr;
        CHECK(uasset_package_get_ftext_base(base_fixture.package.get(), &base_fixture.range, 0U,
                                            &base, nullptr) == UASSET_OK);
        if (base != nullptr) {
            struct BaseViewOutputs {
                uasset_ftext_base_view view{};
            };
            sweep_assets_case<BaseViewOutputs>(
                "uasset_ftext_base_get_view", BaseViewOutputs{},
                [base](BaseViewOutputs& out, uasset_error* error) {
                    return uasset_ftext_base_get_view(base, &out.view, error);
                },
                [](const BaseViewOutputs& out, const allocation_test::SweepResult&) {
                    CHECK(out.view.flags == GBaseFlags);
                    CHECK(out.view.name_space != nullptr && out.view.key != nullptr);
                    CHECK(out.view.source != nullptr && out.view.dev_notes == nullptr);
                },
                [](BaseViewOutputs&) {}, false);
            uasset_ftext_base_release(base);
        }
    }

    FtextFixture none_fixture = make_ftext_none_fixture();
    CHECK(none_fixture.package != nullptr);
    if (none_fixture.package != nullptr) {
        uasset_ftext_none_value* none = nullptr;
        CHECK(uasset_package_get_ftext_none(none_fixture.package.get(), &none_fixture.range, 0U,
                                            &none, nullptr) == UASSET_OK);
        if (none != nullptr) {
            struct NoneViewOutputs {
                uasset_ftext_none_view view{};
            };
            sweep_assets_case<NoneViewOutputs>(
                "uasset_ftext_none_get_view", NoneViewOutputs{},
                [none](NoneViewOutputs& out, uasset_error* error) {
                    return uasset_ftext_none_get_view(none, &out.view, error);
                },
                [](const NoneViewOutputs& out, const allocation_test::SweepResult&) {
                    CHECK(out.view.flags == GNoneFlags && out.view.marker_serialized == 0U);
                    CHECK(out.view.invariant_string == nullptr);
                },
                [](NoneViewOutputs&) {}, false);
            uasset_ftext_none_release(none);
        }
    }

    FtextFixture table_fixture = make_ftext_table_fixture();
    CHECK(table_fixture.package != nullptr);
    if (table_fixture.package != nullptr) {
        uasset_ftext_table_value* table = nullptr;
        CHECK(uasset_package_get_ftext_table(table_fixture.package.get(), &table_fixture.range, 0U,
                                             &table, nullptr) == UASSET_OK);
        if (table != nullptr) {
            struct TableViewOutputs {
                uasset_ftext_table_view view{};
            };
            sweep_assets_case<TableViewOutputs>(
                "uasset_ftext_table_get_view", TableViewOutputs{},
                [table](TableViewOutputs& out, uasset_error* error) {
                    return uasset_ftext_table_get_view(table, &out.view, error);
                },
                [](const TableViewOutputs& out, const allocation_test::SweepResult&) {
                    CHECK(out.view.flags == GBaseFlags && out.view.key != nullptr);
                    CHECK(out.view.table_id.index == 6);
                    CHECK(out.view.table_id.number == static_cast<std::int32_t>(GTableNumber));
                },
                [](TableViewOutputs&) {}, false);
            uasset_ftext_table_release(table);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "allocation_assets_reader_sweeps.out";
    (void)output_path;
    test_anim_accessors();
    test_anim_framing_sweeps();
    test_asset_classification_sweeps();
    test_asset_validation_and_import_sweeps();
    test_material_decoder_sweeps();
    test_bulk_sweeps();
    test_compressed_buffer_sweeps();
    test_editor_bulk_sweeps();
    test_packed_sweeps();
    test_ftext_sweeps();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_assets_reader_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", allocation_test::GFailures);
    return 1;
}

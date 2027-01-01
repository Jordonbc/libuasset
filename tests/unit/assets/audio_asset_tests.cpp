// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_assets.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include "assets/audio_umg_input_conformance.h"
#include "support/world/world_asset_fixture.h"

namespace {

using namespace world_asset_fixture;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kCookedFlag = 0x1U;
constexpr std::uint32_t kOwnerLoadingFlag = 0x2U;
constexpr std::uint32_t kUnknownFlag = 0x20U;
constexpr std::uint32_t kLoadingShift = 2U;
constexpr std::uint8_t kLoadingFive = 5U;
constexpr std::uint32_t kGuidA = 0x11223344U;
constexpr std::uint32_t kGuidB = 0x55667788U;
constexpr std::uint32_t kGuidC = 0x99AABBCCU;
constexpr std::uint32_t kGuidD = 0xDDEEFF00U;
constexpr std::uint32_t kAssetGuidW = 0x01020304U;
constexpr std::uint32_t kLegacyNameIndex = 3U;
constexpr std::uint32_t kLegacyNameNumber = 1U;
constexpr std::uint32_t kCueGraphRef = 7U;
constexpr std::uint8_t kStripGlobal = 0x02U;
constexpr std::uint8_t kStrippedGlobal = 0x01U;
constexpr std::uint8_t kStripClass = 0x82U;
constexpr std::size_t kLegacyPrefixBytes = 12U;
constexpr std::size_t kGuidBytes = 16U;

void put_u32_swapped(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

void put_u32_order(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        put_u32_swapped(out, value);
    } else {
        put32(out, value);
    }
}

std::vector<std::uint8_t> legacy_bulk_record(bool swapped) {
    std::vector<std::uint8_t> record;
    put_u32_order(record, 0x1U, swapped); /* PayloadAtEndOfFile. */
    put_u32_order(record, 0U, swapped);   /* ElementCount. */
    put_u32_order(record, 0U, swapped);   /* SizeOnDisk. */
    for (std::size_t index = 0U; index < 8U; ++index) {
        record.push_back(0U); /* Offset. */
    }
    return record;
}

std::vector<std::uint8_t> cooked_empty_payload(bool swapped) {
    std::vector<std::uint8_t> payload;
    put_u32_order(payload, 0U, swapped); /* Cue point count. */
    put_u32_order(payload, 0U, swapped); /* Format container count. */
    return payload;
}

std::vector<std::uint8_t> build_wave_tail(bool swapped, std::uint32_t flags, bool with_legacy_name,
                                          const std::vector<std::uint8_t>& opaque_payload) {
    std::vector<std::uint8_t> tail;
    put_u32_order(tail, flags, swapped);
    if (with_legacy_name) {
        put_u32_order(tail, kLegacyNameIndex, swapped);
        put_u32_order(tail, kLegacyNameNumber, swapped);
    }
    tail.insert(tail.end(), opaque_payload.begin(), opaque_payload.end());
    put_u32_order(tail, kGuidA, swapped);
    put_u32_order(tail, kGuidB, swapped);
    put_u32_order(tail, kGuidC, swapped);
    put_u32_order(tail, kGuidD, swapped);
    return tail;
}

void test_sound_wave_native_decode() {
    const std::uint32_t uncooked_flags =
        kOwnerLoadingFlag | (kLoadingFive << kLoadingShift) | kUnknownFlag;
    const std::vector<std::uint8_t> bulk = legacy_bulk_record(false);
    const std::vector<std::uint8_t> legacy_tail =
        build_wave_tail(false, uncooked_flags, true, bulk);
    uasset_sound_wave_native_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_sound_wave_native_decode(0U, legacy_tail.data(), legacy_tail.size(), 1U, &info,
                                          &consumed, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && consumed == legacy_tail.size());
    CHECK(info.flags == uncooked_flags && info.unknown_flags == kUnknownFlag &&
          info.has_unknown_flags == 1U && info.is_cooked == 0U &&
          info.has_owner_loading_behavior == 1U && info.loading_behavior == kLoadingFive);
    CHECK(info.has_legacy_compression_name == 1U &&
          info.legacy_compression_index == static_cast<int32_t>(kLegacyNameIndex) &&
          info.legacy_compression_number == static_cast<int32_t>(kLegacyNameNumber));
    CHECK(info.cue_points_offset == 12U && info.compressed_data_guid_offset == 12U + bulk.size() &&
          info.opaque_payload_size == bulk.size() && info.has_opaque_payload == 1U);
    CHECK(info.compressed_data_guid_words[0] == kGuidA &&
          info.compressed_data_guid_words[1] == kGuidB &&
          info.compressed_data_guid_words[2] == kGuidC &&
          info.compressed_data_guid_words[3] == kGuidD);
    CHECK(uasset_sound_wave_validate_uncooked(&info, nullptr) == UASSET_OK);

    const std::vector<std::uint8_t> plain_tail =
        build_wave_tail(false, kOwnerLoadingFlag, false, bulk);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_wave_native_decode(0U, plain_tail.data(), plain_tail.size(), 0U, &info,
                                          &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == plain_tail.size() && info.cue_points_offset == 4U &&
          info.compressed_data_guid_offset == 4U + bulk.size() &&
          info.opaque_payload_size == bulk.size() && info.has_opaque_payload == 1U &&
          info.has_legacy_compression_name == 0U);
    CHECK(info.compressed_data_guid_words[0] == kGuidA);

    const std::vector<std::uint8_t> swapped_bulk = legacy_bulk_record(true);
    const std::vector<std::uint8_t> swapped_tail =
        build_wave_tail(true, kOwnerLoadingFlag | (2U << kLoadingShift), true, swapped_bulk);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_wave_native_decode(1U, swapped_tail.data(), swapped_tail.size(), 1U, &info,
                                          &consumed, nullptr) == UASSET_OK);
    CHECK(info.flags == (kOwnerLoadingFlag | (2U << kLoadingShift)) &&
          info.loading_behavior == 2U && info.legacy_compression_index == 3 &&
          info.compressed_data_guid_words[3] == kGuidD &&
          info.opaque_payload_size == swapped_bulk.size());

    const std::vector<std::uint8_t> cooked_payload = cooked_empty_payload(false);
    const std::vector<std::uint8_t> cooked_tail =
        build_wave_tail(false, kCookedFlag, false, cooked_payload);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_wave_native_decode(0U, cooked_tail.data(), cooked_tail.size(), 0U, &info,
                                          &consumed, nullptr) == UASSET_OK);
    CHECK(info.is_cooked == 1U);
    CHECK(uasset_sound_wave_validate_uncooked(&info, nullptr) == UASSET_ERROR_UNSUPPORTED_COOKED);
    CHECK(uasset_sound_wave_validate_uncooked(nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    std::vector<std::uint8_t> truncated = legacy_tail;
    truncated.resize(kLegacyPrefixBytes + kGuidBytes - 1U);
    CHECK(uasset_sound_wave_native_decode(0U, truncated.data(), truncated.size(), 1U, &info,
                                          &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> shorter_opaque = legacy_tail;
    shorter_opaque.erase(shorter_opaque.begin() +
                         static_cast<std::ptrdiff_t>(kLegacyPrefixBytes + bulk.size() - 1U));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_wave_native_decode(0U, shorter_opaque.data(), shorter_opaque.size(), 1U,
                                          &info, &consumed,
                                          nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> trailing = legacy_tail;
    trailing.push_back(0x55U);
    CHECK(uasset_sound_wave_native_decode(0U, trailing.data(), trailing.size(), 1U, &info,
                                          &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    const std::uint8_t short_bytes[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_sound_wave_native_decode(0U, short_bytes, sizeof(short_bytes), 0U, &info,
                                          &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_sound_wave_native_decode(0U, nullptr, 1U, 0U, &info, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_sound_wave_native_decode(0U, short_bytes, sizeof(short_bytes), 0U, nullptr,
                                          &consumed, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_sound_cue_native_decode() {
    std::vector<std::uint8_t> cue;
    cue.push_back(kStripGlobal);
    cue.push_back(kStripClass);
    put32(cue, kCueGraphRef);
    cue.push_back(0xAAU);
    cue.push_back(0xBBU);
    uasset_sound_cue_native_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_sound_cue_native_decode(0U, cue.data(), cue.size(), 1U, &info, &consumed,
                                         nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && consumed == 6U && info.has_strip_and_graph == 1U &&
          info.global_strip_flags == kStripGlobal && info.class_strip_flags == kStripClass &&
          info.sound_cue_graph_ref == static_cast<int32_t>(kCueGraphRef));
    CHECK(info.opaque_tail_offset == 6U && info.opaque_tail_size == 2U &&
          info.has_opaque_tail == 1U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_cue_native_decode(0U, cue.data(), cue.size(), 0U, &info, &consumed,
                                         nullptr) == UASSET_OK);
    CHECK(consumed == 0U && info.has_strip_and_graph == 0U && info.opaque_tail_offset == 0U &&
          info.opaque_tail_size == cue.size() && info.has_opaque_tail == 1U);
    CHECK(uasset_sound_cue_native_decode(0U, cue.data(), 5U, 1U, &info, &consumed, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    std::vector<std::uint8_t> swapped;
    swapped.push_back(kStripGlobal);
    swapped.push_back(kStripClass);
    put_u32_swapped(swapped, kAssetGuidW);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_cue_native_decode(1U, swapped.data(), swapped.size(), 1U, &info, &consumed,
                                         nullptr) == UASSET_OK);
    CHECK(consumed == 6U && info.sound_cue_graph_ref == static_cast<int32_t>(kAssetGuidW));

    for (const bool swapped_decode : {false, true}) {
        std::vector<std::uint8_t> stripped = {kStrippedGlobal, kStripClass, 0xAAU, 0xBBU};
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_sound_cue_native_decode(swapped_decode ? 1U : 0U, stripped.data(),
                                             stripped.size(), 1U, &info, &consumed,
                                             nullptr) == UASSET_OK);
        CHECK(consumed == 2U && info.has_strip_and_graph == 0U &&
              info.global_strip_flags == kStrippedGlobal && info.class_strip_flags == kStripClass &&
              info.sound_cue_graph_ref == 0 && info.opaque_tail_offset == 2U &&
              info.opaque_tail_size == 2U && info.has_opaque_tail == 1U);
        CHECK(uasset_sound_cue_native_decode(swapped_decode ? 1U : 0U, stripped.data(), 1U, 1U,
                                             &info, &consumed,
                                             nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    CHECK(uasset_sound_cue_native_decode(0U, nullptr, 1U, 1U, &info, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_sound_cue_native_decode(0U, cue.data(), cue.size(), 1U, nullptr, &consumed,
                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_sequence_decode_c_api() {
    using namespace libuasset;
    /* Cooked non-streaming format-container sequence. */
    {
        SoundWaveSequenceOptions options;
        options.serialize_cue_points = true;
        options.streaming_disabled = true;
        SoundWaveSequenceWrite write;
        write.flags = kCookedFlag;
        write.compressed_data_guid = Guid{kGuidA, kGuidB, kGuidC, kGuidD};
        for (const bool swapped : {false, true}) {
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_sound_wave_sequence(swapped, write, options);
            CHECK(bytes.has_value());
            if (!bytes)
                continue;
            uasset_sound_wave_sequence_options desc{};
            desc.struct_size = sizeof(desc);
            desc.serialize_cue_points = 1U;
            desc.streaming_disabled = 1U;
            desc.supports_streaming = 0U;
            uasset_sound_wave_sequence_info info{};
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, bytes->data(), bytes->size(),
                                                    &desc, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) &&
                  info.native.struct_size == sizeof(info.native));
            CHECK(info.native.is_cooked == 1U && info.has_cue_points == 1U &&
                  info.cue_point_count == 0U && info.cue_points_size == 4U &&
                  info.has_cooked_format_container == 1U && info.format_count == 0U &&
                  info.has_raw_payload == 0U && info.has_streamed_platform_data == 0U &&
                  info.native.cue_points_offset == 4U &&
                  info.native.compressed_data_guid_offset == 12U && info.consumed == bytes->size());
            CHECK(info.native.compressed_data_guid_words[0] == kGuidA &&
                  info.native.compressed_data_guid_words[3] == kGuidD);
            std::vector<std::uint8_t> truncated = *bytes;
            truncated.pop_back();
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, truncated.data(),
                                                    truncated.size(), &desc, &info,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            std::vector<std::uint8_t> trailing = *bytes;
            trailing.push_back(0x55U);
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, trailing.data(),
                                                    trailing.size(), &desc, &info,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        }
        uasset_error error{};
        uasset_sound_wave_sequence_info info{};
        CHECK(uasset_sound_wave_sequence_decode(0U, nullptr, 0U, nullptr, &info, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_sound_wave_sequence_options bad{};
        bad.struct_size = sizeof(bad) - 1U;
        CHECK(uasset_sound_wave_sequence_decode(0U, nullptr, 0U, &bad, &info, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        bad.struct_size = sizeof(bad);
        bad.reserved[0] = 1U;
        CHECK(uasset_sound_wave_sequence_decode(0U, nullptr, 0U, &bad, &info, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    /* Cooked streaming sequence places CompressedDataGuid before the platform block. */
    {
        SoundWaveSequenceOptions options;
        options.serialize_cue_points = true;
        options.supports_streaming = true;
        options.streaming_disabled = false;
        options.is_streaming_sound = true;
        options.should_stream_sound = true;
        SoundWaveSequenceWrite write;
        write.flags = kCookedFlag;
        write.compressed_data_guid = Guid{kGuidA, kGuidB, kGuidC, kGuidD};
        write.has_streamed_platform_data = true;
        write.streamed_platform_data.audio_format = NameRef{7, 0};
        StreamedAudioChunkWrite chunk;
        chunk.packed_flags = streamed_chunk_flags::kCooked;
        chunk.bulk.flags = bulk_flags::kPayloadAtEndOfFile;
        chunk.bulk.element_count = 1;
        chunk.data_size = 4;
        chunk.audio_data_size = 4;
        write.streamed_platform_data.chunks.push_back(chunk);
        for (const bool swapped : {false, true}) {
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_sound_wave_sequence(swapped, write, options);
            CHECK(bytes.has_value());
            if (!bytes)
                continue;
            uasset_sound_wave_sequence_options desc{};
            desc.struct_size = sizeof(desc);
            desc.serialize_cue_points = 1U;
            desc.supports_streaming = 1U;
            desc.is_streaming_sound = 1U;
            desc.should_stream_sound = 1U;
            uasset_sound_wave_sequence_info info{};
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, bytes->data(), bytes->size(),
                                                    &desc, &info, nullptr) == UASSET_OK);
            CHECK(info.has_streamed_platform_data == 1U && info.streamed_chunk_count == 1U &&
                  info.has_cooked_format_container == 0U && info.has_raw_payload == 0U &&
                  info.native.cue_points_offset == 4U &&
                  info.native.compressed_data_guid_offset == 8U &&
                  info.streamed_platform_data_offset == 24U &&
                  info.streamed_platform_data_offset + info.streamed_platform_data_size ==
                      bytes->size());
            CHECK(info.native.compressed_data_guid_offset + 16U < bytes->size());
            CHECK(info.native.compressed_data_guid_words[0] == kGuidA);
            std::vector<std::uint8_t> truncated = *bytes;
            truncated.pop_back();
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, truncated.data(),
                                                    truncated.size(), &desc, &info,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            std::vector<std::uint8_t> trailing = *bytes;
            trailing.push_back(0xAAU);
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, trailing.data(),
                                                    trailing.size(), &desc, &info,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            desc.is_streaming_sound = 0U;
            desc.should_stream_sound = 0U;
            CHECK(uasset_sound_wave_sequence_decode(swapped ? 1U : 0U, bytes->data(), bytes->size(),
                                                    &desc, &info,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        }
    }
}

void test_audio_asset_classify() {
    uasset_audio_asset_composition info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_audio_asset_classify("/Script/Engine.SoundWave", &info, nullptr) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_WAVE && info.has_native_prefix == 1U &&
          info.has_tagged_properties == 1U && info.has_cue_points_boundary == 1U &&
          info.has_editor_bulk_payload == 1U && info.has_compressed_data_guid == 1U &&
          info.requires_sound_cue_gate == 0U && info.reject_if_cooked == 1U);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_audio_asset_classify("/Script/Engine.SoundCue", &info, nullptr) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_CUE && info.has_native_prefix == 1U &&
          info.has_tagged_properties == 1U && info.has_cue_points_boundary == 0U &&
          info.has_editor_bulk_payload == 0U && info.has_compressed_data_guid == 0U &&
          info.requires_sound_cue_gate == 1U && info.reject_if_cooked == 0U);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_audio_asset_classify("/Script/Engine.SoundBase", &info, nullptr) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_BASE && info.has_native_prefix == 0U &&
          info.has_tagged_properties == 1U && info.has_cue_points_boundary == 0U &&
          info.requires_sound_cue_gate == 0U && info.reject_if_cooked == 0U);
    CHECK(uasset_audio_asset_classify("/Script/Engine.Texture2D", &info, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_audio_asset_classify(nullptr, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_audio_asset_classify("/Script/Engine.SoundWave", nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_package_audio_export() {
    const std::uint32_t uncooked_flags = kOwnerLoadingFlag | (kLoadingFive << kLoadingShift);
    const std::vector<std::uint8_t> wave_bulk = legacy_bulk_record(false);
    const std::vector<std::uint8_t> wave_tail =
        build_wave_tail(false, uncooked_flags, true, wave_bulk);
    size_t script_end = 0U;
    const std::vector<std::uint8_t> wave_payload = build_payload({}, wave_tail, &script_end);
    PackageOwner wave_package =
        make_class_package("/Script/Engine", "SoundWave", wave_payload, script_end);
    CHECK(wave_package != nullptr);
    if (wave_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(wave_package.get(), 0U, 1U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.family == UASSET_ASSET_FAMILY_SOUND_WAVE &&
              info.has_tagged_properties == 1U && info.has_native_tail == 1U &&
              info.has_sound_wave_native == 1U && info.has_sound_cue_native == 0U);
        CHECK(info.tagged_stream_length > 0U && info.native_tail_offset > 0U &&
              info.native_tail_size == wave_tail.size());
        CHECK(info.sound_wave.flags == uncooked_flags &&
              info.sound_wave.has_legacy_compression_name == 1U &&
              info.sound_wave.cue_points_offset == 12U &&
              info.sound_wave.compressed_data_guid_offset == 12U + wave_bulk.size() &&
              info.sound_wave.opaque_payload_size == wave_bulk.size() &&
              info.sound_wave.compressed_data_guid_words[0] == kGuidA);
        CHECK(uasset_sound_wave_validate_uncooked(&info.sound_wave, nullptr) == UASSET_OK);
        CHECK(uasset_package_inspect_audio_export(wave_package.get(), 1U, 0U, 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_inspect_audio_export(nullptr, 0U, 0U, 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    std::vector<std::uint8_t> cue_tail;
    cue_tail.push_back(kStripGlobal);
    cue_tail.push_back(kStripClass);
    put32(cue_tail, kCueGraphRef);
    script_end = 0U;
    const std::vector<std::uint8_t> cue_payload = build_payload({}, cue_tail, &script_end);
    PackageOwner cue_package =
        make_class_package("/Script/Engine", "SoundCue", cue_payload, script_end);
    CHECK(cue_package != nullptr);
    if (cue_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(cue_package.get(), 0U, 0U, 1U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_CUE && info.has_sound_cue_native == 1U &&
              info.has_sound_wave_native == 0U && info.native_tail_size == 6U);
        CHECK(info.sound_cue.has_strip_and_graph == 1U &&
              info.sound_cue.global_strip_flags == kStripGlobal &&
              info.sound_cue.class_strip_flags == kStripClass &&
              info.sound_cue.sound_cue_graph_ref == static_cast<int32_t>(kCueGraphRef));
    }

    script_end = 0U;
    const std::vector<std::uint8_t> base_payload = build_payload({}, {}, &script_end);
    PackageOwner base_package =
        make_class_package("/Script/Engine", "SoundBase", base_payload, script_end);
    CHECK(base_package != nullptr);
    if (base_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(base_package.get(), 0U, 0U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_BASE && info.has_tagged_properties == 1U &&
              info.has_native_tail == 0U && info.has_sound_wave_native == 0U &&
              info.has_sound_cue_native == 0U && info.has_unexpected_native_tail == 0U);
    }

    script_end = 0U;
    const std::vector<std::uint8_t> base_tail_payload = build_payload({}, {0x55U}, &script_end);
    PackageOwner base_tail_package =
        make_class_package("/Script/Engine", "SoundBase", base_tail_payload, script_end);
    CHECK(base_tail_package != nullptr);
    if (base_tail_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(base_tail_package.get(), 0U, 0U, 0U, &info,
                                                  nullptr) == UASSET_OK);
        CHECK(info.has_native_tail == 1U && info.has_unexpected_native_tail == 1U);
    }

    const std::vector<std::uint8_t> cooked_tail =
        build_wave_tail(false, kCookedFlag, false, cooked_empty_payload(false));
    script_end = 0U;
    const std::vector<std::uint8_t> cooked_payload = build_payload({}, cooked_tail, &script_end);
    PackageOwner cooked_package =
        make_class_package("/Script/Engine", "SoundWave", cooked_payload, script_end);
    CHECK(cooked_package != nullptr);
    if (cooked_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(cooked_package.get(), 0U, 0U, 0U, &info,
                                                  nullptr) == UASSET_OK);
        CHECK(info.sound_wave.is_cooked == 1U);
        CHECK(uasset_sound_wave_validate_uncooked(&info.sound_wave, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    script_end = 0U;
    const std::vector<std::uint8_t> texture_payload = build_payload({}, {}, &script_end);
    PackageOwner texture_package =
        make_class_package("/Script/Engine", "Texture2D", texture_payload, script_end);
    CHECK(texture_package != nullptr);
    if (texture_package != nullptr) {
        uasset_audio_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_audio_export(texture_package.get(), 0U, 0U, 0U, &info,
                                                  nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

} // namespace

int main() {
    test_sound_wave_native_decode();
    test_sound_cue_native_decode();
    test_sequence_decode_c_api();
    test_audio_asset_classify();
    test_package_audio_export();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.audio_asset\n";
        return 0;
    }
    std::cerr << GFailures << " audio asset check(s) failed\n";
    return 1;
}

// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void test_gates() {
    PackageFileVersion file;
    file.ue4 = 522;
    file.ue5 = 1018;
    CustomVersionContainer custom;
    custom.set(kFrameworkObjectVersionKey, 11);
    custom.set(kUe5MainStreamObjectVersionKey, 66);
    custom.set(kFortniteMainBranchObjectVersionKey, 69);
    custom.set(kFortniteSeasonBranchObjectVersionKey, 13);
    const VersionView legacy(file, custom);
    const AudioUmgInputGates old = audio_umg_input_gates_from_versions(legacy);
    CHECK(old.sound_wave_legacy_compression_name);
    CHECK(old.sound_wave_editor_bulk_data);
    CHECK(old.widget_bgc_legacy_named_slots);
    CHECK(old.input_mapping_context_legacy_mappings);
    CHECK(!old.string_table_read_dev_notes);
    CHECK(old.sound_node_cooked_assets_in_editor);

    custom.set(kFrameworkObjectVersionKey, 12);
    custom.set(kFortniteMainBranchObjectVersionKey, 70);
    custom.set(kFortniteSeasonBranchObjectVersionKey, 14);
    custom.set(kFortniteMainBranchObjectVersionKey, 260);
    const VersionView modern(file, custom);
    AudioUmgInputGates updated = audio_umg_input_gates_from_versions(modern);
    CHECK(!updated.sound_wave_legacy_compression_name);
    CHECK(updated.widget_bgc_legacy_named_slots == false);
    CHECK(updated.input_mapping_context_legacy_mappings == false);
    CHECK(updated.string_table_read_dev_notes);
    CHECK(updated.sound_node_cooked_assets_in_editor);

    file.ue4 = 300;
    custom.set(kFrameworkObjectVersionKey, 11);
    const VersionView old_ue4(file, custom);
    updated = audio_umg_input_gates_from_versions(old_ue4);
    CHECK(!updated.sound_node_cooked_assets_in_editor);
}

void test_cue_points() {
    std::vector<SoundWaveCuePoint> points(2);
    points[0].cue_point_id = 7;
    points[0].label = FString::from_ascii("Intro");
    points[0].frame_position = 100;
    points[0].frame_length = 50;
    points[0].is_loop_region = true;
    points[1].cue_point_id = -3;
    points[1].label = FString::empty();
    points[1].frame_position = -9;
    points[1].frame_length = 0;
    points[1].is_loop_region = false;
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_sound_wave_cue_points(swapped, points);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<SoundWaveCuePointsInfo> decoded =
            decode_sound_wave_cue_points(swapped, *bytes);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->points.size() == 2U);
        CHECK(decoded->consumed == bytes->size());
        CHECK(decoded->points[0].cue_point_id == 7);
        CHECK(decoded->points[0].label.to_utf8() == "Intro");
        CHECK(decoded->points[0].frame_position == 100);
        CHECK(decoded->points[0].frame_length == 50);
        CHECK(decoded->points[0].is_loop_region);
        CHECK(decoded->points[1].cue_point_id == -3);
        CHECK(decoded->points[1].label.to_utf8().empty());
        CHECK(!decoded->points[1].is_loop_region);
    }
    const std::array<std::uint8_t, 4> negative{0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_sound_wave_cue_points(false, negative));
    const std::array<std::uint8_t, 6> truncated{1U, 0U, 0U, 0U, 1U, 0U};
    CHECK(!decode_sound_wave_cue_points(false, truncated));
    /* Bool32 must be 0 or 1. */
    std::vector<std::uint8_t> bad_bool;
    put_u32(bad_bool, 1U);
    put_u32(bad_bool, 0U);
    put_u32(bad_bool, 0U);
    put_u32(bad_bool, 0U);
    put_u32(bad_bool, 0U);
    put_u32(bad_bool, 0x00000002U);
    CHECK(!decode_sound_wave_cue_points(false, bad_bool));
}

BulkRecordInfo inline_record(std::uint32_t flags, std::int64_t size) {
    BulkRecordInfo record;
    record.flags = flags;
    record.element_count = 1;
    record.size_on_disk = size;
    record.offset = 0;
    return record;
}

void test_streamed_chunks() {
    const std::array<std::uint8_t, 3> inline_payload{1U, 2U, 3U};
    StreamedAudioChunkWrite chunk;
    chunk.packed_flags = streamed_chunk_flags::kInlined | 0x80000000U;
    chunk.bulk = inline_record(bulk_flags::kForceInlinePayload, 3);
    chunk.inline_payload = inline_payload;
    chunk.data_size = 10;
    chunk.audio_data_size = 8;
    chunk.has_seek_offset = true;
    chunk.seek_offset_in_audio_frames = 123;
    chunk.packed_flags |= streamed_chunk_flags::kHasSeekOffset;
    chunk.has_derived_data_key = true;
    chunk.derived_data_key = FString::from_ascii("DerivedKey");
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_streamed_audio_chunk(swapped, chunk);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<StreamedAudioChunk> decoded =
            decode_streamed_audio_chunk(swapped, *bytes);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->packed_flags == chunk.packed_flags);
        CHECK(decoded->unknown_flags == 0x80000000U);
        CHECK(decoded->data_size == 10 && decoded->audio_data_size == 8);
        CHECK(decoded->has_seek_offset && decoded->seek_offset_in_audio_frames == 123);
        CHECK(decoded->has_derived_data_key && decoded->derived_data_key.to_utf8() == "DerivedKey");
        CHECK(decoded->has_inline_payload && decoded->inline_payload_size == 3U);
        CHECK(decoded->consumed == bytes->size());
        CHECK(std::memcmp(bytes->data() + decoded->inline_payload_offset, inline_payload.data(),
                          3U) == 0);
        /* Re-encode decoded fields plus inline payload slice. */
        StreamedAudioChunkWrite again;
        again.packed_flags = decoded->packed_flags;
        again.bulk = decoded->bulk;
        again.inline_payload =
            std::span<const std::uint8_t>(bytes->data() + decoded->inline_payload_offset, 3U);
        again.data_size = decoded->data_size;
        again.audio_data_size = decoded->audio_data_size;
        again.has_seek_offset = decoded->has_seek_offset;
        again.seek_offset_in_audio_frames = decoded->seek_offset_in_audio_frames;
        again.has_derived_data_key = decoded->has_derived_data_key;
        again.derived_data_key = decoded->derived_data_key;
        const ValueResult<std::vector<std::uint8_t>> reencoded =
            encode_streamed_audio_chunk(swapped, again);
        CHECK(reencoded.has_value() && *reencoded == *bytes);
    }
    /* Cooked chunk emits no DerivedDataKey. */
    StreamedAudioChunkWrite cooked;
    cooked.packed_flags = streamed_chunk_flags::kCooked;
    cooked.bulk = inline_record(bulk_flags::kPayloadAtEndOfFile, 0);
    cooked.data_size = 4;
    cooked.audio_data_size = 4;
    const ValueResult<std::vector<std::uint8_t>> cooked_bytes =
        encode_streamed_audio_chunk(false, cooked);
    CHECK(cooked_bytes.has_value());
    if (cooked_bytes) {
        const ValueResult<StreamedAudioChunk> decoded =
            decode_streamed_audio_chunk(false, *cooked_bytes);
        CHECK(decoded.has_value() && !decoded->has_derived_data_key);
    }
    StreamedAudioChunkWrite bad = chunk;
    bad.packed_flags &= ~streamed_chunk_flags::kCooked;
    bad.data_size = 7;
    bad.audio_data_size = 8;
    CHECK(!encode_streamed_audio_chunk(false, bad));
    bad = chunk;
    bad.packed_flags &= ~streamed_chunk_flags::kHasSeekOffset;
    CHECK(!encode_streamed_audio_chunk(false, bad));
    bad = chunk;
    bad.packed_flags |= streamed_chunk_flags::kCooked;
    CHECK(!encode_streamed_audio_chunk(false, bad));
    bad = chunk;
    bad.inline_payload = std::span<const std::uint8_t>();
    CHECK(!encode_streamed_audio_chunk(false, bad));
    CHECK(!decode_streamed_audio_chunk(false, std::span<const std::uint8_t>()));

    StreamedAudioPlatformDataWrite platform;
    platform.audio_format = NameRef{3, 1};
    platform.chunks.push_back(chunk);
    platform.chunks.push_back(cooked);
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_streamed_audio_platform_data(swapped, platform);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<StreamedAudioPlatformData> decoded =
            decode_streamed_audio_platform_data(swapped, *bytes);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->num_chunks == 2 && decoded->audio_format == (NameRef{3, 1}));
        CHECK(decoded->chunks.size() == 2U && decoded->consumed == bytes->size());
    }
}

void test_seek_table() {
    StreamedAudioChunkSeekTable empty;
    const ValueResult<std::vector<std::uint8_t>> empty_bytes =
        encode_streamed_audio_chunk_seek_table(false, empty);
    CHECK(empty_bytes.has_value() && empty_bytes->empty());
    const ValueResult<StreamedAudioChunkSeekTable> decoded_empty =
        decode_streamed_audio_chunk_seek_table(false, {});
    CHECK(decoded_empty.has_value() && decoded_empty->empty && decoded_empty->consumed == 0U);

    for (const bool swapped : {false, true}) {
        StreamedAudioChunkSeekTable constant;
        constant.empty = false;
        constant.mode = ChunkSeekTableMode::constant_samples_per_entry;
        constant.audio_frames_per_entry = 64;
        constant.start_time_offset = 10;
        constant.values = {0U, 100U, 1000U};
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_streamed_audio_chunk_seek_table(swapped, constant);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        if (!swapped) {
            CHECK(bytes->size() >= 8U && (*bytes)[0] == 'S' && (*bytes)[1] == 'E' &&
                  (*bytes)[2] == 'E' && (*bytes)[3] == 'K');
        }
        const ValueResult<StreamedAudioChunkSeekTable> decoded =
            decode_streamed_audio_chunk_seek_table(swapped, *bytes);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(!decoded->empty && decoded->mode == ChunkSeekTableMode::constant_samples_per_entry);
        CHECK(decoded->audio_frames_per_entry == 64 && decoded->start_time_offset == 10);
        CHECK(decoded->values == constant.values);
        CHECK(decoded->consumed == bytes->size());
        CHECK(chunk_seek_table_constant_find_offset(*decoded, 10 + 128) == 2U);
        CHECK(chunk_seek_table_constant_find_offset(*decoded, 5) == 0U);
        CHECK(chunk_seek_table_constant_get_at(*decoded, 3U) == 192U);

        StreamedAudioChunkSeekTable variable;
        variable.empty = false;
        variable.mode = ChunkSeekTableMode::variable_samples_per_entry;
        variable.offset_values = {0U, 10U, 20U};
        variable.first_time_item = 50;
        variable.time_values = {50U, 60U, 100U};
        const ValueResult<std::vector<std::uint8_t>> vbytes =
            encode_streamed_audio_chunk_seek_table(swapped, variable);
        CHECK(vbytes.has_value());
        if (!vbytes)
            continue;
        const ValueResult<StreamedAudioChunkSeekTable> vdecoded =
            decode_streamed_audio_chunk_seek_table(swapped, *vbytes);
        CHECK(vdecoded.has_value());
        if (!vdecoded)
            continue;
        CHECK(vdecoded->mode == ChunkSeekTableMode::variable_samples_per_entry);
        CHECK(vdecoded->offset_values == variable.offset_values);
        CHECK(vdecoded->first_time_item == 50);
        CHECK(vdecoded->time_values == variable.time_values);
    }
    std::vector<std::uint8_t> bad_magic;
    put_u32(bad_magic, 0x11223344U);
    bad_magic.push_back(0U);
    CHECK(!decode_streamed_audio_chunk_seek_table(false, bad_magic));
    std::vector<std::uint8_t> bad_mode;
    put_u32(bad_mode, 0x4B454553U);
    bad_mode.push_back(2U);
    CHECK(!decode_streamed_audio_chunk_seek_table(false, bad_mode));
    std::vector<std::uint8_t> bad_delta;
    put_u32(bad_delta, 0x4B454553U);
    bad_delta.push_back(0U);
    put_u16(bad_delta, 64);
    put_u32(bad_delta, 0);
    put_u32(bad_delta, 2);
    put_u16(bad_delta, 1);
    put_u16(bad_delta, 2);
    CHECK(!decode_streamed_audio_chunk_seek_table(false, bad_delta));
    StreamedAudioChunkSeekTable nonmonotonic = empty;
    nonmonotonic.empty = false;
    nonmonotonic.values = {0U, 100U, 50U};
    CHECK(!encode_streamed_audio_chunk_seek_table(false, nonmonotonic));
    StreamedAudioChunkSeekTable bad_time;
    bad_time.empty = false;
    bad_time.mode = ChunkSeekTableMode::variable_samples_per_entry;
    bad_time.offset_values = {0U};
    bad_time.first_time_item = 50;
    bad_time.time_values = {49U};
    CHECK(!encode_streamed_audio_chunk_seek_table(false, bad_time));
    StreamedAudioChunkSeekTable too_large_first;
    too_large_first.empty = false;
    too_large_first.mode = ChunkSeekTableMode::variable_samples_per_entry;
    too_large_first.offset_values = {0U};
    too_large_first.first_time_item = 65536U;
    too_large_first.time_values = {0U};
    CHECK(!encode_streamed_audio_chunk_seek_table(false, too_large_first));
    /* Malformed variable tables: empty offsets, empty times, oversized FirstTimeItem. */
    {
        std::vector<std::uint8_t> empty_offsets;
        put_u32(empty_offsets, 0x4B454553U);
        empty_offsets.push_back(1U);
        put_u32(empty_offsets, 0U); /* DeltaOffsets count 0. */
        put_u32(empty_offsets, 0U); /* FirstTimeItem. */
        put_u32(empty_offsets, 1U); /* DeltaTimes count 1. */
        put_u16(empty_offsets, 0U);
        CHECK(!decode_streamed_audio_chunk_seek_table(false, empty_offsets));

        std::vector<std::uint8_t> empty_times;
        put_u32(empty_times, 0x4B454553U);
        empty_times.push_back(1U);
        put_u32(empty_times, 1U); /* DeltaOffsets count 1. */
        put_u16(empty_times, 0U);
        put_u32(empty_times, 0U); /* FirstTimeItem. */
        put_u32(empty_times, 0U); /* DeltaTimes count 0. */
        CHECK(!decode_streamed_audio_chunk_seek_table(false, empty_times));

        std::vector<std::uint8_t> bad_first_time;
        put_u32(bad_first_time, 0x4B454553U);
        bad_first_time.push_back(1U);
        put_u32(bad_first_time, 1U);
        put_u16(bad_first_time, 0U);
        put_u32(bad_first_time, 65536U);
        put_u32(bad_first_time, 1U);
        put_u16(bad_first_time, 0U);
        CHECK(!decode_streamed_audio_chunk_seek_table(false, bad_first_time));

        std::vector<std::uint8_t> bad_time_delta;
        put_u32(bad_time_delta, 0x4B454553U);
        bad_time_delta.push_back(1U);
        put_u32(bad_time_delta, 1U);
        put_u16(bad_time_delta, 0U);
        put_u32(bad_time_delta, 50U);
        put_u32(bad_time_delta, 1U);
        put_u16(bad_time_delta, 1U);
        CHECK(!decode_streamed_audio_chunk_seek_table(false, bad_time_delta));
    }
}

void test_wave_and_riff() {
    const WaveFormatHeader lpcm = make_lpcm_wave_format_header(2, 48000);
    CHECK(lpcm.format_tag == 1U && lpcm.channels == 2U && lpcm.block_align == 4U &&
          lpcm.bits_per_sample == 16U && lpcm.avg_bytes_per_sec == 192000U && lpcm.cb_size == 0U);
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> encoded = encode_wave_format_header(swapped, lpcm);
        CHECK(encoded.size() == GWaveFormatHeaderBytes);
        const ValueResult<WaveFormatHeader> decoded = decode_wave_format_header(swapped, encoded);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->format_tag == lpcm.format_tag && decoded->channels == lpcm.channels &&
                  decoded->samples_per_sec == lpcm.samples_per_sec &&
                  decoded->avg_bytes_per_sec == lpcm.avg_bytes_per_sec &&
                  decoded->block_align == lpcm.block_align &&
                  decoded->bits_per_sample == lpcm.bits_per_sample &&
                  decoded->cb_size == lpcm.cb_size);
        }
    }
    CHECK(!decode_wave_format_header(false, std::vector<std::uint8_t>(17U)));

    std::array<std::int16_t, 14> coef{};
    for (std::size_t index = 0U; index < coef.size(); ++index) {
        coef[index] = static_cast<std::int16_t>(index);
    }
    ValueResult<AdpcmWaveFormat> adpcm = make_adpcm_wave_format(2, 44100, 44100, coef);
    CHECK(adpcm.has_value());
    if (adpcm) {
        CHECK(adpcm->base.format_tag == 2U && adpcm->base.bits_per_sample == 4U &&
              adpcm->base.block_align == 512U && adpcm->samples_per_block == 1012U &&
              adpcm->base.cb_size == 36U);
        CHECK(adpcm->base.avg_bytes_per_sec == (44100U / 1012U) * 512U);
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_adpcm_wave_format(false, *adpcm);
        CHECK(encoded.has_value());
        if (encoded) {
            CHECK(encoded->size() == GAdpcmWaveFormatBytes);
            const ValueResult<AdpcmWaveFormat> decoded = decode_adpcm_wave_format(false, *encoded);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->coef == coef && decoded->samples_per_channel == 44100U &&
                      decoded->num_coef == 14U);
            }
        }
        AdpcmWaveFormat broken = *adpcm;
        broken.base.block_align = 4U;
        CHECK(!encode_adpcm_wave_format(false, broken));
    }
    AdpcmWaveFormat invalid_format;
    invalid_format.base.format_tag = 2U;
    invalid_format.base.bits_per_sample = 4U;
    invalid_format.base.block_align = 512U;
    CHECK(!encode_adpcm_wave_format(false, invalid_format));

    std::vector<std::uint8_t> block(GAdpcmBlockBytes, 0U);
    block[0] = 3U;
    block[1] = 0x34U;
    block[2] = 0x12U;
    block[3] = 0x78U;
    block[4] = 0x56U;
    block[5] = 0xBCU;
    block[6] = 0x9AU;
    const ValueResult<AdpcmBlockPreamble> preamble = decode_adpcm_block_preamble(false, block);
    CHECK(preamble.has_value());
    if (preamble) {
        CHECK(preamble->predictor_index == 3U && preamble->initial_delta == 0x1234 &&
              preamble->sample1 == 0x5678 &&
              preamble->sample2 == static_cast<std::int16_t>(0x9ABC));
    }
    block[0] = 7U;
    CHECK(!decode_adpcm_block_preamble(false, block));
    CHECK(!decode_adpcm_block_preamble(false, std::vector<std::uint8_t>(511U)));

    RiffWave wave;
    RiffChunk fmt;
    fmt.id = {'f', 'm', 't', ' '};
    fmt.data.assign(18U, 0U);
    RiffChunk data;
    data.id = {'d', 'a', 't', 'a'};
    data.data = {1U, 2U, 3U, 4U};
    wave.chunks.push_back(fmt);
    wave.chunks.push_back(data);
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes = encode_riff_wave(swapped, wave);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const std::uint32_t expected_size = 4U + (8U + 18U) + (8U + 4U);
        CHECK(bytes->size() == 8U + expected_size);
        const ValueResult<RiffWave> decoded = decode_riff_wave(swapped, *bytes);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->riff_data_size == expected_size);
            CHECK(decoded->chunks.size() == 2U);
            CHECK(decoded->chunks[0].data.size() == 18U);
            CHECK(decoded->chunks[1].data == data.data);
            CHECK(decoded->consumed == bytes->size());
        }
    }
    const std::array<std::uint8_t, 12> bad_riff{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'};
    CHECK(!decode_riff_wave(false, bad_riff));
    RiffWave broken = wave;
    broken.wave_id = {'X', 'A', 'V', 'E'};
    CHECK(!encode_riff_wave(false, broken));
}

void append_opus_header(std::vector<std::uint8_t>& out, std::uint32_t frames) {
    const char identifier[8] = {'U', 'E', 'O', 'P', 'U', 'S', '\0', '\0'};
    out.insert(out.end(), identifier, identifier + 8);
    out.push_back(0U);
    out.push_back(2U);
    put_u32(out, 48000U);
    put_u32(out, 48000U);
    put_u64(out, 960U);
    put_u32(out, frames);
    put_u32(out, 312U);
    put_u32(out, 0U);
    put_u32(out, 0U);
}

void test_third_party_wrappers() {
    for (const bool swapped : {false, true}) {
        OpusContainerWrite opus;
        opus.header.num_channels = 2U;
        opus.header.sample_rate = 48000U;
        opus.header.encoded_sample_rate = 48000U;
        opus.header.active_sample_count = 960U;
        opus.header.num_encoded_frames = 2U;
        opus.header.num_pre_skip_samples = 312;
        const std::array<std::uint8_t, 3> packet_a{1U, 2U, 3U};
        const std::array<std::uint8_t, 2> packet_b{4U, 5U};
        opus.packets = {packet_a, packet_b};
        const ValueResult<std::vector<std::uint8_t>> bytes = encode_opus_container(swapped, opus);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        CHECK(bytes->size() == 42U + 2U + 3U + 2U + 2U);
        const ValueResult<OpusContainer> decoded = decode_opus_container(swapped, *bytes);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->header.num_encoded_frames == 2U);
            CHECK(decoded->header.active_sample_count == 960U);
            CHECK(decoded->frames.size() == 2U);
            CHECK(decoded->frames[0].size == 3U && decoded->frames[1].size == 2U);
            CHECK(decoded->consumed == bytes->size());
        }
    }
    std::vector<std::uint8_t> bad_opus;
    append_opus_header(bad_opus, 0U);
    bad_opus[0] = 'X';
    CHECK(!decode_opus_container(false, bad_opus));
    std::vector<std::uint8_t> truncated_opus;
    append_opus_header(truncated_opus, 1U);
    put_u16(truncated_opus, 5U);
    truncated_opus.push_back(1U);
    CHECK(!decode_opus_container(false, truncated_opus));
    std::vector<std::uint8_t> trailing_opus;
    append_opus_header(trailing_opus, 0U);
    trailing_opus.push_back(0U);
    CHECK(!decode_opus_container(false, trailing_opus));

    std::vector<std::uint8_t> bink;
    put_u32(bink, 0x55454241U);
    bink.insert(bink.end(), {1U, 2U});
    put_u16(bink, 0U);
    put_u32(bink, 48000U);
    put_u32(bink, 960U);
    put_u16(bink, 64U);
    put_u16(bink, 0U);
    put_u32(bink, 0U);
    put_u16(bink, 1U);
    put_u16(bink, 1U);
    put_u16(bink, 42U);
    /* Normal 3-byte block (high16 = frame size). */
    put_u32(bink, (3U << 16U) | 0x9999U);
    bink.insert(bink.end(), {7U, 8U, 9U});
    /* Trim sentinel block: low16 of trim word = real frame size. */
    put_u32(bink, (0xFFFFU << 16U) | 0x9999U);
    put_u32(bink, (5U << 16U) | 2U);
    bink.insert(bink.end(), {10U, 11U});
    {
        const ValueResult<BinkContainer> decoded = decode_bink_container(false, bink);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->header.channels == 2U);
            CHECK(decoded->seek_entries.size() == 1U && decoded->seek_entries[0] == 42U);
            CHECK(decoded->blocks.size() == 2U);
            CHECK(!decoded->blocks[0].has_trim_word && decoded->blocks[0].payload_size == 3U);
            CHECK(decoded->blocks[1].has_trim_word && decoded->blocks[1].frame_size == 2U &&
                  decoded->blocks[1].trim_to_sample_count == 5U);
            CHECK(decoded->consumed == bink.size());
        }
    }
    std::vector<std::uint8_t> bad_bink = bink;
    bad_bink[0] = 0U;
    CHECK(!decode_bink_container(false, bad_bink));

    for (const bool swapped : {false, true}) {
        RadContainerHeader rad;
        rad.header.tag = 0x52414441U;
        rad.header.bytes_for_first_decode = 16U;
        rad.header.version = 1U;
        rad.header.channels = 2U;
        rad.header.rada_header_bytes = 8U;
        rad.header.shift_bits_for_seek_table_samples = 0U;
        rad.header.bits_for_seek_table_bytes = 4U;
        rad.header.bits_for_seek_table_samples = 4U;
        rad.header.sample_rate = 3U;
        rad.header.frame_count = 100U;
        rad.header.file_size = 120U;
        rad.header.seek_table_entry_count = 1U;
        rad.header.max_block_size = 32U;
        rad.has_seek_table_header = true;
        rad.seek_table_header.words = {1, 2, 3, 4, 5, 6, 7, 8};
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_rad_container_header(swapped, rad);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        CHECK(encoded->size() == GRadAFileHeaderBytes + GRadASeekTableHeaderBytes);
        std::vector<std::uint8_t> padded = *encoded;
        padded.insert(padded.end(), 16U, 0U);
        const ValueResult<RadContainerHeader> decoded =
            decode_rad_container_header(swapped, padded);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_seek_table_header);
            CHECK(decoded->seek_table_header.words == rad.seek_table_header.words);
            CHECK(decoded->seek_table_bytes == 8U);
            CHECK(decoded->stream_headers_offset == 104U);
            CHECK(decoded->seek_table_offset == 112U);
            CHECK(decoded->blocks_offset == 120U);
        }
    }
    std::vector<std::uint8_t> bad_rad(GRadAFileHeaderBytes, 0U);
    CHECK(!decode_rad_container_header(false, bad_rad));

    std::vector<std::uint8_t> ogg;
    auto add_page = [&ogg](std::uint8_t type, std::int64_t granule, std::uint32_t seq,
                           const std::vector<std::uint8_t>& body) {
        const std::size_t offset = ogg.size();
        (void)offset;
        ogg.insert(ogg.end(), {'O', 'g', 'g', 'S'});
        ogg.push_back(0U);
        ogg.push_back(type);
        put_u64(ogg, static_cast<std::uint64_t>(granule));
        put_u32(ogg, 99U);
        put_u32(ogg, seq);
        put_u32(ogg, 0x12345678U);
        ogg.push_back(1U);
        ogg.push_back(static_cast<std::uint8_t>(body.size()));
        ogg.insert(ogg.end(), body.begin(), body.end());
    };
    add_page(2U, 0, 0U, {1U, 2U, 3U});
    add_page(0U, 960, 1U, {4U, 5U});
    const ValueResult<OggStreamInfo> ogg_decoded = decode_ogg_stream(ogg);
    CHECK(ogg_decoded.has_value());
    if (ogg_decoded) {
        CHECK(ogg_decoded->pages.size() == 2U);
        CHECK(ogg_decoded->pages[0].header_offset == 0U &&
              ogg_decoded->pages[0].body_offset == 28U && ogg_decoded->pages[0].body_size == 3U);
        CHECK(ogg_decoded->pages[1].header_offset == 31U && ogg_decoded->pages[1].body_size == 2U);
        CHECK(ogg_decoded->consumed == ogg.size());
    }
    std::vector<std::uint8_t> bad_ogg = ogg;
    bad_ogg[0] = 'X';
    CHECK(!decode_ogg_stream(bad_ogg));
    CHECK(!decode_ogg_stream(std::vector<std::uint8_t>(ogg.begin(), ogg.begin() + 20)));
}

void put_be_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

void put_be_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 64U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

void test_sound_wave_sequence() {
    /* Uncooked legacy bulk raw payload + cue points + legacy compression name + opaque tail. */
    {
        SoundWaveSequenceOptions options;
        options.has_legacy_compression_name = true;
        options.serialize_cue_points = true;
        options.use_editor_bulk_data = false;
        SoundWaveSequenceWrite write;
        write.flags = 0x80000002U;
        write.has_legacy_compression_name = true;
        write.legacy_compression_name = NameRef{5, 1};
        SoundWaveCuePoint cue;
        cue.cue_point_id = 4;
        cue.label = FString::from_ascii("Cue");
        cue.frame_position = 8;
        cue.frame_length = 16;
        write.cue_points = std::span<const SoundWaveCuePoint>(&cue, 1U);
        write.has_raw_payload = true;
        write.raw_payload.is_editor_bulk_data = false;
        write.raw_payload.legacy_bulk = inline_record(bulk_flags::kPayloadAtEndOfFile, 0);
        write.compressed_data_guid = Guid{1, 2, 3, 4};
        for (const bool swapped : {false, true}) {
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_sound_wave_sequence(swapped, write, options);
            CHECK(bytes.has_value());
            if (!bytes)
                continue;
            const ValueResult<SoundWaveSequence> decoded =
                decode_sound_wave_sequence(swapped, *bytes, options);
            CHECK(decoded.has_value());
            if (!decoded)
                continue;
            CHECK(decoded->flags.flags == write.flags);
            CHECK(decoded->flags.is_cooked == false && decoded->flags.unknown_flags == 0x80000000U);
            CHECK(decoded->has_legacy_compression_name &&
                  decoded->legacy_compression_name == (NameRef{5, 1}));
            CHECK(decoded->has_cue_points && decoded->cue_points.size() == 1U &&
                  decoded->cue_points[0].cue_point_id == 4);
            CHECK(decoded->has_raw_payload && decoded->raw_payload.has_legacy_bulk &&
                  !decoded->raw_payload.is_editor_bulk_data);
            CHECK(decoded->compressed_data_guid == (Guid{1, 2, 3, 4}));
            CHECK(decoded->consumed == bytes->size());
            std::vector<std::uint8_t> trailing = *bytes;
            trailing.push_back(0xAAU);
            CHECK(!decode_sound_wave_sequence(swapped, trailing, options));
        }
    }
    /* Cooked format-container branch (streaming disabled). */
    {
        SoundWaveSequenceOptions options;
        options.serialize_cue_points = true;
        options.streaming_disabled = true;
        SoundWaveSequenceWrite write;
        write.flags = 0x1U;
        FormatContainerWriteEntry entry;
        entry.format_name = NameRef{6, 0};
        entry.record = inline_record(bulk_flags::kPayloadAtEndOfFile, 0);
        write.cooked_formats = std::span<const FormatContainerWriteEntry>(&entry, 1U);
        write.compressed_data_guid = Guid{5, 6, 7, 8};
        for (const bool swapped : {false, true}) {
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_sound_wave_sequence(swapped, write, options);
            CHECK(bytes.has_value());
            if (!bytes)
                continue;
            const ValueResult<SoundWaveSequence> decoded =
                decode_sound_wave_sequence(swapped, *bytes, options);
            CHECK(decoded.has_value());
            if (!decoded)
                continue;
            CHECK(decoded->has_cooked_format_container &&
                  decoded->cooked_format_container.entries.size() == 1U &&
                  decoded->cooked_format_container.entries[0].format_name == (NameRef{6, 0}));
            CHECK(!decoded->has_raw_payload && decoded->compressed_data_guid == (Guid{5, 6, 7, 8}));
            CHECK(decoded->has_cue_points && decoded->cue_point_count == 0U &&
                  decoded->cue_points_size == 4U && decoded->format_count == 1U);
            CHECK(decoded->compressed_data_guid_offset + 16U == bytes->size());
            const ValueResult<SoundWaveSequence> scanned =
                scan_sound_wave_sequence(swapped, *bytes, options);
            CHECK(scanned.has_value() && scanned->format_count == 1U &&
                  scanned->compressed_data_guid == decoded->compressed_data_guid &&
                  scanned->cooked_format_container_offset ==
                      decoded->cooked_format_container_offset);
            std::vector<std::uint8_t> truncated = *bytes;
            truncated.pop_back();
            CHECK(!decode_sound_wave_sequence(swapped, truncated, options));
        }
    }
    /* Cooked streaming branch writes CompressedDataGuid then platform block. */
    {
        SoundWaveSequenceOptions options;
        options.serialize_cue_points = true;
        options.supports_streaming = true;
        options.streaming_disabled = false;
        options.is_streaming_sound = true;
        options.should_stream_sound = true;
        SoundWaveSequenceWrite write;
        write.flags = 0x1U;
        write.compressed_data_guid = Guid{9, 10, 11, 12};
        write.has_streamed_platform_data = true;
        write.streamed_platform_data.audio_format = NameRef{7, 0};
        StreamedAudioChunkWrite chunk;
        chunk.packed_flags = streamed_chunk_flags::kCooked;
        chunk.bulk = inline_record(bulk_flags::kPayloadAtEndOfFile, 0);
        chunk.data_size = 4;
        chunk.audio_data_size = 4;
        write.streamed_platform_data.chunks.push_back(chunk);
        for (const bool swapped : {false, true}) {
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_sound_wave_sequence(swapped, write, options);
            CHECK(bytes.has_value());
            if (!bytes)
                continue;
            const ValueResult<SoundWaveSequence> decoded =
                decode_sound_wave_sequence(swapped, *bytes, options);
            CHECK(decoded.has_value());
            if (!decoded)
                continue;
            CHECK(!decoded->has_cooked_format_container && !decoded->has_raw_payload);
            CHECK(decoded->has_streamed_platform_data &&
                  decoded->streamed_platform_data.audio_format == (NameRef{7, 0}) &&
                  decoded->streamed_platform_data.chunks.size() == 1U);
            CHECK(decoded->compressed_data_guid == (Guid{9, 10, 11, 12}));
            CHECK(decoded->has_cue_points && decoded->cue_point_count == 0U &&
                  decoded->cue_points_size == 4U);
            CHECK(decoded->compressed_data_guid_offset + 16U < bytes->size());
            CHECK(decoded->streamed_platform_data_offset ==
                  decoded->compressed_data_guid_offset + 16U);
            CHECK(decoded->streamed_chunk_count == 1U &&
                  decoded->streamed_platform_data_size > 0U &&
                  decoded->streamed_platform_data_offset + decoded->streamed_platform_data_size ==
                      bytes->size());
            const ValueResult<SoundWaveSequence> scanned =
                scan_sound_wave_sequence(swapped, *bytes, options);
            CHECK(scanned.has_value() && scanned->streamed_chunk_count == 1U &&
                  scanned->streamed_platform_data_offset ==
                      decoded->streamed_platform_data_offset &&
                  scanned->compressed_data_guid_offset == decoded->compressed_data_guid_offset);
            std::vector<std::uint8_t> truncated = *bytes;
            truncated.pop_back();
            CHECK(!decode_sound_wave_sequence(swapped, truncated, options));
            std::vector<std::uint8_t> trailing = *bytes;
            trailing.push_back(0xEEU);
            CHECK(!decode_sound_wave_sequence(swapped, trailing, options));
            /* A non-streaming parse must reject the streamed block, not read GUID at EOF. */
            SoundWaveSequenceOptions non_streaming = options;
            non_streaming.is_streaming_sound = false;
            CHECK(!decode_sound_wave_sequence(swapped, *bytes, non_streaming));
        }
    }
    /* Fresh uncooked save uses FEditorBulkData with inline FCompressedBuffer. */
    {
        SoundWaveSequenceOptions options;
        options.use_editor_bulk_data = true;
        SoundWaveSequenceWrite write;
        write.flags = 0x2U;
        write.has_raw_payload = true;
        write.raw_payload.is_editor_bulk_data = true;
        write.raw_payload.editor_bulk.flags = 0U;
        write.raw_payload.editor_bulk.bulk_data_id_words = {1U, 2U, 3U, 4U};
        write.raw_payload.editor_bulk.payload_content_id[0] = 0xABU;
        write.raw_payload.editor_bulk.payload_size = 0;
        write.raw_payload.has_editor_offset_in_file = true;
        write.raw_payload.editor_offset_in_file = 55;
        std::vector<std::uint8_t> compressed;
        put_be_u32(compressed, 0xB7756362U);
        put_be_u32(compressed, 0U);
        compressed.insert(compressed.end(), {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U});
        put_be_u64(compressed, 0U);
        put_be_u64(compressed, 64U);
        compressed.insert(compressed.end(), 32U, 0U);
        CHECK(compressed.size() == 64U);
        write.raw_payload.opaque_payload = compressed;
        write.compressed_data_guid = Guid{13, 14, 15, 16};
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_sound_wave_sequence(false, write, options);
        CHECK(bytes.has_value());
        if (bytes) {
            const ValueResult<SoundWaveSequence> decoded =
                decode_sound_wave_sequence(false, *bytes, options);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->has_raw_payload && decoded->raw_payload.is_editor_bulk_data &&
                      decoded->raw_payload.has_editor_bulk);
                CHECK(decoded->raw_payload.opaque_payload_size == 64U);
                CHECK(decoded->compressed_data_guid == (Guid{13, 14, 15, 16}));
            }
        }
    }
    /* Gate and malformed rejections. */
    {
        SoundWaveSequenceOptions options;
        options.serialize_cue_points = false;
        SoundWaveSequenceWrite write;
        write.flags = 0U;
        write.has_legacy_compression_name = true;
        CHECK(!encode_sound_wave_sequence(false, write, options));
        SoundWaveSequenceWrite missing_raw;
        missing_raw.flags = 0U;
        CHECK(!encode_sound_wave_sequence(false, missing_raw, options));
        SoundWaveSequenceWrite extra = missing_raw;
        extra.has_raw_payload = true;
        extra.raw_payload.legacy_bulk = inline_record(bulk_flags::kPayloadAtEndOfFile, 0);
        extra.has_streamed_platform_data = true;
        SoundWaveSequenceOptions streaming;
        streaming.supports_streaming = true;
        streaming.is_streaming_sound = true;
        streaming.should_stream_sound = true;
        CHECK(!encode_sound_wave_sequence(false, extra, streaming));
        SoundWaveSequenceOptions legacy_name;
        legacy_name.has_legacy_compression_name = true;
        SoundWaveSequenceWrite mismatched;
        mismatched.flags = 0U;
        CHECK(!encode_sound_wave_sequence(false, mismatched, legacy_name));
        CHECK(!decode_sound_wave_sequence(false, std::vector<std::uint8_t>(1U), options));
    }
    /* Editor bulk transient flag and trailer/virtualized conflict fail closed. */
    {
        SoundWaveRawEditorPayloadWrite raw;
        raw.is_editor_bulk_data = true;
        raw.editor_bulk.flags = 0x0040U;
        CHECK(!encode_sound_wave_raw_editor_payload(false, raw));
        raw.editor_bulk.flags = 0x0201U;
        CHECK(!encode_sound_wave_raw_editor_payload(false, raw));
        raw.editor_bulk.flags = 0U;
        raw.has_editor_offset_in_file = false;
        CHECK(!encode_sound_wave_raw_editor_payload(false, raw));
        raw.has_editor_offset_in_file = true;
        raw.editor_bulk.payload_size = -1;
        CHECK(!encode_sound_wave_raw_editor_payload(false, raw));
    }
}

void test_enhanced_input_settings_and_shapes() {
    EnhancedInputSettingsPrefix prefix;
    prefix.save_version = 3;
    EnhancedInputSettingsHeader header;
    header.profile_identifier_string = "ProfileA";
    header.class_path = "/Script/Game.ProfileClass";
    header.object_path = "/Game/Profiles/ProfileA";
    prefix.headers.push_back(header);
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_enhanced_input_settings_prefix(swapped, prefix, false);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        std::vector<std::uint8_t> with_profile = *bytes;
        with_profile.insert(with_profile.end(), {0xDEU, 0xADU, 0xBEU, 0xEFU});
        const ValueResult<EnhancedInputSettingsPrefix> decoded =
            decode_enhanced_input_settings_prefix(swapped, with_profile, 3, false, false);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->save_version == 3 && decoded->headers.size() == 1U);
        CHECK(decoded->headers[0].profile_identifier_string == "ProfileA" &&
              decoded->headers[0].class_path == "/Script/Game.ProfileClass" &&
              decoded->headers[0].object_path == "/Game/Profiles/ProfileA");
        CHECK(decoded->consumed == bytes->size());
        CHECK(decoded->opaque_profile_data_offset == bytes->size() &&
              decoded->opaque_profile_data_size == 4U);
    }
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_enhanced_input_settings_prefix(false, prefix, false);
    CHECK(encoded.has_value());
    if (encoded) {
        const ValueResult<EnhancedInputSettingsPrefix> too_new =
            decode_enhanced_input_settings_prefix(false, *encoded, 2, false, false);
        CHECK(!too_new && too_new.error().category == ErrorCategory::unsupported_version);
        const ValueResult<EnhancedInputSettingsPrefix> legacy =
            decode_enhanced_input_settings_prefix(false, *encoded, 3, true, false);
        CHECK(!legacy && legacy.error().category == ErrorCategory::unsupported_operation);
        const ValueResult<EnhancedInputSettingsPrefix> dirty =
            decode_enhanced_input_settings_prefix(false, *encoded, 3, false, true);
        CHECK(!dirty && dirty.error().category == ErrorCategory::unsupported_operation);
    }
    CHECK(!encode_enhanced_input_settings_prefix(false, prefix, true));
    const ValueResult<std::vector<std::uint8_t>> terminator =
        encode_enhanced_input_object_end_terminator(false);
    CHECK(terminator.has_value());
    if (terminator) {
        const ValueResult<std::size_t> decoded =
            decode_enhanced_input_object_end_terminator(false, *terminator);
        CHECK(decoded.has_value() && *decoded == terminator->size());
    }
    const ValueResult<std::vector<std::uint8_t>> wrong_terminator =
        encode_enhanced_input_object_end_terminator(false);
    CHECK(wrong_terminator.has_value());
    if (wrong_terminator) {
        std::vector<std::uint8_t> copied = *wrong_terminator;
        copied.back() = 'X';
        CHECK(!decode_enhanced_input_object_end_terminator(false, copied));
    }
    CHECK(!decode_enhanced_input_object_end_terminator(false, std::vector<std::uint8_t>(2U)));

    const EnhancedActionKeyMappingShape mapping = enhanced_action_key_mapping_shape();
    CHECK(mapping.has_tagged_properties && mapping.triggers_and_modifiers_instanced_arrays &&
          !mapping.has_native_payload && !mapping.should_be_ignored_serialized &&
          !mapping.always_tick_trigger_persisted);
    const UmgNativeSchemaShape umg = umg_native_schema_shape();
    CHECK(umg.widget_bgc_legacy_named_slots_gate && !umg.widget_bgc_has_native_fields &&
          !umg.widget_blueprint_has_native_payload && !umg.widget_tree_has_native_override &&
          !umg.widget_or_panel_slot_has_native_override &&
          umg.uses_blueprint_instanced_graph_and_delegate_serialization);
}

void test_ucs_pie_and_skinned_prefix() {
    ActorComponentUcsProperties ucs;
    ucs.properties.push_back(SimpleMemberReference{11, NameRef{2, 1}, Guid{1, 2, 3, 4}});
    ucs.properties.push_back(SimpleMemberReference{-3, NameRef{4, 0}, Guid{5, 6, 7, 8}});
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_actor_component_ucs_properties(swapped, ucs, true);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        CHECK(bytes->size() == 4U + 56U);
        const ValueResult<ActorComponentUcsProperties> decoded =
            decode_actor_component_ucs_properties(swapped, *bytes, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_storage && decoded->properties.size() == 2U);
            CHECK(decoded->properties[0].member_parent_ref == 11 &&
                  decoded->properties[0].member_name == (NameRef{2, 1}) &&
                  decoded->properties[0].member_guid == (Guid{1, 2, 3, 4}));
            CHECK(decoded->properties[1].member_parent_ref == -3 &&
                  decoded->properties[1].member_guid == (Guid{5, 6, 7, 8}));
            CHECK(decoded->consumed == bytes->size());
        }
    }
    ActorComponentUcsProperties legacy;
    const ValueResult<std::vector<std::uint8_t>> no_storage =
        encode_actor_component_ucs_properties(false, legacy, false);
    CHECK(no_storage.has_value() && no_storage->empty());
    CHECK(!encode_actor_component_ucs_properties(false, ucs, false));
    const std::array<std::uint8_t, 4> negative{0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_actor_component_ucs_properties(false, negative, true));

    ActorPieDuplicateComponents pie;
    pie.component_refs = {4, 5};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_actor_pie_duplicate_components(swapped, pie, true);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<ActorPieDuplicateComponents> decoded =
            decode_actor_pie_duplicate_components(swapped, *bytes, true);
        CHECK(decoded.has_value() && decoded->active &&
              decoded->component_refs == pie.component_refs && decoded->consumed == bytes->size());
    }
    ActorPieDuplicateComponents absent;
    CHECK(encode_actor_pie_duplicate_components(false, absent, false).has_value());
    CHECK(!encode_actor_pie_duplicate_components(false, pie, false));
    CHECK(!decode_actor_pie_duplicate_components(false, std::vector<std::uint8_t>(1U), true));

    InstancedSkinnedMeshPrefix prefix;
    prefix.cooked = true;
    prefix.has_skip_serialization_properties_data = true;
    const std::array<std::uint8_t, 3> tail{7U, 8U, 9U};
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_instanced_skinned_mesh_prefix(false, prefix, tail);
    CHECK(bytes.has_value() && bytes->size() == 11U);
    if (bytes) {
        const ValueResult<InstancedSkinnedMeshPrefix> decoded =
            decode_instanced_skinned_mesh_prefix(false, *bytes);
        CHECK(decoded.has_value() && decoded->cooked &&
              decoded->has_skip_serialization_properties_data &&
              decoded->opaque_tail_offset == 8U && decoded->opaque_tail_size == 3U);
    }
    CHECK(!decode_instanced_skinned_mesh_prefix(false, std::vector<std::uint8_t>(7U)));
}

void test_sound_nodes_and_legacy() {
    for (const bool swapped : {false, true}) {
        SoundNodePrefix modern;
        modern.has_strip_flags = true;
        modern.global_strip_flags = 0x03U;
        modern.class_strip_flags = 0x80U;
        modern.graph_node_ref = 12;
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_sound_node_prefix(swapped, modern, true);
        CHECK(bytes.has_value());
        if (bytes) {
            const ValueResult<SoundNodePrefix> decoded =
                decode_sound_node_prefix(swapped, *bytes, true);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->has_strip_flags && decoded->global_strip_flags == 0x03U &&
                      decoded->class_strip_flags == 0x80U && decoded->graph_node_ref == 12 &&
                      !decoded->has_legacy_graph_node);
            }
        }
        SoundNodePrefix legacy;
        legacy.has_legacy_graph_node = true;
        legacy.graph_node_ref = -4;
        const ValueResult<std::vector<std::uint8_t>> legacy_bytes =
            encode_sound_node_prefix(swapped, legacy, false);
        CHECK(legacy_bytes.has_value());
        if (legacy_bytes) {
            CHECK(legacy_bytes->size() == 4U);
            const ValueResult<SoundNodePrefix> decoded =
                decode_sound_node_prefix(swapped, *legacy_bytes, false);
            CHECK(decoded.has_value() && decoded->has_legacy_graph_node &&
                  decoded->graph_node_ref == -4);
        }
        SoundNodeWavePlayerRef hard;
        hard.has_hard_reference_flag = true;
        hard.hard_reference = true;
        hard.sound_wave_ref = 20;
        const ValueResult<std::vector<std::uint8_t>> hard_bytes =
            encode_sound_node_wave_player_ref(swapped, hard, true);
        CHECK(hard_bytes.has_value() && hard_bytes->size() == 8U);
        if (hard_bytes) {
            const ValueResult<SoundNodeWavePlayerRef> decoded =
                decode_sound_node_wave_player_ref(swapped, *hard_bytes, true);
            CHECK(decoded.has_value() && decoded->hard_reference && decoded->sound_wave_ref == 20);
            /* Archive bool is the 4-byte bool32 form, so 7 bytes is truncated. */
            std::vector<std::uint8_t> truncated(hard_bytes->begin(), hard_bytes->end() - 1U);
            CHECK(!decode_sound_node_wave_player_ref(swapped, truncated, true));
            std::vector<std::uint8_t> bad_bool = *hard_bytes;
            if (!swapped) {
                bad_bool[0] = 2U;
            } else {
                bad_bool[0] = 2U;
            }
            CHECK(!decode_sound_node_wave_player_ref(swapped, bad_bool, true));
        }
        SoundNodeWavePlayerRef soft;
        soft.has_hard_reference_flag = true;
        soft.hard_reference = false;
        soft.sound_wave_ref = 21;
        const ValueResult<std::vector<std::uint8_t>> soft_bytes =
            encode_sound_node_wave_player_ref(swapped, soft, true);
        CHECK(soft_bytes.has_value());
        if (soft_bytes) {
            const ValueResult<SoundNodeWavePlayerRef> decoded =
                decode_sound_node_wave_player_ref(swapped, *soft_bytes, true);
            CHECK(decoded.has_value() && !decoded->hard_reference && decoded->sound_wave_ref == 21);
        }
        SoundNodeWavePlayerRef old;
        old.has_hard_reference_flag = false;
        old.sound_wave_ref = 22;
        const ValueResult<std::vector<std::uint8_t>> old_bytes =
            encode_sound_node_wave_player_ref(swapped, old, false);
        CHECK(old_bytes.has_value() && old_bytes->size() == 4U);
    }
    SoundNodePrefix mismatch;
    mismatch.has_strip_flags = true;
    CHECK(!encode_sound_node_prefix(false, mismatch, false));

    std::vector<std::int32_t> named{1, 2, 3};
    std::vector<std::int32_t> available{9};
    std::vector<std::int32_t> instance;
    migrate_widget_bgc_named_slots(false, named, available, instance);
    CHECK(available == std::vector<std::int32_t>{9} && instance.empty());
    migrate_widget_bgc_named_slots(true, named, available, instance);
    CHECK(available == named && instance == named);

    EnhancedActionKeyMappingDescriptor mapping;
    mapping.action_ref = 3;
    mapping.key_name = "SpaceBar";
    mapping.setting_behavior = 1U;
    mapping.trigger_refs = {4};
    mapping.modifier_refs = {5};
    std::vector<EnhancedActionKeyMappingDescriptor> legacy_mappings{mapping};
    std::vector<EnhancedActionKeyMappingDescriptor> defaults;
    migrate_input_mapping_context(false, legacy_mappings, defaults);
    CHECK(legacy_mappings.size() == 1U && defaults.empty());
    migrate_input_mapping_context(true, legacy_mappings, defaults);
    CHECK(legacy_mappings.empty() && defaults.size() == 1U && defaults[0].key_name == "SpaceBar" &&
          defaults[0].trigger_refs == std::vector<std::int32_t>{4});

    for (const bool swapped : {false, true}) {
        ActorCookedLabel label;
        label.is_cooked = true;
        label.actor_label = FString::from_ascii("Actor_1");
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_actor_cooked_label(swapped, label, true);
        CHECK(bytes.has_value());
        if (bytes) {
            const ValueResult<ActorCookedLabel> decoded =
                decode_actor_cooked_label(swapped, *bytes, true);
            CHECK(decoded.has_value() && decoded->is_cooked &&
                  decoded->actor_label.to_utf8() == "Actor_1");
        }
        ActorCookedLabel uncooked;
        uncooked.is_cooked = false;
        const ValueResult<std::vector<std::uint8_t>> uncooked_bytes =
            encode_actor_cooked_label(swapped, uncooked, true);
        CHECK(uncooked_bytes.has_value() && uncooked_bytes->size() == 4U);
    }
    ActorCookedLabel gated;
    gated.is_cooked = true;
    CHECK(!encode_actor_cooked_label(false, gated, false));
    const ValueResult<ActorCookedLabel> zero =
        decode_actor_cooked_label(false, std::span<const std::uint8_t>(), false);
    CHECK(zero.has_value() && zero->consumed == 0U && !zero->is_cooked);

    const ActorComponentRemoteFlags flags = classify_actor_component_remote_flags(0xE5U);
    CHECK(flags.registered && !flags.initialized && flags.tick_functions && !flags.begun_play &&
          !flags.physics_state && flags.tick_enabled && flags.unknown_flags == 0xC0U);
    const std::array<std::uint8_t, 1> remote{0xE5U};
    const ValueResult<ActorComponentRemoteFlags> remote_decoded =
        decode_actor_component_remote_flags(remote);
    CHECK(remote_decoded.has_value() && remote_decoded->flags == 0xE5U);
    CHECK(encode_actor_component_remote_flags(*remote_decoded) == std::vector<std::uint8_t>{0xE5U});
    CHECK(!decode_actor_component_remote_flags(std::span<const std::uint8_t>()));
}

} // namespace

int main() {
    test_gates();
    test_cue_points();
    test_streamed_chunks();
    test_seek_table();
    test_wave_and_riff();
    test_third_party_wrappers();
    test_sound_wave_sequence();
    test_enhanced_input_settings_and_shapes();
    test_ucs_pie_and_skinned_prefix();
    test_sound_nodes_and_legacy();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.audio_umg_conformance\n";
        return 0;
    }
    return 1;
}

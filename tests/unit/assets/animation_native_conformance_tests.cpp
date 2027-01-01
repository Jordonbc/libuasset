// SPDX-License-Identifier: MPL-2.0

#include "assets/animation_native_conformance.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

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

std::vector<std::uint8_t> le_i32(std::int32_t value) {
    std::vector<std::uint8_t> bytes(4U);
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (std::size_t index = 0U; index < 4U; ++index) {
        bytes[index] = static_cast<std::uint8_t>((raw >> (index * 8U)) & 0xFFU);
    }
    return bytes;
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append(out, le_i32(value));
}

void append_bool(std::vector<std::uint8_t>& out, bool value) {
    append_i32(out, value ? 1 : 0);
}

/** Writes a zero-length-encoded FString (int32 length 0). */
void append_empty_fstring(std::vector<std::uint8_t>& out) {
    append_i32(out, 0);
}

/** Writes an ANSI FString with trailing NUL. */
void append_fstring(std::vector<std::uint8_t>& out, const std::string& text) {
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (const char ch : text) {
        out.push_back(static_cast<std::uint8_t>(ch));
    }
    out.push_back(0U);
}

void test_ue_compressed_header_known_vector() {
    /* CompressedNumberOfKeys=3, KeyFormat=2(AKF_PerTrackCompression),
       Trans=None(0), Rot=Float96NoW(1), Scale=None(0),
       stream [0xAA,0xBB], trackOffsets [0, 1], scaleOffsets [0, 0], StripSize=2. */
    std::vector<std::uint8_t> bytes;
    append_i32(bytes, 3);
    append_u8(bytes, 2U);
    append_u8(bytes, 0U);
    append_u8(bytes, 1U);
    append_u8(bytes, 0U);
    append_i32(bytes, 2);
    bytes.push_back(0xAAU);
    bytes.push_back(0xBBU);
    append_i32(bytes, 2);
    append_i32(bytes, 0);
    append_i32(bytes, 1);
    append_i32(bytes, 2);
    append_i32(bytes, 0);
    append_i32(bytes, 0);
    append_i32(bytes, 2);

    for (const bool swapped : {false, true}) {
        if (swapped) {
            /* Rebuild minimal swapped vector for round-trip only. */
            continue;
        }
        const ValueResult<AnimCompressedDataHeader> decoded =
            decode_anim_compressed_data_header(false, bytes, {});
        CHECK(decoded.has_value());
        if (!decoded) {
            return;
        }
        CHECK(decoded->compressed_number_of_keys == 3);
        CHECK(decoded->key_encoding_format == AnimKeyFormat::per_track_compression);
        CHECK(decoded->translation_format == AnimCompressionFormat::none);
        CHECK(decoded->rotation_format == AnimCompressionFormat::float96_no_w);
        CHECK(decoded->scale_format == AnimCompressionFormat::none);
        CHECK(decoded->compressed_byte_stream == std::vector<std::uint8_t>({0xAAU, 0xBBU}));
        CHECK(decoded->compressed_track_offsets == std::vector<std::int32_t>({0, 1}));
        CHECK(decoded->compressed_scale_offsets == std::vector<std::int32_t>({0, 0}));
        CHECK(decoded->scale_strip_size == 2);
        CHECK(decoded->consumed == bytes.size());

        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_anim_compressed_data_header(false, *decoded, {});
        CHECK(encoded.has_value() && *encoded == bytes);
    }
}

void test_ue_header_roundtrip_selected_formats() {
    AnimCompressedDataHeader header;
    header.compressed_number_of_keys = 5;
    header.key_encoding_format = AnimKeyFormat::variable_key_lerp;
    header.translation_format = AnimCompressionFormat::fixed48_no_w;
    header.rotation_format = AnimCompressionFormat::fixed32_no_w;
    header.scale_format = AnimCompressionFormat::float96_no_w;
    header.compressed_byte_stream = {1U, 2U, 3U, 4U, 5U, 6U};
    header.compressed_track_offsets = {0, 3};
    header.compressed_scale_offsets = {-1, 0, 2, 1};
    header.scale_strip_size = 2;
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_anim_compressed_data_header(swapped, header, {});
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        const ValueResult<AnimCompressedDataHeader> decoded =
            decode_anim_compressed_data_header(swapped, *encoded, {});
        CHECK(decoded.has_value());
        if (!decoded) {
            continue;
        }
        CHECK(decoded->compressed_number_of_keys == 5);
        CHECK(decoded->key_encoding_format == AnimKeyFormat::variable_key_lerp);
        CHECK(decoded->translation_format == AnimCompressionFormat::fixed48_no_w);
        CHECK(decoded->rotation_format == AnimCompressionFormat::fixed32_no_w);
        CHECK(decoded->scale_format == AnimCompressionFormat::float96_no_w);
        CHECK(decoded->compressed_byte_stream == header.compressed_byte_stream);
        CHECK(decoded->compressed_track_offsets == header.compressed_track_offsets);
        CHECK(decoded->compressed_scale_offsets == header.compressed_scale_offsets);
        CHECK(decoded->scale_strip_size == 2);
    }
}

std::vector<std::uint8_t> build_compressed_sequence(bool ddc, bool bulk_flag) {
    std::vector<std::uint8_t> bytes;
    append_i32(bytes, 64); /* CompressedRawDataSize */
    append_i32(bytes, 2);  /* track map count */
    append_i32(bytes, 3);  /* BoneTreeIndex 3 */
    append_i32(bytes, 4);  /* BoneTreeIndex 4 */
    if (ddc) {
        append_i32(bytes, 2);
        append_fstring(bytes, "curve_a");
        append_fstring(bytes, "curve_b");
    } else {
        append_i32(bytes, 2);
        append_i32(bytes, 11); /* NameRef index */
        append_i32(bytes, 0);
        append_i32(bytes, 12);
        append_i32(bytes, 2);
    }
    append_i32(bytes, 3); /* NumBytes */
    if (bulk_flag) {
        append_bool(bytes, false); /* bUseBulkDataForLoad */
    }
    bytes.push_back(0x01U);
    bytes.push_back(0x02U);
    bytes.push_back(0x03U);
    append_empty_fstring(bytes); /* BoneCodecDDCHandle */
    append_empty_fstring(bytes); /* CurveCodecPath */
    append_i32(bytes, 2);        /* NumCurveBytes */
    bytes.push_back(0x10U);
    bytes.push_back(0x20U);
    return bytes;
}

std::vector<std::uint8_t> append_ue_header_tail(std::vector<std::uint8_t> bytes) {
    append_i32(bytes, 2); /* CompressedNumberOfKeys */
    bytes.push_back(1U);  /* key format variable */
    bytes.push_back(0U);
    bytes.push_back(1U);
    bytes.push_back(0U);
    append_i32(bytes, 3); /* CompressedByteStream length */
    bytes.push_back(0xDEU);
    bytes.push_back(0xADU);
    bytes.push_back(0xBEU);
    append_i32(bytes, 2); /* track offsets [0, 1] */
    append_i32(bytes, 0);
    append_i32(bytes, 1);
    append_i32(bytes, 0); /* scale offset data empty */
    append_i32(bytes, 2); /* strip size */
    return bytes;
}

void test_compressed_sequence_ddc_roundtrip() {
    std::vector<std::uint8_t> bytes = append_ue_header_tail(build_compressed_sequence(true, false));
    for (const bool swapped : {false, true}) {
        if (swapped) {
            continue;
        }
        AnimCompressedSequenceOptions options;
        options.ddc_curve_names = true;
        options.has_bulk_flag_gate = false;
        const ValueResult<AnimCompressedSequence> decoded =
            decode_anim_compressed_sequence(bytes, options);
        CHECK(decoded.has_value());
        if (!decoded) {
            return;
        }
        CHECK(decoded->compressed_raw_data_size == 64);
        CHECK(decoded->track_map_bone_tree_indices == std::vector<std::int32_t>({3, 4}));
        CHECK(decoded->curve_strings == std::vector<std::string>({"curve_a", "curve_b"}));
        CHECK(decoded->num_bytes == 3);
        CHECK(decoded->inline_bytes == std::vector<std::uint8_t>({1U, 2U, 3U}));
        CHECK(decoded->bone_codec_ddc_handle.empty());
        CHECK(decoded->curve_codec_path.empty());
        CHECK(decoded->curve_bytes == std::vector<std::uint8_t>({0x10U, 0x20U}));
        CHECK(decoded->has_codec_data);
        CHECK(decoded->ue_header.compressed_number_of_keys == 2);
        CHECK(decoded->ue_header.key_encoding_format == AnimKeyFormat::variable_key_lerp);
        CHECK(decoded->ue_header.compressed_byte_stream ==
              std::vector<std::uint8_t>({0xDEU, 0xADU, 0xBEU}));
        CHECK(decoded->ue_header.compressed_track_offsets == std::vector<std::int32_t>({0, 1}));
        CHECK(decoded->consumed == bytes.size());

        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_anim_compressed_sequence(*decoded, options);
        CHECK(encoded.has_value() && *encoded == bytes);
    }
}

void test_compressed_sequence_indexed_names_and_bulk_flag() {
    std::vector<std::uint8_t> bytes = append_ue_header_tail(build_compressed_sequence(false, true));
    AnimCompressedSequenceOptions options;
    options.ddc_curve_names = false;
    options.has_bulk_flag_gate = true;
    const ValueResult<AnimCompressedSequence> decoded =
        decode_anim_compressed_sequence(bytes, options);
    CHECK(decoded.has_value());
    if (!decoded) {
        return;
    }
    CHECK(decoded->has_bulk_flag_gate);
    CHECK(!decoded->uses_bulk_data);
    CHECK(decoded->curve_name_refs.size() == 2U);
    CHECK(decoded->curve_name_refs[0].index == 11 && decoded->curve_name_refs[1].number == 2);
    CHECK(decoded->track_map_offset == 8U);
    CHECK(decoded->track_map_size == 8U);
    CHECK(decoded->byte_stream_offset > 0U);
    CHECK(decoded->byte_stream_size == 3U);
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_anim_compressed_sequence(*decoded, options);
    CHECK(encoded.has_value() && *encoded == bytes);
}

void test_acl_compressed_data_database_variant() {
    AnimAclCompressedData data;
    data.compressed_number_of_keys = 4;
    data.b_compression_failed = false;
    data.sequence_name_hash = 0x12345678U;
    AnimCompressedDataOptions options;
    options.editor_non_filtered = true;
    data.has_compressed_clip = true;
    data.compressed_clip = {9U, 8U, 7U};
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_anim_acl_compressed_data(false, data, true, options);
    CHECK(encoded.has_value());
    if (!encoded) {
        return;
    }
    const ValueResult<AnimAclCompressedData> decoded =
        decode_anim_acl_compressed_data(false, *encoded, true, options);
    CHECK(decoded.has_value());
    if (!decoded) {
        return;
    }
    CHECK(decoded->compressed_number_of_keys == 4);
    CHECK(!decoded->b_compression_failed);
    CHECK(decoded->sequence_name_hash == 0x12345678U);
    CHECK(decoded->has_compressed_clip &&
          decoded->compressed_clip == std::vector<std::uint8_t>({9U, 8U, 7U}));
    CHECK(decoded->consumed == encoded->size());

    /* Runtime (non-editor) variant omits CompressedClip. */
    AnimCompressedDataOptions runtime_options;
    const ValueResult<std::vector<std::uint8_t>> runtime_encoded =
        encode_anim_acl_compressed_data(false, data, true, runtime_options);
    CHECK(runtime_encoded.has_value());
    if (runtime_encoded) {
        CHECK(runtime_encoded->size() + 11U == encoded->size());
    }
}

void test_error_stats_fail_closed_and_truncation() {
    /* Non-empty editor error stats array is rejected as unsupported. */
    std::vector<std::uint8_t> bytes;
    append_i32(bytes, 1);
    append_i32(bytes, 1);
    append_i32(bytes, 777);
    const ValueResult<AnimCompressedDataHeader> decoded =
        decode_anim_compressed_data_header(false, bytes, {true, {}});
    CHECK(!decoded.has_value());
    if (!decoded) {
        CHECK(decoded.error().category == ErrorCategory::unsupported_operation);
    }

    /* Empty editor stats array keeps decoding succeeding. */
    std::vector<std::uint8_t> empty_stats;
    append_i32(empty_stats, 1);
    append_i32(empty_stats, 0);
    empty_stats.push_back(0U);
    empty_stats.push_back(0U);
    empty_stats.push_back(1U);
    empty_stats.push_back(0U);
    append_i32(empty_stats, 0);
    append_i32(empty_stats, 0);
    append_i32(empty_stats, 0);
    append_i32(empty_stats, 2);
    const ValueResult<AnimCompressedDataHeader> ok =
        decode_anim_compressed_data_header(false, empty_stats, {true, {}});
    CHECK(ok.has_value() && ok->error_stats_count == 0U);

    /* Truncated header is malformed. */
    std::vector<std::uint8_t> truncated(bytes.begin(), bytes.begin() + 3);
    const ValueResult<AnimCompressedDataHeader> bad =
        decode_anim_compressed_data_header(false, truncated, {});
    CHECK(!bad.has_value());
    if (!bad) {
        CHECK(bad.error().category == ErrorCategory::malformed_structure);
    }
}

void test_header_offset_bounds() {
    AnimCompressedDataHeader header;
    header.compressed_byte_stream = {1U, 2U};
    header.compressed_track_offsets = {5}; /* out of range */
    const Status status = validate_anim_compressed_data_header_bounds(header);
    CHECK(!status.has_value());
    header.compressed_track_offsets = {-1, 1};
    const Status valid = validate_anim_compressed_data_header_bounds(header);
    CHECK(valid.has_value());
}

void test_rich_curve_roundtrip_and_validation() {
    AnimCompressedRichCurve curve;
    curve.compression_format = 2U; /* RCCF_Linear */
    curve.key_time_format = 0U;
    curve.pre_infinity_extrap = 1U;
    curve.post_infinity_extrap = 1U;
    curve.num_keys_or_constant = 4;
    curve.compressed_keys = {0x11U, 0x22U, 0x33U, 0x44U};
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_anim_compressed_rich_curve(false, curve);
    CHECK(encoded.has_value());
    if (!encoded) {
        return;
    }
    const ValueResult<AnimCompressedRichCurve> decoded =
        decode_anim_compressed_rich_curve(false, *encoded);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->compression_format == 2U && decoded->key_time_format == 0U);
        CHECK(decoded->pre_infinity_extrap == 1U && decoded->post_infinity_extrap == 1U);
        CHECK(decoded->num_keys_or_constant == 4);
        CHECK(decoded->compressed_keys == curve.compressed_keys);
        CHECK(decoded->consumed == encoded->size());
    }
    /* Empty format with key bytes is malformed. */
    curve.compression_format = 0U;
    const ValueResult<std::vector<std::uint8_t>> bad =
        encode_anim_compressed_rich_curve(false, curve);
    CHECK(!bad.has_value());
}

void test_curve_codecs() {
    AnimCurveCodecOptions options;
    options.num_curves = 2;

    AnimCurveCodecStream uniform;
    uniform.kind = AnimCurveCodecKind::uniform_indexable;
    uniform.num_samples = 3;
    uniform.sample_rate = 30.0F;
    uniform.samples = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
    ValueResult<std::vector<std::uint8_t>> bytes = encode_anim_curve_codec_stream(uniform, options);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimCurveCodecStream> decoded =
            decode_anim_curve_codec_stream(AnimCurveCodecKind::uniform_indexable, *bytes, options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->num_samples == 3 && decoded->sample_rate == 30.0F);
            CHECK(decoded->samples.size() == 6U && decoded->samples[5] == 6.0F);
            CHECK(decoded->consumed == bytes->size());
        }
    }

    AnimCurveCodecStream sampled;
    sampled.kind = AnimCurveCodecKind::uniformly_sampled;
    sampled.num_constant_curves = 1;
    sampled.num_samples = 2;
    sampled.sample_rate = 15.0F;
    sampled.constant_bitset = {1U};
    sampled.constant_samples = {7.0F};
    sampled.animated_samples = {8.0F, 9.0F};
    bytes = encode_anim_curve_codec_stream(sampled, options);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimCurveCodecStream> decoded =
            decode_anim_curve_codec_stream(AnimCurveCodecKind::uniformly_sampled, *bytes, options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->num_constant_curves == 1 &&
                  decoded->constant_bitset == std::vector<std::uint32_t>({1U}));
            CHECK(decoded->constant_samples == std::vector<float>({7.0F}));
            CHECK(decoded->animated_samples == std::vector<float>({8.0F, 9.0F}));
        }
    }

    AnimCurveCodecStream rich;
    rich.kind = AnimCurveCodecKind::compressed_rich_curve;
    AnimRichCurveDesc desc;
    desc.compression_format = 2U;
    desc.key_time_format = 1U;
    desc.constant_value_num_keys = 3;
    desc.key_data_offset = 32;
    rich.curve_descs = {desc, desc};
    rich.key_bytes = {0xAAU, 0xBBU};
    bytes = encode_anim_curve_codec_stream(rich, options);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimCurveCodecStream> decoded = decode_anim_curve_codec_stream(
            AnimCurveCodecKind::compressed_rich_curve, *bytes, options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->curve_descs.size() == 2U);
            CHECK(decoded->curve_descs[0].key_data_offset == 32);
            CHECK(decoded->key_bytes == rich.key_bytes);
        }
    }

    AnimCurveCodecStream acl;
    acl.kind = AnimCurveCodecKind::acl_curve;
    acl.acl_blob = {0x01U, 0x02U};
    acl.has_acl_failure_padding = true;
    bytes = encode_anim_curve_codec_stream(acl, options);
    CHECK(bytes.has_value());
    if (bytes) {
        CHECK(bytes->size() == 6U);
        CHECK((*bytes)[2] == 0xCDU && (*bytes)[3] == 0xCDU);
        CHECK((*bytes)[4] == 0xFAU && (*bytes)[5] == 0xFAU);
        const ValueResult<AnimCurveCodecStream> decoded =
            decode_anim_curve_codec_stream(AnimCurveCodecKind::acl_curve, *bytes, options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_acl_failure_padding);
            CHECK(decoded->acl_blob == acl.acl_blob);
        }
    }
}

void test_sequence_tail_branches() {
    /* Legacy framework blob. */
    AnimSequenceCompressedTailOptions legacy_options;
    legacy_options.branch = AnimSequenceBranch::legacy_framework_blob;
    legacy_options.legacy_raw_data_only_flag = true;
    AnimSequenceCompressedTail legacy;
    legacy.legacy_num_bytes = 3;
    legacy.legacy_bytes = {1U, 2U, 3U};
    ValueResult<std::vector<std::uint8_t>> bytes =
        encode_anim_sequence_compressed_tail(legacy, legacy_options);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimSequenceCompressedTail> decoded =
            decode_anim_sequence_compressed_tail(*bytes, legacy_options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->old_framework_legacy_blob);
            CHECK(decoded->legacy_bytes == legacy.legacy_bytes);
            CHECK(decoded->consumed == bytes->size());
        }
    }

    /* Editor single branch writes bSerializeCompressedData false, no payload. */
    AnimSequenceCompressedTailOptions editor_options;
    editor_options.branch = AnimSequenceBranch::editor_single;
    AnimSequenceCompressedTail editor;
    editor.serialize_compressed_data = false;
    bytes = encode_anim_sequence_compressed_tail(editor, editor_options);
    CHECK(bytes.has_value() && bytes->size() == 4U && (*bytes)[0] == 0U);
    if (bytes) {
        const ValueResult<AnimSequenceCompressedTail> decoded =
            decode_anim_sequence_compressed_tail(*bytes, editor_options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_compressed_flag && !decoded->serialize_compressed_data);
            CHECK(decoded->consumed == 4U);
        }
    }

    /* Transacting branch never writes compressed payload even when flag true. */
    AnimSequenceCompressedTailOptions transacting_options;
    transacting_options.branch = AnimSequenceBranch::transacting;
    editor.serialize_compressed_data = true;
    bytes = encode_anim_sequence_compressed_tail(editor, transacting_options);
    CHECK(bytes.has_value() && bytes->size() == 4U && (*bytes)[0] == 0U);

    /* Platform map branch with one entry and trailing current-platform hash. */
    AnimSequenceCompressedTailOptions map_options;
    map_options.branch = AnimSequenceBranch::platform_map;
    map_options.ddc_curve_names = true;
    AnimSequenceCompressedTail mapped;
    mapped.serialize_compressed_data = true;
    mapped.platform_map.platform_count = 1U;
    AnimPlatformCompressedEntry entry;
    entry.platform_hash.fill(0x5AU);
    AnimCompressedSequenceOptions entry_options;
    entry_options.ddc_curve_names = true;
    entry.sequence = *decode_anim_compressed_sequence(
        append_ue_header_tail(build_compressed_sequence(true, false)), entry_options);
    mapped.platform_map.entries.push_back(entry);
    mapped.platform_map.current_platform_hash.fill(0x77U);
    bytes = encode_anim_sequence_compressed_tail(mapped, map_options);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimSequenceCompressedTail> decoded =
            decode_anim_sequence_compressed_tail(*bytes, map_options);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->platform_map.platform_count == 1U);
            CHECK(decoded->platform_map.entries.size() == 1U);
            CHECK(decoded->platform_map.entries[0].platform_hash == entry.platform_hash);
            CHECK(decoded->platform_map.current_platform_hash ==
                  mapped.platform_map.current_platform_hash);
            const ValueResult<std::vector<std::uint8_t>> reencoded =
                encode_anim_sequence_compressed_tail(*decoded, map_options);
            CHECK(reencoded.has_value() && *reencoded == *bytes);
        }
    }
}

void test_ddc_debug_tail() {
    AnimDdcDebugTail tail;
    tail.owner_name.index = 4;
    tail.owner_name.number = 1;
    tail.machine_name = "host";
    tail.build_time = "20260101000000";
    tail.exe_name = "Editor";
    tail.cmd_line = "-run";
    tail.has_track_array_count = true;
    tail.track_count = 1U;
    tail.opaque_tracks = {0xAAU, 0xBBU, 0xCCU};
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_anim_ddc_debug_tail(false, tail);
    CHECK(encoded.has_value());
    if (!encoded) {
        return;
    }
    const ValueResult<AnimDdcDebugTail> decoded = decode_anim_ddc_debug_tail(false, *encoded);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->owner_name.index == 4 && decoded->owner_name.number == 1);
        CHECK(decoded->machine_name == "host" && decoded->build_time == "20260101000000");
        CHECK(decoded->exe_name == "Editor" && decoded->cmd_line == "-run");
        CHECK(decoded->track_count == 1U && decoded->opaque_tracks == tail.opaque_tracks);
        CHECK(decoded->consumed == encoded->size());
    }
}

void test_streamable_and_instance_flags() {
    AnimStreamableTail cooked;
    cooked.b_cooked = true;
    cooked.opaque_cooked_data = {0x01U, 0x02U, 0x03U};
    ValueResult<std::vector<std::uint8_t>> bytes = encode_anim_streamable_tail(false, cooked);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<AnimStreamableTail> decoded = decode_anim_streamable_tail(false, *bytes);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->b_cooked && decoded->opaque_cooked_data == cooked.opaque_cooked_data);
        }
    }
    AnimStreamableTail uncooked;
    bytes = encode_anim_streamable_tail(false, uncooked);
    CHECK(bytes.has_value() && bytes->size() == 4U);
    if (bytes) {
        const ValueResult<AnimStreamableTail> decoded = decode_anim_streamable_tail(false, *bytes);
        CHECK(decoded.has_value() && !decoded->b_cooked);
    }

    const std::vector<std::uint8_t> flag_byte = {0xADU};
    const ValueResult<AnimInstanceRemoteFlags> flags =
        decode_anim_instance_remote_flags(false, flag_byte);
    CHECK(flags.has_value());
    if (flags) {
        CHECK(flags->update_animation_enabled && !flags->uninitialized);
        CHECK(flags->dispatched_anim_graph_notifies && flags->dispatched_montage_notifies);
        CHECK(flags->unknown_bits == 0xA0U);
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_anim_instance_remote_flags(*flags);
        CHECK(encoded.has_value() && *encoded == flag_byte);
    }
}

void test_runtime_block_descriptor() {
    const std::vector<std::uint8_t> bytes = {1U, 2U, 3U};
    const ValueResult<AnimRuntimeBlockInfo> info = describe_anim_runtime_provider_block(
        AnimRuntimeBlockKind::sequence_transform_instance_layers, bytes);
    CHECK(info.has_value());
    if (info) {
        CHECK(info->blocking == AnimRuntimeBlockKind::sequence_transform_instance_layers);
        CHECK(info->has_opaque_payload && info->opaque_size == 3U);
    }
    AnimRuntimeGateOptions transacting;
    transacting.transacting = true;
    const ValueResult<AnimRuntimeBlockInfo> empty = describe_anim_runtime_provider_block(
        AnimRuntimeBlockKind::runtime_transform_tracks, bytes, transacting);
    CHECK(empty.has_value() && !empty->has_opaque_payload && empty->opaque_size == 0U);
}

} // namespace

int main() {
    test_ue_compressed_header_known_vector();
    test_ue_header_roundtrip_selected_formats();
    test_compressed_sequence_ddc_roundtrip();
    test_compressed_sequence_indexed_names_and_bulk_flag();
    test_acl_compressed_data_database_variant();
    test_error_stats_fail_closed_and_truncation();
    test_header_offset_bounds();
    test_rich_curve_roundtrip_and_validation();
    test_curve_codecs();
    test_sequence_tail_branches();
    test_ddc_debug_tail();
    test_streamable_and_instance_flags();
    test_runtime_block_descriptor();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.animation_native_conformance\n";
        return 0;
    }
    return 1;
}

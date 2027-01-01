// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_native.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static void put_i32(uint8_t* out, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    for (unsigned index = 0U; index < 4U; ++index) {
        out[index] = (uint8_t)((raw >> (index * 8U)) & 0xFFU);
    }
}

static void test_compressed_data_header_decode(void) {
    uint8_t bytes[64] = {0};
    size_t offset = 0U;
    put_i32(bytes + offset, 3);
    offset += 4U;
    bytes[offset++] = 2U; /* AKF_PerTrackCompression */
    bytes[offset++] = 0U;
    bytes[offset++] = 1U;
    bytes[offset++] = 0U;
    put_i32(bytes + offset, 2U);
    offset += 4U;
    bytes[offset++] = 0xAAU;
    bytes[offset++] = 0xBBU;
    put_i32(bytes + offset, 2U);
    offset += 4U;
    put_i32(bytes + offset, 0U);
    offset += 4U;
    put_i32(bytes + offset, 1U);
    offset += 4U;
    put_i32(bytes + offset, 0U);
    offset += 4U;
    put_i32(bytes + offset, 2U);
    offset += 4U;

    uasset_anim_compressed_data_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_anim_native_compressed_data_decode(0U, bytes, offset, 0U, &info, &consumed,
                                                    NULL) == UASSET_OK);
    CHECK(consumed == offset && info.compressed_number_of_keys == 3);
    CHECK(info.key_encoding_format == UASSET_ANIM_KEY_FORMAT_PER_TRACK_COMPRESSION);
    CHECK(info.rotation_format == UASSET_ANIM_COMPRESSION_FORMAT_FLOAT96_NO_W);
    CHECK(info.byte_stream_size == 2U && info.track_offset_count == 2U);
    CHECK(info.scale_offset_count == 0U && info.scale_strip_size == 2);

    /* Truncated input is malformed. */
    CHECK(uasset_anim_native_compressed_data_decode(0U, bytes, 6U, 0U, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    /* Editor error-stats array with a nonzero count fails closed. */
    uint8_t stats[8] = {0};
    put_i32(stats, 1);
    put_i32(stats + 4, 1);
    CHECK(uasset_anim_native_compressed_data_decode(0U, stats, sizeof(stats), 1U, &info, &consumed,
                                                    NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
}

static void test_acl_compressed_data(void) {
    uasset_anim_acl_compressed_data_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = (uint32_t)sizeof(info);
    info.compressed_number_of_keys = 4;
    info.sequence_name_hash = 0x12345678U;
    const uint8_t clip[3] = {9U, 8U, 7U};
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_anim_native_acl_compressed_data_encode(0U, &info, 1U, 1U, clip, sizeof(clip), &out,
                                                        &out_size, NULL) == UASSET_OK);
    CHECK(out != NULL && out_size == 23U);
    if (out != NULL) {
        uasset_anim_acl_compressed_data_info decoded;
        memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(uasset_anim_native_acl_compressed_data_decode(0U, out, out_size, 1U, 1U, &decoded,
                                                            &consumed, NULL) == UASSET_OK);
        CHECK(decoded.compressed_number_of_keys == 4 && decoded.sequence_name_hash == 0x12345678U);
        CHECK(decoded.has_compressed_clip == 1U && decoded.compressed_clip_size == 3U);
        CHECK(consumed == out_size);
        uasset_buffer_release(out);
    }
}

static void test_rich_curve_encode_decode(void) {
    uasset_anim_rich_curve_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = (uint32_t)sizeof(info);
    info.compression_format = 2U;
    info.key_time_format = 0U;
    info.pre_infinity_extrap = 1U;
    info.post_infinity_extrap = 1U;
    info.num_keys_or_constant = 2;
    const uint8_t keys[4] = {1U, 2U, 3U, 4U};
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_anim_native_rich_curve_encode(0U, &info, keys, sizeof(keys), &out, &out_size,
                                               NULL) == UASSET_OK);
    CHECK(out != NULL && out_size == 16U);
    if (out != NULL) {
        uasset_anim_rich_curve_info decoded;
        memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(uasset_anim_native_rich_curve_decode(0U, out, out_size, &decoded, &consumed, NULL) ==
              UASSET_OK);
        CHECK(decoded.compression_format == 2U && decoded.num_keys_or_constant == 2);
        CHECK(decoded.num_bytes == 4U && consumed == out_size);
        uasset_buffer_release(out);
    }
}

static void test_compressed_sequence_decode(void) {
    uint8_t bytes[64] = {0};
    size_t offset = 0U;
    put_i32(bytes + offset, 64);
    offset += 4U;
    put_i32(bytes + offset, 0);
    offset += 4U; /* empty track map */
    put_i32(bytes + offset, 0);
    offset += 4U; /* empty curve names */
    put_i32(bytes + offset, 2);
    offset += 4U; /* NumBytes */
    bytes[offset++] = 0x01U;
    bytes[offset++] = 0x02U;
    put_i32(bytes + offset, 0);
    offset += 4U; /* empty BoneCodecDDCHandle */
    put_i32(bytes + offset, 0);
    offset += 4U; /* empty CurveCodecPath */
    put_i32(bytes + offset, 0);
    offset += 4U; /* NumCurveBytes */

    uasset_anim_compressed_sequence_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_anim_native_sequence_decode(0U, bytes, offset, 1U, 0U, 0U, UASSET_ANIM_CODEC_NONE,
                                             &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == offset && info.compressed_raw_data_size == 64 && info.num_bytes == 2);
    CHECK(info.byte_stream_offset > 0U && info.byte_stream_size == 2U);
    CHECK(info.curve_bytes_size == 0U && info.has_codec_data == 0U);

    /* Decode before codec with UE codec fails on missing header. */
    CHECK(uasset_anim_native_sequence_decode(0U, bytes, offset, 1U, 0U, 0U,
                                             UASSET_ANIM_CODEC_UE_COMPRESSED, &info, &consumed,
                                             NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_sequence_tail_encode(void) {
    const uint8_t payload[2] = {0xAAU, 0xBBU};
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_anim_native_sequence_tail_encode(0U, UASSET_ANIM_SEQUENCE_BRANCH_EDITOR_SINGLE, 0U,
                                                  1U, payload, sizeof(payload), &out, &out_size,
                                                  NULL) == UASSET_OK);
    CHECK(out != NULL && out_size == 6U);
    if (out != NULL) {
        CHECK(out[0] == 1U && out[4] == 0xAAU && out[5] == 0xBBU);
        uasset_buffer_release(out);
    }
    /* Transacting branch writes a false flag only. */
    out = NULL;
    out_size = 0U;
    CHECK(uasset_anim_native_sequence_tail_encode(0U, UASSET_ANIM_SEQUENCE_BRANCH_TRANSACTING, 0U,
                                                  1U, payload, sizeof(payload), &out, &out_size,
                                                  NULL) == UASSET_OK);
    CHECK(out != NULL && out_size == 4U && out[0] == 0U);
    if (out != NULL) {
        uasset_buffer_release(out);
    }
}

static void test_instance_flags_and_streamable(void) {
    uint8_t byte = 0U;
    CHECK(uasset_anim_native_instance_flags_encode(1U, 0U, 1U, 0U, 0xA0U, &byte, NULL) ==
          UASSET_OK);
    CHECK(byte == 0xA5U);
    uint8_t update = 0U, uninit = 0U, anim = 0U, montage = 0U, unknown = 0U;
    CHECK(uasset_anim_native_instance_flags_decode(&byte, 1U, &update, &uninit, &anim, &montage,
                                                   &unknown, NULL) == UASSET_OK);
    CHECK(update == 1U && uninit == 0U && anim == 1U && montage == 0U && unknown == 0xA0U);

    const uint8_t cooked[6] = {1U, 0U, 0U, 0U, 0xDEU, 0xADU};
    uint8_t is_cooked = 0U;
    uint64_t opaque_offset = 0U;
    uint64_t opaque_size = 0U;
    CHECK(uasset_anim_native_streamable_decode(0U, cooked, sizeof(cooked), &is_cooked,
                                               &opaque_offset, &opaque_size, NULL) == UASSET_OK);
    CHECK(is_cooked == 1U && opaque_offset == 4U && opaque_size == 2U);
}

int main(void) {
    test_compressed_data_header_decode();
    test_acl_compressed_data();
    test_rich_curve_encode_decode();
    test_compressed_sequence_decode();
    test_sequence_tail_encode();
    test_instance_flags_and_streamable();
    if (g_failures == 0) {
        printf("[PASS] integration.c.assets.animation_native_conformance\n");
        return 0;
    }
    return 1;
}

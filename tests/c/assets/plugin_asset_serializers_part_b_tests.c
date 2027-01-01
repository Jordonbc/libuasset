// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_asset_part_b.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void le32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        out[i] = (uint8_t)(value >> (8U * i));
    }
}

static void test_classification(void) {
    uasset_plugin_part_b_class_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/ControlRig.RigHierarchy", &info, NULL) ==
          UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info) && info.section == 29U &&
          info.kind == UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE && info.has_opaque_block == 1U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/RigVM.RigVMLink", &info, NULL) == UASSET_OK);
    CHECK(info.section == 23U && info.codec == UASSET_PLUGIN_PART_B_CODEC_RIGVM_LINK &&
          info.has_executable_codec == 1U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/PoseSearch.PoseSearchDatabase", &info, NULL) ==
          UASSET_OK);
    CHECK(info.section == 36U && info.kind == UASSET_PLUGIN_PART_B_KIND_STRUCTURED_ARCHIVE &&
          (info.capabilities & UASSET_PLUGIN_PART_B_CAP_COOK_PAYLOAD) != 0U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/Unknown.Unknown", &info, NULL) == UASSET_OK);
    CHECK(info.section == 0U && info.kind == UASSET_PLUGIN_PART_B_KIND_UNKNOWN);
    CHECK(uasset_plugin_part_b_classify(NULL, &info, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_link_roundtrip(void) {
    uint8_t wire[32];
    size_t pos = 0U;
    le32(wire + pos, 4U);
    pos += 4U;
    memcpy(wire + pos, "abc\0", 4U);
    pos += 4U;
    le32(wire + pos, 0U);
    pos += 4U;

    uasset_plugin_part_b_rigvm_link link;
    memset(&link, 0, sizeof(link));
    CHECK(uasset_plugin_part_b_rigvm_link_decode(0U, wire, pos, &link, NULL) == UASSET_OK);
    CHECK(link.consumed == pos && link.source_pin_path.length == 3U &&
          memcmp(link.source_pin_path.data, "abc", 3U) == 0 && link.target_pin_path.length == 0U);

    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_rigvm_link_encode(0U, &link, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    CHECK(encoded_size == pos && memcmp(encoded, wire, pos) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_rigvm_link_release(&link);
    uasset_plugin_part_b_rigvm_link_release(&link);

    size_t consumed = 0U;
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVMLink", 0U, 0U, wire, pos, &consumed,
                                        NULL) == UASSET_OK);
    CHECK(consumed == pos);
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVMLink", 0U, 0U, wire, 6U, &consumed,
                                        NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVM", 0U, 0U, wire, pos, &consumed,
                                        NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
}

static void test_control_rig_helpers(void) {
    uint8_t limit_bytes[8] = {1U, 0U, 0U, 0U, 1U, 0U, 0U, 0U};
    uasset_plugin_part_b_control_limit_enabled limit;
    memset(&limit, 0, sizeof(limit));
    CHECK(uasset_plugin_part_b_control_rig_limit_enabled_decode(
              0U, limit_bytes, sizeof(limit_bytes), &limit, NULL) == UASSET_OK);
    CHECK(limit.minimum == 1U && limit.maximum == 1U && limit.consumed == 8U);

    uasset_plugin_part_b_control_rig_hierarchy_settings settings;
    memset(&settings, 0, sizeof(settings));
    settings.struct_size = (uint32_t)sizeof(settings);
    settings.control_rig_version = 7;
    settings.use_compressed_archive = 1U;
    settings.serialization_phase = 1;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_control_rig_hierarchy_settings_encode(
              0U, &settings, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == 36U);
    uasset_plugin_part_b_control_rig_hierarchy_settings decoded;
    memset(&decoded, 0, sizeof(decoded));
    CHECK(uasset_plugin_part_b_control_rig_hierarchy_settings_decode(0U, encoded, encoded_size,
                                                                     &decoded, NULL) == UASSET_OK);
    CHECK(decoded.control_rig_version == 7 && decoded.use_compressed_archive == 1U &&
          decoded.serialization_phase == 1);
    uasset_buffer_release(encoded);

    uint8_t metadata[16];
    le32(metadata, 3U);
    le32(metadata + 4U, 4U); /* NameRef number */
    le32(metadata + 8U, 9U); /* type */
    le32(metadata + 12U, 0U);
    uasset_plugin_part_b_control_rig_metadata_header header;
    memset(&header, 0, sizeof(header));
    CHECK(uasset_plugin_part_b_control_rig_metadata_header_decode(0U, metadata, sizeof(metadata),
                                                                  &header, NULL) == UASSET_OK);
    CHECK(header.name.index == 3 && header.name.number == 4 && header.type == 9 &&
          header.opaque_offset == 12U && header.opaque_size == 4U);
}

static void test_geometry_and_groom(void) {
    uint8_t wire[44];
    le32(wire, 0U);      /* matrix sample count */
    le32(wire + 4U, 1U); /* time count */
    le32(wire + 8U, 0x3F800000U);
    le32(wire + 12U, 2U); /* materials */
    uasset_plugin_part_b_geometry_track track;
    memset(&track, 0, sizeof(track));
    CHECK(uasset_plugin_part_b_geometry_track_decode(0U, wire, 16U, &track, NULL) == UASSET_OK);
    CHECK(track.matrix_sample_count == 0U && track.matrix_sample_time_count == 1U &&
          track.material_count == 2U && track.consumed == 16U &&
          track.matrix_sample_times[0] == 1.0F);
    uasset_plugin_part_b_geometry_track_release(&track);

    /* Groom cache chunk with minimal bulk record: flags 0x400, count 1, size 4, offset 8. */
    uint8_t groom[40];
    le32(groom, 1U);
    le32(groom + 4U, 4U);
    le32(groom + 8U, 2U);
    le32(groom + 12U, 0x400U);
    le32(groom + 16U, 1U);
    le32(groom + 20U, 4U);
    memset(groom + 24U, 0, 8U);
    groom[24U] = 8U;
    uasset_plugin_part_b_groom_cache cache;
    memset(&cache, 0, sizeof(cache));
    CHECK(uasset_plugin_part_b_groom_cache_decode(0U, groom, 32U, &cache, NULL) == UASSET_OK);
    CHECK(cache.chunk_count == 1U && cache.chunks[0].data_size == 4 &&
          cache.chunks[0].frame_index == 2 && cache.chunks[0].bulk.offset == 8 &&
          cache.consumed == 32U);
    uasset_plugin_part_b_groom_cache_release(&cache);
}

int main(void) {
    test_classification();
    test_link_roundtrip();
    test_control_rig_helpers();
    test_geometry_and_groom();
    return GFailures == 0 ? 0 : 1;
}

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

static void test_control_rig_nested(void) {
    uint8_t info_wire[32];
    for (uint32_t i = 0U; i < 8U; ++i) {
        le32(info_wire + i * 4U, i + 1U);
    }
    uasset_plugin_part_b_hierarchy_elements_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_hierarchy_elements_info_decode(0U, info_wire, sizeof(info_wire),
                                                              &info, NULL) == UASSET_OK);
    CHECK(info.counts[6] == 7U && info.num_components == 8U && info.consumed == 32U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_hierarchy_elements_info_encode(0U, &info, &encoded, &encoded_size,
                                                              NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(info_wire) && memcmp(encoded, info_wire, sizeof(info_wire)) == 0);
    uasset_buffer_release(encoded);

    uint8_t euler[56];
    le32(euler, 3U);
    le32(euler + 4U, 0U);
    memset(euler + 8U, 0, 48U);
    uasset_plugin_part_b_preferred_euler_angles angles;
    memset(&angles, 0, sizeof(angles));
    CHECK(uasset_plugin_part_b_preferred_euler_angles_decode(0U, 1U, euler, sizeof(euler), &angles,
                                                             NULL) == UASSET_OK);
    CHECK(angles.rotation_order.index == 3 && angles.consumed == sizeof(euler));

    uint8_t metadata[4];
    le32(metadata, 0x3F800000U);
    uasset_plugin_part_b_rig_metadata_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_decode(
              0U, UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT, 0U, metadata, sizeof(metadata), &value,
              NULL) == UASSET_OK);
    CHECK(value.float32_value == 1.0F && value.consumed == 4U);

    /* LWC-gated FVector: 12 bytes pre-LWC, 24 bytes current. */
    uint8_t vector32[12] = {0};
    le32(vector32, 0x3F800000U);
    memset(&value, 0, sizeof(value));
    CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_decode(
              0U, UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR, 0U, vector32, sizeof(vector32), &value,
              NULL) == UASSET_OK);
    CHECK(value.vector[0] == 1.0 && value.consumed == 12U);
    uint8_t vector64[24] = {0};
    vector64[6] = 0xF0U;
    vector64[7] = 0x3FU; /* 1.0 as IEEE double 0x3FF0000000000000 */
    memset(&value, 0, sizeof(value));
    CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_decode(
              0U, UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR, 1U, vector64, sizeof(vector64), &value,
              NULL) == UASSET_OK);
    CHECK(value.vector[0] == 1.0 && value.consumed == 24U);

    uint8_t array_wire[12];
    le32(array_wire, 2U);
    le32(array_wire + 4U, 0x3F800000U);
    le32(array_wire + 8U, 0x40000000U);
    uasset_plugin_part_b_rig_metadata_array array;
    memset(&array, 0, sizeof(array));
    CHECK(uasset_plugin_part_b_control_rig_metadata_array_decode(
              0U, UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT_ARRAY, 1U, array_wire, sizeof(array_wire),
              &array, NULL) == UASSET_OK);
    CHECK(array.count == 2U && array.elements[1].float32_value == 2.0F &&
          array.consumed == sizeof(array_wire));
    uasset_plugin_part_b_control_rig_metadata_array_release(&array);
}

static void test_script_and_mutable(void) {
    uint8_t script_wire[20];
    le32(script_wire, 1U);      /* one field path */
    le32(script_wire + 4U, 1U); /* one segment */
    le32(script_wire + 8U, 6U);
    le32(script_wire + 12U, 0U);
    le32(script_wire + 16U, -3); /* owner */
    uasset_plugin_part_b_script_properties props;
    memset(&props, 0, sizeof(props));
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 1U, script_wire, sizeof(script_wire),
                                                        &props, NULL) == UASSET_OK);
    CHECK(props.count == 1U && props.entries[0].segments[0].index == 6 &&
          props.entries[0].owner_index == -3 && props.consumed == sizeof(script_wire));
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_script_properties_encode(0U, 1U, &props, &encoded, &encoded_size,
                                                        NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(script_wire) &&
          memcmp(encoded, script_wire, sizeof(script_wire)) == 0);
    uasset_buffer_release(encoded);
    /* Gate off consumes the owner-less entry and reports the trailing owner unconsumed. */
    uasset_plugin_part_b_script_properties_release(&props);
    memset(&props, 0, sizeof(props));
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 0U, script_wire, sizeof(script_wire),
                                                        &props, NULL) == UASSET_OK);
    CHECK(props.count == 1U && props.entries[0].has_owner == 0U && props.consumed == 16U);
    uasset_plugin_part_b_script_properties_release(&props);

    uint8_t no_owner[16] = {0};
    le32(no_owner, 1U);
    le32(no_owner + 4U, 1U);
    le32(no_owner + 8U, 6U);
    le32(no_owner + 12U, 0U);
    memset(&props, 0, sizeof(props));
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 0U, no_owner, sizeof(no_owner), &props,
                                                        NULL) == UASSET_OK);
    CHECK(props.count == 1U && props.entries[0].has_owner == 0U &&
          props.consumed == sizeof(no_owner));
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 1U, no_owner, sizeof(no_owner), &props,
                                                        NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_plugin_part_b_script_properties_release(&props);

    uint8_t block_wire[16] = {0};
    le32(block_wire, 12U);
    block_wire[4U] = 5U;
    block_wire[8U] = 0x40U;
    uasset_plugin_part_b_mutable_block block;
    memset(&block, 0, sizeof(block));
    CHECK(uasset_plugin_part_b_mutable_streamable_block_decode(0U, block_wire, sizeof(block_wire),
                                                               &block, NULL) == UASSET_OK);
    CHECK(block.file_id == 12U && block.flags == 5U && block.offset == 64U);
}

static void test_pose_and_framing(void) {
    uint8_t pose_wire[64];
    size_t pos = 0U;
    le32(pose_wire + pos, 0U); /* Values */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* MaxKey */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* MaxValue */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* DeltaKeyValue */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* DataValues count */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* PoseMetadata count */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* bAnyBlockTransition */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* Assets count */
    pos += 4U;
    le32(pose_wire + pos, 0U); /* EventData count */
    pos += 4U;
    le32(pose_wire + pos, 0x3F000000U); /* MinCostAddend 0.5 */
    pos += 4U;

    uasset_plugin_part_b_pose_search_index_base index;
    memset(&index, 0, sizeof(index));
    CHECK(uasset_plugin_part_b_pose_search_index_base_decode(0U, 0U, pose_wire, pos, &index,
                                                             NULL) == UASSET_OK);
    CHECK(index.min_cost_addend == 0.5F && index.consumed == pos);
    uasset_plugin_part_b_pose_search_index_base_release(&index);

    uint8_t usd[4];
    le32(usd, 2U);
    uasset_plugin_part_b_usd_cache_version version;
    memset(&version, 0, sizeof(version));
    CHECK(uasset_plugin_part_b_usd_cache_version_decode(0U, usd, sizeof(usd), &version, NULL) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    le32(usd, 1U);
    CHECK(uasset_plugin_part_b_usd_cache_version_decode(0U, usd, sizeof(usd), &version, NULL) ==
          UASSET_OK);
    CHECK(version.version == 1 && version.consumed == 4U);

    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_usd_cache_version_encode(0U, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    CHECK(encoded_size == 4U && memcmp(encoded, usd, 4U) == 0);
    uasset_buffer_release(encoded);
}

int main(void) {
    test_control_rig_nested();
    test_script_and_mutable();
    test_pose_and_framing();
    return GFailures == 0 ? 0 : 1;
}

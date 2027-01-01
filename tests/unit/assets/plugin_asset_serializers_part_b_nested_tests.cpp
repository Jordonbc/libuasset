// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_asset_part_b.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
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

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void putf(std::vector<std::uint8_t>& out, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(out, bits);
}

[[maybe_unused]] void putd(std::vector<std::uint8_t>& out, double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put64(out, bits);
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void test_full_transform(void) {
    uasset_plugin_part_b_compact_transform transform;
    std::memset(&transform, 0, sizeof(transform));
    transform.struct_size = static_cast<std::uint32_t>(sizeof(transform));
    transform.state = 12U;
    transform.full_transform = 1U;
    transform.full_rotation[3] = 1.0;
    transform.full_translation[0] = 2.5;
    transform.full_translation[1] = 3.0;
    transform.full_scale[0] = 4.0;
    transform.full_scale[1] = 4.0;
    transform.full_scale[2] = 4.0;

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_encode_ex(
              0U, 0U, 1U, &transform, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 81U && encoded[0] == 12U);
    uasset_plugin_part_b_compact_transform decoded;
    std::memset(&decoded, 0, sizeof(decoded));
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
              0U, 1U, 0U, 1U, encoded, encoded_size, &decoded, nullptr) == UASSET_OK);
    CHECK(decoded.full_transform == 1U && decoded.full_rotation[3] == 1.0 &&
          decoded.full_translation[0] == 2.5 && decoded.full_scale[2] == 4.0 &&
          decoded.consumed == 81U);
    // Legacy full transform reads no state byte.
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
              0U, 1U, 1U, 1U, encoded + 1U, encoded_size - 1U, &decoded, nullptr) == UASSET_OK);
    CHECK(decoded.consumed == 80U && decoded.full_translation[0] == 2.5);
    uasset_buffer_release(encoded);

    // Pre-LWC float width is 1 + 16 + 12 + 12 = 41 bytes.
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_encode_ex(
              0U, 1U, 0U, &transform, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 41U && encoded[0] == 12U);
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
              0U, 1U, 0U, 0U, encoded, encoded_size, &decoded, nullptr) == UASSET_OK);
    CHECK(decoded.full_translation[0] == 2.5 && decoded.consumed == 41U);
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
              0U, 1U, 0U, 1U, encoded, encoded_size, &decoded, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_buffer_release(encoded);
}

void test_hierarchy_elements_and_euler(void) {
    std::vector<std::uint8_t> wire;
    for (std::uint32_t i = 1U; i <= 8U; ++i) {
        put32(wire, i);
    }
    uasset_plugin_part_b_hierarchy_elements_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_hierarchy_elements_info_decode(0U, wire.data(), wire.size(), &info,
                                                              nullptr) == UASSET_OK);
    CHECK(info.counts[0] == 1U && info.counts[6] == 7U && info.num_components == 8U &&
          info.consumed == 32U);
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_hierarchy_elements_info_encode(0U, &info, &encoded, &encoded_size,
                                                              nullptr) == UASSET_OK);
    CHECK(encoded_size == 32U && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    CHECK(uasset_plugin_part_b_hierarchy_elements_info_decode(
              0U, wire.data(), 31U, &info, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_plugin_part_b_preferred_euler_angles angles;
    std::memset(&angles, 0, sizeof(angles));
    angles.struct_size = static_cast<std::uint32_t>(sizeof(angles));
    angles.rotation_order = {5, 1};
    angles.current[0] = 1.5;
    angles.initial[2] = -3.0;
    for (unsigned double_precision = 0U; double_precision <= 1U; ++double_precision) {
        CHECK(uasset_plugin_part_b_preferred_euler_angles_encode(
                  0U, double_precision, &angles, &encoded, &encoded_size, nullptr) == UASSET_OK);
        CHECK(encoded_size == (double_precision ? 8U + 48U : 8U + 24U));
        uasset_plugin_part_b_preferred_euler_angles decoded;
        std::memset(&decoded, 0, sizeof(decoded));
        CHECK(uasset_plugin_part_b_preferred_euler_angles_decode(
                  0U, double_precision, encoded, encoded_size, &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.rotation_order.index == 5 && decoded.rotation_order.number == 1 &&
              decoded.current[0] == 1.5 && decoded.initial[2] == -3.0 &&
              decoded.consumed == encoded_size);
        uasset_buffer_release(encoded);
    }
}

void test_metadata_values(void) {
    const uasset_plugin_part_b_rig_metadata_type types[] = {
        UASSET_PLUGIN_PART_B_RIG_METADATA_BOOL,         UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT,
        UASSET_PLUGIN_PART_B_RIG_METADATA_INT32,        UASSET_PLUGIN_PART_B_RIG_METADATA_NAME,
        UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR,       UASSET_PLUGIN_PART_B_RIG_METADATA_ROTATOR,
        UASSET_PLUGIN_PART_B_RIG_METADATA_QUAT,         UASSET_PLUGIN_PART_B_RIG_METADATA_TRANSFORM,
        UASSET_PLUGIN_PART_B_RIG_METADATA_LINEAR_COLOR,
    };
    for (const auto type : types) {
        uasset_plugin_part_b_rig_metadata_value value;
        std::memset(&value, 0, sizeof(value));
        value.struct_size = static_cast<std::uint32_t>(sizeof(value));
        value.boolean = 1U;
        value.float32_value = 2.5F;
        value.int32_value = -7;
        value.name = {4, 2};
        value.vector[0] = 3.25;
        value.rotator[1] = 90.0;
        value.quat[3] = 1.0;
        value.transform[0] = 1.0;
        value.transform[4] = 5.5;
        value.linear_color[2] = 0.75F;

        std::uint8_t* encoded = nullptr;
        std::size_t encoded_size = 0U;
        CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_encode(
                  0U, type, 1U, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
        uasset_plugin_part_b_rig_metadata_value decoded;
        std::memset(&decoded, 0, sizeof(decoded));
        CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_decode(
                  0U, type, 1U, encoded, encoded_size, &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.consumed == encoded_size);
        if (type == UASSET_PLUGIN_PART_B_RIG_METADATA_BOOL) {
            CHECK(encoded_size == 4U && decoded.boolean == 1U);
        }
        if (type == UASSET_PLUGIN_PART_B_RIG_METADATA_TRANSFORM) {
            CHECK(encoded_size == 80U && decoded.transform[0] == 1.0 &&
                  decoded.transform[4] == 5.5);
        }
        uasset_buffer_release(encoded);

        const auto array_type = static_cast<uasset_plugin_part_b_rig_metadata_type>(type + 1U);
        uasset_plugin_part_b_rig_metadata_value values[2] = {value, value};
        uasset_plugin_part_b_rig_metadata_array array;
        std::memset(&array, 0, sizeof(array));
        array.struct_size = static_cast<std::uint32_t>(sizeof(array));
        array.count = 2U;
        array.elements = values;
        CHECK(uasset_plugin_part_b_control_rig_metadata_array_encode(
                  0U, array_type, 1U, &array, &encoded, &encoded_size, nullptr) == UASSET_OK);
        uasset_plugin_part_b_rig_metadata_array decoded_array;
        std::memset(&decoded_array, 0, sizeof(decoded_array));
        CHECK(uasset_plugin_part_b_control_rig_metadata_array_decode(
                  0U, array_type, 1U, encoded, encoded_size, &decoded_array, nullptr) == UASSET_OK);
        CHECK(decoded_array.count == 2U && decoded_array.consumed == encoded_size);
        switch (type) {
        case UASSET_PLUGIN_PART_B_RIG_METADATA_BOOL:
            CHECK(decoded_array.elements[1].boolean == 1U);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT:
            CHECK(decoded_array.elements[1].float32_value == 2.5F);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_INT32:
            CHECK(decoded_array.elements[1].int32_value == -7);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_NAME:
            CHECK(decoded_array.elements[1].name.index == 4 &&
                  decoded_array.elements[1].name.number == 2);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR:
            CHECK(decoded_array.elements[1].vector[0] == 3.25);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_ROTATOR:
            CHECK(decoded_array.elements[1].rotator[1] == 90.0);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_QUAT:
            CHECK(decoded_array.elements[1].quat[3] == 1.0);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_TRANSFORM:
            CHECK(decoded_array.elements[1].transform[0] == 1.0 &&
                  decoded_array.elements[1].transform[4] == 5.5);
            break;
        case UASSET_PLUGIN_PART_B_RIG_METADATA_LINEAR_COLOR:
            CHECK(decoded_array.elements[1].linear_color[2] == 0.75F);
            break;
        default:
            CHECK(false);
            break;
        }
        uasset_plugin_part_b_control_rig_metadata_array_release(&decoded_array);
        uasset_buffer_release(encoded);
    }
    uasset_plugin_part_b_rig_metadata_value value;
    std::memset(&value, 0, sizeof(value));
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_encode(
              0U, UASSET_PLUGIN_PART_B_RIG_METADATA_ELEMENT_KEY, 1U, &value, &encoded,
              &encoded_size, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_plugin_part_b_control_rig_metadata_scalar_decode(
              0U, 1U, 1U, nullptr, 0U, &value, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_script_properties(void) {
    std::vector<std::uint8_t> wire;
    put32(wire, 2U); // array count
    put32(wire, 2U); // entry 0 path segments
    put32(wire, 3U);
    put32(wire, 0U);
    put32(wire, 7U);
    put32(wire, 1U);
    put32(wire, 0xFFFFFFF5U); // owner index -11
    put32(wire, 1U);          // entry 1 path segments
    put32(wire, 9U);
    put32(wire, 0U);
    put32(wire, 0xFFFFFFFFU); // owner index -1

    uasset_plugin_part_b_script_properties props;
    std::memset(&props, 0, sizeof(props));
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 1U, wire.data(), wire.size(), &props,
                                                        nullptr) == UASSET_OK);
    CHECK(props.count == 2U && props.consumed == wire.size());
    CHECK(props.entries[0].segment_count == 2U && props.entries[0].segments[0].index == 3 &&
          props.entries[0].segments[1].index == 7 && props.entries[0].owner_index == -11 &&
          props.entries[0].has_owner == 1U);
    CHECK(props.entries[1].segment_count == 1U && props.entries[1].segments[0].index == 9 &&
          props.entries[1].owner_index == -1 && props.entries[1].has_owner == 1U);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_script_properties_encode(0U, 1U, &props, &encoded, &encoded_size,
                                                        nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_script_properties_release(&props);
    uasset_plugin_part_b_script_properties_release(nullptr);

    // Without the owner gate the same payload is truncated at the first owner int32.
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 0U, wire.data(), wire.size(), &props,
                                                        nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> no_owner;
    put32(no_owner, 1U);
    put32(no_owner, 1U);
    put32(no_owner, 9U);
    put32(no_owner, 0U);
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 0U, no_owner.data(), no_owner.size(),
                                                        &props, nullptr) == UASSET_OK);
    CHECK(props.count == 1U && props.entries[0].has_owner == 0U &&
          props.consumed == no_owner.size());
    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 1U, no_owner.data(), no_owner.size(),
                                                        &props, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_plugin_part_b_script_properties_release(&props);

    CHECK(uasset_plugin_part_b_script_properties_decode(0U, 1U, wire.data(), wire.size() - 1U,
                                                        &props, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    size_t consumed = 0U;
    CHECK(uasset_plugin_part_b_validate("/Script/ScriptPlugin.ScriptBlueprintGeneratedClass", 0U,
                                        UASSET_PLUGIN_PART_B_GATE_FIELD_PATH_OWNER, wire.data(),
                                        wire.size(), &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == wire.size());
}

void test_mutable_and_soft_path(void) {
    std::vector<std::uint8_t> block_wire;
    put32(block_wire, 0x1234U);
    put32(block_wire, 0x00070002U); // Flags u16 + reserved u16
    put64(block_wire, 0x1122334455667788ULL);
    uasset_plugin_part_b_mutable_block block;
    std::memset(&block, 0, sizeof(block));
    CHECK(uasset_plugin_part_b_mutable_streamable_block_decode(
              0U, block_wire.data(), block_wire.size(), &block, nullptr) == UASSET_OK);
    CHECK(block.file_id == 0x1234U && block.flags == 2U && block.reserved_padding == 7U &&
          block.offset == 0x1122334455667788ULL && block.consumed == 16U);
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_mutable_streamable_block_encode(0U, &block, &encoded, &encoded_size,
                                                               nullptr) == UASSET_OK);
    CHECK(encoded_size == 16U && std::memcmp(encoded, block_wire.data(), 16U) == 0);
    uasset_buffer_release(encoded);

    std::vector<std::uint8_t> bulk_wire;
    put32(bulk_wire, 1U);  // ModelStreamables count
    put32(bulk_wire, 42U); // key
    append(bulk_wire, block_wire);
    put32(bulk_wire, 1U); // NumBulkDatas
    put32(bulk_wire, 0x400U);
    put32(bulk_wire, 3U);
    put32(bulk_wire, 9U);
    put64(bulk_wire, 128U);
    uasset_plugin_part_b_mutable_bulk_data bulk;
    std::memset(&bulk, 0, sizeof(bulk));
    CHECK(uasset_plugin_part_b_mutable_bulk_data_decode(0U, 1U, bulk_wire.data(), bulk_wire.size(),
                                                        &bulk, nullptr) == UASSET_OK);
    CHECK(bulk.streamable_count == 1U && bulk.streamables[0].key == 42U &&
          bulk.streamables[0].block.flags == 2U && bulk.bulk_data_count == 1U &&
          bulk.bulk_datas[0].size_on_disk == 9 && bulk.bulk_datas[0].offset == 128 &&
          bulk.consumed == bulk_wire.size());
    CHECK(uasset_plugin_part_b_mutable_bulk_data_encode(0U, 1U, &bulk, &encoded, &encoded_size,
                                                        nullptr) == UASSET_OK);
    CHECK(encoded_size == bulk_wire.size() &&
          std::memcmp(encoded, bulk_wire.data(), bulk_wire.size()) == 0);
    uasset_buffer_release(encoded);
    // Uncooked path does not consume cooked bulk records.
    uasset_plugin_part_b_mutable_bulk_data_release(&bulk);
    std::memset(&bulk, 0, sizeof(bulk));
    CHECK(uasset_plugin_part_b_mutable_bulk_data_decode(0U, 0U, bulk_wire.data(), bulk_wire.size(),
                                                        &bulk, nullptr) == UASSET_OK);
    CHECK(bulk.bulk_data_count == 0U && bulk.consumed == 24U);
    uasset_plugin_part_b_mutable_bulk_data_release(&bulk);

    std::vector<std::uint8_t> soft_wire;
    put32(soft_wire, 4U);
    put32(soft_wire, 1U);
    put32(soft_wire, 9U);
    put32(soft_wire, 0U);
    put32(soft_wire, 3U);
    soft_wire.insert(soft_wire.end(), {'S', 'u', 'b'});
    uasset_plugin_part_b_soft_object_path path;
    std::memset(&path, 0, sizeof(path));
    CHECK(uasset_plugin_part_b_ftg_material_decode(0U, soft_wire.data(), soft_wire.size(), &path,
                                                   nullptr) == UASSET_OK);
    CHECK(path.package_name.index == 4 && path.asset_name.index == 9 &&
          path.sub_path.length == 3U && std::memcmp(path.sub_path.data, "Sub", 3U) == 0 &&
          path.consumed == soft_wire.size());
    CHECK(uasset_plugin_part_b_ftg_material_encode(0U, &path, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded_size == soft_wire.size() &&
          std::memcmp(encoded, soft_wire.data(), soft_wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_soft_object_path_release(&path);
    std::vector<std::uint8_t> bad_soft;
    put32(bad_soft, 4U);
    put32(bad_soft, 1U);
    put32(bad_soft, 9U);
    put32(bad_soft, 0U);
    put32(bad_soft, 0xFFFFFFFFU);
    CHECK(uasset_plugin_part_b_ftg_material_decode(0U, bad_soft.data(), bad_soft.size(), &path,
                                                   nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_pose_search_base(void) {
    std::vector<std::uint8_t> wire;
    put32(wire, 2U); // Values
    putf(wire, 0.25F);
    putf(wire, 0.75F);
    put32(wire, 10U); // MaxKey
    put32(wire, 20U); // MaxValue
    put32(wire, 1U);  // DeltaKeyValue
    put32(wire, 2U);  // DataValues
    put32(wire, 3U);
    put32(wire, 4U);
    put32(wire, 1U);       // PoseMetadata
    put32(wire, 8U);       // ValueOffset
    put32(wire, 2U);       // AssetIndex
    put32(wire, 1U);       // bInBlockTransition
    wire.push_back(0x00U); // FFloat16 1.0 (2 bytes, 0x3C00 LE)
    wire.push_back(0x3CU);
    put32(wire, 1U); // bAnyBlockTransition
    put32(wire, 1U); // Assets
    put32(wire, 7U); // SourceAssetIdx
    put32(wire, 1U); // bMirrored
    put32(wire, 0U); // bLooping
    put32(wire, 1U); // bDisableReselection
    put32(wire, 2U); // PermutationIdx
    putf(wire, 1.5F);
    putf(wire, 2.5F);
    put32(wire, 0U);   // FirstPoseIdx
    put32(wire, 1U);   // FirstSampleIdx
    put32(wire, 5U);   // LastSampleIdx
    putf(wire, 30.0F); // ToRealTimeFactor
    put32(wire, 1U);   // EventData
    put32(wire, 11U);  // tag name index
    put32(wire, 0U);
    put32(wire, 2U); // pose indices
    put32(wire, 1U);
    put32(wire, 3U);
    putf(wire, -0.5F); // MinCostAddend
    putf(wire, 1.0F);  // Stats
    putf(wire, 2.0F);
    putf(wire, 3.0F);
    putf(wire, 4.0F);
    wire.push_back(0xAAU); // opaque extension tail

    uasset_plugin_part_b_pose_search_index_base index;
    std::memset(&index, 0, sizeof(index));
    CHECK(uasset_plugin_part_b_pose_search_index_base_decode(0U, 1U, wire.data(), wire.size(),
                                                             &index, nullptr) == UASSET_OK);
    CHECK(index.values_count == 2U && index.values[1] == 0.75F &&
          index.values_to_pose_indexes.max_key == 10 &&
          index.values_to_pose_indexes.value_count == 2U &&
          index.values_to_pose_indexes.values[1] == 4);
    CHECK(index.pose_metadata_count == 1U && index.pose_metadata[0].value_offset == 8U &&
          index.pose_metadata[0].in_block_transition == 1U &&
          index.pose_metadata[0].cost_addend == 0x3C00U);
    CHECK(index.any_block_transition == 1U && index.asset_count == 1U &&
          index.assets[0].source_asset_idx == 7 && index.assets[0].mirrored == 1U &&
          index.assets[0].disable_reselection == 1U && index.assets[0].last_sample_idx == 5 &&
          index.assets[0].to_real_time_factor == 30.0F);
    CHECK(index.event_count == 1U && index.events[0].tag.index == 11 &&
          index.events[0].pose_count == 2U && index.events[0].pose_indices[1] == 3);
    CHECK(index.min_cost_addend == -0.5F && index.has_editor_stats == 1U &&
          index.editor_stats[3] == 4.0F && index.consumed == wire.size() - 1U);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_pose_search_index_base_encode(0U, &index, &encoded, &encoded_size,
                                                             nullptr) == UASSET_OK);
    CHECK(encoded_size == index.consumed && std::memcmp(encoded, wire.data(), encoded_size) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_pose_search_index_base_release(&index);

    std::memset(&index, 0, sizeof(index));
    CHECK(uasset_plugin_part_b_pose_search_index_base_decode(0U, 0U, wire.data(), wire.size(),
                                                             &index, nullptr) == UASSET_OK);
    CHECK(index.has_editor_stats == 0U && index.consumed == wire.size() - 17U);
    uasset_plugin_part_b_pose_search_index_base_release(&index);
    CHECK(uasset_plugin_part_b_pose_search_index_base_decode(
              0U, 1U, wire.data(), 10U, &index, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    size_t consumed = 0U;
    CHECK(uasset_plugin_part_b_validate("/Script/PoseSearch.SearchIndex", 0U,
                                        UASSET_PLUGIN_PART_B_GATE_EDITOR_STATS, wire.data(),
                                        wire.size(), &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == wire.size() - 1U);
}

void test_remaining_framing(void) {
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;

    // ACL cooked / uncooked.
    std::vector<std::uint8_t> acl;
    put32(acl, 1U);
    put32(acl, 0x400U);
    put32(acl, 2U);
    put32(acl, 16U);
    put64(acl, 64U);
    uasset_plugin_part_b_acl_database_framing acl_info;
    std::memset(&acl_info, 0, sizeof(acl_info));
    CHECK(uasset_plugin_part_b_acl_database_framing_decode(0U, acl.data(), acl.size(), &acl_info,
                                                           nullptr) == UASSET_OK);
    CHECK(acl_info.cooked == 1U && acl_info.has_bulk_record == 1U &&
          acl_info.bulk.size_on_disk == 16 && acl_info.consumed == acl.size());
    CHECK(uasset_plugin_part_b_acl_database_framing_encode(0U, &acl_info, &encoded, &encoded_size,
                                                           nullptr) == UASSET_OK);
    CHECK(encoded_size == acl.size() && std::memcmp(encoded, acl.data(), acl.size()) == 0);
    uasset_buffer_release(encoded);

    // USD cache version boundary.
    std::vector<std::uint8_t> usd;
    put32(usd, 2U);
    uasset_plugin_part_b_usd_cache_version usd_info;
    std::memset(&usd_info, 0, sizeof(usd_info));
    CHECK(uasset_plugin_part_b_usd_cache_version_decode(
              0U, usd.data(), usd.size(), &usd_info, nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    usd.clear();
    put32(usd, 1U);
    CHECK(uasset_plugin_part_b_usd_cache_version_decode(0U, usd.data(), usd.size(), &usd_info,
                                                        nullptr) == UASSET_OK);
    CHECK(usd_info.version == 1 && usd_info.consumed == 4U);
    CHECK(uasset_plugin_part_b_usd_cache_version_encode(0U, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded_size == 4U && std::memcmp(encoded, usd.data(), 4U) == 0);
    uasset_buffer_release(encoded);

    // Compute graph header.
    uasset_plugin_part_b_compute_graph_header compute;
    std::memset(&compute, 0, sizeof(compute));
    CHECK(uasset_plugin_part_b_compute_graph_header_decode(0U, usd.data(), usd.size(), &compute,
                                                           nullptr) == UASSET_OK);
    CHECK(compute.kernel_resource_count == 1 && compute.consumed == 4U);
    CHECK(uasset_plugin_part_b_compute_graph_header_encode(0U, &compute, &encoded, &encoded_size,
                                                           nullptr) == UASSET_OK);
    CHECK(encoded_size == 4U);
    uasset_buffer_release(encoded);
    usd.clear();
    put32(usd, 0xFFFFFFFFU);
    CHECK(uasset_plugin_part_b_compute_graph_header_decode(
              0U, usd.data(), usd.size(), &compute, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    // Deformer legacy kernels (all NumResources must be zero).
    std::vector<std::uint8_t> kernels;
    put32(kernels, 2U);
    put32(kernels, 0U);
    put32(kernels, 0U);
    uasset_plugin_part_b_deformer_legacy_kernels kernel_info;
    std::memset(&kernel_info, 0, sizeof(kernel_info));
    CHECK(uasset_plugin_part_b_deformer_legacy_kernels_decode(0U, kernels.data(), kernels.size(),
                                                              &kernel_info, nullptr) == UASSET_OK);
    CHECK(kernel_info.num_kernels == 2U && kernel_info.consumed == 12U &&
          kernel_info.resources_per_kernel[1] == 0);
    CHECK(uasset_plugin_part_b_deformer_legacy_kernels_encode(0U, &kernel_info, &encoded,
                                                              &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 12U && std::memcmp(encoded, kernels.data(), 12U) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_deformer_legacy_kernels_release(&kernel_info);
    kernels[4U] = 3U;
    CHECK(uasset_plugin_part_b_deformer_legacy_kernels_decode(0U, kernels.data(), kernels.size(),
                                                              &kernel_info, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

} // namespace

int main() {
    test_full_transform();
    test_hierarchy_elements_and_euler();
    test_metadata_values();
    test_script_properties();
    test_mutable_and_soft_path();
    test_pose_search_base();
    test_remaining_framing();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.plugin_asset_serializers_part_b_nested\n";
        return 0;
    }
    std::cerr << GFailures << " nested Part B check(s) failed\n";
    return 1;
}

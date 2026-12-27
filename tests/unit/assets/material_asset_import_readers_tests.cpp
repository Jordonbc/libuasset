// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "support/world/world_asset_fixture.h"

namespace {

using namespace world_asset_fixture;

int GFailures = 0;

/** Builds one /Script/Engine.<class> export with a proven package import outer chain. */
PackageOwner make_engine_class_package(const char* class_name,
                                       const std::vector<std::uint8_t>& payload,
                                       int64_t script_end) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* const names[] = {"None",    "/Script/CoreUObject", "Class",
                                 "Package", "/Script/Engine",      class_name};
    for (const char* name : names) {
        if (add_name(package.get(), name) == 0xFFFFFFFFU) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info package_import;
    std::memset(&package_import, 0, sizeof(package_import));
    package_import.class_package.index = 1;
    package_import.class_name.index = 3;
    package_import.outer_index = 0;
    package_import.object_name.index = 4;
    uint32_t package_import_index = 0U;
    if (uasset_package_add_import(package.get(), &package_import, &package_import_index, nullptr) !=
            UASSET_OK ||
        package_import_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info class_import;
    std::memset(&class_import, 0, sizeof(class_import));
    class_import.class_package.index = 1;
    class_import.class_name.index = 2;
    class_import.outer_index = -1;
    class_import.object_name.index = 5;
    class_import.package_name.index = 4;
    class_import.has_package_name = 1U;
    uint32_t class_import_index = 0U;
    if (uasset_package_add_import(package.get(), &class_import, &class_import_index, nullptr) !=
            UASSET_OK ||
        class_import_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<int32_t>(class_import_index) - 1;
    entry.outer_index = 0;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    if (script_end > 0) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = script_end;
    }
    uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

struct ByteRangeConstants {
    static constexpr std::uint32_t kColorWord = 0x11223344U;
    static constexpr std::size_t kFieldBytes = 4U;
};

std::vector<std::uint8_t> build_fstring(const std::string& text, bool swapped) {
    constexpr std::size_t kLengthBytes = 4U;
    std::vector<std::uint8_t> out(kLengthBytes + text.size() + 1U, 0U);
    const std::uint32_t length = static_cast<std::uint32_t>(text.size() + 1U);
    for (std::size_t index = 0U; index < kLengthBytes; ++index) {
        out[index] = swapped ? static_cast<std::uint8_t>((length >> (24U - index * 8U)) & 0xFFU)
                             : static_cast<std::uint8_t>((length >> (index * 8U)) & 0xFFU);
    }
    const std::uint8_t* const text_bytes = reinterpret_cast<const std::uint8_t*>(text.data());
    if (!text.empty()) {
        std::memcpy(out.data() + kLengthBytes, text_bytes, text.size());
    }
    return out;
}

void test_force_nanite_usage_decode() {
    const std::uint8_t little_true[4] = {1U, 0U, 0U, 0U};
    const std::uint8_t big_true[4] = {0U, 0U, 0U, 1U};
    uasset_material_force_nanite_usage_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 99U;
    CHECK(uasset_material_force_nanite_usage_decode(0U, little_true, sizeof(little_true), 1U, &info,
                                                    &consumed, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_field == 1U &&
          info.force_nanite_usage == 1U && info.opaque_tail_offset == 4U &&
          consumed == ByteRangeConstants::kFieldBytes);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_material_force_nanite_usage_decode(1U, big_true, sizeof(big_true), 1U, &info,
                                                    &consumed, nullptr) == UASSET_OK);
    CHECK(info.force_nanite_usage == 1U && info.opaque_tail_offset == 4U);
    const std::uint8_t little_false[4] = {0U, 0U, 0U, 0U};
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_material_force_nanite_usage_decode(0U, little_false, sizeof(little_false), 1U,
                                                    &info, &consumed, nullptr) == UASSET_OK);
    CHECK(info.has_field == 1U && info.force_nanite_usage == 0U);

    const std::uint8_t untouched[4] = {0xAAU, 0xBBU, 0xCCU, 0xDDU};
    std::memset(&info, 0x55, sizeof(info));
    consumed = 77U;
    CHECK(uasset_material_force_nanite_usage_decode(0U, untouched, sizeof(untouched), 0U, &info,
                                                    &consumed, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_field == 0U &&
          info.force_nanite_usage == 0U && info.opaque_tail_offset == 0U && consumed == 0U);

    const std::uint8_t truncated[3] = {0U, 0U, 0U};
    CHECK(uasset_material_force_nanite_usage_decode(0U, truncated, sizeof(truncated), 1U, &info,
                                                    &consumed,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    const std::uint8_t invalid_bool[4] = {2U, 0U, 0U, 0U};
    CHECK(uasset_material_force_nanite_usage_decode(0U, invalid_bool, sizeof(invalid_bool), 1U,
                                                    &info, &consumed,
                                                    nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_material_force_nanite_usage_decode(0U, nullptr, 1U, 1U, &info, &consumed,
                                                    nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_legacy_color_decode() {
    const std::uint8_t little_word[4] = {0x44U, 0x33U, 0x22U, 0x11U};
    const std::uint8_t big_word[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    uasset_material_expression_legacy_color_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_material_expression_legacy_color_decode(0U, little_word, sizeof(little_word), 1U,
                                                         &info, &consumed, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_color_constant == 1U &&
          info.color_word == ByteRangeConstants::kColorWord && info.opaque_tail_offset == 4U &&
          consumed == ByteRangeConstants::kFieldBytes);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_material_expression_legacy_color_decode(1U, big_word, sizeof(big_word), 1U, &info,
                                                         &consumed, nullptr) == UASSET_OK);
    CHECK(info.has_color_constant == 1U && info.color_word == ByteRangeConstants::kColorWord);
    std::memset(&info, 0x55, sizeof(info));
    consumed = 77U;
    CHECK(uasset_material_expression_legacy_color_decode(0U, little_word, sizeof(little_word), 0U,
                                                         &info, &consumed, nullptr) == UASSET_OK);
    CHECK(info.has_color_constant == 0U && info.color_word == 0U && info.opaque_tail_offset == 0U &&
          consumed == 0U);
    const std::uint8_t truncated[3] = {0U, 0U, 0U};
    CHECK(uasset_material_expression_legacy_color_decode(0U, truncated, sizeof(truncated), 1U,
                                                         &info, &consumed, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_material_expression_legacy_color_decode(0U, nullptr, 1U, 1U, &info, &consumed,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_material_shader_maps_package() {
    std::vector<std::uint8_t> tail;
    put32(tail, 2U); /* NumResourcesToSave */
    put32(tail, 3U); /* resource 0 length */
    tail.insert(tail.end(), {'A', 'B', 'C'});
    put32(tail, 2U); /* resource 1 length */
    tail.insert(tail.end(), {'D', 'E'});
    tail.push_back(0x7FU); /* opaque trailing version-gated bytes */
    tail.push_back(0x80U);
    size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload({}, tail, &script_end);
    PackageOwner package = make_engine_class_package("Material", payload, script_end);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_byte_range blocks[2];
    std::memset(blocks, 0, sizeof(blocks));
    uasset_material_shader_maps_inspection info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_material_shader_maps(package.get(), 0U, blocks, 2U, &info,
                                                     nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_shader_map_blocks == 1U &&
          info.block_count == 2U && info.native_tail_size == tail.size());
    CHECK(info.consumed_size == 17U && info.opaque_tail_size == 2U);
    CHECK(info.opaque_tail_offset == info.native_tail_offset + info.consumed_size);
    CHECK(blocks[0].offset == info.native_tail_offset + 8U && blocks[0].size == 3U);
    CHECK(blocks[1].offset == info.native_tail_offset + 15U && blocks[1].size == 2U);

    uasset_byte_range one_block;
    std::memset(&one_block, 0x5A, sizeof(one_block));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_material_shader_maps(package.get(), 0U, &one_block, 1U, &info,
                                                     nullptr) == UASSET_OK);
    CHECK(info.block_count == 2U && one_block.offset == info.native_tail_offset + 8U &&
          one_block.size == 3U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_material_shader_maps(package.get(), 0U, nullptr, 0U, &info,
                                                     nullptr) == UASSET_OK);
    CHECK(info.block_count == 2U && info.opaque_tail_size == 2U);
    CHECK(uasset_package_decode_material_shader_maps(package.get(), 0U, nullptr, 1U, &info,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_material_shader_maps(package.get(), 1U, blocks, 2U, &info,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_material_shader_maps(nullptr, 0U, blocks, 2U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    size_t other_script_end = 0U;
    const std::vector<std::uint8_t> other_payload = build_payload({}, tail, &other_script_end);
    PackageOwner other_package =
        make_engine_class_package("MaterialInstanceConstant", other_payload, other_script_end);
    CHECK(other_package != nullptr);
    if (other_package != nullptr) {
        CHECK(uasset_package_decode_material_shader_maps(other_package.get(), 0U, blocks, 2U, &info,
                                                         nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_asset_import_data_record() {
    const std::string json_text = "{\"SourceFiles\":[]}";
    const std::vector<std::uint8_t> little_json = build_fstring(json_text, false);
    std::vector<std::uint8_t> little_record = little_json;
    little_record.insert(little_record.end(), {0x11U, 0x22U, 0x33U});

    uasset_asset_import_data_record_info info;
    uasset_string json = {nullptr, 0U};
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_import_data_record_decode(0U, little_record.data(), little_record.size(), 1U,
                                                 &info, &json, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_json_blob == 1U &&
          info.json_blob_offset == 0U && info.json_blob_wire_size == little_json.size() &&
          info.tagged_properties_offset == little_json.size() &&
          info.tagged_properties_size == 3U && info.has_tagged_properties_tail == 1U);
    CHECK(json.data != nullptr && std::string(json.data, json.length) == json_text);
    uasset_string_release(&json);

    const std::vector<std::uint8_t> big_json = build_fstring(json_text, true);
    std::vector<std::uint8_t> big_record = big_json;
    big_record.push_back(0x44U);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_import_data_record_decode(1U, big_record.data(), big_record.size(), 1U,
                                                 &info, &json, nullptr) == UASSET_OK);
    CHECK(info.json_blob_wire_size == big_json.size() && info.tagged_properties_size == 1U);
    CHECK(json.data != nullptr && std::string(json.data, json.length) == json_text);
    uasset_string_release(&json);

    const std::uint8_t no_json[2] = {0xAAU, 0xBBU};
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_import_data_record_decode(0U, no_json, sizeof(no_json), 0U, &info, &json,
                                                 nullptr) == UASSET_OK);
    CHECK(info.has_json_blob == 0U && info.json_blob_wire_size == 0U &&
          info.tagged_properties_offset == 0U && info.tagged_properties_size == 2U &&
          info.has_tagged_properties_tail == 1U);
    CHECK(json.data != nullptr && json.length == 0U);
    uasset_string_release(&json);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_import_data_record_decode(0U, no_json, sizeof(no_json), 0U, &info, nullptr,
                                                 nullptr) == UASSET_OK);
    CHECK(info.tagged_properties_size == 2U);

    std::vector<std::uint8_t> bad = little_json;
    bad.resize(3U);
    CHECK(uasset_asset_import_data_record_decode(0U, bad.data(), bad.size(), 1U, &info, &json,
                                                 nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_asset_import_data_record_decode(0U, nullptr, 1U, 1U, &info, &json, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_asset_import_data_package() {
    const std::string json_text = "{\"SourceFiles\":[{\"DisplayLabelName\":\"A\"}]}";
    std::vector<std::uint8_t> export_payload = build_fstring(json_text, false);
    const std::size_t json_wire_size = export_payload.size();
    export_payload.insert(export_payload.end(), {0x90U, 0x91U});
    PackageOwner package = make_engine_class_package("AssetImportData", export_payload, 0);
    CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_package_asset_import_data_info info;
        uasset_string json = {nullptr, 0U};
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_asset_import_data_export(package.get(), 0U, 1U, &info, &json,
                                                             nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) &&
              info.family == UASSET_ASSET_FAMILY_ASSET_IMPORT_DATA &&
              info.payload_size == export_payload.size() && info.has_json_blob == 1U &&
              info.json_blob_wire_size == json_wire_size &&
              info.tagged_properties_offset == json_wire_size &&
              info.tagged_properties_size == export_payload.size() - json_wire_size);
        CHECK(json.data != nullptr && std::string(json.data, json.length) == json_text);
        uasset_string_release(&json);

        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_asset_import_data_export(package.get(), 0U, 0U, &info, nullptr,
                                                             nullptr) == UASSET_OK);
        CHECK(info.has_json_blob == 0U && info.tagged_properties_offset == 0U &&
              info.tagged_properties_size == export_payload.size());
        CHECK(uasset_package_decode_asset_import_data_export(
                  package.get(), 1U, 0U, &info, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }

    size_t other_script_end = 0U;
    const std::vector<std::uint8_t> other_payload = build_payload({}, {}, &other_script_end);
    PackageOwner other = make_engine_class_package("Material", other_payload, other_script_end);
    CHECK(other != nullptr);
    if (other != nullptr) {
        uasset_package_asset_import_data_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_asset_import_data_export(other.get(), 0U, 1U, &info, nullptr,
                                                             nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_asset_user_data_classify() {
    uasset_asset_user_data_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_user_data_classify("/Script/Engine.AssetUserData", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.family == UASSET_ASSET_FAMILY_ASSET_USER_DATA &&
          info.is_documented_base_class == 1U && info.has_native_prefix == 0U &&
          info.has_tagged_properties == 0U && info.uses_instanced_owner_reference == 1U &&
          info.has_serialize_override == 0U);
    CHECK(uasset_asset_user_data_classify("/Script/Engine.Material", &info, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_asset_user_data_classify(nullptr, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_asset_user_data_classify("/Script/Engine.AssetUserData", nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_force_nanite_usage_decode();
    test_legacy_color_decode();
    test_material_shader_maps_package();
    test_asset_import_data_record();
    test_asset_import_data_package();
    test_asset_user_data_classify();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.material_asset_import_readers\n";
        return 0;
    }
    std::cerr << GFailures << " material/import reader check(s) failed\n";
    return 1;
}

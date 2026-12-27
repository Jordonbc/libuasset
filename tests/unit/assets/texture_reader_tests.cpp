// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/texture_readers.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include <libuasset/advanced/package/bulk_editor.h>

#include "api/common/c_api_internal.h"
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

constexpr std::size_t kStripBytes = 2U;
constexpr std::uint8_t kUnknownGlobalBit = 0x08U;
constexpr std::uint8_t kGlobalEditorBit = 0x01U;
constexpr std::uint8_t kGlobalAudioBit = 0x02U;
constexpr std::uint8_t kGlobalCookingBit = 0x04U;
constexpr std::uint8_t kClassFlags = 0x82U;
constexpr std::uint32_t kSourceValue = 0x12345678U;
constexpr std::uint32_t kEnginePackageNameIndex = 4U;
constexpr std::uint32_t kSourcePropertyNameIndex = 6U;
constexpr std::uint32_t kIntPropertyNameIndex = 7U;
constexpr std::uint32_t kAssetImportDataPropertyNameIndex = 8U;
constexpr std::uint32_t kStructPropertyNameIndex = 10U;
constexpr std::uint32_t kTextureSourceStructNameIndex = 11U;
constexpr std::uint32_t kOtherStructNameIndex = 12U;
constexpr std::size_t kRootControlBytes = 1U;
constexpr std::size_t kStructPropertyTagHeaderBytes = 49U;
constexpr std::size_t kSourceValueOffset = kRootControlBytes + kStructPropertyTagHeaderBytes;
constexpr std::size_t kEditorBulkFixedPrefixBytes = 48U;
constexpr std::size_t kEditorBulkOffsetBytes = 8U;
constexpr std::size_t kEditorBulkOffsetPrefixBytes =
    kEditorBulkFixedPrefixBytes + kEditorBulkOffsetBytes;
constexpr std::uint32_t kEditorBulkTrailerFlag = 0x00000200U;
constexpr std::uint32_t kEditorBulkVirtualizedFlag = 0x00000001U;
constexpr std::uint32_t kEditorBulkLegacyFlag = 0x00000004U;
constexpr std::uint32_t kEditorBulkLegacyCompressedFlag = 0x00000008U;
constexpr std::int64_t kTrailerRawSize = 1234;
constexpr std::int64_t kOffsetRawSize = 42;
constexpr std::uint64_t kAdditionalDataOffsetDelta = 128U;
constexpr std::int64_t kNoTrailerEntryIndex = -1;

void put_u32_swapped(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

/** Builds one /Script/Engine.<class> export with a proven package import outer chain. */
PackageOwner make_engine_texture_package(const char* class_name,
                                         const std::vector<std::uint8_t>& payload,
                                         int64_t script_end) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* const names[] = {"None",         "/Script/CoreUObject", "Class",
                                 "Package",      "/Script/Engine",      class_name,
                                 "Source",       "IntProperty",         "AssetImportData",
                                 "LightingGuid", "StructProperty",      "FTextureSource",
                                 "OtherStruct"};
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

bool copy_payload(uasset_package* package, std::vector<std::uint8_t>& out) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    if (uasset_package_get_export_payload(package, 0U, &data, &size, nullptr) != UASSET_OK) {
        return false;
    }
    out.clear();
    if (size != 0U) {
        if (data == nullptr) {
            return false;
        }
        out.assign(data, data + size);
    }
    return true;
}

std::vector<std::uint8_t> build_source_tags() {
    std::vector<std::uint8_t> tags;
    tag_int(tags, 6U, 7U, static_cast<std::int32_t>(kSourceValue));
    return tags;
}

void test_texture_base_decode() {
    const std::uint8_t bytes[5] = {static_cast<std::uint8_t>(kGlobalEditorBit | kGlobalCookingBit),
                                   kClassFlags, 0xAAU, 0xBBU, 0xCCU};
    uasset_texture_native_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_texture_native_decode(0U, bytes, sizeof(bytes), &info, &consumed, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && consumed == kStripBytes);
    CHECK(info.global_strip_flags == (kGlobalEditorBit | kGlobalCookingBit) &&
          info.class_strip_flags == kClassFlags);
    CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 0U &&
          info.needed_for_cooking_strip_flag == 1U && info.unknown_global_bits == 0U &&
          info.has_unknown_global_bits == 0U);
    CHECK(info.opaque_tail_offset == 2U && info.opaque_tail_size == 3U);

    const std::uint8_t unknown[3] = {static_cast<std::uint8_t>(kGlobalAudioBit | kUnknownGlobalBit),
                                     0xFFU, 0x11U};
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_texture_native_decode(1U, unknown, sizeof(unknown), &info, &consumed, nullptr) ==
          UASSET_OK);
    CHECK(info.audio_visual_strip_flag == 1U && info.unknown_global_bits == kUnknownGlobalBit &&
          info.has_unknown_global_bits == 1U && info.opaque_tail_size == 1U);

    const std::uint8_t truncated[1] = {kGlobalEditorBit};
    CHECK(uasset_texture_native_decode(0U, truncated, sizeof(truncated), &info, &consumed,
                                       nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_texture_native_decode(0U, nullptr, 1U, &info, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_texture2d_decode() {
    std::vector<std::uint8_t> uncooked = {
        static_cast<std::uint8_t>(kGlobalEditorBit | kGlobalAudioBit), kClassFlags};
    put_bool32(uncooked, false);
    uncooked.push_back(0x55U);
    uncooked.push_back(0x66U);
    uasset_texture2d_native_info info;
    std::memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_texture2d_native_decode(0U, uncooked.data(), uncooked.size(), 0U, &info, &consumed,
                                         nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && consumed == 6U);
    CHECK(info.b_cooked == 0U && info.has_cooked_branch == 0U &&
          info.has_serialize_mip_data == 0U && info.serialize_mip_data == 0U);
    CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 1U &&
          info.needed_for_cooking_strip_flag == 0U);
    CHECK(info.cooked_platform_block_offset == 0U && info.cooked_platform_block_size == 0U &&
          info.opaque_tail_offset == 6U && info.opaque_tail_size == 2U);
    CHECK(uasset_texture2d_native_validate_uncooked(&info, nullptr) == UASSET_OK);

    std::vector<std::uint8_t> cooked_big;
    cooked_big.push_back(0U);
    cooked_big.push_back(kClassFlags);
    put_u32_swapped(cooked_big, 1U); /* bCooked true in byte-swapped form */
    put_u32_swapped(cooked_big, 1U); /* bSerializeMipData true */
    cooked_big.insert(cooked_big.end(), {0x10U, 0x20U, 0x30U});
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_texture2d_native_decode(1U, cooked_big.data(), cooked_big.size(), 0U, &info,
                                         &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == 10U && info.b_cooked == 1U && info.has_cooked_branch == 1U &&
          info.has_serialize_mip_data == 1U && info.serialize_mip_data == 1U);
    CHECK(info.cooked_platform_block_offset == 10U && info.cooked_platform_block_size == 3U &&
          info.opaque_tail_offset == 10U && info.opaque_tail_size == 3U);
    CHECK(uasset_texture2d_native_validate_uncooked(&info, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);

    std::vector<std::uint8_t> exposed_only = {0U, kClassFlags};
    put_bool32(exposed_only, false);
    put_bool32(exposed_only, false);
    exposed_only.push_back(0x77U);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_texture2d_native_decode(0U, exposed_only.data(), exposed_only.size(), 1U, &info,
                                         &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == 10U && info.b_cooked == 0U && info.has_cooked_branch == 1U &&
          info.serialize_mip_data == 0U && info.cooked_platform_block_size == 1U);
    CHECK(uasset_texture2d_native_validate_uncooked(&info, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);

    std::vector<std::uint8_t> truncated = {0U, 0U};
    put_bool32(truncated, true);
    truncated.push_back(0U); /* only 1 byte of bSerializeMipData bool */
    CHECK(uasset_texture2d_native_decode(0U, truncated.data(), truncated.size(), 0U, &info,
                                         &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> bad_bool = {0U, 0U};
    bad_bool.insert(bad_bool.end(), {2U, 0U, 0U, 0U});
    std::vector<std::uint8_t> bad_bool_swapped = {0U, 0U};
    put_u32_swapped(bad_bool_swapped, 2U);
    CHECK(uasset_texture2d_native_decode(0U, bad_bool.data(), bad_bool.size(), 0U, &info, &consumed,
                                         nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_texture2d_native_decode(1U, bad_bool_swapped.data(), bad_bool_swapped.size(), 0U,
                                         &info, &consumed,
                                         nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_texture2d_native_decode(0U, nullptr, 1U, 0U, &info, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_texture2d_native_validate_uncooked(nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void put_word_order(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_name_order(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word_order(out, index, swapped);
    put_word_order(out, 0U, swapped);
}

void put_int_tag_order(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                       std::uint32_t value, bool swapped) {
    put_name_order(out, name, swapped);
    put_name_order(out, type, swapped);
    put_word_order(out, 0U, swapped); // Modern inner count.
    put_word_order(out, 4U, swapped); // Value size.
    out.push_back(0U);                // Flags.
    put_word_order(out, value, swapped);
}

void put_u64_order(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    if (swapped) {
        for (unsigned int shift = 64U; shift > 0U; shift -= 8U) {
            out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
        }
        return;
    }
    put_word_order(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFU), false);
    put_word_order(out, static_cast<std::uint32_t>(value >> 32U), false);
}

void put_blob_tag_order(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                        const std::vector<std::uint8_t>& value, bool swapped) {
    put_name_order(out, name, swapped);
    put_name_order(out, type, swapped);
    put_word_order(out, 0U, swapped); // Modern inner count.
    put_word_order(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U); // Flags.
    out.insert(out.end(), value.begin(), value.end());
}

void put_struct_blob_tag_order(std::vector<std::uint8_t>& out, std::uint32_t name,
                               std::uint32_t struct_type, std::uint32_t outer_name,
                               const std::vector<std::uint8_t>& value, bool swapped) {
    put_name_order(out, name, swapped);
    put_name_order(out, kStructPropertyNameIndex, swapped);
    put_word_order(out, 1U, swapped); // Root type tree node has one child.
    put_name_order(out, struct_type, swapped);
    put_word_order(out, 1U, swapped); // Struct node has one outer path child.
    put_name_order(out, outer_name, swapped);
    put_word_order(out, 0U, swapped); // Outer node is a leaf.
    put_word_order(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U); // Flags.
    out.insert(out.end(), value.begin(), value.end());
}

std::array<std::uint8_t, 20> make_content_id(std::uint8_t seed) {
    std::array<std::uint8_t, 20> identifier{};
    for (std::size_t index = 0U; index < identifier.size(); ++index) {
        identifier[index] = static_cast<std::uint8_t>(seed + index);
    }
    return identifier;
}

void append_editor_bulk_prefix(std::vector<std::uint8_t>& out, std::uint32_t flags,
                               const std::array<std::uint8_t, 20>& content_id,
                               std::int64_t payload_size, bool with_offset, std::int64_t offset,
                               bool swapped) {
    put_word_order(out, flags, swapped);
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        put_word_order(out, word + 1U, swapped);
    }
    out.insert(out.end(), content_id.begin(), content_id.end());
    put_u64_order(out, static_cast<std::uint64_t>(payload_size), swapped);
    if (with_offset) {
        put_u64_order(out, static_cast<std::uint64_t>(offset), swapped);
    }
}

std::vector<std::uint8_t> build_texture2d_payload_with_tags(const std::vector<std::uint8_t>& tags,
                                                            bool swapped, std::size_t& script_end) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U); // Root class-control byte.
    payload.insert(payload.end(), tags.begin(), tags.end());
    put_name_order(payload, 0U, swapped); // None terminator.
    script_end = payload.size();
    put_word_order(payload, 0U, swapped); // Lazy GUID marker false.
    payload.push_back(0U);                // Global strip flags.
    payload.push_back(kClassFlags);       // Class strip flags.
    put_word_order(payload, 0U, swapped); // bCooked false.
    return payload;
}

std::vector<std::uint8_t>
build_texture2d_payload_with_source(const std::vector<std::uint8_t>& source_value, bool swapped,
                                    std::size_t& script_end) {
    std::vector<std::uint8_t> tags;
    put_struct_blob_tag_order(tags, kSourcePropertyNameIndex, kTextureSourceStructNameIndex,
                              kEnginePackageNameIndex, source_value, swapped);
    return build_texture2d_payload_with_tags(tags, swapped, script_end);
}

void test_tagged_metadata_property_spans_both_endian() {
    constexpr std::uint32_t kAssetImportValue = 0x55667788U;
    constexpr std::uint32_t kLightingValue = 0x99AABBCCU;
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool swap = swapped != 0;
        std::vector<std::uint8_t> tags;
        put_int_tag_order(tags, 6U, 7U, kSourceValue, swap);
        put_int_tag_order(tags, 8U, 7U, kAssetImportValue, swap);
        put_int_tag_order(tags, 9U, 7U, kLightingValue, swap);

        std::vector<std::uint8_t> payload;
        payload.push_back(0U); /* Root class-control byte. */
        payload.insert(payload.end(), tags.begin(), tags.end());
        put_name_order(payload, 0U, swap); /* None terminator. */
        const std::size_t script_end = payload.size();
        put_word_order(payload, 0U, swap); /* Lazy GUID marker false. */
        const std::size_t native_tail = payload.size();
        payload.push_back(kGlobalEditorBit);
        payload.push_back(kClassFlags);
        put_word_order(payload, 0U, swap); /* bCooked false. */
        payload.push_back(0x5AU);

        PackageOwner package = make_engine_texture_package("Texture", payload, script_end);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        package->package.byte_swapped = swap;
        package->package.summary.byte_swapped = swap;
        std::vector<std::uint8_t> before;
        CHECK(copy_payload(package.get(), before));
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(package.get(), 0U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_property_frame == 1U && info.tagged_property_count == 3U);
        CHECK(info.has_source_property == 1U && info.source_value_offset + 4U <= payload.size() &&
              info.source_value_size == 4U);
        CHECK(info.has_asset_import_data_property == 1U &&
              info.asset_import_data_value_offset + 4U <= payload.size() &&
              info.asset_import_data_value_size == 4U);
        CHECK(info.has_lighting_guid_property == 1U &&
              info.lighting_guid_value_offset + 4U <= payload.size() &&
              info.lighting_guid_value_size == 4U);
        CHECK(info.native_tail_offset == native_tail && info.b_cooked == 0U);
        std::uint8_t stored[4] = {0U, 0U, 0U, 0U};
        if (info.asset_import_data_value_offset + 4U <= payload.size()) {
            for (std::uint32_t i = 0U; i < 4U; ++i) {
                stored[i] =
                    payload[static_cast<std::size_t>(info.asset_import_data_value_offset + i)];
            }
            std::uint32_t decoded = 0U;
            for (std::uint32_t i = 0U; i < 4U; ++i) {
                decoded |= static_cast<std::uint32_t>(stored[swap ? 3U - i : i]) << (8U * i);
            }
            CHECK(decoded == kAssetImportValue);
        }
        std::vector<std::uint8_t> after;
        CHECK(copy_payload(package.get(), after) && after == before);
    }
}

void test_package_texture_exports() {
    const std::vector<std::uint8_t> tags = build_source_tags();

    std::vector<std::uint8_t> texture_tail = {
        static_cast<std::uint8_t>(kGlobalEditorBit | kGlobalCookingBit), kClassFlags, 0xAAU};
    size_t script_end = 0U;
    const std::vector<std::uint8_t> texture_payload =
        build_payload(tags, texture_tail, &script_end);
    PackageOwner texture_package =
        make_engine_texture_package("Texture", texture_payload, script_end);
    CHECK(texture_package != nullptr);
    if (texture_package != nullptr) {
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(texture_package.get(), 0U, 0U, &info,
                                                    nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.family == UASSET_ASSET_FAMILY_TEXTURE &&
              info.is_texture2d == 0U && info.has_property_frame == 1U &&
              info.has_texture_prefix == 1U);
        CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 0U &&
              info.needed_for_cooking_strip_flag == 1U && info.has_cooked_branch == 0U &&
              info.b_cooked == 0U);
        CHECK(info.native_tail_offset > 0U && info.native_tail_size == texture_tail.size() &&
              info.prefix_consumed_size == 2U &&
              info.opaque_tail_offset == info.native_tail_offset + 2U &&
              info.opaque_tail_size == 1U && info.has_opaque_native_tail == 1U);
        CHECK(info.has_source_property == 1U && info.source_value_size == 4U &&
              info.source_value_offset + 4U <= texture_payload.size());
        if (info.source_value_offset + 4U <= texture_payload.size()) {
            std::uint32_t stored = 0U;
            std::memcpy(&stored, texture_payload.data() + info.source_value_offset, 4U);
            CHECK(stored == kSourceValue);
        }
        CHECK(info.platform_block_size == 0U);
    }

    std::vector<std::uint8_t> uncooked_tail = {
        static_cast<std::uint8_t>(kGlobalEditorBit | kGlobalAudioBit), kClassFlags};
    put_bool32(uncooked_tail, false);
    script_end = 0U;
    const std::vector<std::uint8_t> uncooked_payload =
        build_payload(tags, uncooked_tail, &script_end);
    PackageOwner uncooked_package =
        make_engine_texture_package("Texture2D", uncooked_payload, script_end);
    CHECK(uncooked_package != nullptr);
    if (uncooked_package != nullptr) {
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(uncooked_package.get(), 0U, 0U, &info,
                                                    nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D && info.is_texture2d == 1U &&
              info.has_texture_prefix == 1U && info.b_cooked == 0U &&
              info.has_cooked_branch == 0U && info.has_serialize_mip_data == 0U);
        CHECK(info.prefix_consumed_size == 6U && info.has_opaque_native_tail == 0U &&
              info.platform_block_size == 0U);
        CHECK(info.has_source_property == 1U && info.source_value_size == 4U);
        CHECK(uasset_texture2d_native_validate_uncooked(nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    std::vector<std::uint8_t> cooked_tail = {0U, kClassFlags};
    put_bool32(cooked_tail, true);
    put_bool32(cooked_tail, true);
    cooked_tail.insert(cooked_tail.end(), {0x31U, 0x32U, 0x33U, 0x34U});
    script_end = 0U;
    const std::vector<std::uint8_t> cooked_payload = build_payload(tags, cooked_tail, &script_end);
    PackageOwner cooked_package =
        make_engine_texture_package("Texture2D", cooked_payload, script_end);
    CHECK(cooked_package != nullptr);
    if (cooked_package != nullptr) {
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(cooked_package.get(), 0U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D && info.b_cooked == 1U &&
              info.has_cooked_branch == 1U && info.has_serialize_mip_data == 1U &&
              info.serialize_mip_data == 1U);
        CHECK(info.prefix_consumed_size == 10U &&
              info.platform_block_offset == info.native_tail_offset + 10U &&
              info.platform_block_size == 4U && info.opaque_tail_size == 4U &&
              info.has_opaque_native_tail == 1U);
    }

    script_end = 0U;
    const std::vector<std::uint8_t> material_payload =
        build_payload(tags, texture_tail, &script_end);
    PackageOwner material_package =
        make_engine_texture_package("Material", material_payload, script_end);
    CHECK(material_package != nullptr);
    if (material_package != nullptr) {
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(material_package.get(), 0U, 0U, &info,
                                                    nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    uasset_texture_export_inspection info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_inspect_texture_export(nullptr, 0U, 0U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspect_texture_export(texture_package.get(), 1U, 0U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_source_bulk_classification() {
    const std::uint64_t inline_offset = static_cast<std::uint64_t>(kSourceValueOffset) +
                                        static_cast<std::uint64_t>(kEditorBulkOffsetPrefixBytes);
    for (int swapped_value = 0; swapped_value <= 1; ++swapped_value) {
        const bool swap = swapped_value != 0;
        const std::array<std::uint8_t, 20> content_id = make_content_id(0x40U);
        const std::array<std::uint8_t, 20> other_id = make_content_id(0x80U);

        std::vector<std::uint8_t> source;
        append_editor_bulk_prefix(source, kEditorBulkTrailerFlag, content_id, kTrailerRawSize,
                                  false, 0, swap);
        CHECK(source.size() == kEditorBulkFixedPrefixBytes);
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> payload =
            build_texture2d_payload_with_source(source, swap, script_end);
        PackageOwner package = make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        package->package.byte_swapped = swap;
        package->package.summary.byte_swapped = swap;
        package->package.trailer.present = true;
        package->package.trailer.entries.resize(2U);
        package->package.trailer.entries[0].identifier = other_id;
        package->package.trailer.entries[1].identifier = content_id;
        package->package.trailer.entries[1].access_mode = 0U;
        uasset_texture_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(package.get(), 0U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(info.has_source_bulk_prefix == 1U &&
              info.source_bulk_branch ==
                  static_cast<std::uint32_t>(UASSET_EDITOR_BULK_BRANCH_TRAILER));
        CHECK(info.source_bulk_flags == kEditorBulkTrailerFlag &&
              info.has_source_bulk_offset_in_file == 0U && info.source_bulk_offset_in_file == 0 &&
              info.source_bulk_payload_size == kTrailerRawSize &&
              info.source_bulk_requires_trailer_lookup == 1U);
        CHECK(std::memcmp(info.source_bulk_payload_content_id, content_id.data(),
                          content_id.size()) == 0);
        CHECK(info.has_source_bulk_trailer_entry == 1U &&
              info.source_bulk_trailer_entry_index == 1);

        package->package.trailer.entries[1].identifier = other_id;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_texture_export(package.get(), 0U, 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_source_bulk_prefix == 1U && info.source_bulk_requires_trailer_lookup == 1U &&
              info.has_source_bulk_trailer_entry == 0U &&
              info.source_bulk_trailer_entry_index == kNoTrailerEntryIndex);

        std::vector<std::uint8_t> inline_source;
        append_editor_bulk_prefix(inline_source, 0U, content_id, kOffsetRawSize, true,
                                  static_cast<std::int64_t>(inline_offset), swap);
        CHECK(inline_source.size() == kEditorBulkOffsetPrefixBytes);
        payload = build_texture2d_payload_with_source(inline_source, swap, script_end);
        PackageOwner inline_package = make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(inline_package != nullptr);
        if (inline_package != nullptr) {
            inline_package->package.byte_swapped = swap;
            inline_package->package.summary.byte_swapped = swap;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(inline_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_bulk_prefix == 1U &&
                  info.source_bulk_branch ==
                      static_cast<std::uint32_t>(UASSET_EDITOR_BULK_BRANCH_SELF_CONTAINED_INLINE));
            CHECK(info.source_bulk_flags == 0U && info.has_source_bulk_offset_in_file == 1U &&
                  info.source_bulk_offset_in_file == static_cast<std::int64_t>(inline_offset) &&
                  info.source_bulk_payload_size == kOffsetRawSize &&
                  info.source_bulk_requires_trailer_lookup == 0U &&
                  info.has_source_bulk_trailer_entry == 0U &&
                  info.source_bulk_trailer_entry_index == kNoTrailerEntryIndex);
            CHECK(std::memcmp(info.source_bulk_payload_content_id, content_id.data(),
                              content_id.size()) == 0);
        }

        const std::uint64_t additional_offset = inline_offset + kAdditionalDataOffsetDelta;
        std::vector<std::uint8_t> additional_source;
        append_editor_bulk_prefix(additional_source, 0U, content_id, kOffsetRawSize, true,
                                  static_cast<std::int64_t>(additional_offset), swap);
        payload = build_texture2d_payload_with_source(additional_source, swap, script_end);
        PackageOwner additional_package =
            make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(additional_package != nullptr);
        if (additional_package != nullptr) {
            additional_package->package.byte_swapped = swap;
            additional_package->package.summary.byte_swapped = swap;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(additional_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_bulk_prefix == 1U &&
                  info.source_bulk_branch ==
                      static_cast<std::uint32_t>(UASSET_EDITOR_BULK_BRANCH_ADDITIONAL_DATA));
            CHECK(info.has_source_bulk_offset_in_file == 1U &&
                  info.source_bulk_offset_in_file == static_cast<std::int64_t>(additional_offset) &&
                  info.source_bulk_payload_size == kOffsetRawSize);
        }

        std::vector<std::uint8_t> legacy_source;
        append_editor_bulk_prefix(
            legacy_source, kEditorBulkLegacyFlag | kEditorBulkLegacyCompressedFlag, content_id,
            kOffsetRawSize, true, static_cast<std::int64_t>(inline_offset), swap);
        payload = build_texture2d_payload_with_source(legacy_source, swap, script_end);
        PackageOwner legacy_package = make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(legacy_package != nullptr);
        if (legacy_package != nullptr) {
            legacy_package->package.byte_swapped = swap;
            legacy_package->package.summary.byte_swapped = swap;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(legacy_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_bulk_prefix == 1U &&
                  info.source_bulk_branch ==
                      static_cast<std::uint32_t>(UASSET_EDITOR_BULK_BRANCH_LEGACY_REFERENCE));
            CHECK(info.source_bulk_flags ==
                      (kEditorBulkLegacyFlag | kEditorBulkLegacyCompressedFlag) &&
                  info.has_source_bulk_offset_in_file == 1U &&
                  info.source_bulk_offset_in_file == static_cast<std::int64_t>(inline_offset) &&
                  info.source_bulk_payload_size == kOffsetRawSize);
        }
    }
}

bool source_bulk_is_default(const uasset_texture_export_inspection& info) {
    if (info.has_source_bulk_prefix != 0U || info.source_bulk_branch != 0U ||
        info.source_bulk_flags != 0U || info.has_source_bulk_offset_in_file != 0U ||
        info.source_bulk_offset_in_file != 0 || info.source_bulk_payload_size != 0 ||
        info.source_bulk_requires_trailer_lookup != 0U ||
        info.has_source_bulk_trailer_entry != 0U ||
        info.source_bulk_trailer_entry_index != kNoTrailerEntryIndex) {
        return false;
    }
    for (std::size_t index = 0U; index < 20U; ++index) {
        if (info.source_bulk_payload_content_id[index] != 0U) {
            return false;
        }
    }
    return true;
}

void test_source_bulk_fallback() {
    for (int swapped_value = 0; swapped_value <= 1; ++swapped_value) {
        const bool swap = swapped_value != 0;
        std::vector<std::vector<std::uint8_t>> sources;
        sources.emplace_back(4U, 0xAAU);
        sources.emplace_back(kEditorBulkOffsetPrefixBytes, 0xFFU);
        std::vector<std::uint8_t> unknown_placement;
        append_editor_bulk_prefix(unknown_placement, 0U, make_content_id(0x40U), 10, true, -5,
                                  swap);
        sources.push_back(unknown_placement);
        std::vector<std::uint8_t> conflicting_flags;
        append_editor_bulk_prefix(conflicting_flags,
                                  kEditorBulkTrailerFlag | kEditorBulkVirtualizedFlag,
                                  make_content_id(0x40U), 20, false, 0, swap);
        sources.push_back(conflicting_flags);
        std::vector<std::uint8_t> compressed_without_legacy;
        append_editor_bulk_prefix(compressed_without_legacy, kEditorBulkLegacyCompressedFlag,
                                  make_content_id(0x40U), 64, true, 512, swap);
        sources.push_back(compressed_without_legacy);
        std::vector<std::uint8_t> trailing_extra;
        append_editor_bulk_prefix(trailing_extra, kEditorBulkTrailerFlag, make_content_id(0x40U),
                                  kTrailerRawSize, false, 0, swap);
        trailing_extra.push_back(0U);
        sources.push_back(trailing_extra);
        for (const std::vector<std::uint8_t>& source : sources) {
            std::size_t script_end = 0U;
            const std::vector<std::uint8_t> payload =
                build_texture2d_payload_with_source(source, swap, script_end);
            PackageOwner package = make_engine_texture_package("Texture2D", payload, script_end);
            CHECK(package != nullptr);
            if (package == nullptr) {
                continue;
            }
            package->package.byte_swapped = swap;
            package->package.summary.byte_swapped = swap;
            uasset_texture_export_inspection info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(package.get(), 0U, 0U, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.has_source_property == 1U &&
                  info.source_value_size == static_cast<std::uint64_t>(source.size()));
            CHECK(info.has_texture_prefix == 1U && info.b_cooked == 0U);
            CHECK(source_bulk_is_default(info));
        }
    }
}

void test_source_bulk_schema_gate() {
    for (int swapped_value = 0; swapped_value <= 1; ++swapped_value) {
        const bool swap = swapped_value != 0;
        const std::array<std::uint8_t, 20> content_id = make_content_id(0x40U);
        std::vector<std::uint8_t> valid_prefix;
        append_editor_bulk_prefix(valid_prefix, kEditorBulkTrailerFlag, content_id, kTrailerRawSize,
                                  false, 0, swap);
        CHECK(valid_prefix.size() == kEditorBulkFixedPrefixBytes);

        std::vector<std::uint8_t> int_source_tags;
        put_blob_tag_order(int_source_tags, kSourcePropertyNameIndex, kIntPropertyNameIndex,
                           valid_prefix, swap);
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> payload =
            build_texture2d_payload_with_tags(int_source_tags, swap, script_end);
        PackageOwner int_source_package =
            make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(int_source_package != nullptr);
        if (int_source_package != nullptr) {
            int_source_package->package.byte_swapped = swap;
            int_source_package->package.summary.byte_swapped = swap;
            uasset_texture_export_inspection info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(int_source_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_property == 1U &&
                  info.source_value_size == static_cast<std::uint64_t>(valid_prefix.size()));
            CHECK(source_bulk_is_default(info));
        }

        std::vector<std::uint8_t> wrong_struct_tags;
        put_struct_blob_tag_order(wrong_struct_tags, kSourcePropertyNameIndex,
                                  kOtherStructNameIndex, kEnginePackageNameIndex, valid_prefix,
                                  swap);
        payload = build_texture2d_payload_with_tags(wrong_struct_tags, swap, script_end);
        PackageOwner wrong_struct_package =
            make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(wrong_struct_package != nullptr);
        if (wrong_struct_package != nullptr) {
            wrong_struct_package->package.byte_swapped = swap;
            wrong_struct_package->package.summary.byte_swapped = swap;
            uasset_texture_export_inspection info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(wrong_struct_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_property == 1U &&
                  info.source_value_size == static_cast<std::uint64_t>(valid_prefix.size()));
            CHECK(source_bulk_is_default(info));
        }

        std::vector<std::uint8_t> other_name_tags;
        put_struct_blob_tag_order(other_name_tags, kAssetImportDataPropertyNameIndex,
                                  kTextureSourceStructNameIndex, kEnginePackageNameIndex,
                                  valid_prefix, swap);
        payload = build_texture2d_payload_with_tags(other_name_tags, swap, script_end);
        PackageOwner other_name_package =
            make_engine_texture_package("Texture2D", payload, script_end);
        CHECK(other_name_package != nullptr);
        if (other_name_package != nullptr) {
            other_name_package->package.byte_swapped = swap;
            other_name_package->package.summary.byte_swapped = swap;
            uasset_texture_export_inspection info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_texture_export(other_name_package.get(), 0U, 0U, &info,
                                                        nullptr) == UASSET_OK);
            CHECK(info.has_source_property == 0U && info.has_asset_import_data_property == 1U &&
                  info.asset_import_data_value_size ==
                      static_cast<std::uint64_t>(valid_prefix.size()));
            CHECK(source_bulk_is_default(info));
        }
    }
}

} // namespace

int main() {
    test_texture_base_decode();
    test_texture2d_decode();
    test_tagged_metadata_property_spans_both_endian();
    test_package_texture_exports();
    test_source_bulk_classification();
    test_source_bulk_fallback();
    test_source_bulk_schema_gate();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.texture_readers\n";
        return 0;
    }
    std::cerr << GFailures << " texture reader check(s) failed\n";
    return 1;
}

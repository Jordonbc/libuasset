#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kByteBits = 8U;
constexpr std::uint32_t kWordBits = 32U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kInvalidHugeCount = 0x7FFFFFFFU;
constexpr std::uint32_t kSentinelStructSize = 0xAAAAAAAAU;
constexpr std::int32_t kSentinelWord = 99;
constexpr std::uint32_t kSentinelFlags = 0xDEADBEEFU;
constexpr std::int32_t kSentinelIndex = 99;
constexpr std::uint32_t kOutOfRangeObjectIndex = 99U;
constexpr std::uint32_t kOutOfRangeLodIndex = 1U;
constexpr std::uint32_t kInvalidBitsetKind = 99U;

constexpr std::uint32_t kExpectedNameCount = 24U;
constexpr std::uint32_t kExpectedThumbnailCount = 1U;
constexpr std::uint32_t kThumbnailWidth = 64;
constexpr std::uint32_t kThumbnailHeight = 32;
constexpr std::uint32_t kThumbnailCompressedSize = 4U;
constexpr const char* kThumbnailClassName = "Blueprint";
constexpr const char* kThumbnailObjectPath = "TestAsset";

constexpr std::int32_t kWorldTilePositionX = 1;
constexpr std::int32_t kWorldTilePositionY = 2;
constexpr std::int32_t kWorldTilePositionZ = 3;
constexpr float kWorldTileBounds[6] = {-1.0F, -2.0F, -3.5F, 4.5F, 5.5F, 6.5F};
constexpr std::int32_t kWorldTileLayerReserved0 = 11;
constexpr std::int32_t kWorldTileLayerReserved1X = 22;
constexpr std::int32_t kWorldTileLayerReserved1Y = 33;
constexpr std::int32_t kWorldTileLayerStreamingDistance = 44;
constexpr std::int32_t kWorldTileZOrder = 88;
constexpr std::uint32_t kExpectedWorldTileLodCount = 1U;
constexpr std::int32_t kWorldTileLodRelativeDistance = 55;
constexpr float kWorldTileLodReserved0 = 0.5F;
constexpr float kWorldTileLodReserved1 = -0.25F;
constexpr std::int32_t kWorldTileLodReserved2 = 66;
constexpr std::int32_t kWorldTileLodReserved3 = 77;
constexpr const char* kWorldTileLayerName = "LayerA";
constexpr const char* kWorldTileParentName = "ParentTile";

constexpr std::uint32_t kExpectedRegistryObjectCount = 1U;
constexpr std::uint32_t kExpectedRegistryTagCount = 2U;
constexpr const char* kRegistryObjectPath = "/Game/Test/TestAsset";
constexpr const char* kRegistryClassName = "Blueprint";
constexpr const char* kRegistryTag0Key = "TagA";
constexpr const char* kRegistryTag0Value = "ValA";
constexpr const char* kRegistryTag1Key = "TagB";
constexpr const char* kRegistryTag1Value = "ValB";
constexpr std::uint32_t kExpectedBitsetWordCount = 1U;
constexpr std::uint32_t kExpectedImportUsedWord = 0x2AU;
constexpr std::uint32_t kExpectedSoftPackageUsedWord = 1U;
constexpr std::uint32_t kExpectedExtraDependencyCount = 1U;
constexpr std::int32_t kExpectedExtraDependencyNameIndex = 16;
constexpr std::int32_t kExpectedExtraDependencyNameNumber = 0;
constexpr std::uint32_t kExpectedExtraDependencyFlags = 3U;

constexpr std::size_t kWorldTileLayerStringOffset = 36U;
constexpr std::size_t kRegistryDependencyOffsetSize = 8U;
constexpr std::int32_t kOverLimitThumbnailCount = 5;
constexpr std::uint32_t kThumbnailEntryLimit = 4U;
constexpr std::int32_t kOverLimitRegistryObjectCount = 25;
constexpr std::uint32_t kRegistryEntryLimit = 24U;

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t shift = 0U; shift < kWordBits; shift += kByteBits) {
        bytes[offset + shift / kByteBits] = static_cast<std::uint8_t>((value >> shift) & kByteMask);
    }
}

void patch_i32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value) {
    patch_u32(bytes, offset, static_cast<std::uint32_t>(value));
}

void patch_i64_zero(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    patch_u32(bytes, offset, 0U);
    patch_u32(bytes, offset + sizeof(std::uint32_t), 0U);
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

bool find_section(uasset_package* package, const char* wanted, uasset_section_info& out) {
    const std::uint32_t count = uasset_package_section_count(package);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string name{};
        uasset_section_info info{};
        uasset_error error{};
        if (uasset_package_get_section(package, index, &name, &info, &error) != UASSET_OK) {
            return false;
        }
        const bool match = name.data != nullptr && std::string(name.data) == wanted;
        uasset_string_release(&name);
        if (match) {
            out = info;
            return true;
        }
    }
    return false;
}

void check_selected_thumbnail(uasset_package_inspection* inspection, uasset_error& error) {
    CHECK(uasset_package_inspection_thumbnail_count(inspection) == kExpectedThumbnailCount);
    uasset_thumbnail_info info{};
    uasset_string class_name{};
    uasset_string object_path{};
    CHECK(uasset_package_inspection_get_thumbnail(inspection, 0U, &info, &class_name, &object_path,
                                              &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.width == static_cast<std::int32_t>(kThumbnailWidth));
    CHECK(info.height == static_cast<std::int32_t>(kThumbnailHeight));
    CHECK(info.is_jpeg != 0U);
    CHECK(info.original_file_offset > 0);
    CHECK(info.compressed_size == kThumbnailCompressedSize);
    CHECK(info.payload_offset == static_cast<std::uint64_t>(info.original_file_offset));
    CHECK(take_string(class_name) == kThumbnailClassName);
    CHECK(take_string(object_path) == kThumbnailObjectPath);
}

void check_selected_world_tile(uasset_package_inspection* inspection, uasset_error& error) {
    CHECK(uasset_package_inspection_world_tile_lod_count(inspection) == kExpectedWorldTileLodCount);
    uasset_world_tile_info info{};
    uasset_string layer_name{};
    uasset_string parent_name{};
    CHECK(uasset_package_inspection_world_tile_info(inspection, &info, &layer_name, &parent_name,
                                                &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.present != 0U);
    CHECK(info.position_x == kWorldTilePositionX);
    CHECK(info.position_y == kWorldTilePositionY);
    CHECK(info.position_z == kWorldTilePositionZ);
    for (std::size_t index = 0U; index < 6U; ++index) {
        CHECK(info.bounds[index] == kWorldTileBounds[index]);
    }
    CHECK(info.layer_reserved0 == kWorldTileLayerReserved0);
    CHECK(info.layer_reserved1_x == kWorldTileLayerReserved1X);
    CHECK(info.layer_reserved1_y == kWorldTileLayerReserved1Y);
    CHECK(info.layer_streaming_distance == kWorldTileLayerStreamingDistance);
    CHECK(info.z_order == kWorldTileZOrder);
    CHECK(info.lod_count == kExpectedWorldTileLodCount);
    CHECK(info.hide_in_tile_view != 0U);
    CHECK(info.layer_distance_streaming_enabled != 0U);
    CHECK(take_string(layer_name) == kWorldTileLayerName);
    CHECK(take_string(parent_name) == kWorldTileParentName);

    uasset_world_tile_lod_info lod{};
    CHECK(uasset_package_inspection_get_world_tile_lod(inspection, 0U, &lod, &error) == UASSET_OK);
    CHECK(lod.struct_size == static_cast<std::uint32_t>(sizeof(lod)));
    CHECK(lod.relative_streaming_distance == kWorldTileLodRelativeDistance);
    CHECK(lod.reserved0 == kWorldTileLodReserved0);
    CHECK(lod.reserved1 == kWorldTileLodReserved1);
    CHECK(lod.reserved2 == kWorldTileLodReserved2);
    CHECK(lod.reserved3 == kWorldTileLodReserved3);
}

void check_selected_asset_registry(uasset_package_inspection* inspection, uasset_error& error) {
    CHECK(uasset_package_inspection_asset_registry_object_count(inspection) ==
          kExpectedRegistryObjectCount);
    uasset_string object_path{};
    uasset_string class_name{};
    std::uint32_t tag_count = 0U;
    CHECK(uasset_package_inspection_get_asset_registry_object(inspection, 0U, &object_path, &class_name,
                                                          &tag_count, &error) == UASSET_OK);
    CHECK(take_string(object_path) == kRegistryObjectPath);
    CHECK(take_string(class_name) == kRegistryClassName);
    CHECK(tag_count == kExpectedRegistryTagCount);
    uasset_string key{};
    uasset_string value{};
    CHECK(uasset_package_inspection_get_asset_registry_tag(inspection, 0U, 0U, &key, &value, &error) ==
          UASSET_OK);
    CHECK(take_string(key) == kRegistryTag0Key);
    CHECK(take_string(value) == kRegistryTag0Value);
    CHECK(uasset_package_inspection_get_asset_registry_tag(inspection, 0U, 1U, &key, &value, &error) ==
          UASSET_OK);
    CHECK(take_string(key) == kRegistryTag1Key);
    CHECK(take_string(value) == kRegistryTag1Value);
    CHECK(uasset_package_inspection_asset_registry_bitset_word_count(
              inspection, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME) ==
          kExpectedBitsetWordCount);
    CHECK(uasset_package_inspection_asset_registry_bitset_word_count(
              inspection, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME) ==
          kExpectedBitsetWordCount);
    std::uint32_t word = 0U;
    CHECK(uasset_package_inspection_get_asset_registry_bitset_word(
              inspection, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &word, &error) ==
          UASSET_OK);
    CHECK(word == kExpectedImportUsedWord);
    CHECK(uasset_package_inspection_get_asset_registry_bitset_word(
              inspection, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 0U, &word, &error) ==
          UASSET_OK);
    CHECK(word == kExpectedSoftPackageUsedWord);
    CHECK(uasset_package_inspection_asset_registry_extra_dependency_count(inspection) ==
          kExpectedExtraDependencyCount);
    uasset_name_ref dependency_name{};
    std::uint32_t flags = 0U;
    CHECK(uasset_package_inspection_get_asset_registry_extra_dependency(
              inspection, 0U, &dependency_name, &flags, &error) == UASSET_OK);
    CHECK(dependency_name.index == kExpectedExtraDependencyNameIndex);
    CHECK(dependency_name.number == kExpectedExtraDependencyNameNumber);
    CHECK(flags == kExpectedExtraDependencyFlags);
}

void test_selected_values() {
    const std::vector<std::uint8_t> package = test_fixtures::build_metadata_rich_package();
    uasset_error error{};

    uasset_package_inspection* thumbnails = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS),
        nullptr, &error);
    CHECK(thumbnails != nullptr);
    if (thumbnails != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(thumbnails, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS));
        CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS));
        CHECK(summary.has_thumbnail_table == 1U);
        CHECK(uasset_package_inspection_name_count(thumbnails) == 0U);
        check_selected_thumbnail(thumbnails, error);
        uasset_package_inspection_release(thumbnails);
    }

    uasset_package_inspection* world_tile = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO),
        nullptr, &error);
    CHECK(world_tile != nullptr);
    if (world_tile != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(world_tile, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO));
        CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO));
        CHECK(summary.has_world_tile_info == 1U);
        CHECK(uasset_package_inspection_name_count(world_tile) == 0U);
        check_selected_world_tile(world_tile, error);
        uasset_package_inspection_release(world_tile);
    }

    uasset_package_inspection* registry = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY),
        nullptr, &error);
    CHECK(registry != nullptr);
    if (registry != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(registry, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_ASSET_REGISTRY));
        CHECK(summary.has_asset_registry_data == 1U);
        CHECK(uasset_package_inspection_name_count(registry) == kExpectedNameCount);
        check_selected_asset_registry(registry, error);
        uasset_package_inspection_release(registry);
    }

    uasset_package_inspection* all = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(all != nullptr);
    if (all != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(all, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_ALL));
        CHECK(summary.has_thumbnail_table == 1U);
        CHECK(summary.has_asset_registry_data == 1U);
        CHECK(summary.has_world_tile_info == 1U);
        check_selected_thumbnail(all, error);
        check_selected_world_tile(all, error);
        check_selected_asset_registry(all, error);
        uasset_package_inspection_release(all);
    }
}

void test_selected_unselected_failures() {
    const std::vector<std::uint8_t> base = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    uasset_package* full = uasset_package_open_memory(base.data(), base.size(), nullptr, &error);
    CHECK(full != nullptr);
    if (full == nullptr) {
        return;
    }
    uasset_section_info thumbnail_section{};
    uasset_section_info registry_section{};
    uasset_section_info world_tile_section{};
    CHECK(find_section(full, "thumbnail table", thumbnail_section));
    CHECK(find_section(full, "asset registry", registry_section));
    CHECK(find_section(full, "world tile info", world_tile_section));
    CHECK(thumbnail_section.present && thumbnail_section.size >= 12U);
    CHECK(registry_section.present && registry_section.size >= 16U);
    CHECK(world_tile_section.present && world_tile_section.size >= 76U);
    uasset_package_release(full);

    std::vector<std::uint8_t> bad_thumbnails = base;
    patch_u32(bad_thumbnails, thumbnail_section.offset, kInvalidHugeCount);
    uasset_package_inspection* world_tile_with_bad_thumbnails = uasset_package_inspection_open_memory(
        bad_thumbnails.data(), bad_thumbnails.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO), nullptr, &error);
    CHECK(world_tile_with_bad_thumbnails != nullptr);
    if (world_tile_with_bad_thumbnails != nullptr) {
        CHECK(uasset_package_inspection_thumbnail_count(world_tile_with_bad_thumbnails) == 0U);
        check_selected_world_tile(world_tile_with_bad_thumbnails, error);
        uasset_package_inspection_release(world_tile_with_bad_thumbnails);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(bad_thumbnails.data(), bad_thumbnails.size(),
                                            static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS),
                                            nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_world_tile = base;
    patch_u32(bad_world_tile, world_tile_section.offset + kWorldTileLayerStringOffset,
              kInvalidHugeCount);
    uasset_package_inspection* thumbnails_with_bad_world_tile = uasset_package_inspection_open_memory(
        bad_world_tile.data(), bad_world_tile.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS), nullptr, &error);
    CHECK(thumbnails_with_bad_world_tile != nullptr);
    if (thumbnails_with_bad_world_tile != nullptr) {
        CHECK(uasset_package_inspection_world_tile_lod_count(thumbnails_with_bad_world_tile) == 0U);
        check_selected_thumbnail(thumbnails_with_bad_world_tile, error);
        uasset_package_inspection_release(thumbnails_with_bad_world_tile);
    }
    error = {};
    CHECK(
        uasset_package_inspection_open_memory(bad_world_tile.data(), bad_world_tile.size(),
                                          static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO),
                                          nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_registry = base;
    patch_i64_zero(bad_registry, registry_section.offset);
    uasset_package_inspection* thumbnails_with_bad_registry = uasset_package_inspection_open_memory(
        bad_registry.data(), bad_registry.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS), nullptr, &error);
    CHECK(thumbnails_with_bad_registry != nullptr);
    if (thumbnails_with_bad_registry != nullptr) {
        CHECK(uasset_package_inspection_asset_registry_object_count(thumbnails_with_bad_registry) ==
              0U);
        check_selected_thumbnail(thumbnails_with_bad_registry, error);
        uasset_package_inspection_release(thumbnails_with_bad_registry);
    }
    error = {};
    CHECK(
        uasset_package_inspection_open_memory(bad_registry.data(), bad_registry.size(),
                                          static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY),
                                          nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> over_limit_thumbnails = base;
    patch_i32(over_limit_thumbnails, thumbnail_section.offset, kOverLimitThumbnailCount);
    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_section_entries = kThumbnailEntryLimit;
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              over_limit_thumbnails.data(), over_limit_thumbnails.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS), &limits, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);
    uasset_package_inspection* world_tile_with_limit = uasset_package_inspection_open_memory(
        over_limit_thumbnails.data(), over_limit_thumbnails.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO), &limits, &error);
    CHECK(world_tile_with_limit != nullptr);
    if (world_tile_with_limit != nullptr) {
        check_selected_world_tile(world_tile_with_limit, error);
        uasset_package_inspection_release(world_tile_with_limit);
    }

    std::vector<std::uint8_t> over_limit_registry = base;
    patch_i32(over_limit_registry, registry_section.offset + kRegistryDependencyOffsetSize,
              kOverLimitRegistryObjectCount);
    uasset_parse_limits_init(&limits);
    limits.max_section_entries = kRegistryEntryLimit;
    error = {};
    CHECK(
        uasset_package_inspection_open_memory(over_limit_registry.data(), over_limit_registry.size(),
                                          static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY),
                                          &limits, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);
    uasset_package_inspection* thumbnails_with_limit = uasset_package_inspection_open_memory(
        over_limit_registry.data(), over_limit_registry.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS), &limits, &error);
    CHECK(thumbnails_with_limit != nullptr);
    if (thumbnails_with_limit != nullptr) {
        check_selected_thumbnail(thumbnails_with_limit, error);
        uasset_package_inspection_release(thumbnails_with_limit);
    }
}

void test_invalid_arguments() {
    const std::vector<std::uint8_t> package = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    CHECK(uasset_package_inspection_thumbnail_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_world_tile_lod_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_asset_registry_object_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_asset_registry_bitset_word_count(
              nullptr, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME) == 0U);
    CHECK(uasset_package_inspection_asset_registry_extra_dependency_count(nullptr) == 0U);

    uasset_package_inspection* names_only = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES), nullptr,
        &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        uasset_thumbnail_info thumbnail_info{};
        std::memset(&thumbnail_info, 0xAA, sizeof(thumbnail_info));
        uasset_string class_name{};
        uasset_string object_path{};
        CHECK(uasset_package_inspection_get_thumbnail(names_only, 0U, &thumbnail_info, &class_name,
                                                  &object_path,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(thumbnail_info.struct_size == kSentinelStructSize);
        CHECK(class_name.data == nullptr && object_path.data == nullptr);
        CHECK(std::string(error.message).find("was not loaded") != std::string::npos);

        uasset_world_tile_info tile_info{};
        std::memset(&tile_info, 0xAA, sizeof(tile_info));
        uasset_string layer_name{};
        uasset_string parent_name{};
        CHECK(uasset_package_inspection_world_tile_info(names_only, &tile_info, &layer_name,
                                                    &parent_name,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(tile_info.struct_size == kSentinelStructSize);
        CHECK(layer_name.data == nullptr && parent_name.data == nullptr);

        uasset_world_tile_lod_info lod_info{};
        std::memset(&lod_info, 0xAA, sizeof(lod_info));
        CHECK(uasset_package_inspection_get_world_tile_lod(names_only, 0U, &lod_info, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(lod_info.struct_size == kSentinelStructSize);

        std::uint32_t tag_count = static_cast<std::uint32_t>(kSentinelWord);
        uasset_string registry_path{};
        uasset_string registry_class{};
        CHECK(uasset_package_inspection_get_asset_registry_object(names_only, 0U, &registry_path,
                                                              &registry_class, &tag_count,
                                                              &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(registry_path.data == nullptr && registry_class.data == nullptr);
        CHECK(tag_count == static_cast<std::uint32_t>(kSentinelWord));

        uasset_string key{};
        uasset_string value{};
        CHECK(uasset_package_inspection_get_asset_registry_tag(names_only, 0U, 0U, &key, &value,
                                                           &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(key.data == nullptr && value.data == nullptr);

        std::uint32_t word = static_cast<std::uint32_t>(kSentinelWord);
        CHECK(uasset_package_inspection_get_asset_registry_bitset_word(
                  names_only, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &word, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(word == static_cast<std::uint32_t>(kSentinelWord));

        uasset_name_ref dependency_name{kSentinelIndex, kSentinelIndex};
        std::uint32_t flags = kSentinelFlags;
        CHECK(uasset_package_inspection_get_asset_registry_extra_dependency(
                  names_only, 0U, &dependency_name, &flags, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(dependency_name.index == kSentinelIndex && dependency_name.number == kSentinelIndex);
        CHECK(flags == kSentinelFlags);
        uasset_package_inspection_release(names_only);
    }

    uasset_package_inspection* all = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(all != nullptr);
    if (all != nullptr) {
        uasset_thumbnail_info thumbnail_info{};
        std::memset(&thumbnail_info, 0xAA, sizeof(thumbnail_info));
        uasset_string class_name{};
        uasset_string object_path{};
        CHECK(uasset_package_inspection_get_thumbnail(all, kOutOfRangeObjectIndex, &thumbnail_info,
                                                  &class_name, &object_path,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(thumbnail_info.struct_size == kSentinelStructSize);
        CHECK(class_name.data == nullptr && object_path.data == nullptr);

        uasset_world_tile_lod_info lod_info{};
        std::memset(&lod_info, 0xAA, sizeof(lod_info));
        CHECK(uasset_package_inspection_get_world_tile_lod(all, kOutOfRangeLodIndex, &lod_info,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(lod_info.struct_size == kSentinelStructSize);

        std::uint32_t tag_count = static_cast<std::uint32_t>(kSentinelWord);
        uasset_string registry_path{};
        uasset_string registry_class{};
        CHECK(uasset_package_inspection_get_asset_registry_object(
                  all, kOutOfRangeObjectIndex, &registry_path, &registry_class, &tag_count,
                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(tag_count == static_cast<std::uint32_t>(kSentinelWord));
        CHECK(registry_path.data == nullptr && registry_class.data == nullptr);

        uasset_string key{};
        uasset_string value{};
        CHECK(uasset_package_inspection_get_asset_registry_tag(all, 0U, kExpectedRegistryTagCount, &key,
                                                           &value,
                                                           &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(key.data == nullptr && value.data == nullptr);

        std::uint32_t word = static_cast<std::uint32_t>(kSentinelWord);
        CHECK(uasset_package_inspection_asset_registry_bitset_word_count(
                  all, static_cast<uasset_asset_registry_bitset>(kInvalidBitsetKind)) == 0U);
        CHECK(uasset_package_inspection_get_asset_registry_bitset_word(
                  all, static_cast<uasset_asset_registry_bitset>(kInvalidBitsetKind), 0U, &word,
                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(word == static_cast<std::uint32_t>(kSentinelWord));
        CHECK(uasset_package_inspection_get_asset_registry_bitset_word(
                  all, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, kExpectedBitsetWordCount,
                  &word, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(word == static_cast<std::uint32_t>(kSentinelWord));

        uasset_name_ref dependency_name{kSentinelIndex, kSentinelIndex};
        std::uint32_t flags = kSentinelFlags;
        CHECK(uasset_package_inspection_get_asset_registry_extra_dependency(
                  all, kOutOfRangeObjectIndex, &dependency_name, &flags, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(dependency_name.index == kSentinelIndex && dependency_name.number == kSentinelIndex);
        CHECK(flags == kSentinelFlags);
        uasset_package_inspection_release(all);
    }
}

void test_swapped_selection() {
    const std::vector<std::uint8_t> swapped = test_fixtures::build_metadata_rich_package_swapped();
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        swapped.data(), swapped.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        std::cerr << "swapped inspection failed: " << error.message << "\n";
        return;
    }
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    CHECK(summary.byte_swapped == 1U);
    check_selected_thumbnail(inspection, error);
    check_selected_world_tile(inspection, error);
    check_selected_asset_registry(inspection, error);
    uasset_package_inspection_release(inspection);
}

} // namespace

int main() {
    test_selected_values();
    test_selected_unselected_failures();
    test_invalid_arguments();
    test_swapped_selection();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_world_registry\n";
        return 0;
    }
    std::cerr << GFailures << " section inspection world/registry check(s) failed\n";
    return 1;
}

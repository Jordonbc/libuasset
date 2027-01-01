// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

int GFailures = 0;

constexpr std::size_t GUnchangedAnimationConsumed = 77U;
constexpr std::size_t GUnchangedTileConsumed = 99U;
constexpr std::size_t GUnchangedNativeConsumed = 88U;
constexpr std::int32_t GMalformedCurveCount = 8;
constexpr std::int32_t GMalformedLodNameCount = 5;
constexpr std::int32_t GMalformedLevelCount = 5;
constexpr std::int32_t GMalformedGeneratedNameCount = 4;
constexpr std::int32_t GMalformedDataTableRowCount = 4;
constexpr std::size_t GNameRefBytes = 8U;
constexpr std::size_t GPositionBytes = 8U;
constexpr std::size_t GBoundsBytes = 24U;
constexpr std::size_t GZeroFourByteFields = 16U;
constexpr unsigned GShift24 = 24U;
constexpr unsigned GShift16 = 16U;
constexpr unsigned GShift8 = 8U;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((raw >> GShift24) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((raw >> GShift16) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((raw >> GShift8) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(raw & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(raw & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((raw >> GShift8) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((raw >> GShift16) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((raw >> GShift24) & 0xFFU));
    }
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

void test_animation_curve_name_bounds() {
    for (const bool swapped : {false, true}) {
        for (const bool ddc_curve_names : {false, true}) {
            std::vector<std::uint8_t> bytes;
            append_i32(bytes, 0, swapped);
            append_i32(bytes, 0, swapped);
            append_i32(bytes, GMalformedCurveCount, swapped);
            uasset_anim_compressed_header_info info = {};
            std::size_t consumed = GUnchangedAnimationConsumed;
            uasset_error error = {};
            const uasset_status status = uasset_anim_compressed_header_decode(
                swapped ? 1U : 0U, bytes.data(), bytes.size(), ddc_curve_names ? 1U : 0U, 0U, &info,
                &consumed, &error);
            CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(consumed == GUnchangedAnimationConsumed && info.struct_size == 0U);
            CHECK(std::string(error.section) == "asset-animation");
            CHECK(std::string(error.message).find("Curve name array is truncated") !=
                  std::string::npos);
        }
    }
}

void test_world_composition_lod_name_bounds() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> bytes;
        append_zeros(bytes, GNameRefBytes);                 // PackageName FName
        append_zeros(bytes, GPositionBytes);                // Position X/Y
        append_zeros(bytes, GBoundsBytes);                  // Bounds
        append_i32(bytes, 0, swapped);                      // Empty layer FString
        append_zeros(bytes, GZeroFourByteFields);           // Layer numeric fields
        append_i32(bytes, 0, swapped);                      // bDistanceStreamingEnabled
        append_i32(bytes, 0, swapped);                      // LOD entry count
        append_i32(bytes, 0, swapped);                      // ZOrder
        append_i32(bytes, GMalformedLodNameCount, swapped); // LOD names, no entries
        uasset_world_composition_tile* tile = nullptr;
        std::size_t consumed = GUnchangedTileConsumed;
        uasset_error error = {};
        const uasset_status status = uasset_world_composition_tile_decode(
            swapped ? 1U : 0U, bytes.data(), bytes.size(), 0U, &tile, &consumed, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(tile == nullptr && consumed == GUnchangedTileConsumed);
        CHECK(std::string(error.section) == "world-composition");
        CHECK(std::string(error.message).find("LOD package names are truncated") !=
              std::string::npos);
    }
}

void test_world_levels_count_bounds() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> payload;
        append_i32(payload, 0, swapped);                    // No object lazy GUID
        append_i32(payload, -1, swapped);                   // PersistentLevel import ref
        append_i32(payload, GMalformedLevelCount, swapped); // Levels count with no entries
        world_asset_fixture::PackageOwner package =
            world_asset_fixture::make_class_package("/Script/Engine", "World", payload, 0);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        uasset_world_native* native = nullptr;
        uasset_error error = {};
        const uasset_status status = uasset_package_decode_world_native(
            package.get(), 0U, UASSET_WORLD_ARCHIVE_NON_LOADING, &native, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(native == nullptr);
        CHECK(std::string(error.section) == "world-levels");
        CHECK(std::string(error.message).find("UWorld Levels array is truncated") !=
              std::string::npos);
        CHECK(std::string(error.path) == "World.Levels");
    }
}

void test_world_partition_generated_name_bounds() {
    for (const bool swapped : {false, true}) {
        world_asset_fixture::PackageOwner package =
            world_asset_fixture::make_class_package("/Script/Engine", "WorldPartition", {}, 0);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        std::vector<std::uint8_t> data;
        append_i32(data, -1, swapped);                           // DataLayerManager import ref
        append_i32(data, -1, swapped);                           // StreamingPolicy import ref
        append_i32(data, GMalformedGeneratedNameCount, swapped); // Names, no entries
        uasset_wp_native_state* state = nullptr;
        std::size_t consumed = GUnchangedNativeConsumed;
        uasset_error error = {};
        const uasset_status status = uasset_package_decode_world_partition_native(
            package.get(), data.data(), data.size(), UASSET_WP_NATIVE_ARCHIVE_PIE_DUPLICATE, 0U,
            &state, &consumed, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(state == nullptr && consumed == GUnchangedNativeConsumed);
        CHECK(std::string(error.section) == "wp-native");
        CHECK(std::string(error.message)
                  .find("GeneratedLevelStreamingPackageNames array is "
                        "truncated") != std::string::npos);
    }
}

void test_data_table_row_count_bounds() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> tail;
        append_i32(tail, GMalformedDataTableRowCount, swapped);
        std::size_t script_end = 0U;
        const std::vector<std::uint8_t> payload =
            world_asset_fixture::build_payload({}, tail, &script_end);
        world_asset_fixture::PackageOwner package = world_asset_fixture::make_class_package(
            "/Script/Engine", "DataTable", payload, static_cast<std::int64_t>(script_end));
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        uasset_data_table_rows* rows = nullptr;
        uasset_error error = {};
        const uasset_status status =
            uasset_package_decode_data_table_rows(package.get(), 0U, &rows, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(rows == nullptr);
        CHECK(std::string(error.section) == "data-table-rows");
        CHECK(std::string(error.message).find("DataTable row array is truncated") !=
              std::string::npos);
    }
}

} // namespace

int main() {
    test_animation_curve_name_bounds();
    test_world_composition_lod_name_bounds();
    test_world_levels_count_bounds();
    test_world_partition_generated_name_bounds();
    test_data_table_row_count_bounds();
    if (GFailures == 0) {
        std::printf("[PASS] unit.reader_framing_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d reader framing bounds check(s) failed\n", GFailures);
    return 1;
}

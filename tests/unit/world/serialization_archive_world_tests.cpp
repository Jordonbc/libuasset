// SPDX-License-Identifier: MPL-2.0

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_composition_codec.h"
#include "world/world_native_decode.h"
#include "world/world_partition_native_decode.h"
#include "world/world_serialization_internal.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace libuasset;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

struct Wire {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }
    void u32(std::uint32_t value) {
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }
    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }
    void f32(float value) {
        std::uint32_t bits = 0U;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }
    void f64(double value) {
        std::uint64_t bits = 0U;
        std::memcpy(&bits, &value, sizeof(bits));
        for (std::uint32_t index = 0U; index < 8U; ++index) {
            const std::uint32_t shift = swapped ? (7U - index) * 8U : index * 8U;
            bytes.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xFFU));
        }
    }
    void bool32(bool value) {
        u32(value ? 1U : 0U);
    }
    void name(std::int32_t index, std::int32_t number = 0) {
        i32(index);
        i32(number);
    }
    void guid(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
        u32(a);
        u32(b);
        u32(c);
        u32(d);
    }
    void fstring(const char* text) {
        const std::size_t length = std::strlen(text);
        i32(static_cast<std::int32_t>(length + 1U));
        bytes.insert(bytes.end(), text, text + length);
        bytes.push_back(0U);
    }
};

Package make_world_package(bool swapped, const char* class_name, std::vector<std::uint8_t> payload,
                           bool has_script_offsets, std::int64_t script_start,
                           std::int64_t script_end, std::int32_t ue5 = 1018) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions = PackageFileVersion{};
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = ue5;
    static const char* const names[] = {"None", "/Script/Engine", "Class", "Asset"};
    for (const char* name : names) {
        NameEntry entry;
        entry.name = FString::from_ascii(name);
        package.names.push_back(std::move(entry));
    }
    ImportEntry import;
    import.class_package = {0, 0};
    import.class_name = {0, 0};
    import.has_package_name = true;
    import.package_name = {1, 0};
    import.object_name = {2, 0};
    package.imports.push_back(import);
    NameEntry class_entry;
    class_entry.name = FString::from_ascii(class_name);
    package.names.push_back(std::move(class_entry));
    package.imports[0].object_name = {4, 0};
    ExportEntry export_entry;
    export_entry.class_index = -1;
    export_entry.object_name = {3, 0};
    export_entry.outer_index = 0;
    export_entry.serial_offset = 0;
    export_entry.serial_size = static_cast<std::int64_t>(payload.size());
    export_entry.has_script_offsets = has_script_offsets;
    export_entry.script_serialization_start_offset = script_start;
    export_entry.script_serialization_end_offset = script_end;
    package.exports.push_back(export_entry);
    package.export_payload_overrides.resize(1U);
    package.export_payload_overrides[0] = std::move(payload);
    return package;
}

Package make_named_package(bool swapped, std::int32_t ue5, std::size_t name_count) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions = PackageFileVersion{};
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = ue5;
    for (std::size_t index = 0U; index < name_count; ++index) {
        NameEntry entry;
        entry.name = FString::from_ascii(index == 0U ? "None" : "N" + std::to_string(index));
        package.names.push_back(std::move(entry));
    }
    ImportEntry import;
    package.imports.push_back(import);
    package.exports.push_back(ExportEntry{});
    return package;
}

WorldCompositionTileEncodeInput composition_tile() {
    WorldCompositionTileEncodeInput tile;
    tile.package_name = {1, 0};
    tile.position_x = 12;
    tile.position_y = -5;
    tile.position_z = 3;
    const float bounds[6] = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
    for (std::size_t index = 0U; index < 6U; ++index) {
        tile.bounds[index] = bounds[index];
    }
    tile.layer_name = FString::from_ascii("Layer");
    tile.parent_name = FString::from_ascii("Parent");
    tile.layer_reserved0 = 7;
    tile.layer_reserved1_x = 8;
    tile.layer_reserved1_y = 9;
    tile.layer_streaming_distance = 10;
    tile.layer_distance_streaming_enabled = true;
    tile.hide_in_tile_view = true;
    tile.z_order = 11;
    tile.lod_count = 1U;
    tile.lod_words = {21U, 22U, 23U, 24U, 25U};
    tile.lod_names = {{4, 0}, {5, 1}};
    return tile;
}

void test_world_composition_exact_and_roundtrip() {
    for (const bool swapped : {false, true}) {
        const ParseLimits limits;
        const WorldCompositionTileEncodeInput input = composition_tile();
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_world_composition_tile(swapped, 3U, input, limits);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        Wire expected;
        expected.swapped = swapped;
        expected.name(1, 0);
        expected.i32(12);
        expected.i32(-5);
        expected.i32(3);
        for (const float bound : input.bounds) {
            expected.f32(bound);
        }
        expected.fstring("Layer");
        expected.i32(7);
        expected.i32(8);
        expected.i32(9);
        expected.i32(10);
        expected.bool32(true);
        expected.bool32(true);
        expected.fstring("Parent");
        expected.i32(1);
        for (const std::uint32_t word : input.lod_words) {
            expected.u32(word);
        }
        expected.i32(11);
        expected.i32(2);
        expected.name(4, 0);
        expected.name(5, 1);
        CHECK(*encoded == expected.bytes);

        const ValueResult<WorldCompositionTileDecodeResult> decoded =
            decode_world_composition_tile_wire(swapped, *encoded, 3U, limits);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->consumed == encoded->size());
            CHECK(decoded->tile.package_name.index == 1);
            CHECK(decoded->tile.position_z == 3);
            CHECK(decoded->tile.bounds[5] == 6.0F);
            CHECK(decoded->tile.layer_name == "Layer");
            CHECK(decoded->tile.parent_name == "Parent");
            CHECK(decoded->tile.has_3d_position && decoded->tile.hide_in_tile_view);
            CHECK(decoded->tile.lod_count == 1U);
            CHECK(decoded->tile.lod_words == input.lod_words);
            CHECK(decoded->tile.lod_names.size() == 2U);
            // Decode -> encode byte-identical round trip.
            WorldCompositionTileEncodeInput round;
            round.package_name = decoded->tile.package_name;
            round.position_x = decoded->tile.position_x;
            round.position_y = decoded->tile.position_y;
            round.position_z = decoded->tile.position_z;
            round.bounds = decoded->tile.bounds;
            round.layer_name = FString::from_ascii(decoded->tile.layer_name);
            round.parent_name = FString::from_ascii(decoded->tile.parent_name);
            round.layer_reserved0 = decoded->tile.layer_reserved0;
            round.layer_reserved1_x = decoded->tile.layer_reserved1_x;
            round.layer_reserved1_y = decoded->tile.layer_reserved1_y;
            round.layer_streaming_distance = decoded->tile.layer_streaming_distance;
            round.layer_distance_streaming_enabled = decoded->tile.layer_distance_streaming_enabled;
            round.hide_in_tile_view = decoded->tile.hide_in_tile_view;
            round.z_order = decoded->tile.z_order;
            round.lod_count = decoded->tile.lod_count;
            round.lod_words = decoded->tile.lod_words;
            round.lod_names = decoded->tile.lod_names;
            const ValueResult<std::vector<std::uint8_t>> reencoded =
                encode_world_composition_tile(swapped, 3U, round, limits);
            CHECK(reencoded.has_value() && *reencoded == *encoded);
        }

        // Unknown tail remains unread and reader position only advances over tile.
        std::vector<std::uint8_t> with_tail = *encoded;
        with_tail.insert(with_tail.end(), {0xAAU, 0xBBU});
        const ValueResult<WorldCompositionTileDecodeResult> tail_decoded =
            decode_world_composition_tile_wire(swapped, with_tail, 3U, limits);
        CHECK(tail_decoded.has_value() && tail_decoded->consumed + 2U == with_tail.size());

        // Array framing exact bytes and roundtrip.
        const std::array<WorldCompositionTileEncodeInput, 1> tiles{input};
        const ValueResult<std::vector<std::uint8_t>> tiles_encoded =
            encode_world_composition_tiles(swapped, 3U, tiles, limits);
        CHECK(tiles_encoded.has_value());
        Wire expected_tiles;
        expected_tiles.swapped = swapped;
        expected_tiles.i32(1);
        expected_tiles.bytes.insert(expected_tiles.bytes.end(), expected.bytes.begin(),
                                    expected.bytes.end());
        CHECK(tiles_encoded && *tiles_encoded == expected_tiles.bytes);
        const ValueResult<WorldCompositionTilesDecodeResult> tiles_decoded =
            decode_world_composition_tiles_wire(swapped, *tiles_encoded, 3U, limits);
        CHECK(tiles_decoded.has_value() && tiles_decoded->consumed == tiles_encoded->size() &&
              tiles_decoded->tiles.tiles.size() == 1U);
    }
}

void test_world_composition_gates_and_errors() {
    const ParseLimits limits;
    WorldCompositionTileEncodeInput tile = composition_tile();

    // 2D without hide/parent.
    WorldCompositionTileEncodeInput flat;
    flat.package_name = {1, 0};
    flat.layer_name = FString::from_ascii("Layer");
    const ValueResult<std::vector<std::uint8_t>> flat_encoded =
        encode_world_composition_tile(false, 0U, flat, limits);
    CHECK(flat_encoded.has_value());
    const ValueResult<WorldCompositionTileDecodeResult> flat_decoded =
        decode_world_composition_tile_wire(false, *flat_encoded, 0U, limits);
    CHECK(flat_decoded.has_value() && flat_decoded->consumed == flat_encoded->size() &&
          !flat_decoded->tile.has_3d_position && !flat_decoded->tile.hide_in_tile_view &&
          flat_decoded->tile.parent_name.empty() && flat_decoded->tile.position_z == 0);

    WorldCompositionTileEncodeInput nonzero_z = flat;
    nonzero_z.position_z = 1;
    const ValueResult<std::vector<std::uint8_t>> nonzero_z_result =
        encode_world_composition_tile(false, 0U, nonzero_z, limits);
    CHECK(!nonzero_z_result.has_value() &&
          nonzero_z_result.error().category == ErrorCategory::invalid_argument &&
          nonzero_z_result.error().path == "info.position_z");

    WorldCompositionTileEncodeInput hidden_2d = flat;
    hidden_2d.hide_in_tile_view = true;
    const ValueResult<std::vector<std::uint8_t>> hidden_2d_result =
        encode_world_composition_tile(false, 0U, hidden_2d, limits);
    CHECK(!hidden_2d_result.has_value() &&
          hidden_2d_result.error().category == ErrorCategory::invalid_argument &&
          hidden_2d_result.error().path == "parent_name");

    WorldCompositionTileEncodeInput parent_2d = flat;
    parent_2d.parent_name = FString::from_ascii("Parent");
    const ValueResult<std::vector<std::uint8_t>> parent_2d_result =
        encode_world_composition_tile(false, 0U, parent_2d, limits);
    CHECK(!parent_2d_result.has_value() &&
          parent_2d_result.error().category == ErrorCategory::invalid_argument);

    const ValueResult<std::vector<std::uint8_t>> unknown_flags =
        encode_world_composition_tile(false, 4U, tile, limits);
    CHECK(!unknown_flags.has_value() &&
          unknown_flags.error().category == ErrorCategory::unsupported_operation &&
          unknown_flags.error().path == "flags" && unknown_flags.error().limit == "known=0x1|0x2");
    CHECK(!validate_world_composition_flags(4U).has_value());
    CHECK(validate_world_composition_flags(3U).has_value());

    WorldCompositionTileEncodeInput bad_lod_count = tile;
    bad_lod_count.lod_count = 2U;
    const ValueResult<std::vector<std::uint8_t>> bad_lod_result =
        encode_world_composition_tile(false, 3U, bad_lod_count, limits);
    CHECK(!bad_lod_result.has_value() &&
          bad_lod_result.error().category == ErrorCategory::invalid_argument &&
          bad_lod_result.error().path == "info.lod_count");

    WorldCompositionTileEncodeInput negative_name = tile;
    negative_name.lod_names = {{-1, 0}};
    const ValueResult<std::vector<std::uint8_t>> negative_name_result =
        encode_world_composition_tile(false, 3U, negative_name, limits);
    CHECK(!negative_name_result.has_value() &&
          negative_name_result.error().category == ErrorCategory::invalid_argument);

    WorldCompositionTileEncodeInput canonical_bad = flat;
    canonical_bad.layer_name = FString::from_ascii("bad");
    canonical_bad.layer_name.encoded_as_zero_length = true;
    const ValueResult<std::vector<std::uint8_t>> canonical_result =
        encode_world_composition_tile(false, 0U, canonical_bad, limits);
    CHECK(!canonical_result.has_value() &&
          canonical_result.error().category == ErrorCategory::malformed_property &&
          canonical_result.error().limit == "consistent-fstring");

    ParseLimits tight_strings;
    tight_strings.max_string_characters = 2U;
    const ValueResult<std::vector<std::uint8_t>> string_limit_result =
        encode_world_composition_tile(false, 0U, flat, tight_strings);
    CHECK(!string_limit_result.has_value() &&
          string_limit_result.error().category == ErrorCategory::malformed_property &&
          string_limit_result.error().limit == "string-limit");

    ParseLimits tight_entries;
    tight_entries.max_container_elements = 0U;
    tight_entries.max_section_entries = 0U;
    const ValueResult<std::vector<std::uint8_t>> lod_limit_result =
        encode_world_composition_tile(false, 3U, tile, tight_entries);
    CHECK(!lod_limit_result.has_value() &&
          lod_limit_result.error().category == ErrorCategory::invalid_argument &&
          lod_limit_result.error().path == "info.lod_count");

    const std::array<WorldCompositionTileEncodeInput, 1> tight_tile_array{tile};
    const ValueResult<std::vector<std::uint8_t>> tight_tiles =
        encode_world_composition_tiles(false, 3U, tight_tile_array, tight_entries);
    CHECK(!tight_tiles.has_value() &&
          tight_tiles.error().category == ErrorCategory::invalid_argument &&
          tight_tiles.error().path == "tile_count");

    // Per-tile validation stops at the first bad tile without deep-copying the rest.
    WorldCompositionTileEncodeInput bad_first = tile;
    bad_first.layer_name = FString::from_ascii("bad");
    bad_first.layer_name.encoded_as_zero_length = true;
    const std::array<WorldCompositionTileEncodeInput, 2> bad_tiles{bad_first, tile};
    const ValueResult<std::vector<std::uint8_t>> bad_first_result =
        encode_world_composition_tiles(false, 3U, bad_tiles, limits);
    CHECK(!bad_first_result.has_value() &&
          bad_first_result.error().category == ErrorCategory::malformed_property &&
          bad_first_result.error().limit == "consistent-fstring" &&
          bad_first_result.error().path == "Layer.Name");

    WorldCompositionTileEncodeInput bad_second = tile;
    bad_second.parent_name = FString::from_ascii("bad");
    bad_second.parent_name.encoded_as_zero_length = true;
    const std::array<WorldCompositionTileEncodeInput, 2> bad_second_array{tile, bad_second};
    const ValueResult<std::vector<std::uint8_t>> bad_second_result =
        encode_world_composition_tiles(false, 3U, bad_second_array, limits);
    CHECK(!bad_second_result.has_value() &&
          bad_second_result.error().category == ErrorCategory::malformed_property &&
          bad_second_result.error().path == "ParentTilePackageName");

    // Truncated tile and array error categories.
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_world_composition_tile(false, 3U, tile, limits);
    CHECK(encoded.has_value());
    if (encoded) {
        std::vector<std::uint8_t> truncated(encoded->begin(), encoded->end() - 1U);
        const ValueResult<WorldCompositionTileDecodeResult> decoded =
            decode_world_composition_tile_wire(false, truncated, 3U, limits);
        CHECK(!decoded.has_value() &&
              decoded.error().category == ErrorCategory::malformed_structure);
    }
    std::vector<std::uint8_t> bad_count = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    const ValueResult<WorldCompositionTilesDecodeResult> bad_count_decoded =
        decode_world_composition_tiles_wire(false, bad_count, 0U, limits);
    CHECK(!bad_count_decoded.has_value() &&
          bad_count_decoded.error().category == ErrorCategory::malformed_structure &&
          bad_count_decoded.error().path == "composition.tiles");

    // Tight LOD count decode limit.
    WorldCompositionTileEncodeInput lod_tile = flat;
    lod_tile.lod_count = 1U;
    lod_tile.lod_words = {1U, 2U, 3U, 4U, 5U};
    const ValueResult<std::vector<std::uint8_t>> lod_encoded =
        encode_world_composition_tile(false, 0U, lod_tile, limits);
    CHECK(lod_encoded.has_value());
    if (lod_encoded) {
        const ValueResult<WorldCompositionTileDecodeResult> lod_limited =
            decode_world_composition_tile_wire(false, *lod_encoded, 0U, tight_entries);
        CHECK(!lod_limited.has_value() &&
              lod_limited.error().category == ErrorCategory::malformed_structure &&
              lod_limited.error().path == "tile.lod_count");
    }
}

void test_world_native_prefix_exact_and_decode() {
    for (const bool swapped : {false, true}) {
        FString url = FString::from_ascii("Map");
        // Loading/saving encodes PersistentLevel + empty Extra/Streaming arrays.
        Package versioned = make_world_package(swapped, "World", {0U, 0U, 0U, 0U}, true, 0, 4);
        const ValueResult<std::vector<std::uint8_t>> loading =
            encode_world_native_prefix(versioned, 0U, -1, {}, 0, FString{});
        CHECK(loading.has_value());
        Wire expected_loading;
        expected_loading.swapped = swapped;
        expected_loading.i32(-1);
        expected_loading.i32(0);
        expected_loading.i32(0);
        CHECK(loading && *loading == expected_loading.bytes);

        const ValueResult<std::vector<std::uint8_t>> legacy =
            encode_world_native_prefix(versioned, 2U, -1, {}, 0, FString{});
        CHECK(!legacy.has_value() &&
              legacy.error().category == ErrorCategory::unsupported_operation &&
              legacy.error().path == "World.ArchiveMode" &&
              legacy.error().limit == "loading|non-loading");
        const ValueResult<std::vector<std::uint8_t>> bad_mode =
            encode_world_native_prefix(versioned, 3U, -1, {}, 0, FString{});
        CHECK(!bad_mode.has_value() &&
              bad_mode.error().category == ErrorCategory::invalid_argument &&
              bad_mode.error().path == "World.ArchiveMode" && bad_mode.error().limit == "0|1");
        const std::array<std::int32_t, 1> refs{-1};
        const ValueResult<std::vector<std::uint8_t>> loading_extra =
            encode_world_native_prefix(versioned, 0U, -1, refs, 0, FString{});
        CHECK(!loading_extra.has_value() &&
              loading_extra.error().category == ErrorCategory::invalid_argument &&
              loading_extra.error().path == "World.LoadingMode");

        Package old = make_world_package(swapped, "World", {0U, 0U, 0U, 0U}, true, 0, 4, 1009);
        const ValueResult<std::vector<std::uint8_t>> old_loading =
            encode_world_native_prefix(old, 0U, -1, {}, 0, FString{});
        CHECK(!old_loading.has_value() &&
              old_loading.error().category == ErrorCategory::unsupported_operation &&
              old_loading.error().path == "World.ArchiveMode" &&
              old_loading.error().limit == "ue5-script-offsets");

        // Non-loading mode: URLs and following fields are opaque at the boundary.
        const std::array<std::int32_t, 2> levels{-1, 1};
        WorldNativeEncodeInput non_loading_input;
        non_loading_input.archive_mode = 1U;
        non_loading_input.persistent_level = -1;
        non_loading_input.levels = levels;
        non_loading_input.current_level = 1;
        const std::uint8_t url_tail[] = {0x0AU, 0x00U, 0x00U, 0x00U, 0x4DU, 0x61U,
                                         0x70U, 0x00U, 0x91U, 0x92U, 0x93U, 0x94U};
        non_loading_input.opaque_tail = url_tail;
        const ValueResult<std::vector<std::uint8_t>> non_loading =
            encode_world_native_prefix_full(versioned, non_loading_input);
        CHECK(non_loading.has_value());
        Wire expected_non_loading;
        expected_non_loading.swapped = swapped;
        expected_non_loading.i32(-1);
        expected_non_loading.i32(2);
        expected_non_loading.i32(-1);
        expected_non_loading.i32(1);
        expected_non_loading.i32(1);
        for (const std::uint8_t byte : url_tail) {
            expected_non_loading.u8(byte);
        }
        CHECK(non_loading && *non_loading == expected_non_loading.bytes);

        // Decode non-loading transfer payload: stops before FURL and preserves tail.
        Package decode_pkg = make_world_package(swapped, "World", *non_loading, false, 0, 0);
        const ValueResult<WorldNativePrefixDecoded> decoded =
            decode_world_native_prefix(decode_pkg, 0U, 1U);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->persistent_level == -1 && decoded->current_level == 1);
            CHECK(decoded->levels.size() == 2U && decoded->levels[0] == -1 &&
                  decoded->levels[1] == 1);
            CHECK(decoded->url.empty());
            CHECK(decoded->native_end_offset == 20U);
            CHECK(decoded->opaque_tail_offset == 20U &&
                  decoded->opaque_tail_size == sizeof(url_tail));
        }
        const ValueResult<std::vector<std::uint8_t>> old_url_write =
            encode_world_native_prefix(versioned, 1U, -1, levels, 1, url);
        CHECK(!old_url_write.has_value() &&
              old_url_write.error().category == ErrorCategory::unsupported_operation &&
              old_url_write.error().path == "World.URL");

        // Full encode: extras, streaming, PIE tail and savegame gate.
        WorldNativeEncodeInput full_input;
        full_input.archive_mode = 0U;
        full_input.flags = GWorldNativeFlagPieDuplicate | GWorldNativeFlagLegacySavegameSummary;
        full_input.persistent_level = -1;
        full_input.legacy_savegame_summary_ref = 0;
        const std::int32_t extras[1] = {1};
        const std::int32_t streaming[1] = {-1};
        full_input.extra_referenced_objects = extras;
        full_input.streaming_levels = streaming;
        full_input.pie_origin_location[0] = 3;
        full_input.pie_requested_origin_location[2] = -4;
        FString pie_name = FString::from_ascii("PieWorld");
        full_input.pie_original_world_name = &pie_name;
        const ValueResult<std::vector<std::uint8_t>> full =
            encode_world_native_prefix_full(versioned, full_input);
        CHECK(full.has_value());
        std::vector<std::uint8_t> full_scripted(4U, 0U);
        full_scripted.insert(full_scripted.end(), 4U, 0U);
        if (full) {
            full_scripted.insert(full_scripted.end(), full->begin(), full->end());
        }
        Package full_pkg = make_world_package(swapped, "World", full_scripted, true, 0, 4);
        const ValueResult<WorldNativePrefixDecoded> full_decoded =
            decode_world_native_prefix(full_pkg, 0U, 0U, full_input.flags);
        CHECK(full_decoded.has_value());
        if (full_decoded) {
            CHECK(full_decoded->extra_referenced_objects.size() == 1U &&
                  full_decoded->extra_referenced_objects[0] == 1);
            CHECK(full_decoded->streaming_levels.size() == 1U &&
                  full_decoded->streaming_levels[0] == -1);
            CHECK(full_decoded->pie_origin_location[0] == 3 &&
                  full_decoded->pie_requested_origin_location[2] == -4 &&
                  full_decoded->pie_original_world_name == "PieWorld");
        }
        // Existing legacy editor views gate fails closed explicitly.
        Package views_pkg = make_world_package(swapped, "World", full_scripted, true, 0, 4);
        const ValueResult<WorldNativePrefixDecoded> views =
            decode_world_native_prefix(views_pkg, 0U, 0U, full_input.flags | 1U);
        CHECK(!views.has_value() && views.error().category == ErrorCategory::unsupported_operation);

        // Loading/saving payload requires Super script offsets + lazy marker.
        std::vector<std::uint8_t> scripted(4U, 0U);
        scripted.insert(scripted.end(), 4U, 0U); // absent lazy GUID marker
        scripted.insert(scripted.end(), loading->begin(), loading->end());
        Package loading_pkg = make_world_package(swapped, "World", scripted, true, 0, 4);
        const ValueResult<WorldNativePrefixDecoded> loading_decoded =
            decode_world_native_prefix(loading_pkg, 0U, 0U);
        CHECK(loading_decoded.has_value() && loading_decoded->persistent_level == -1 &&
              loading_decoded->levels.empty() && loading_decoded->current_level == 0 &&
              loading_decoded->url.empty() && loading_decoded->native_end_offset == 20U);

        const ValueResult<WorldPrefixDecode> front_prefix = decode_world_prefix(loading_pkg, 0U);
        CHECK(front_prefix.has_value() && front_prefix->persistent_level == -1 &&
              front_prefix->script_end_offset == 4U);

        // Malformed: truncated native fields and bad references.
        std::vector<std::uint8_t> truncated = scripted;
        truncated.resize(scripted.size() - 4U);
        Package truncated_pkg = make_world_package(swapped, "World", truncated, true, 0, 4);
        const ValueResult<WorldNativePrefixDecoded> truncated_decoded =
            decode_world_native_prefix(truncated_pkg, 0U, 0U);
        CHECK(!truncated_decoded.has_value() &&
              truncated_decoded.error().category == ErrorCategory::malformed_structure);

        Package missing_offsets = make_world_package(swapped, "World", scripted, false, 0, 0);
        const ValueResult<WorldNativePrefixDecoded> missing =
            decode_world_native_prefix(missing_offsets, 0U, 0U);
        CHECK(!missing.has_value() &&
              missing.error().category == ErrorCategory::unsupported_operation &&
              missing.error().message.find("script offsets") != std::string::npos);

        Package wrong_world = make_world_package(swapped, "NotWorld", scripted, true, 0, 4);
        const ValueResult<WorldNativePrefixDecoded> wrong =
            decode_world_native_prefix(wrong_world, 0U, 0U);
        CHECK(!wrong.has_value() && wrong.error().category == ErrorCategory::unsupported_operation);

        // ULevel native prefix stops before FURL; post-Actors bytes stay opaque.
        const std::int32_t level_actors[2] = {-1, 1};
        LevelNativeEncodeInput level_input;
        level_input.actors = level_actors;
        const std::uint8_t tail[8] = {0x11U, 0U, 0U, 0U, 0x55U, 0x00U, 0x66U, 0x77U};
        level_input.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> level_native =
            encode_level_native(versioned, level_input);
        CHECK(level_native.has_value());
        std::vector<std::uint8_t> level_payload(4U, 0U);
        level_payload.insert(level_payload.end(), 4U, 0U);
        level_payload.insert(level_payload.end(), level_native->begin(), level_native->end());
        Package level_pkg = make_world_package(swapped, "Level", level_payload, true, 0, 4);
        const ValueResult<LevelNativeDecoded> level_decoded = decode_level_native(level_pkg, 0U);
        CHECK(level_decoded.has_value());
        if (level_decoded) {
            CHECK(level_decoded->actors.size() == 2U && level_decoded->actors[0] == -1);
            CHECK(level_decoded->url.empty() && level_decoded->model == 0);
            CHECK(level_decoded->opaque_tail_offset == 20U &&
                  level_decoded->opaque_tail_size == sizeof(tail) &&
                  level_decoded->native_end_offset == level_payload.size());
        }
        LevelNativeEncodeInput post_url_input = level_input;
        post_url_input.url = FString::from_ascii("LevelUrl");
        const ValueResult<std::vector<std::uint8_t>> post_url =
            encode_level_native(versioned, post_url_input);
        CHECK(!post_url.has_value() &&
              post_url.error().category == ErrorCategory::unsupported_operation &&
              post_url.error().path == "Level.URL");
        const ValueResult<LevelNativeDecoded> legacy_trans = decode_level_native(level_pkg, 0U, 1U);
        CHECK(!legacy_trans.has_value() &&
              legacy_trans.error().category == ErrorCategory::unsupported_operation);
    }
}

void test_world_partition_prefix_exact_and_decode() {
    for (const bool swapped : {false, true}) {
        Package package = make_named_package(swapped, 1018, 4);
        const ValueResult<std::vector<std::uint8_t>> normal_uncooked =
            encode_world_partition_native_prefix(package, 0U, false, 0, true, 0, {}, false);
        CHECK(normal_uncooked.has_value());
        Wire expected_normal;
        expected_normal.swapped = swapped;
        expected_normal.bool32(false);
        CHECK(normal_uncooked && *normal_uncooked == expected_normal.bytes);
        const ValueResult<WorldPartitionNativeDecode> decoded_uncooked =
            decode_world_partition_native(package, *normal_uncooked, 0U, true);
        CHECK(decoded_uncooked.has_value() && decoded_uncooked->has_cooked &&
              !decoded_uncooked->is_cooked && !decoded_uncooked->has_streaming_policy &&
              decoded_uncooked->native_end_offset == normal_uncooked->size());

        const ValueResult<std::vector<std::uint8_t>> normal_cooked =
            encode_world_partition_native_prefix(package, 0U, true, -1, true, 0, {}, false);
        CHECK(normal_cooked.has_value());
        Wire expected_cooked;
        expected_cooked.swapped = swapped;
        expected_cooked.bool32(true);
        expected_cooked.i32(-1);
        CHECK(normal_cooked && *normal_cooked == expected_cooked.bytes);
        std::vector<std::uint8_t> with_tail = *normal_cooked;
        with_tail.push_back(0xEEU);
        const ValueResult<WorldPartitionNativeDecode> decoded_cooked =
            decode_world_partition_native(package, with_tail, 0U, true);
        CHECK(decoded_cooked.has_value() && decoded_cooked->has_cooked &&
              decoded_cooked->is_cooked && decoded_cooked->has_streaming_policy &&
              decoded_cooked->has_cooked_streaming_policy &&
              decoded_cooked->streaming_policy_ref == -1 &&
              decoded_cooked->native_end_offset + 1U == with_tail.size());

        const std::array<FString, 1> names{FString::from_ascii("CellPkg")};
        const ValueResult<std::vector<std::uint8_t>> pie =
            encode_world_partition_native_prefix(package, 1U, false, 1, false, -1, names, true);
        CHECK(pie.has_value());
        Wire expected_pie;
        expected_pie.swapped = swapped;
        expected_pie.i32(-1);
        expected_pie.i32(1);
        expected_pie.i32(1);
        expected_pie.fstring("CellPkg");
        expected_pie.bool32(true);
        CHECK(pie && *pie == expected_pie.bytes);
        const ValueResult<WorldPartitionNativeDecode> decoded_pie =
            decode_world_partition_native(package, *pie, 1U, false);
        CHECK(decoded_pie.has_value() && decoded_pie->has_external_data_layer_manager &&
              decoded_pie->external_data_layer_manager_ref == -1 &&
              decoded_pie->has_streaming_policy && decoded_pie->streaming_policy_ref == 1 &&
              decoded_pie->has_generated_package_names &&
              decoded_pie->generated_names.size() == 1U &&
              decoded_pie->generated_names[0] == "CellPkg" && decoded_pie->has_is_pie &&
              decoded_pie->is_pie && decoded_pie->native_end_offset == pie->size());

        const ValueResult<std::vector<std::uint8_t>> bad_mode =
            encode_world_partition_native_prefix(package, 2U, false, 0, false, 0, {}, false);
        CHECK(!bad_mode.has_value() &&
              bad_mode.error().category == ErrorCategory::invalid_argument &&
              bad_mode.error().path == "WorldPartition.ArchiveMode");
        const ValueResult<WorldPartitionNativeDecode> bad_decode =
            decode_world_partition_native(package, {}, 2U, false);
        CHECK(!bad_decode.has_value() &&
              bad_decode.error().category == ErrorCategory::invalid_argument);

        const ValueResult<std::vector<std::uint8_t>> normal_pie_fields =
            encode_world_partition_native_prefix(package, 0U, true, 0, false, -1, {}, false);
        CHECK(!normal_pie_fields.has_value() &&
              normal_pie_fields.error().category == ErrorCategory::invalid_argument &&
              normal_pie_fields.error().path == "WorldPartition.NormalMode");
        const ValueResult<std::vector<std::uint8_t>> policy_without_gate =
            encode_world_partition_native_prefix(package, 0U, false, 1, true, 0, {}, false);
        CHECK(!policy_without_gate.has_value() &&
              policy_without_gate.error().category == ErrorCategory::invalid_argument &&
              policy_without_gate.error().path == "WorldPartition.StreamingPolicy");
    }

    ParseLimits tight;
    tight.max_container_elements = 0U;
    tight.max_section_entries = 0U;
    Package package = make_named_package(false, 1018, 4);
    package.limits = tight;
    const std::array<FString, 1> names{FString::from_ascii("CellPkg")};
    const ValueResult<std::vector<std::uint8_t>> count_limit =
        encode_world_partition_native_prefix(package, 1U, false, 1, false, -1, names, true);
    CHECK(!count_limit.has_value() &&
          count_limit.error().category == ErrorCategory::malformed_structure &&
          count_limit.error().path == "WorldPartition.GeneratedNames");
    Wire bad_count;
    bad_count.i32(-1);
    bad_count.i32(1);
    bad_count.i32(1); // count > 0 with tight max 0
    const ValueResult<WorldPartitionNativeDecode> count_decode =
        decode_world_partition_native(package, bad_count.bytes, 1U, false);
    CHECK(!count_decode.has_value() &&
          count_decode.error().category == ErrorCategory::malformed_structure &&
          count_decode.error().path == "generated_package_names");
}

void test_runtime_cell_data_prefix_exact_and_errors() {
    for (const bool swapped : {false, true}) {
        const FString name = FString::from_ascii("CellB");
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_runtime_cell_data_prefix(swapped, name);
        CHECK(encoded.has_value());
        Wire expected;
        expected.swapped = swapped;
        expected.fstring("CellB");
        CHECK(encoded && *encoded == expected.bytes);
        std::vector<std::uint8_t> with_tail = *encoded;
        with_tail.insert(with_tail.end(), {0xAAU, 0xBBU});
        const ValueResult<RuntimeCellDataPrefixDecoded> decoded =
            decode_runtime_cell_data_prefix(swapped, with_tail);
        CHECK(decoded.has_value() && decoded->consumed == encoded->size() &&
              decoded->opaque_tail_offset == encoded->size() && decoded->debug_name == "CellB" &&
              decoded->debug_name_length == 5);
        const ValueResult<RuntimeCellDataPrefixDecoded> truncated = decode_runtime_cell_data_prefix(
            swapped, std::span<const std::uint8_t>(encoded->data(), encoded->size() - 1U));
        CHECK(!truncated.has_value() &&
              truncated.error().category == ErrorCategory::malformed_structure);
    }
    FString canonical_bad = FString::from_ascii("bad");
    canonical_bad.encoded_as_zero_length = true;
    const ValueResult<std::vector<std::uint8_t>> bad =
        encode_wp_runtime_cell_data_prefix(false, canonical_bad);
    CHECK(!bad.has_value() && bad.error().category == ErrorCategory::malformed_property &&
          bad.error().path == "CellDebugName" && bad.error().limit == "consistent-fstring");
}

WpCellMappingEncoding mapping_encoding(const Package& package, bool wide) {
    (void)wide;
    WpCellMappingEncoding mapping;
    mapping.package = &package;
    mapping.package_name = {1, 0};
    mapping.path_name = {2, 0};
    mapping.base_class_package = {3, 0};
    mapping.base_class_name = {4, 0};
    mapping.native_class_package = {5, 0};
    mapping.native_class_name = {6, 0};
    mapping.container_id_words = {0xA1U, 0xB2U, 0xC3U, 0xD4U};
    static const double rotation[4] = {1.0, 2.0, 3.0, 4.0};
    static const double translation[3] = {5.0, 6.0, 7.0};
    static const double scale[3] = {8.0, 9.0, 10.0};
    static const double editor_rotation[4] = {11.0, 12.0, 13.0, 14.0};
    static const double editor_translation[3] = {21.0, 22.0, 23.0};
    static const double editor_scale[3] = {24.0, 25.0, 26.0};
    mapping.container_rotation = rotation;
    mapping.container_translation = translation;
    mapping.container_scale = scale;
    mapping.editor_rotation = editor_rotation;
    mapping.editor_translation = editor_translation;
    mapping.editor_scale = editor_scale;
    mapping.container_package = {7, 0};
    mapping.world_package = {8, 0};
    mapping.actor_instance_guid_words = {1U, 2U, 3U, 4U};
    mapping.loaded_path = {9, 0};
    mapping.is_editor_only = true;
    mapping.property_override_count = 1U;
    static const std::array<std::uint32_t, 4> owner{0x11U, 0x12U, 0x13U, 0x14U};
    static const std::array<std::array<std::uint32_t, 4>, 1> path{
        std::array<std::uint32_t, 4>{0x21U, 0x22U, 0x23U, 0x24U}};
    static const WpCellPropertyOverrideEncoding override_entry{
        owner, FString::from_ascii("AssetPath"), NameRef{2, 0}, path};
    mapping.property_overrides =
        std::span<const WpCellPropertyOverrideEncoding>(&override_entry, 1U);
    return mapping;
}

void append_mapping_names(Package& package) {
    const char* const names[] = {"Package",
                                 "Path",
                                 "BaseClass",
                                 "NativeClass",
                                 "ContainerID",
                                 "ContainerTransform",
                                 "EditorOnlyParentTransform",
                                 "ContainerPackage",
                                 "WorldPackage",
                                 "ActorInstanceGuid",
                                 "bIsEditorOnly",
                                 "PropertyOverrides",
                                 "OwnerContainerID",
                                 "AssetPath",
                                 "PackageName",
                                 "LoadedPath",
                                 "ContainerPath",
                                 "NameProperty",
                                 "StructProperty",
                                 "BoolProperty",
                                 "ArrayProperty",
                                 "StrProperty",
                                 "TopLevelAssetPath",
                                 "AssetName",
                                 "Guid",
                                 "Transform",
                                 "Quat",
                                 "Vector",
                                 "Rotation",
                                 "Translation",
                                 "Scale3D",
                                 "WorldPartitionRuntimeCellPropertyOverride",
                                 "/Script/CoreUObject",
                                 "/Script/Engine"};
    for (const char* name : names) {
        NameEntry entry;
        entry.name = FString::from_ascii(name);
        package.names.push_back(std::move(entry));
    }
}

void test_runtime_cell_mapping_exact_and_errors() {
    for (const bool swapped : {false, true}) {
        Package package = make_named_package(swapped, 1018, 12);
        append_mapping_names(package);
        const WpCellMappingEncoding mapping = mapping_encoding(package, true);
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_cell_object_mapping(mapping);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        std::vector<std::uint8_t> with_tail = *encoded;
        with_tail.insert(with_tail.end(), {0xAAU, 0xBBU});
        const ValueResult<RuntimeCellMappingDecoded> decoded =
            decode_runtime_cell_mapping(package, with_tail, "world-partition-runtime");
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->package_name.index == 1 && decoded->loaded_path.index == 9);
            CHECK((decoded->container_id_words ==
                   std::array<std::uint32_t, 4>{0xA1U, 0xB2U, 0xC3U, 0xD4U}));
            CHECK(decoded->container_rotation[3] == 4.0 &&
                  decoded->container_translation[2] == 7.0 && decoded->container_scale[2] == 10.0);
            CHECK(decoded->editor_parent_rotation[3] == 14.0 &&
                  decoded->editor_parent_translation[2] == 23.0 &&
                  decoded->editor_parent_scale[2] == 26.0);
            CHECK((decoded->actor_instance_guid_words ==
                   std::array<std::uint32_t, 4>{1U, 2U, 3U, 4U}));
            CHECK(decoded->is_editor_only && decoded->property_override_count == 1U);
            CHECK(decoded->opaque_tail_offset == encoded->size());
            CHECK(decoded->opaque_tail_size == 2U);
        }
        const ValueResult<RuntimeCellMappingDecoded> parsed =
            decode_runtime_cell_mapping_overrides(package, *encoded, "world-partition-runtime");
        CHECK(parsed.has_value() && parsed->property_overrides.size() == 1U &&
              parsed->property_overrides[0].asset_path == "AssetPath" &&
              parsed->property_overrides[0].package_name.index == 2 &&
              parsed->property_overrides[0].container_path.size() == 1U);
        const ValueResult<RuntimeCellMappingDecoded> malformed =
            decode_runtime_cell_mapping_overrides(
                package, std::span<const std::uint8_t>(encoded->data(), encoded->size() - 4U),
                "world-partition-runtime");
        CHECK(!malformed.has_value() &&
              (malformed.error().category == ErrorCategory::malformed_property ||
               malformed.error().category == ErrorCategory::malformed_structure));
    }

    Package legacy = make_named_package(false, 1011, 12);
    append_mapping_names(legacy);
    const ValueResult<std::vector<std::uint8_t>> legacy_encoded =
        encode_wp_cell_object_mapping(mapping_encoding(legacy, false));
    CHECK(!legacy_encoded.has_value() &&
          legacy_encoded.error().category == ErrorCategory::unsupported_operation);

    Package package = make_named_package(false, 1018, 12);
    append_mapping_names(package);
    WpCellMappingEncoding bad_name = mapping_encoding(package, true);
    bad_name.package_name = {99, 0};
    const ValueResult<std::vector<std::uint8_t>> bad_name_result =
        encode_wp_cell_object_mapping(bad_name);
    CHECK(!bad_name_result.has_value() &&
          bad_name_result.error().category == ErrorCategory::malformed_property &&
          bad_name_result.error().path == "WorldPartition.CellObjectMapping");
    WpCellMappingEncoding missing = mapping_encoding(package, true);
    missing.package = nullptr;
    const ValueResult<std::vector<std::uint8_t>> missing_result =
        encode_wp_cell_object_mapping(missing);
    CHECK(!missing_result.has_value() &&
          missing_result.error().category == ErrorCategory::invalid_argument &&
          missing_result.error().path == "WorldPartition.CellObjectMapping");
}

} // namespace

int main() {
    test_world_composition_exact_and_roundtrip();
    test_world_composition_gates_and_errors();
    test_world_native_prefix_exact_and_decode();
    test_world_partition_prefix_exact_and_decode();
    test_runtime_cell_data_prefix_exact_and_errors();
    test_runtime_cell_mapping_exact_and_errors();
    return GFailures == 0 ? 0 : 1;
}

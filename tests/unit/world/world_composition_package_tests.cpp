// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/world/world_composition.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_CLASS,
    N_ENGINE,
    N_WORLD_COMPOSITION,
    N_WORLD,
    N_TILES,
    N_ARRAY_PROPERTY,
    N_STRUCT_PROPERTY,
    N_TILE_STRUCT,
    N_OTHER_PROP,
    N_EXTRA_PROP,
    N_INT_PROPERTY,
    N_TILE_PKG_A,
    N_TILE_PKG_B,
    N_LOD_PKG,
    N_NEIGHBOR_EXPORT,
    N_TARGET_EXPORT,
    N_SECOND_TARGET_EXPORT,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Class",
                                     "/Script/Engine",
                                     "WorldComposition",
                                     "World",
                                     "Tiles",
                                     "ArrayProperty",
                                     "StructProperty",
                                     "WorldCompositionTile",
                                     "OtherProp",
                                     "ExtraProp",
                                     "IntProperty",
                                     "TilePkgA",
                                     "TilePkgB",
                                     "LodPkg",
                                     "NeighborExport",
                                     "WorldCompositionExport",
                                     "SecondWorldCompositionExport"};

enum class PayloadKind { normal, missing_tiles, wrong_tiles_type, truncated_tiles, trailing_tiles };

enum class ExportLayout { unique, no_world_composition, duplicate_world_composition };

constexpr std::uint32_t GIntPropertyBytes = 4U;
constexpr std::size_t GTruncatedValueBytes = 12U;
constexpr std::uint32_t GNeighborOtherValue = 0x11223344U;
constexpr std::uint32_t GNeighborExtraValue = 0x55667788U;
constexpr std::uint32_t GTilesPropertyValue = 42U;
constexpr std::uint16_t GTileCount = 2U;
constexpr std::uint32_t GBoundsCount = 6U;
constexpr std::int32_t GTileOneX = 1;
constexpr std::int32_t GTileOneY = 2;
constexpr std::int32_t GTileOneZ = 3;
constexpr std::int32_t GTileTwoX = -4;
constexpr std::int32_t GTileTwoY = -2;
constexpr std::int32_t GTileTwoZ = 7;
constexpr float GTileOneBoundsBase = 1.0F;
constexpr float GTileTwoBoundsBase = 7.0F;
constexpr std::int32_t GTileOneReserved0 = 5;
constexpr std::int32_t GTileOneReserved1X = 6;
constexpr std::int32_t GTileOneReserved1Y = 7;
constexpr std::int32_t GTileOneStreamingDistance = 8;
constexpr std::int32_t GTileTwoReserved0 = 14;
constexpr std::int32_t GTileTwoReserved1X = 15;
constexpr std::int32_t GTileTwoReserved1Y = 16;
constexpr std::int32_t GTileTwoStreamingDistance = 17;
constexpr std::int32_t GTileOneZOrder = 9;
constexpr std::int32_t GTileTwoZOrder = -3;
constexpr std::int32_t GLodRelativeStreamingDistance = 11;
constexpr float GLodReserved0 = 0.25F;
constexpr float GLodReserved1 = -0.5F;
constexpr std::int32_t GLodReserved2 = 12;
constexpr std::int32_t GLodReserved3 = 13;
constexpr std::int32_t GLodPackageNumber = 2;
constexpr std::uint8_t GNativeTailByte0 = 0xDEU;
constexpr std::uint8_t GNativeTailByte1 = 0xADU;
constexpr std::uint8_t GTrailingTileByte = 0xAAU;
constexpr std::uint8_t GNeighborPayloadByte = 0xBBU;
constexpr std::uint8_t GTagFlagsNone = 0U;
constexpr std::int32_t GOldUnsupportedUe4 = libuasset::kCurrentUE4Version - 1;

/** Writes an unsigned 32-bit word in the selected byte order. */
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

/** Writes a signed 32-bit word in the selected byte order. */
void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Writes an IEEE-754 binary32 word in the selected byte order. */
void put_f32(std::vector<std::uint8_t>& out, float value, bool swapped) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u32(out, bits, swapped);
}

/** Writes a generic 32-bit bool value. */
void put_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped) {
    put_u32(out, value ? 1U : 0U, swapped);
}

/** Writes an FName reference. */
void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
              std::uint32_t number = 0U) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

/** Writes an FString in the selected byte order. */
void put_fstring(std::vector<std::uint8_t>& out, const std::string& text, bool swapped) {
    if (text.empty()) {
        put_u32(out, 0U, swapped);
        return;
    }
    put_u32(out, static_cast<std::uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

/** Appends one modern leaf IntProperty tag and value. */
void append_int_property(std::vector<std::uint8_t>& out, std::uint32_t name, int32_t value,
                         bool swapped) {
    put_name(out, name, swapped);
    put_name(out, N_INT_PROPERTY, swapped);
    put_u32(out, 0U, swapped);
    put_u32(out, static_cast<std::uint32_t>(GIntPropertyBytes), swapped);
    out.push_back(GTagFlagsNone);
    put_i32(out, value, swapped);
}

/** Appends the modern Tiles ArrayProperty tag with nested struct type nodes. */
void append_tiles_property(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& value,
                           bool swapped) {
    put_name(out, N_TILES, swapped);
    put_name(out, N_ARRAY_PROPERTY, swapped);
    put_u32(out, 1U, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_u32(out, 1U, swapped);
    put_name(out, N_TILE_STRUCT, swapped);
    put_u32(out, 1U, swapped);
    put_name(out, N_ENGINE, swapped);
    put_u32(out, 0U, swapped);
    put_u32(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(GTagFlagsNone);
    out.insert(out.end(), value.begin(), value.end());
}

/** Builds one endian-correct persisted Tiles array with two FWorldCompositionTile records. */
std::vector<std::uint8_t> build_tiles_value(bool swapped) {
    std::vector<std::uint8_t> out;
    put_u32(out, GTileCount, swapped);

    put_name(out, N_TILE_PKG_A, swapped);
    put_i32(out, GTileOneX, swapped);
    put_i32(out, GTileOneY, swapped);
    put_i32(out, GTileOneZ, swapped);
    for (std::uint32_t index = 0U; index < GBoundsCount; ++index) {
        put_f32(out, GTileOneBoundsBase + static_cast<float>(index), swapped);
    }
    put_fstring(out, "LayerA", swapped);
    put_i32(out, GTileOneReserved0, swapped);
    put_i32(out, GTileOneReserved1X, swapped);
    put_i32(out, GTileOneReserved1Y, swapped);
    put_i32(out, GTileOneStreamingDistance, swapped);
    put_bool32(out, true, swapped);
    put_bool32(out, true, swapped);
    put_fstring(out, "ParentPkg", swapped);
    put_i32(out, 1, swapped);
    put_i32(out, GLodRelativeStreamingDistance, swapped);
    put_f32(out, GLodReserved0, swapped);
    put_f32(out, GLodReserved1, swapped);
    put_i32(out, GLodReserved2, swapped);
    put_i32(out, GLodReserved3, swapped);
    put_i32(out, GTileOneZOrder, swapped);
    put_i32(out, 1, swapped);
    put_name(out, N_LOD_PKG, swapped, static_cast<std::uint32_t>(GLodPackageNumber));

    put_name(out, N_TILE_PKG_B, swapped);
    put_i32(out, GTileTwoX, swapped);
    put_i32(out, GTileTwoY, swapped);
    put_i32(out, GTileTwoZ, swapped);
    for (std::uint32_t index = 0U; index < GBoundsCount; ++index) {
        put_f32(out, GTileTwoBoundsBase + static_cast<float>(index), swapped);
    }
    put_fstring(out, "LayerB", swapped);
    put_i32(out, GTileTwoReserved0, swapped);
    put_i32(out, GTileTwoReserved1X, swapped);
    put_i32(out, GTileTwoReserved1Y, swapped);
    put_i32(out, GTileTwoStreamingDistance, swapped);
    put_bool32(out, false, swapped);
    put_bool32(out, false, swapped);
    put_fstring(out, "", swapped);
    put_i32(out, 0, swapped);
    put_i32(out, GTileTwoZOrder, swapped);
    put_i32(out, 0, swapped);
    return out;
}

/** Builds one WorldComposition export payload with neighbor properties and an opaque tail. */
std::vector<std::uint8_t> build_payload(bool swapped, PayloadKind kind,
                                        std::size_t& out_script_end) {
    std::vector<std::uint8_t> tags;
    append_int_property(tags, N_OTHER_PROP, static_cast<std::int32_t>(GNeighborOtherValue),
                        swapped);
    const std::vector<std::uint8_t> full_tiles = build_tiles_value(swapped);
    if (kind == PayloadKind::normal) {
        append_tiles_property(tags, full_tiles, swapped);
    } else if (kind == PayloadKind::wrong_tiles_type) {
        append_int_property(tags, N_TILES, static_cast<std::int32_t>(GTilesPropertyValue), swapped);
    } else if (kind == PayloadKind::truncated_tiles) {
        const std::size_t length =
            full_tiles.size() < GTruncatedValueBytes ? full_tiles.size() : GTruncatedValueBytes;
        const std::vector<std::uint8_t> truncated(
            full_tiles.begin(), full_tiles.begin() + static_cast<std::ptrdiff_t>(length));
        append_tiles_property(tags, truncated, swapped);
    } else if (kind == PayloadKind::trailing_tiles) {
        std::vector<std::uint8_t> trailing = full_tiles;
        trailing.push_back(GTrailingTileByte);
        append_tiles_property(tags, trailing, swapped);
    }
    append_int_property(tags, N_EXTRA_PROP, static_cast<std::int32_t>(GNeighborExtraValue),
                        swapped);

    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    put_name(payload, N_NONE, swapped);
    out_script_end = payload.size();
    put_bool32(payload, false, swapped);
    payload.push_back(GNativeTailByte0);
    payload.push_back(GNativeTailByte1);
    return payload;
}

struct Fixture {
    std::unique_ptr<uasset_package, decltype(&uasset_package_release)> owner{
        nullptr, uasset_package_release};
    std::uint32_t target_export = 0U;
};

/** Adds one exported object using the synthetic WorldComposition class import. */
std::uint32_t add_composition_export(uasset_package* package, std::uint32_t import_index,
                                     std::uint32_t object_name,
                                     const std::vector<std::uint8_t>& payload,
                                     std::size_t script_end) {
    uasset_export_info target{};
    target.class_index = -static_cast<std::int32_t>(import_index) - 1;
    target.object_name.index = object_name;
    target.first_export_dependency = -1;
    target.has_script_offsets = 1U;
    target.script_serialization_start_offset = 0;
    target.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t target_index = 0U;
    CHECK(uasset_package_add_export(package, &target, payload.data(), payload.size(), &target_index,
                                    nullptr) == UASSET_OK);
    return target_index;
}

/** Builds a synthetic package with World and WorldComposition class imports and exports. */
Fixture make_fixture(bool swapped, const std::vector<std::uint8_t>& payload, std::size_t script_end,
                     ExportLayout layout) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.owner.get(), GNames[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    uasset_import_info world_import{};
    world_import.class_package.index = N_CORE;
    world_import.class_name.index = N_CLASS;
    world_import.object_name.index = N_WORLD;
    world_import.package_name.index = N_ENGINE;
    world_import.has_package_name = 1U;
    std::uint32_t world_import_index = 0U;
    CHECK(uasset_package_add_import(fixture.owner.get(), &world_import, &world_import_index,
                                    nullptr) == UASSET_OK);
    uasset_import_info composition_import{};
    composition_import.class_package.index = N_CORE;
    composition_import.class_name.index = N_CLASS;
    composition_import.object_name.index = N_WORLD_COMPOSITION;
    composition_import.package_name.index = N_ENGINE;
    composition_import.has_package_name = 1U;
    std::uint32_t composition_import_index = 0U;
    CHECK(uasset_package_add_import(fixture.owner.get(), &composition_import,
                                    &composition_import_index, nullptr) == UASSET_OK);

    const std::uint8_t neighbor_payload[1] = {GNeighborPayloadByte};
    uasset_export_info neighbor_export{};
    neighbor_export.class_index = -static_cast<std::int32_t>(world_import_index) - 1;
    neighbor_export.object_name.index = N_NEIGHBOR_EXPORT;
    neighbor_export.first_export_dependency = -1;
    std::uint32_t neighbor_index = 0U;
    CHECK(uasset_package_add_export(fixture.owner.get(), &neighbor_export, neighbor_payload,
                                    sizeof(neighbor_payload), &neighbor_index,
                                    nullptr) == UASSET_OK);

    if (layout != ExportLayout::no_world_composition) {
        fixture.target_export = add_composition_export(
            fixture.owner.get(), composition_import_index, N_TARGET_EXPORT, payload, script_end);
        if (layout == ExportLayout::duplicate_world_composition) {
            (void)add_composition_export(fixture.owner.get(), composition_import_index,
                                         N_SECOND_TARGET_EXPORT, payload, script_end);
        }
    }
    fixture.owner->package.byte_swapped = swapped;
    fixture.owner->package.summary.byte_swapped = swapped;
    return fixture;
}

std::string take_string(uasset_string& value) {
    if (value.data == nullptr) {
        return {};
    }
    std::string text(value.data, value.length);
    uasset_string_release(&value);
    return text;
}

void verify_tile_one(uasset_world_composition_tile* tile) {
    uasset_name_ref package_name{};
    CHECK(uasset_world_composition_tile_package_name(tile, &package_name, nullptr) == UASSET_OK);
    CHECK(package_name.index == static_cast<std::int32_t>(N_TILE_PKG_A) &&
          package_name.number == 0);

    uasset_world_tile_info_data info{};
    CHECK(uasset_world_composition_tile_info(tile, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.position_x == GTileOneX && info.position_y == GTileOneY &&
          info.position_z == GTileOneZ && info.has_3d_position == 1U);
    for (std::uint32_t index = 0U; index < GBoundsCount; ++index) {
        CHECK(info.bounds[index] == GTileOneBoundsBase + static_cast<float>(index));
    }
    CHECK(info.layer_reserved0 == GTileOneReserved0 &&
          info.layer_reserved1_x == GTileOneReserved1X &&
          info.layer_reserved1_y == GTileOneReserved1Y &&
          info.layer_streaming_distance == GTileOneStreamingDistance);
    CHECK(info.layer_distance_streaming_enabled == 1U && info.hide_in_tile_view == 1U);
    CHECK(info.lod_count == 1U && info.z_order == GTileOneZOrder);
    uasset_string layer_name{};
    uasset_string parent_name{};
    CHECK(uasset_world_composition_tile_layer_name(tile, &layer_name, nullptr) == UASSET_OK);
    CHECK(uasset_world_composition_tile_parent_name(tile, &parent_name, nullptr) == UASSET_OK);
    CHECK(take_string(layer_name) == "LayerA");
    CHECK(take_string(parent_name) == "ParentPkg");

    uasset_name_ref lod_name{};
    CHECK(uasset_world_composition_tile_lod_name(tile, 0U, &lod_name, nullptr) == UASSET_OK);
    CHECK(lod_name.index == static_cast<std::int32_t>(N_LOD_PKG) &&
          lod_name.number == GLodPackageNumber);
    uasset_world_tile_lod_info lod_info{};
    std::memset(&lod_info, 0, sizeof(lod_info));
    CHECK(uasset_world_composition_tile_get_lod_info(tile, 0U, &lod_info, nullptr) == UASSET_OK);
    CHECK(lod_info.struct_size == sizeof(lod_info) &&
          lod_info.relative_streaming_distance == GLodRelativeStreamingDistance &&
          lod_info.reserved0 == GLodReserved0 && lod_info.reserved1 == GLodReserved1 &&
          lod_info.reserved2 == GLodReserved2 && lod_info.reserved3 == GLodReserved3);
}

void verify_tile_two(uasset_world_composition_tile* tile) {
    uasset_name_ref package_name{};
    CHECK(uasset_world_composition_tile_package_name(tile, &package_name, nullptr) == UASSET_OK);
    CHECK(package_name.index == static_cast<std::int32_t>(N_TILE_PKG_B) &&
          package_name.number == 0);
    uasset_world_tile_info_data info{};
    CHECK(uasset_world_composition_tile_info(tile, &info, nullptr) == UASSET_OK);
    CHECK(info.position_x == GTileTwoX && info.position_y == GTileTwoY &&
          info.position_z == GTileTwoZ && info.has_3d_position == 1U);
    for (std::uint32_t index = 0U; index < GBoundsCount; ++index) {
        CHECK(info.bounds[index] == GTileTwoBoundsBase + static_cast<float>(index));
    }
    CHECK(info.layer_reserved0 == GTileTwoReserved0 &&
          info.layer_reserved1_x == GTileTwoReserved1X &&
          info.layer_reserved1_y == GTileTwoReserved1Y &&
          info.layer_streaming_distance == GTileTwoStreamingDistance);
    CHECK(info.layer_distance_streaming_enabled == 0U && info.hide_in_tile_view == 0U);
    CHECK(info.lod_count == 0U && info.z_order == GTileTwoZOrder);
    uasset_string layer_name{};
    uasset_string parent_name{};
    CHECK(uasset_world_composition_tile_layer_name(tile, &layer_name, nullptr) == UASSET_OK);
    CHECK(uasset_world_composition_tile_parent_name(tile, &parent_name, nullptr) == UASSET_OK);
    CHECK(take_string(layer_name) == "LayerB");
    CHECK(take_string(parent_name).empty());
}

void verify_tiles(const uasset_world_composition_tiles* tiles) {
    CHECK(tiles != nullptr);
    if (tiles == nullptr) {
        return;
    }
    CHECK(uasset_world_composition_tiles_count(tiles) == GTileCount);
    uasset_world_composition_tile* first = nullptr;
    uasset_world_composition_tile* second = nullptr;
    CHECK(uasset_world_composition_tiles_get_tile(tiles, 0U, &first, nullptr) == UASSET_OK);
    CHECK(uasset_world_composition_tiles_get_tile(tiles, 1U, &second, nullptr) == UASSET_OK);
    if (first != nullptr) {
        verify_tile_one(first);
        uasset_world_composition_tile_release(first);
    }
    if (second != nullptr) {
        verify_tile_two(second);
        uasset_world_composition_tile_release(second);
    }
}

void test_success(bool swapped) {
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        build_payload(swapped, PayloadKind::normal, script_end);
    Fixture fixture = make_fixture(swapped, payload, script_end, ExportLayout::unique);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    const std::uint8_t* before_data = nullptr;
    std::size_t before_size = 0U;
    CHECK(uasset_package_get_export_payload(fixture.owner.get(), fixture.target_export,
                                            &before_data, &before_size, nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> before(before_data, before_data + before_size);

    uasset_world_composition_tiles* tiles = nullptr;
    CHECK(uasset_package_decode_world_composition_tiles(fixture.owner.get(), &tiles, nullptr) ==
          UASSET_OK);
    verify_tiles(tiles);
    uasset_world_composition_tiles_release(tiles);

    const std::uint8_t* after_data = nullptr;
    std::size_t after_size = 0U;
    CHECK(uasset_package_get_export_payload(fixture.owner.get(), fixture.target_export, &after_data,
                                            &after_size, nullptr) == UASSET_OK);
    CHECK(after_size == before.size() &&
          std::memcmp(after_data, before.data(), before.size()) == 0);
}

void test_missing_tiles(bool swapped) {
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        build_payload(swapped, PayloadKind::missing_tiles, script_end);
    Fixture fixture = make_fixture(swapped, payload, script_end, ExportLayout::unique);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_world_composition_tiles* tiles = nullptr;
    CHECK(uasset_package_decode_world_composition_tiles(fixture.owner.get(), &tiles, nullptr) ==
          UASSET_OK);
    CHECK(tiles != nullptr && uasset_world_composition_tiles_count(tiles) == 0U);
    uasset_world_composition_tiles_release(tiles);
}

void expect_decode_error(bool swapped, PayloadKind kind, ExportLayout layout,
                         uasset_status expected) {
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(swapped, kind, script_end);
    Fixture fixture = make_fixture(swapped, payload, script_end, layout);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_world_composition_tiles* tiles = nullptr;
    CHECK(uasset_package_decode_world_composition_tiles(fixture.owner.get(), &tiles, nullptr) ==
          expected);
    CHECK(tiles == nullptr);
}

void test_rejections(bool swapped) {
    expect_decode_error(swapped, PayloadKind::normal, ExportLayout::no_world_composition,
                        UASSET_ERROR_UNSUPPORTED_OPERATION);
    expect_decode_error(swapped, PayloadKind::normal, ExportLayout::duplicate_world_composition,
                        UASSET_ERROR_UNSUPPORTED_OPERATION);
    expect_decode_error(swapped, PayloadKind::wrong_tiles_type, ExportLayout::unique,
                        UASSET_ERROR_UNSUPPORTED_OPERATION);
    expect_decode_error(swapped, PayloadKind::truncated_tiles, ExportLayout::unique,
                        UASSET_ERROR_MALFORMED_STRUCTURE);
    expect_decode_error(swapped, PayloadKind::trailing_tiles, ExportLayout::unique,
                        UASSET_ERROR_MALFORMED_PROPERTY);

    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        build_payload(swapped, PayloadKind::normal, script_end);
    Fixture old_fixture = make_fixture(swapped, payload, script_end, ExportLayout::unique);
    CHECK(old_fixture.owner != nullptr);
    if (old_fixture.owner != nullptr) {
        old_fixture.owner->package.summary.versions.ue4 = GOldUnsupportedUe4;
        uasset_world_composition_tiles* tiles = nullptr;
        CHECK(uasset_package_decode_world_composition_tiles(
                  old_fixture.owner.get(), &tiles, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(tiles == nullptr);
    }

    Fixture fixture = make_fixture(swapped, payload, script_end, ExportLayout::unique);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner != nullptr) {
        uasset_world_composition_tiles* tiles = nullptr;
        CHECK(uasset_package_decode_world_composition_tiles(nullptr, &tiles, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_world_composition_tiles(
                  fixture.owner.get(), nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

} // namespace

int main() {
    test_success(false);
    test_success(true);
    test_missing_tiles(false);
    test_missing_tiles(true);
    test_rejections(false);
    test_rejections(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.world_composition_package\n");
        return 0;
    }
    std::fprintf(stderr, "%d world composition package check(s) failed\n", GFailures);
    return 1;
}

// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_PACKAGE_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_PACKAGE_FIXTURES_H

/**
 * Synthetic package fixtures for material, animation, import-data and reader sweeps.
 *
 * Every builder produces a complete in-memory package whose decoded success
 * path processes non-empty tagged properties, cached streams, shader-map blocks
 * or native prefixes so allocation-failure coverage reaches real work.
 */

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <string>
#include <vector>

#include "support/allocation/allocation_assets_fixtures.h"

namespace allocation_package_fixtures {

using Bytes = allocation_assets_fixtures::Bytes;
using PackageOwner = allocation_assets_fixtures::PackageOwner;

constexpr std::uint32_t GCachedName = 5U;
constexpr std::uint32_t GPropertyTypeName = 6U;
constexpr std::int32_t GCachedIntValue = 7;
constexpr std::uint8_t GStreamOpaqueByte = 0x5AU;
constexpr std::uint8_t GShaderOpaqueBytes[2] = {0x7FU, 0x80U};

/** Builds one little-endian int-property stream using explicit name indices. */
inline Bytes build_int_stream(std::uint32_t property_name, std::uint32_t type_name,
                              std::int32_t value) {
    Bytes stream;
    world_asset_fixture::tag_int(stream, property_name, type_name, value);
    world_asset_fixture::put_name(stream, 0);
    return stream;
}

/** Builds a saved-data bool and tagged stream for cached-stream decoding. */
inline Bytes build_saved_stream(std::uint32_t property_name, std::uint32_t type_name,
                                std::int32_t value) {
    Bytes saved;
    world_asset_fixture::put_bool32(saved, true);
    const Bytes stream = build_int_stream(property_name, type_name, value);
    saved.insert(saved.end(), stream.begin(), stream.end());
    return saved;
}

/** Builds a minimal package carrying cached-stream property names. */
inline PackageOwner make_cached_stream_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* const names[] = {"None", "CachedValue", "IntProperty"};
    for (const char* name : names) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), name, &added, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    return package;
}

/** Builds a MaterialInterface export with a saved cached stream tail. */
inline PackageOwner make_interface_cached_export_package() {
    Bytes tail;
    world_asset_fixture::put_bool32(tail, true);
    const Bytes stream = build_int_stream(GCachedName, GPropertyTypeName, GCachedIntValue);
    tail.insert(tail.end(), stream.begin(), stream.end());
    tail.push_back(GStreamOpaqueByte);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "MaterialInterface", payload,
                                                   static_cast<std::int64_t>(script_end),
                                                   {"CachedValue", "IntProperty"});
}

/** Builds a MaterialInstanceConstant export with interface and instance streams. */
inline PackageOwner make_instance_cached_export_package() {
    const Bytes interface_stream =
        build_int_stream(GCachedName, GPropertyTypeName, GCachedIntValue);
    const Bytes instance_stream =
        build_int_stream(GCachedName, GPropertyTypeName, GCachedIntValue + 4);
    Bytes tail;
    world_asset_fixture::put_bool32(tail, true);
    tail.insert(tail.end(), interface_stream.begin(), interface_stream.end());
    world_asset_fixture::put_bool32(tail, true);
    tail.insert(tail.end(), instance_stream.begin(), instance_stream.end());
    tail.push_back(GStreamOpaqueByte);
    tail.push_back(0x5BU);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "MaterialInstanceConstant",
                                                   payload, static_cast<std::int64_t>(script_end),
                                                   {"CachedValue", "IntProperty"});
}

/** Builds a Material export carrying two shader-map blocks and opaque tail bytes. */
inline PackageOwner make_shader_maps_package() {
    Bytes tail = allocation_assets_fixtures::build_shader_maps_bytes();
    tail.insert(tail.end(), GShaderOpaqueBytes, GShaderOpaqueBytes + sizeof(GShaderOpaqueBytes));
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "Material", payload,
                                                   static_cast<std::int64_t>(script_end));
}

/** Adds one minimal child export to a material fixture package. */
inline bool add_material_export(uasset_package* package, std::int32_t class_index,
                                std::uint32_t object_name, std::int32_t outer_index,
                                std::uint32_t* out_index) {
    const std::uint8_t payload[1] = {0U};
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.outer_index = outer_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    return uasset_package_add_export(package, &entry, payload, sizeof(payload), out_index,
                                     nullptr) == UASSET_OK;
}

/** Builds a Material package with EditorOnlyData and expression subobjects. */
inline PackageOwner make_material_subobject_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Class",
                                 "/Script/Engine",
                                 "Material",
                                 "MatAsset",
                                 "MatAssetEditorOnlyData",
                                 "MaterialExpressionConstant",
                                 "ExprAsset",
                                 "OtherAsset"};
    for (const char* name : names) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), name, &added, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 4;
    import.package_name.index = 3;
    import.has_package_name = 1U;
    import.outer_index = 0;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK ||
        import_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.object_name.index = 7;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK ||
        import_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::uint32_t export_index = 0U;
    if (!add_material_export(package.get(), -1, 5U, 0, &export_index) || export_index != 0U ||
        !add_material_export(package.get(), -1, 6U, 1, &export_index) || export_index != 1U ||
        !add_material_export(package.get(), -2, 8U, 1, &export_index) || export_index != 2U ||
        !add_material_export(package.get(), -1, 9U, 0, &export_index) || export_index != 3U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Builds an AnimSequence export with compressed framing and curve data. */
inline PackageOwner make_anim_sequence_package() {
    Bytes tail;
    world_asset_fixture::put_bool32(tail, true);
    const Bytes block = allocation_assets_fixtures::build_anim_ddc_block();
    tail.insert(tail.end(), block.begin(), block.end());
    tail.push_back(0xAAU);
    tail.push_back(0xBBU);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "AnimSequence", payload,
                                                   static_cast<std::int64_t>(script_end));
}

/** Builds a UAssetImportData export containing a JSON blob and opaque tail. */
inline PackageOwner make_asset_import_data_package() {
    Bytes payload;
    world_asset_fixture::put_fstring(payload, "{\"SourceFiles\":[{\"DisplayLabelName\":\"A\"}]}");
    payload.push_back(0x90U);
    payload.push_back(0x91U);
    return world_asset_fixture::make_class_package("/Script/Engine", "AssetImportData", payload, 0);
}

/** Builds a USoundWave export with a native flags/GUID tail. */
inline PackageOwner make_inspect_audio_package() {
    const Bytes tail = allocation_assets_fixtures::build_sound_wave_tail();
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "SoundWave", payload,
                                                   static_cast<std::int64_t>(script_end));
}

/** Builds a UStaticMesh export with a native strip/reference/GUID tail. */
inline PackageOwner make_inspect_static_mesh_package() {
    const Bytes tail = allocation_assets_fixtures::build_static_mesh_prefix();
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "StaticMesh", payload,
                                                   static_cast<std::int64_t>(script_end));
}

/** Builds a UTexture2D export with a native strip/bCooked tail. */
inline PackageOwner make_inspect_texture_package() {
    const Bytes tail = allocation_assets_fixtures::build_texture2d_native_prefix();
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload({}, tail, &script_end);
    return world_asset_fixture::make_class_package("/Script/Engine", "Texture2D", payload,
                                                   static_cast<std::int64_t>(script_end));
}

/** Builds package bytes with a local Method=None trailer entry. */
inline Bytes build_trailer_compressed_package_bytes() {
    const Bytes raw = {0x48U, 0x69U};
    const Bytes buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        0x10U, static_cast<std::uint64_t>(buffer.size()), static_cast<std::uint64_t>(raw.size()));
    return test_fixtures::editor_bulk::build_trailer_package({entry}, buffer);
}

} // namespace allocation_package_fixtures

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_PACKAGE_FIXTURES_H

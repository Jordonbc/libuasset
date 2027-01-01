// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_FIXTURES_H

/**
 * Shared synthetic fixtures and sweep driver for asset/format allocation tests.
 *
 * The single libuasset-tests executable provides the centralized allocation
 * replacement operators in allocation_failure_runtime.cpp. Inputs are
 * deterministic synthetic bytes; no real Unreal assets are used.
 */

#include <libuasset/advanced/assets/ai_input_assets.h>
#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/audio_assets.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/assets/static_mesh_reader.h>
#include <libuasset/advanced/assets/texture_readers.h>
#include <libuasset/advanced/assets/umg.h>
#include <libuasset/advanced/package/asset_preservation.h>
#include <libuasset/advanced/package/binary_primitives.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/compressed_buffer.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "allocation_failure_support.h"
#include "allocation_sweep_case.h"
#include "api/common/c_api_internal.h"
#include "support/package/editor_bulk_fixture.h"
#include "support/package/trailer_fixtures.h"
#include "support/world/world_asset_fixture.h"

namespace allocation_assets_fixtures {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = world_asset_fixture::PackageOwner;
using world_asset_fixture::put32;
using world_asset_fixture::put_bool32;
using world_asset_fixture::put_fstring;
using world_asset_fixture::put_name;

constexpr std::uint32_t GUe4Version = 522U;
constexpr std::uint32_t GUe5Version = 1012U;
constexpr std::uint32_t GTrackIndex = 2U;
constexpr std::uint32_t GBoneTreeIndex = 3U;
constexpr std::uint32_t GCompressedRawDataSize = 4U;
constexpr std::uint32_t GInlineStreamBytes = 3U;
constexpr std::uint8_t GInlineStream[GInlineStreamBytes] = {0x41U, 0x42U, 0x43U};
constexpr std::uint32_t GCurveNameIndexA = 5U;
constexpr std::uint32_t GCurveNameIndexB = 6U;
constexpr std::uint32_t GShaderMapBlockCount = 2U;
constexpr std::uint32_t GShaderMapBlockLengthA = 3U;
constexpr std::uint32_t GShaderMapBlockLengthB = 2U;
constexpr std::uint8_t GShaderMapBlockA[3] = {0x11U, 0x22U, 0x33U};
constexpr std::uint8_t GShaderMapBlockB[2] = {0x44U, 0x55U};
constexpr const char GJsonText[] = "{\"key\":\"allocation-sweep-payload\"}";
constexpr std::uint32_t GJsonTextLength = static_cast<std::uint32_t>(sizeof(GJsonText) - 1U);
constexpr std::uint32_t GSoundUncookedFlags = 0x00000002U;
constexpr std::uint8_t GGlobalStripByte = 0x02U;
constexpr std::uint8_t GClassStripByte = 0x82U;
constexpr std::int32_t GBodySetupRef = -3;
constexpr std::int32_t GNavCollisionRef = -7;
constexpr std::int32_t GSoundCueGraphRef = 7;
constexpr std::uint32_t GGuidWords[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
constexpr std::uint32_t GOpaqueCueBytes = 2U;
constexpr std::uint8_t GOpaqueCue[GOpaqueCueBytes] = {0x10U, 0x20U};
constexpr std::uint32_t GBaseFlags = 0x08U;
constexpr std::uint8_t GBaseHistory = 0U;
constexpr std::uint8_t GNoneHistory = 255U;
constexpr std::uint8_t GTableHistory = 11U;
constexpr std::uint32_t GNoneFlags = 0x02U;
constexpr std::uint32_t GTableNumber = 0xFFFFFFFEU;
constexpr std::uint32_t GTextNameCaption = 6U;
constexpr std::uint32_t GTextNameType = 7U;
constexpr std::uint32_t GInputTriggersName = 5U;
constexpr std::uint32_t GInputModifiersName = 6U;
constexpr std::uint32_t GObjectPropertyName = 7U;
constexpr std::uint32_t GArrayPropertyName = 8U;
constexpr std::uint32_t GTargetName = 9U;
constexpr std::uint32_t GUmgRootWidgetName = 5U;
constexpr std::uint32_t GUmgAllWidgetsName = 6U;
constexpr std::uint32_t GWidgetRefs[2] = {1U, 0U};
constexpr std::uint32_t GWidgetRefCount = 2U;
constexpr std::int32_t GRootWidgetRef = 1;
constexpr std::uint32_t GPreservationNameCount = 12U;
constexpr const char* GPreservationNames[GPreservationNameCount] = {
    "None",           "/Script/CoreUObject", "Package",      "Class",
    "/Script/Engine", "Texture2D",           "FieldInt",     "IntProperty",
    "UnknownField",   "UnknownProperty",     "SkippedField", "SkippedType"};
constexpr std::uint32_t GPreservationFieldName = 6U;
constexpr std::uint32_t GPreservationFieldType = 7U;
constexpr std::uint32_t GPreservationUnknownName = 8U;
constexpr std::uint32_t GPreservationUnknownType = 9U;
constexpr std::uint32_t GPreservationSkippedName = 10U;
constexpr std::uint32_t GPreservationSkippedType = 11U;
constexpr std::uint32_t GPreservationFieldValue = 123456U;
constexpr std::uint32_t GPreservationUnknownValue = 0xCAFEBABEU;
constexpr std::uint8_t GUnknownTagFlag = 0x80U;
constexpr std::uint8_t GSkippedTagFlag = 0x20U;
constexpr std::uint8_t GBulkPayload[8] = {0xDEU, 0xADU, 0xBEU, 0xEFU, 0x01U, 0x02U, 0x03U, 0x04U};
constexpr std::uint32_t GEditorBulkIdWords[4] = {0x01234567U, 0x89ABCDEFU, 0x10203040U,
                                                 0x50607080U};
constexpr std::uint8_t GEditorBulkContentId[20] = {0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U,
                                                   0x77U, 0x88U, 0x99U, 0xAAU, 0xBBU, 0xCCU, 0xDDU,
                                                   0xEEU, 0xFFU, 0x10U, 0x20U, 0x30U, 0x40U};
constexpr std::int64_t GEditorBulkPayloadSize = 8;
constexpr std::int64_t GEditorBulkOffset = 64;
constexpr std::uint64_t GEditorBulkStreamPosition = 56U;
constexpr std::uint32_t GEditorBulkCount = 1U;
constexpr std::int32_t GPreservationCustomVersion = 273;
constexpr uasset_custom_version_key GPreservationCustomKey = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                              0x0DEAC7D6U};
constexpr std::int32_t GMetaOffset = 4096;
constexpr std::int32_t GThumbnailOffset = 8192;
constexpr std::int32_t GRegistryOffset = 12288;
constexpr std::int32_t GTileOffset = 16384;
constexpr std::uint32_t GFormatOptionsAlwaysSign = 1U;
constexpr std::uint32_t GFormatOptionMinIntegral = 1U;
constexpr std::uint32_t GFormatOptionMaxIntegral = 2U;
constexpr std::uint32_t GFormatOptionMinFractional = 3U;
constexpr std::uint32_t GFormatOptionMaxFractional = 4U;
constexpr std::uint32_t GFtextMaskStoredFlags = UASSET_FTEXT_FLAG_CONVERTED_PROPERTY |
                                                UASSET_FTEXT_FLAG_INITIALIZED_FROM_STRING |
                                                UASSET_FTEXT_FLAG_IMMUTABLE;
constexpr std::uint32_t GLegacyBulkFlags = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
constexpr std::uint32_t GCompressedRawLayoutBytes = 4U;

/** Appends one host little-endian word. */
inline void put_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    put32(out, value);
}

/** Appends one serialized FString with ANSI characters and NUL. */
inline void put_ansi_string(std::vector<std::uint8_t>& out, const std::string& text) {
    put_fstring(out, text);
}

/** Builds a DDC FString compressed animation framing block with one track. */
inline Bytes build_anim_ddc_block() {
    Bytes block;
    put_word(block, GCompressedRawDataSize);
    put_word(block, 1U);
    put_word(block, GTrackIndex);
    put_word(block, GBoneTreeIndex);
    put_word(block, 2U);
    put_ansi_string(block, "curvea");
    put_ansi_string(block, "curveb");
    put_word(block, GInlineStreamBytes);
    block.insert(block.end(), GInlineStream, GInlineStream + GInlineStreamBytes);
    return block;
}

/** Builds an indexed FName compressed animation framing block with curves. */
inline Bytes build_anim_indexed_block() {
    Bytes block;
    put_word(block, GCompressedRawDataSize);
    put_word(block, 1U);
    put_word(block, GTrackIndex);
    put_word(block, GBoneTreeIndex);
    put_word(block, 2U);
    put_name(block, static_cast<std::int32_t>(GCurveNameIndexA));
    put_name(block, static_cast<std::int32_t>(GCurveNameIndexB));
    put_word(block, GInlineStreamBytes);
    block.insert(block.end(), GInlineStream, GInlineStream + GInlineStreamBytes);
    return block;
}

/** Builds an ASCII JSON FString payload for import-data decoders. */
inline Bytes build_import_json_bytes() {
    Bytes bytes;
    put_word(bytes, GJsonTextLength + 1U);
    bytes.insert(bytes.end(), GJsonText, GJsonText + GJsonTextLength);
    bytes.push_back(0U);
    return bytes;
}

/** Builds a two-block inline material shader-map value. */
inline Bytes build_shader_maps_bytes() {
    Bytes bytes;
    put_word(bytes, GShaderMapBlockCount);
    put_word(bytes, GShaderMapBlockLengthA);
    bytes.insert(bytes.end(), GShaderMapBlockA, GShaderMapBlockA + GShaderMapBlockLengthA);
    put_word(bytes, GShaderMapBlockLengthB);
    bytes.insert(bytes.end(), GShaderMapBlockB, GShaderMapBlockB + GShaderMapBlockLengthB);
    return bytes;
}

/** Builds a USoundWave native tail with flags, legacy raw payload and GUID. */
inline Bytes build_sound_wave_tail() {
    Bytes tail;
    put_word(tail, GSoundUncookedFlags);
    put_word(tail, 1U); /* FByteBulkData PayloadAtEndOfFile. */
    put_word(tail, 0U); /* ElementCount. */
    put_word(tail, 0U); /* SizeOnDisk. */
    put_word(tail, 0U); /* Offset low. */
    put_word(tail, 0U); /* Offset high. */
    for (std::uint32_t word : GGuidWords) {
        put_word(tail, word);
    }
    return tail;
}

/** Builds a USoundCue strip-flag and graph-reference prefix. */
inline Bytes build_sound_cue_prefix() {
    Bytes bytes = {GGlobalStripByte, GClassStripByte};
    put_word(bytes, static_cast<std::uint32_t>(GSoundCueGraphRef));
    return bytes;
}

/** Builds a UStaticMesh native prefix with NavCollision reference and GUID. */
inline Bytes build_static_mesh_prefix() {
    Bytes bytes;
    bytes.push_back(GGlobalStripByte);
    bytes.push_back(GClassStripByte);
    put_bool32(bytes, false);
    put_word(bytes, static_cast<std::uint32_t>(GBodySetupRef));
    put_word(bytes, static_cast<std::uint32_t>(GNavCollisionRef));
    for (std::uint32_t word : GGuidWords) {
        put_word(bytes, word);
    }
    return bytes;
}

/** Builds a UTexture strip-flag native prefix. */
inline Bytes build_texture_native_prefix() {
    return Bytes{GGlobalStripByte, GClassStripByte};
}

/** Builds an uncooked UTexture2D strip-flag and bCooked native prefix. */
inline Bytes build_texture2d_native_prefix() {
    Bytes bytes;
    bytes.push_back(GGlobalStripByte);
    bytes.push_back(GClassStripByte);
    put_bool32(bytes, false);
    return bytes;
}

/** Builds one little-endian FNumberFormattingOptions record with AlwaysSign. */
inline Bytes build_number_formatting_bytes() {
    Bytes bytes;
    put_bool32(bytes, true);
    put_bool32(bytes, false);
    bytes.push_back(0U);
    put_word(bytes, GFormatOptionMinIntegral);
    put_word(bytes, GFormatOptionMaxIntegral);
    put_word(bytes, GFormatOptionMinFractional);
    put_word(bytes, GFormatOptionMaxFractional);
    return bytes;
}

/** Builds one valid persisted FEditorBulkData record prefix. */
inline Bytes build_editor_bulk_prefix() {
    const std::array<std::uint8_t, 20> content_id = {
        0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U, 0x99U,
        0xAAU, 0xBBU, 0xCCU, 0xDDU, 0xEEU, 0xFFU, 0x10U, 0x20U, 0x30U, 0x40U};
    return test_fixtures::editor_bulk::build_editor_prefix(
        0U, false, content_id, GEditorBulkPayloadSize, GEditorBulkOffset);
}

/** Builds one valid method-None FCompressedBuffer. */
inline Bytes build_compressed_buffer_bytes() {
    const Bytes raw = {0x48U, 0x69U};
    return test_fixtures::trailer::build_uncompressed_buffer(raw);
}

/** Builds one complete v1 legacy compressed chunk stream. */
inline Bytes build_bulk_framing_bytes() {
    return Bytes{0xC1U, 0x83U, 0x2AU, 0x9EU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U,
                 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x04U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
                 0x00U, 0x00U, 0x06U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x04U,
                 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x06U, 0x00U, 0x00U, 0x00U,
                 0x00U, 0x00U, 0x00U, 0x00U, 0xAAU, 0xBBU, 0xCCU, 0xDDU};
}

/** Builds one FBulkData metadata record with zero flags. */
inline Bytes build_bulk_record_bytes() {
    Bytes bytes;
    put_word(bytes, 0U);
    put_word(bytes, 1U);
    put_word(bytes, 2U);
    put_word(bytes, 0U);
    put_word(bytes, 0U);
    return bytes;
}

/** Builds a one-entry package with modern tagged attributes. */
inline PackageOwner make_ftext_package(std::uint32_t ue5, const Bytes& wire,
                                       std::int32_t custom_version) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(GUe4Version);
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;
    if (custom_version >= 0) {
        const uasset_custom_version_key key{0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
        if (uasset_package_declare_custom_version(package.get(), key, custom_version, nullptr) !=
            UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    const char* names[] = {"None",    "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                           "Caption", "TextProperty"};
    std::uint32_t index = 0U;
    for (const char* name : names) {
        if (uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(package.get(), &entry, wire.data(), wire.size(), &index,
                                  nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Package plus verified tagged range for one FText view fixture. */
struct FtextFixture {
    PackageOwner package{nullptr, uasset_package_release};
    uasset_tagged_stream_range range{};
};

/** Appends a modern TextProperty tag carrying a Base history value. */
inline void append_base_tag_header(Bytes& wire, std::uint32_t value_size, std::uint8_t root) {
    wire.push_back(root);
    put_name(wire, static_cast<std::int32_t>(GTextNameCaption));
    put_name(wire, static_cast<std::int32_t>(GTextNameType));
    put_word(wire, 0U);
    put_word(wire, value_size);
    wire.push_back(0U);
}

/** Builds a Base-history FText fixture. */
inline FtextFixture make_ftext_base_fixture() {
    FtextFixture fixture;
    Bytes text;
    put_word(text, GBaseFlags);
    text.push_back(GBaseHistory);
    put_ansi_string(text, "N");
    put_ansi_string(text, "K");
    put_word(text, 0xFFFFFFFEU);
    text.push_back(0xA9U);
    text.push_back(0x03U);
    text.push_back(0U);
    text.push_back(0U);
    Bytes wire;
    append_base_tag_header(wire, static_cast<std::uint32_t>(text.size()), 0xABU);
    wire.insert(wire.end(), text.begin(), text.end());
    put_name(wire, 0);
    fixture.range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    fixture.package = make_ftext_package(GUe5Version, wire, -1);
    return fixture;
}

/** Builds a None-history FText fixture without a serialized marker. */
inline FtextFixture make_ftext_none_fixture() {
    FtextFixture fixture;
    Bytes text;
    put_word(text, GNoneFlags);
    text.push_back(GNoneHistory);
    Bytes wire;
    append_base_tag_header(wire, static_cast<std::uint32_t>(text.size()), 0xBAU);
    wire.insert(wire.end(), text.begin(), text.end());
    put_name(wire, 0);
    fixture.range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    fixture.package = make_ftext_package(GUe5Version, wire, -1);
    return fixture;
}

/** Builds a StringTableEntry-history FText fixture. */
inline FtextFixture make_ftext_table_fixture() {
    FtextFixture fixture;
    Bytes text;
    put_word(text, GBaseFlags);
    text.push_back(GTableHistory);
    put_name(text, 6, static_cast<std::int32_t>(GTableNumber));
    put_word(text, 0xFFFFFFFEU);
    text.push_back(0xA9U);
    text.push_back(0x03U);
    text.push_back(0U);
    text.push_back(0U);
    Bytes wire;
    append_base_tag_header(wire, static_cast<std::uint32_t>(text.size()), 0x2AU);
    wire.insert(wire.end(), text.begin(), text.end());
    put_name(wire, 0);
    fixture.range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    fixture.package = make_ftext_package(GUe5Version, wire, -1);
    return fixture;
}

/** Builds a Texture2D export with custom version, metadata offsets and opaque tail. */
inline PackageOwner make_preservation_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(GUe4Version);
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(GUe5Version);
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;
    for (const char* name : GPreservationNames) {
        std::uint32_t index = 0U;
        if (uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (uasset_package_declare_custom_version(package.get(), GPreservationCustomKey,
                                              GPreservationCustomVersion, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 3;
    import.object_name.index = 5;
    import.package_name.index = 4;
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }

    Bytes tags;
    world_asset_fixture::tag_int(tags, GPreservationFieldName, GPreservationFieldType,
                                 static_cast<std::int32_t>(GPreservationFieldValue));
    put_name(tags, static_cast<std::int32_t>(GPreservationUnknownName));
    put_name(tags, static_cast<std::int32_t>(GPreservationUnknownType));
    put_word(tags, 0U);
    put_word(tags, 4U);
    tags.push_back(GUnknownTagFlag);
    put_word(tags, GPreservationUnknownValue);
    put_name(tags, static_cast<std::int32_t>(GPreservationSkippedName));
    put_name(tags, static_cast<std::int32_t>(GPreservationSkippedType));
    put_word(tags, 0U);
    put_word(tags, 0U);
    tags.push_back(GSkippedTagFlag);

    Bytes payload;
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    world_asset_fixture::tag_terminator(payload);
    const std::size_t script_end = payload.size();
    put_word(payload, 0U);
    payload.push_back(0U);
    payload.push_back(0U);
    put_word(payload, 0U);
    const Bytes editor_prefix = build_editor_bulk_prefix();
    payload.insert(payload.end(), editor_prefix.begin(), editor_prefix.end());
    payload.insert(payload.end(), GBulkPayload, GBulkPayload + sizeof(GBulkPayload));

    uasset_export_info entry{};
    entry.class_index = -static_cast<std::int32_t>(import_index) - 1;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package->package.summary.metadata_offset = GMetaOffset;
    package->package.summary.thumbnail_table_offset = GThumbnailOffset;
    package->package.summary.asset_registry_data_offset = GRegistryOffset;
    package->package.summary.world_tile_info_data_offset = GTileOffset;
    return package;
}

/** Appends one synthetic target export with names matching the package name table. */
inline bool add_target_export(uasset_package* package, std::uint32_t object_name_index) {
    const Bytes payload = {0U};
    uasset_export_info entry{};
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(object_name_index);
    entry.first_export_dependency = -1;
    std::uint32_t index = 0U;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), &index,
                                     nullptr) == UASSET_OK;
}

/** Builds a decoded UInputAction fixture with non-empty trigger/modifier arrays. */
inline PackageOwner make_input_action_package() {
    Bytes trigger_value;
    put_word(trigger_value, 2U);
    put_word(trigger_value, 1U);
    put_word(trigger_value, 0U);
    Bytes modifier_value;
    put_word(modifier_value, 1U);
    put_word(modifier_value, 0U);
    Bytes tags;
    world_asset_fixture::tag_array(tags, GInputTriggersName, GArrayPropertyName,
                                   GObjectPropertyName, trigger_value);
    world_asset_fixture::tag_array(tags, GInputModifiersName, GArrayPropertyName,
                                   GObjectPropertyName, modifier_value);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    PackageOwner package = world_asset_fixture::make_class_package(
        "/Script/EnhancedInput", "InputAction", payload, static_cast<std::int64_t>(script_end),
        {"Triggers", "Modifiers", "ObjectProperty", "ArrayProperty", "Target"});
    if (package && !add_target_export(package.get(), GTargetName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Builds a decoded UWidgetTree fixture with RootWidget and AllWidgets. */
inline PackageOwner make_umg_widget_tree_package() {
    Bytes widget_value;
    put_word(widget_value, GWidgetRefCount);
    for (std::uint32_t ref : GWidgetRefs) {
        put_word(widget_value, ref);
    }
    Bytes tags;
    world_asset_fixture::tag_object(tags, GUmgRootWidgetName, GObjectPropertyName, GRootWidgetRef);
    world_asset_fixture::tag_array(tags, GUmgAllWidgetsName, GArrayPropertyName,
                                   GObjectPropertyName, widget_value);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    PackageOwner package = world_asset_fixture::make_class_package(
        "/Script/UMG", "WidgetTree", payload, static_cast<std::int64_t>(script_end),
        {"RootWidget", "AllWidgets", "ObjectProperty", "ArrayProperty", "Target"});
    if (package && !add_target_export(package.get(), GTargetName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/**
 * Sweeps one operation across injected failure points and checks containment.
 *
 * Outputs must stay unchanged on injected failure with a structured internal
 * error and restored live allocations; success must be reachable. The expected
 * failure-point count is asserted so allocation-free exemptions are proven to
 * remain at zero while swept exports must observe at least one tracked point.
 */
template <typename Outputs, typename Operation, typename Verify, typename Cleanup>
void sweep_assets_case(const char* label, Outputs before, Operation operation, Verify verify,
                       Cleanup cleanup, bool expect_failure_points) {
    const long baseline = allocation_test::live_allocations();
    bool saw_success = false;
    long failure_points = 0L;
    for (long failure_index = 0L; failure_index <= allocation_test::kMaximumFailurePoints;
         ++failure_index) {
        Outputs outputs = before;
        const std::array<unsigned char, sizeof(Outputs)> initial_bytes =
            allocation_test::snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        allocation_test::SweepResult result = allocation_test::injected_call(
            failure_index, [&]() -> uasset_status { return operation(outputs, &error); });
        allocation_test::end_injection();
        CHECK(!result.escaped_exception);
        if (result.escaped_exception) {
            break;
        }
        if (!(result.allocation_attempts > failure_index)) {
            saw_success = result.status == UASSET_OK;
            if (result.status == UASSET_OK) {
                if (!expect_failure_points) {
                    CHECK(result.allocation_attempts == 0L);
                }
                verify(outputs, result);
            }
            cleanup(outputs);
            CHECK(allocation_test::live_allocations() == baseline);
            break;
        }
        if (result.status == UASSET_OK) {
            saw_success = true;
            verify(outputs, result);
            cleanup(outputs);
            CHECK(allocation_test::live_allocations() == baseline);
            continue;
        }
        ++failure_points;
        CHECK(allocation_test::object_bytes_equal(outputs, initial_bytes));
        allocation_test::check_structured_internal(error);
        cleanup(outputs);
        CHECK(allocation_test::live_allocations() == baseline);
    }
    CHECK(saw_success);
    if (expect_failure_points) {
        CHECK(failure_points > 0L);
    } else {
        CHECK(failure_points == 0L);
    }
    std::printf("[INFO] allocation sweep %s: %ld failure point(s)\n", label, failure_points);
}

/** Sweeps an operation with no owned outputs. */
template <typename Operation>
void sweep_no_outputs(const char* label, Operation operation, bool expect_failure_points) {
    struct NoOutputs {};
    sweep_assets_case<NoOutputs>(
        label, NoOutputs{}, [&](NoOutputs&, uasset_error* error) { return operation(error); },
        [](const NoOutputs&, const allocation_test::SweepResult&) {}, [](NoOutputs&) {},
        expect_failure_points);
}

} // namespace allocation_assets_fixtures

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_FIXTURES_H

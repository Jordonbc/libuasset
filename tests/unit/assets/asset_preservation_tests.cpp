// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/asset_preservation.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_ENGINE = 4,
    N_TEXTURE2D = 5,
    N_FIELD_INT = 6,
    N_INT_PROPERTY = 7,
    N_UNKNOWN_FIELD = 8,
    N_UNKNOWN_PROPERTY = 9,
    N_SKIPPED_FIELD = 10,
    N_SKIPPED_TYPE = 11,
    N_MATERIAL = 12,
    N_ANIM_SEQUENCE = 13,
    N_SOUND_WAVE = 14,
    N_DATATABLE = 15,
    N_COUNT = 16
};

constexpr const char* GNames[N_COUNT] = {
    "None",           "/Script/CoreUObject", "Package",      "Class",
    "/Script/Engine", "Texture2D",           "FieldInt",     "IntProperty",
    "UnknownField",   "UnknownProperty",     "SkippedField", "SkippedType",
    "Material",       "AnimSequence",        "SoundWave",    "DataTable"};
constexpr std::uint32_t GUe4Version = 522U;
constexpr std::uint32_t GUe5Version = 1012U;
constexpr std::uint8_t GUnknownFlag = 0x80U;
constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::uint32_t GFieldValue = 123456U;
constexpr std::uint32_t GUnknownValue = 0xCAFEBABEU;
constexpr std::uint32_t GBulkIdWords[4] = {0x01234567U, 0x89ABCDEFU, 0x10203040U, 0x50607080U};
constexpr std::uint8_t GBulkContentId[20] = {0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U,
                                             0x77U, 0x88U, 0x99U, 0xAAU, 0xBBU, 0xCCU, 0xDDU,
                                             0xEEU, 0xFFU, 0x10U, 0x20U, 0x30U, 0x40U};
constexpr std::uint8_t GBulkPayload[8] = {0xDEU, 0xADU, 0xBEU, 0xEFU, 0x01U, 0x02U, 0x03U, 0x04U};
constexpr std::int64_t GBulkPayloadSize = 8;
constexpr uasset_custom_version_key GCustomKey = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                  0x0DEAC7D6U};
constexpr std::int32_t GCustomVersion = 273;
constexpr const char* GCustomKeyText = "601D1886-AC64-4F84-AA16-D3DE0DEAC7D6";
constexpr const char* GCustomRegisteredText = "FFortniteMainBranchObjectVersion";
constexpr std::size_t GOpaqueHeaderSize = 6U;
constexpr std::uint32_t GMaterialPtrCount = 2U;
constexpr std::uint32_t GSoundUncookedFlags = 0x00000006U;
constexpr std::int32_t GMetadataOffset = 4096;
constexpr std::int32_t GThumbnailOffset = 8192;
constexpr std::int32_t GRegistryOffset = 12288;
constexpr std::int32_t GTileOffset = 16384;

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
    Bytes payload;
    Bytes tagged_stream;
    Bytes opaque_native;
    Bytes editor_bulk_prefix;
};

void put_u8(Bytes& out, std::uint8_t value) {
    out.push_back(value);
}

void put_u32_order(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_i32_order(Bytes& out, std::int32_t value, bool swapped) {
    put_u32_order(out, static_cast<std::uint32_t>(value), swapped);
}

void put_i64_order(Bytes& out, std::int64_t value, bool swapped) {
    const std::uint64_t raw = static_cast<std::uint64_t>(value);
    if (!swapped) {
        for (std::uint32_t index = 0U; index < 8U; ++index) {
            out.push_back(static_cast<std::uint8_t>((raw >> (8U * index)) & 0xFFU));
        }
    } else {
        for (std::uint32_t index = 0U; index < 8U; ++index) {
            out.push_back(static_cast<std::uint8_t>((raw >> (8U * (7U - index))) & 0xFFU));
        }
    }
}

void put_name_order(Bytes& out, std::uint32_t name, bool swapped) {
    put_u32_order(out, name, swapped);
    put_u32_order(out, 0U, swapped);
}

void put_modern_tag(Bytes& out, bool swapped, std::uint32_t property_name, std::uint32_t type_name,
                    const Bytes& value, std::uint8_t flags) {
    put_name_order(out, property_name, swapped);
    put_name_order(out, type_name, swapped);
    put_i32_order(out, 0, swapped);
    put_i32_order(out, static_cast<std::int32_t>(value.size()), swapped);
    put_u8(out, flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(Bytes& out, bool swapped) {
    put_name_order(out, N_NONE, swapped);
}

void make_bulk_prefix(Bytes& out, bool swapped) {
    put_u32_order(out, 0U, swapped); // Flags 0 require the OffsetInFile field.
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        put_u32_order(out, GBulkIdWords[index], swapped);
    }
    out.insert(out.end(), GBulkContentId, GBulkContentId + sizeof(GBulkContentId));
    put_i64_order(out, GBulkPayloadSize, swapped);
    put_i64_order(out, 0, swapped); // OffsetInFile: placeholder inline record.
}

bool make_fixture(Fixture& fixture, bool swapped, bool cooked) {
    fixture.payload.clear();
    fixture.tagged_stream.clear();
    fixture.opaque_native.clear();
    fixture.editor_bulk_prefix.clear();
    fixture.package.reset(uasset_package_create(nullptr));
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return false;
    }
    fixture.package->package.summary.versions.ue4 = GUe4Version;
    fixture.package->package.summary.versions.ue5 = GUe5Version;
    fixture.package->package.byte_swapped = swapped;
    fixture.package->package.summary.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.package.get(), GNames[index], &added, nullptr) ==
              UASSET_OK);
        CHECK(added == index);
    }
    CHECK(uasset_package_declare_custom_version(fixture.package.get(), GCustomKey, GCustomVersion,
                                                nullptr) == UASSET_OK);
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_CLASS;
    import.object_name.index = N_TEXTURE2D;
    import.package_name.index = N_ENGINE;
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &import_index, nullptr) ==
          UASSET_OK);

    Bytes tags;
    Bytes int_value;
    put_i32_order(int_value, static_cast<std::int32_t>(GFieldValue), swapped);
    put_modern_tag(tags, swapped, N_FIELD_INT, N_INT_PROPERTY, int_value, 0U);
    Bytes unknown_value;
    put_u32_order(unknown_value, GUnknownValue, swapped);
    put_modern_tag(tags, swapped, N_UNKNOWN_FIELD, N_UNKNOWN_PROPERTY, unknown_value, GUnknownFlag);
    put_modern_tag(tags, swapped, N_SKIPPED_FIELD, N_SKIPPED_TYPE, Bytes(), GSkippedFlag);

    fixture.payload.push_back(0U); // Root class-control byte.
    fixture.payload.insert(fixture.payload.end(), tags.begin(), tags.end());
    put_terminator(fixture.payload, swapped);
    fixture.tagged_stream = fixture.payload;
    const std::size_t script_end = fixture.payload.size();
    put_i32_order(fixture.payload, 0, swapped); // Lazy GUID marker: false.
    put_u8(fixture.opaque_native, 0U);          // GlobalStripFlags.
    put_u8(fixture.opaque_native, 0U);          // ClassStripFlags.
    put_i32_order(fixture.opaque_native, cooked ? 1 : 0, swapped);
    make_bulk_prefix(fixture.editor_bulk_prefix, swapped);
    fixture.opaque_native.insert(fixture.opaque_native.end(), fixture.editor_bulk_prefix.begin(),
                                 fixture.editor_bulk_prefix.end());
    fixture.opaque_native.insert(fixture.opaque_native.end(), GBulkPayload,
                                 GBulkPayload + sizeof(GBulkPayload));
    fixture.payload.insert(fixture.payload.end(), fixture.opaque_native.begin(),
                           fixture.opaque_native.end());

    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = N_TEXTURE2D;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &export_index, nullptr) == UASSET_OK);

    fixture.package->package.summary.metadata_offset = GMetadataOffset;
    fixture.package->package.summary.thumbnail_table_offset = GThumbnailOffset;
    fixture.package->package.summary.asset_registry_data_offset = GRegistryOffset;
    fixture.package->package.summary.world_tile_info_data_offset = GTileOffset;
    return true;
}

bool make_simple_asset(Fixture& fixture, bool swapped, std::uint32_t class_name_index,
                       const Bytes& tail) {
    fixture.payload.clear();
    fixture.tagged_stream.clear();
    fixture.opaque_native.clear();
    fixture.editor_bulk_prefix.clear();
    fixture.package.reset(uasset_package_create(nullptr));
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return false;
    }
    fixture.package->package.summary.versions.ue4 = GUe4Version;
    fixture.package->package.summary.versions.ue5 = GUe5Version;
    fixture.package->package.byte_swapped = swapped;
    fixture.package->package.summary.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.package.get(), GNames[index], &added, nullptr) ==
              UASSET_OK);
        CHECK(added == index);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_CLASS;
    import.object_name.index = static_cast<std::int32_t>(class_name_index);
    import.package_name.index = N_ENGINE;
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &import_index, nullptr) ==
          UASSET_OK);

    fixture.payload.push_back(0U);
    put_terminator(fixture.payload, swapped);
    fixture.tagged_stream = fixture.payload;
    const std::size_t script_end = fixture.payload.size();
    put_i32_order(fixture.payload, 0, swapped);
    fixture.payload.insert(fixture.payload.end(), tail.begin(), tail.end());
    fixture.opaque_native = tail;

    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(class_name_index);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &export_index, nullptr) == UASSET_OK);
    return true;
}

bool bytes_are(const std::uint8_t* data, size_t size, const Bytes& expected) {
    return size == expected.size() &&
           (size == 0U || (data != nullptr && std::memcmp(data, expected.data(), size) == 0));
}

bool text_is(uasset_string* text, const char* expected) {
    const bool equal = text->data != nullptr && text->length == std::strlen(expected) &&
                       std::memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

void test_preservation(bool swapped, bool cooked) {
    Fixture fixture;
    CHECK(make_fixture(fixture, swapped, cooked));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.export_index == 0U && info.asset_family == UASSET_ASSET_FAMILY_TEXTURE2D);
    CHECK(info.byte_swapped == (swapped ? 1U : 0U));
    CHECK(info.custom_version_count == 1U);
    CHECK(info.tagged_property_count == 3U);
    CHECK(info.unknown_flag_tag_count == 1U);
    CHECK(info.skipped_tag_count == 1U);
    CHECK(info.extension_tag_count == 0U);
    CHECK(info.package_flags == fixture.package->package.summary.package_flags);
    CHECK(info.file_version_ue4 == static_cast<std::int32_t>(GUe4Version) &&
          info.file_version_ue5 == static_cast<std::int32_t>(GUe5Version));
    CHECK(info.outer_index == 0 && info.class_index == -1 && info.super_index == 0);
    CHECK(info.outer_reference_kind == static_cast<std::uint32_t>(UASSET_REFERENCE_NULL));
    CHECK(info.class_reference_kind == static_cast<std::uint32_t>(UASSET_REFERENCE_IMPORT));
    CHECK(info.super_reference_kind == static_cast<std::uint32_t>(UASSET_REFERENCE_NULL));
    CHECK(info.has_property_frame == 1U && info.has_opaque_native_block == 1U);
    CHECK(info.has_cooked_flag == 1U && info.is_cooked == (cooked ? 1U : 0U));
    CHECK(info.payload_size == fixture.payload.size());
    CHECK(info.tagged_stream_offset == 0U &&
          info.tagged_stream_length == fixture.tagged_stream.size());
    CHECK(info.opaque_native_size == fixture.opaque_native.size());
    CHECK(info.has_metadata_sections == 1U);
    const std::uint32_t expected_flags =
        UASSET_ASSET_PRESERVATION_FLAG_CUSTOM_VERSIONS_PRESERVED |
        UASSET_ASSET_PRESERVATION_FLAG_EXPORT_PAYLOAD_PRESERVED |
        UASSET_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED |
        UASSET_ASSET_PRESERVATION_FLAG_UNKNOWN_TAG_FLAGS_PRESENT |
        UASSET_ASSET_PRESERVATION_FLAG_SKIPPED_TAGS_PRESENT |
        UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT |
        UASSET_ASSET_PRESERVATION_FLAG_SUBOBJECT_ORDERING_PRESERVED |
        UASSET_ASSET_PRESERVATION_FLAG_METADATA_FIELDS_PRESERVED |
        UASSET_ASSET_PRESERVATION_FLAG_METADATA_SECTIONS_PRESENT |
        UASSET_ASSET_PRESERVATION_FLAG_STRIP_FLAGS_PRESENT;
    CHECK((info.flags & expected_flags) == expected_flags);
    if (swapped) {
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_BYTE_SWAPPED) != 0U);
    } else {
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_BYTE_SWAPPED) == 0U);
    }
    if (cooked) {
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED) != 0U);
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_COOKED_ONLY) != 0U);
        CHECK(info.cooked_validation_status ==
              static_cast<std::uint32_t>(UASSET_ERROR_UNSUPPORTED_COOKED));
    } else {
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED) == 0U);
        CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_COOKED_ONLY) == 0U);
        CHECK(info.cooked_validation_status == static_cast<std::uint32_t>(UASSET_OK));
    }

    const std::uint8_t* payload = nullptr;
    size_t payload_size = 0U;
    CHECK(uasset_asset_preservation_get_export_payload(report, &payload, &payload_size, nullptr) ==
          UASSET_OK);
    CHECK(bytes_are(payload, payload_size, fixture.payload));
    const std::uint8_t* stream = nullptr;
    size_t stream_size = 0U;
    CHECK(uasset_asset_preservation_get_tagged_stream(report, &stream, &stream_size, nullptr) ==
          UASSET_OK);
    CHECK(bytes_are(stream, stream_size, fixture.tagged_stream));
    const std::uint8_t* opaque = nullptr;
    size_t opaque_size = 0U;
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque, &opaque_size, nullptr) ==
          UASSET_OK);
    CHECK(bytes_are(opaque, opaque_size, fixture.opaque_native));

    uasset_editor_bulk_data_info bulk;
    std::memset(&bulk, 0, sizeof(bulk));
    bulk.struct_size = sizeof(bulk);
    size_t bulk_consumed = 0U;
    CHECK(opaque_size >= GOpaqueHeaderSize);
    CHECK(uasset_editor_bulk_data_decode(swapped ? 1U : 0U, opaque + GOpaqueHeaderSize,
                                         opaque_size - GOpaqueHeaderSize, &bulk, &bulk_consumed,
                                         nullptr) == UASSET_OK);
    CHECK(bulk_consumed == fixture.editor_bulk_prefix.size());
    CHECK(bulk.flags == 0U && bulk.payload_size == GBulkPayloadSize);
    CHECK(bulk.has_offset_in_file == 1U && bulk.offset_in_file == 0);
    CHECK(bulk.bulk_data_id_words[0] == GBulkIdWords[0] &&
          bulk.bulk_data_id_words[1] == GBulkIdWords[1] &&
          bulk.bulk_data_id_words[2] == GBulkIdWords[2] &&
          bulk.bulk_data_id_words[3] == GBulkIdWords[3]);
    CHECK(std::memcmp(bulk.payload_content_id, GBulkContentId, sizeof(GBulkContentId)) == 0);
    CHECK(opaque_size >= GOpaqueHeaderSize + bulk_consumed + sizeof(GBulkPayload));
    CHECK(std::memcmp(opaque + GOpaqueHeaderSize + bulk_consumed, GBulkPayload,
                      sizeof(GBulkPayload)) == 0);

    uasset_package_summary_metadata metadata;
    std::memset(&metadata, 0, sizeof(metadata));
    CHECK(uasset_asset_preservation_get_summary_metadata(report, &metadata, nullptr) == UASSET_OK);
    CHECK(metadata.metadata_offset == GMetadataOffset &&
          metadata.thumbnail_table_offset == GThumbnailOffset &&
          metadata.asset_registry_data_offset == GRegistryOffset &&
          metadata.world_tile_info_data_offset == GTileOffset);

    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.has_property_frame == 1U && inspection.has_opaque_native_block == 1U);
    CHECK(inspection.opaque_native_offset == fixture.payload.size() - fixture.opaque_native.size());

    CHECK(uasset_asset_preservation_custom_version_count(report) == 1U);
    uasset_custom_version_info version;
    std::memset(&version, 0, sizeof(version));
    uasset_string key = {nullptr, 0U};
    uasset_string friendly = {nullptr, 0U};
    uasset_string registered = {nullptr, 0U};
    CHECK(uasset_asset_preservation_get_custom_version(report, 0U, &version, &key, &friendly,
                                                       &registered, nullptr) == UASSET_OK);
    CHECK(version.key_a == GCustomKey.a && version.key_b == GCustomKey.b &&
          version.key_c == GCustomKey.c && version.key_d == GCustomKey.d);
    CHECK(version.version == GCustomVersion);
    CHECK(text_is(&key, GCustomKeyText));
    CHECK(friendly.length == 0U);
    uasset_string_release(&friendly);
    CHECK(text_is(&registered, GCustomRegisteredText));

    uasset_asset_preservation_info unchanged;
    std::memset(&unchanged, 0, sizeof(unchanged));
    CHECK(uasset_asset_preservation_get_info(report, &unchanged, nullptr) == UASSET_OK);
    uasset_string key_only = {nullptr, 0U};
    CHECK(uasset_asset_preservation_get_custom_version(report, 0U, &version, &key_only, nullptr,
                                                       nullptr, nullptr) == UASSET_OK);
    CHECK(text_is(&key_only, GCustomKeyText));
    CHECK(uasset_asset_preservation_custom_version_count(report) == 1U);
    uasset_asset_preservation_report_release(report);
}

void test_material_shader_maps(bool swapped) {
    Bytes tail;
    put_i32_order(tail, static_cast<std::int32_t>(GMaterialPtrCount), swapped);
    const Bytes shader_one = {0xA1U, 0xB2U, 0xC3U};
    const Bytes shader_two = {0xD4U, 0xE5U};
    put_i32_order(tail, static_cast<std::int32_t>(shader_one.size()), swapped);
    tail.insert(tail.end(), shader_one.begin(), shader_one.end());
    put_i32_order(tail, static_cast<std::int32_t>(shader_two.size()), swapped);
    tail.insert(tail.end(), shader_two.begin(), shader_two.end());
    const std::size_t shader_bytes = tail.size();
    const Bytes opaque = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U};
    tail.insert(tail.end(), opaque.begin(), opaque.end());

    Fixture fixture;
    CHECK(make_simple_asset(fixture, swapped, N_MATERIAL, tail));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.asset_family == UASSET_ASSET_FAMILY_MATERIAL);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_SHADER_MAP_BLOCKS_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED) == 0U);
    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.has_shader_map_blocks == 1U && inspection.shader_map_block_count == 2U);
    CHECK(inspection.has_opaque_native_block == 1U &&
          inspection.opaque_native_size == opaque.size());
    const std::uint8_t* opaque_data = nullptr;
    size_t opaque_size = 0U;
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque_data, &opaque_size,
                                                      nullptr) == UASSET_OK);
    CHECK(bytes_are(opaque_data, opaque_size, opaque));
    const std::uint8_t* payload = nullptr;
    size_t payload_size = 0U;
    CHECK(uasset_asset_preservation_get_export_payload(report, &payload, &payload_size, nullptr) ==
          UASSET_OK);
    CHECK(bytes_are(payload, payload_size, fixture.payload));
    const std::size_t tail_offset = fixture.payload.size() - tail.size();
    uasset_byte_range blocks[2] = {};
    std::uint32_t block_count = 0U;
    std::uint64_t consumed = 0U;
    CHECK(uasset_material_shader_maps_decode(swapped ? 1U : 0U, payload + tail_offset, tail.size(),
                                             blocks, GMaterialPtrCount, &block_count, &consumed,
                                             nullptr) == UASSET_OK);
    CHECK(block_count == GMaterialPtrCount && consumed == shader_bytes);
    CHECK(blocks[0].size == shader_one.size() && blocks[1].size == shader_two.size());
    CHECK(std::memcmp(payload + tail_offset + consumed, opaque.data(), opaque.size()) == 0);
    uasset_asset_preservation_report_release(report);
}

void test_data_table_section(bool swapped) {
    Bytes tail;
    put_i32_order(tail, 1, swapped);
    const Bytes row_bytes = {0xAAU, 0xBBU, 0xCCU};
    tail.insert(tail.end(), row_bytes.begin(), row_bytes.end());
    Fixture fixture;
    CHECK(make_simple_asset(fixture, swapped, N_DATATABLE, tail));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.asset_family == UASSET_ASSET_FAMILY_DATA_TABLE);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_DATA_TABLE_SECTION_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED) == 0U);
    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.has_data_table_section == 1U && inspection.data_table_row_count == 1);
    CHECK(inspection.data_table_offset == fixture.payload.size() - tail.size() &&
          inspection.data_table_size == tail.size());
    const std::uint8_t* opaque = nullptr;
    size_t opaque_size = 0U;
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque, &opaque_size, nullptr) ==
          UASSET_OK);
    CHECK(bytes_are(opaque, opaque_size, tail));
    uasset_asset_preservation_report_release(report);
}

void test_animation_compressed_opaque(bool swapped) {
    Bytes tail;
    put_i32_order(tail, 1, swapped);
    const Bytes opaque = {0x91U, 0x92U, 0x93U, 0x94U, 0x95U, 0x96U};
    tail.insert(tail.end(), opaque.begin(), opaque.end());
    Fixture fixture;
    CHECK(make_simple_asset(fixture, swapped, N_ANIM_SEQUENCE, tail));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.asset_family == UASSET_ASSET_FAMILY_ANIM_SEQUENCE);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_ANIM_COMPRESSED_FLAG_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT) != 0U);
    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.has_anim_compressed_flag == 1U && inspection.anim_compressed == 1U);
    const std::uint8_t* opaque_data = nullptr;
    size_t opaque_size = 0U;
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque_data, &opaque_size,
                                                      nullptr) == UASSET_OK);
    CHECK(bytes_are(opaque_data, opaque_size, opaque));
    uasset_asset_preservation_report_release(report);
}

void test_sound_flags_opaque(bool swapped) {
    Bytes tail;
    put_u32_order(tail, GSoundUncookedFlags, swapped);
    const Bytes opaque = {0xB1U, 0xB2U, 0xB3U, 0xB4U};
    tail.insert(tail.end(), opaque.begin(), opaque.end());
    Fixture fixture;
    CHECK(make_simple_asset(fixture, swapped, N_SOUND_WAVE, tail));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_asset_preservation_report* report = nullptr;
    CHECK(uasset_package_inspect_asset_preservation(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.asset_family == UASSET_ASSET_FAMILY_SOUND_WAVE);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_SOUND_WAVE_FLAGS_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT) != 0U);
    CHECK((info.flags & UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED) == 0U);
    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.has_sound_wave_flags == 1U &&
          inspection.sound_wave_flags == GSoundUncookedFlags);
    CHECK(inspection.has_cooked_flag == 1U && inspection.is_cooked == 0U);
    const std::uint8_t* opaque_data = nullptr;
    size_t opaque_size = 0U;
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque_data, &opaque_size,
                                                      nullptr) == UASSET_OK);
    CHECK(bytes_are(opaque_data, opaque_size, tail));
    CHECK(opaque_size == 4U + opaque.size() &&
          std::memcmp(opaque_data + 4U, opaque.data(), opaque.size()) == 0);
    uasset_asset_preservation_report_release(report);
}

void test_invalid_arguments() {
    uasset_asset_preservation_report* sentinel =
        reinterpret_cast<uasset_asset_preservation_report*>(static_cast<std::uintptr_t>(1U));
    uasset_asset_preservation_report* report = sentinel;
    CHECK(uasset_package_inspect_asset_preservation(nullptr, 0U, &report, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    const std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_asset_preservation_get_export_payload(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 0U);
    uasset_asset_preservation_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_preservation_get_info(nullptr, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(info.struct_size == 0U);
    uasset_asset_preservation_report_release(nullptr);
}

} // namespace

int main() {
    test_preservation(false, false);
    test_preservation(true, false);
    test_preservation(false, true);
    test_preservation(true, true);
    test_material_shader_maps(false);
    test_material_shader_maps(true);
    test_data_table_section(false);
    test_data_table_section(true);
    test_animation_compressed_opaque(false);
    test_animation_compressed_opaque(true);
    test_sound_flags_opaque(false);
    test_sound_flags_opaque(true);
    test_invalid_arguments();
    if (GFailures == 0) {
        std::printf("[PASS] unit.asset_preservation\n");
        return 0;
    }
    std::fprintf(stderr, "%d asset preservation check(s) failed\n", GFailures);
    return 1;
}

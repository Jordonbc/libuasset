// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_match.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/class_import_fixture.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

enum NameIndex {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_ASSET = 5,
    N_STRUCT_PROPERTY = 6,
    N_FIELD_A = 7,
    N_OLD_STRUCT = 8,
    N_NEW_STRUCT = 9,
    N_MYGAME = 10,
    N_MYGAME_PATH = 11,
    N_NAME_COUNT = 12
};

constexpr std::uint32_t GMapEntrySize = sizeof(uasset_schema_match_struct_map_entry);
constexpr std::uint8_t GLegacyGuidBytes[16] = {0x44U, 0x33U, 0x22U, 0x11U, 0x88U, 0x77U,
                                               0x66U, 0x55U, 0xCCU, 0xBBU, 0xAAU, 0x99U,
                                               0x00U, 0xFFU, 0xEEU, 0xDDU};
constexpr std::uint8_t GLegacyValueBytes[4] = {0x0AU, 0x00U, 0x00U, 0x00U};

void put_u8(Bytes& out, std::uint8_t value) {
    out.push_back(value);
}

void put_u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put_u32(Bytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_u64(Bytes& out, std::uint64_t value) {
    put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put_u32(out, static_cast<std::uint32_t>(value >> 32U));
}

void put_name(Bytes& out, std::uint32_t index) {
    put_u32(out, index);
    put_u32(out, 0U);
}

bool string_matches(uasset_string* text, const char* expected) {
    const bool equal = text->data != nullptr && text->length == std::strlen(expected) &&
                       std::memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

bool make_package(PackageOwner& package, Bytes& export_payload, std::int64_t script_end) {
    const char* const names[N_NAME_COUNT] = {
        "None",   "/Script/CoreUObject", "Package", "Class",     "Object",
        "Asset",  "StructProperty",      "FieldA",  "OldStruct", "NewStruct",
        "MyGame", "/Script/MyGame"};
    package.reset(uasset_package_create(nullptr));
    CHECK(package != nullptr);
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1010;
    std::uint32_t index = 0U;
    for (std::uint32_t name = N_NONE; name < N_NAME_COUNT; ++name) {
        CHECK(uasset_package_add_name(package.get(), names[name], &index, nullptr) == UASSET_OK &&
              index == name);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_MYGAME_PATH;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK &&
          index == 0U);
    import.class_name.index = N_CLASS;
    import.object_name.index = N_NEW_STRUCT;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK &&
          index == 1U);
    std::int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(package.get(), &class_index, nullptr) == UASSET_OK);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    CHECK(uasset_package_add_export(package.get(), &entry, export_payload.data(),
                                    export_payload.size(), &index, nullptr) == UASSET_OK &&
          index == 0U);
    return true;
}

bool build_schema(const uasset_package* package, uasset_schema_list*& out_schema,
                  size_t& out_consumed) {
    Bytes wire;
    put_u32(wire, 1U); /* PropertyCount */
    put_name(wire, N_STRUCT_PROPERTY);
    put_name(wire, N_FIELD_A);
    put_u32(wire, 0U);                             /* FlagsPrivateDummy */
    put_u32(wire, 0U);                             /* metadata presence */
    put_u32(wire, 1U);                             /* ArrayDim */
    put_u32(wire, 4U);                             /* ElementSize */
    put_u64(wire, 0U);                             /* PropertyFlags */
    put_u16(wire, 0U);                             /* DefaultRepIndex */
    put_name(wire, N_NONE);                        /* RepNotifyFunc */
    put_u8(wire, 0U);                              /* BlueprintReplicationCondition */
    put_u32(wire, static_cast<std::uint32_t>(-2)); /* Struct object reference */
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    out_schema = nullptr;
    out_consumed = 0U;
    const uasset_status status = uasset_package_decode_schema_list(
        package, wire.data(), wire.size(), 1U, &out_schema, &out_consumed, &error);
    CHECK(status == UASSET_OK && out_schema != nullptr && out_consumed == wire.size());
    return true;
}

bool test_legacy_struct_mapping() {
    Bytes stream;
    put_name(stream, N_FIELD_A);
    put_name(stream, N_STRUCT_PROPERTY);
    put_u32(stream, static_cast<std::uint32_t>(sizeof(GLegacyValueBytes)));
    put_u32(stream, 0U); /* ArrayIndex */
    put_name(stream, N_OLD_STRUCT);
    stream.insert(stream.end(), GLegacyGuidBytes, GLegacyGuidBytes + sizeof(GLegacyGuidBytes));
    put_u8(stream, 0U); /* HasPropertyGuid */
    stream.insert(stream.end(), GLegacyValueBytes, GLegacyValueBytes + sizeof(GLegacyValueBytes));
    put_name(stream, N_NONE);
    PackageOwner package(nullptr, uasset_package_release);
    CHECK(make_package(package, stream, static_cast<std::int64_t>(stream.size())));
    uasset_schema_list* schema = nullptr;
    size_t consumed = 0U;
    CHECK(build_schema(package.get(), schema, consumed));

    uasset_tagged_stream_range range;
    range.offset = 0U;
    range.length = stream.size();
    range.export_index = 0U;
    range.class_stream = 1U;

    uasset_schema_match_report* report = nullptr;
    CHECK(uasset_package_match_schema_properties(package.get(), schema, &range, &report, nullptr) ==
              UASSET_OK &&
          report != nullptr);
    uasset_schema_match_tag_info tag;
    std::memset(&tag, 0, sizeof(tag));
    CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
    CHECK((tag.match_flags & UASSET_SCHEMA_MATCH_TYPE_TREE) == 0U);
    CHECK(tag.has_struct_identity == 1U && tag.tag_struct_name.index == N_OLD_STRUCT);
    CHECK(tag.has_legacy_struct_guid == 1U && tag.has_struct_guid_name == 0U);
    CHECK(std::memcmp(tag.tag_legacy_struct_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes)) == 0);
    {
        uasset_string stored_path = {nullptr, 0U};
        uasset_string stored_guid_name = {nullptr, 0U};
        CHECK(uasset_schema_match_report_get_tag_struct_path(report, 0U, &stored_path, nullptr) ==
                  UASSET_OK &&
              string_matches(&stored_path, "OldStruct"));
        CHECK(uasset_schema_match_report_get_tag_struct_guid_name(
                  report, 0U, &stored_guid_name, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    uasset_schema_match_report_release(report);
    report = nullptr;

    {
        uasset_schema_match_struct_map_entry expected_map;
        std::memset(&expected_map, 0, sizeof(expected_map));
        expected_map.struct_size = GMapEntrySize;
        expected_map.kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID;
        expected_map.expected_path = "newstruct";
        std::memcpy(expected_map.expected_legacy_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes));
        CHECK(uasset_package_match_schema_properties_with_struct_map(package.get(), schema, &range,
                                                                     &expected_map, 1U, &report,
                                                                     nullptr) == UASSET_OK &&
              report != nullptr);
        std::memset(&tag, 0, sizeof(tag));
        CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
        CHECK(tag.schema_node_index == 1U);
        CHECK((tag.match_flags &
               (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID)) ==
              (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID));
        CHECK((tag.match_flags &
               (UASSET_SCHEMA_MATCH_STRUCT_PATH | UASSET_SCHEMA_MATCH_STRUCT_GUID)) == 0U);
        CHECK(tag.has_legacy_struct_guid == 1U &&
              std::memcmp(tag.tag_legacy_struct_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes)) ==
                  0);
        {
            uasset_string stored_path = {nullptr, 0U};
            CHECK(uasset_schema_match_report_get_tag_struct_path(report, 0U, &stored_path,
                                                                 nullptr) == UASSET_OK &&
                  string_matches(&stored_path, "OldStruct"));
        }
        uasset_schema_match_report_release(report);
        report = nullptr;

        std::uint8_t different_guid[16];
        std::memcpy(different_guid, GLegacyGuidBytes, sizeof(different_guid));
        different_guid[0] ^= 0xFFU;
        std::memcpy(expected_map.expected_legacy_guid, different_guid, sizeof(different_guid));
        CHECK(uasset_package_match_schema_properties_with_struct_map(package.get(), schema, &range,
                                                                     &expected_map, 1U, &report,
                                                                     nullptr) == UASSET_OK &&
              report != nullptr);
        std::memset(&tag, 0, sizeof(tag));
        CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
        CHECK((tag.match_flags &
               (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID |
                UASSET_SCHEMA_MATCH_STRUCT_GUID)) == 0U);
        CHECK(tag.has_legacy_struct_guid == 1U);
        uasset_schema_match_report_release(report);
        report = nullptr;
        {
            uasset_schema_match_struct_map_entry conflict[2];
            std::memset(conflict, 0, sizeof(conflict));
            for (std::uint32_t index = 0U; index < 2U; ++index) {
                conflict[index].struct_size = GMapEntrySize;
                conflict[index].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID;
                std::memcpy(conflict[index].expected_legacy_guid, GLegacyGuidBytes,
                            sizeof(GLegacyGuidBytes));
            }
            conflict[0].expected_path = "NewStruct";
            conflict[1].expected_path = "OtherStruct";
            report = reinterpret_cast<uasset_schema_match_report*>(1U);
            CHECK(uasset_package_match_schema_properties_with_struct_map(
                      package.get(), schema, &range, conflict, 2U, &report, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT &&
                  report == reinterpret_cast<uasset_schema_match_report*>(1U));
            report = nullptr;
        }
    }

    uasset_schema_match_struct_map_entry guid_map;
    std::memset(&guid_map, 0, sizeof(guid_map));
    guid_map.struct_size = GMapEntrySize;
    guid_map.kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID;
    guid_map.expected_path = "newstruct";
    std::memcpy(guid_map.stored_legacy_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes));
    CHECK(uasset_package_match_schema_properties_with_struct_map(
              package.get(), schema, &range, &guid_map, 1U, &report, nullptr) == UASSET_OK &&
          report != nullptr);
    std::memset(&tag, 0, sizeof(tag));
    CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
    CHECK(tag.schema_node_index == 1U);
    CHECK((tag.match_flags & (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_GUID)) ==
          (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_GUID));
    CHECK((tag.match_flags & UASSET_SCHEMA_MATCH_STRUCT_PATH) == 0U);
    CHECK(tag.has_struct_identity == 1U && tag.tag_struct_name.index == N_OLD_STRUCT);
    CHECK(tag.has_legacy_struct_guid == 1U);
    CHECK(std::memcmp(tag.tag_legacy_struct_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes)) == 0);
    {
        uasset_string stored_path = {nullptr, 0U};
        CHECK(uasset_schema_match_report_get_tag_struct_path(report, 0U, &stored_path, nullptr) ==
                  UASSET_OK &&
              string_matches(&stored_path, "OldStruct"));
    }
    uasset_schema_match_report_release(report);
    report = nullptr;

    {
        uasset_schema_match_struct_map_entry conflict[2];
        uasset_schema_match_report* sentinel = reinterpret_cast<uasset_schema_match_report*>(1U);
        std::memset(conflict, 0, sizeof(conflict));
        conflict[0].struct_size = GMapEntrySize;
        conflict[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID;
        conflict[0].expected_path = "NewStruct";
        std::memcpy(conflict[0].stored_legacy_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes));
        conflict[1] = conflict[0];
        conflict[1].expected_path = "OtherStruct";
        report = sentinel;
        CHECK(uasset_package_match_schema_properties_with_struct_map(
                  package.get(), schema, &range, conflict, 2U, &report, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              report == sentinel);
        report = nullptr;
    }

    uasset_schema_match_struct_map_entry path_map;
    std::memset(&path_map, 0, sizeof(path_map));
    path_map.struct_size = GMapEntrySize;
    path_map.kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
    path_map.stored_text = "oldstruct";
    path_map.expected_path = "/script/mygame.newstruct";
    CHECK(uasset_package_match_schema_properties_with_struct_map(
              package.get(), schema, &range, &path_map, 1U, &report, nullptr) == UASSET_OK &&
          report != nullptr);
    std::memset(&tag, 0, sizeof(tag));
    CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
    CHECK((tag.match_flags & (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_PATH)) ==
          (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_PATH));
    CHECK((tag.match_flags & UASSET_SCHEMA_MATCH_STRUCT_GUID) == 0U);
    uasset_schema_match_report_release(report);
    report = nullptr;

    path_map.struct_size = static_cast<std::uint32_t>(
        offsetof(uasset_schema_match_struct_map_entry, expected_modern_guid));
    {
        uasset_schema_match_report* sentinel = reinterpret_cast<uasset_schema_match_report*>(1U);
        report = sentinel;
        CHECK(uasset_package_match_schema_properties_with_struct_map(
                  package.get(), schema, &range, &path_map, 1U, &report, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              report == sentinel);
        report = nullptr;
    }
    uasset_schema_list_release(schema);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_legacy_struct_mapping() ? 0 : 1;
}

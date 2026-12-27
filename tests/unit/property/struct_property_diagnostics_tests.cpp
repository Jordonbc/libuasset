// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/struct_property_diagnostics.h>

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
    N_OBJECT = 4,
    N_ASSET = 5,
    N_STRUCT_PROPERTY = 6,
    N_CLASS_PROPERTY = 7,
    N_INT_PROPERTY = 8,
    N_FIELD = 9,
    N_OLD_STRUCT = 10,
    N_NEW_STRUCT = 11,
    N_VECTOR3F = 12,
    N_VECTOR = 13,
    N_MYGAME = 14,
    N_GUID_TEXT = 15,
    N_NAME_COUNT = 16
};

constexpr const char* GNames[N_NAME_COUNT] = {"None",           "/Script/CoreUObject",
                                              "Package",        "Class",
                                              "Object",         "Asset",
                                              "StructProperty", "ClassProperty",
                                              "IntProperty",    "Field",
                                              "OldStruct",      "NewStruct",
                                              "Vector3f",       "Vector",
                                              "MyGame",         "0123456789abcdef0123456789abcdef"};
constexpr const char* GGuidText = "0123456789abcdef0123456789abcdef";
constexpr std::uint8_t GBinaryFlag = 0x08U;
constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::uint32_t GLegacyGuidWords[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
constexpr std::uint8_t GLegacyGuidBytes[16] = {0x44U, 0x33U, 0x22U, 0x11U, 0x88U, 0x77U,
                                               0x66U, 0x55U, 0xCCU, 0xBBU, 0xAAU, 0x99U,
                                               0x00U, 0xFFU, 0xEEU, 0xDDU};
constexpr std::uint8_t GUnknownBytes[4] = {0xAAU, 0xBBU, 0xCCU, 0xDDU};
constexpr std::uint32_t GCoreFPropertiesVersion = 4U;
constexpr std::uint32_t GPreFPropertiesVersion = 3U;
constexpr std::uint32_t GUe4Version = 522U;
constexpr std::uint32_t GModernUe5Version = 1012U;
constexpr std::uint32_t GLegacyUe5Version = 1010U;

struct TypeNode {
    std::uint32_t name;
    std::int32_t children;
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

void put_f32_order(Bytes& out, float value, bool swapped) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u32_order(out, bits, swapped);
}

void put_name_order(Bytes& out, std::uint32_t name, bool swapped) {
    put_u32_order(out, name, swapped);
    put_u32_order(out, 0U, swapped);
}

void put_modern_tag(Bytes& out, bool swapped, std::uint32_t property_name,
                    const std::vector<TypeNode>& nodes, std::uint8_t flags, const Bytes& value) {
    put_name_order(out, property_name, swapped);
    for (const TypeNode& node : nodes) {
        put_name_order(out, node.name, swapped);
        put_i32_order(out, node.children, swapped);
    }
    put_i32_order(out, static_cast<std::int32_t>(value.size()), swapped);
    put_u8(out, flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_struct_tag(Bytes& out, bool swapped, std::uint32_t property_name,
                           std::uint32_t struct_name, const Bytes& value) {
    put_name_order(out, property_name, swapped);
    put_name_order(out, N_STRUCT_PROPERTY, swapped);
    put_i32_order(out, static_cast<std::int32_t>(value.size()), swapped);
    put_i32_order(out, 0, swapped);
    put_name_order(out, struct_name, swapped);
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        put_u32_order(out, GLegacyGuidWords[word], swapped);
    }
    put_u8(out, 0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(Bytes& out, bool swapped) {
    put_name_order(out, N_NONE, swapped);
}

bool make_package(PackageOwner& package, bool swapped, bool modern, bool pre_fproperties) {
    package.reset(uasset_package_create(nullptr));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return false;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = modern ? GModernUe5Version : GLegacyUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    const uasset_custom_version_key core_key = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
    CHECK(uasset_package_declare_custom_version(
              package.get(), core_key,
              static_cast<std::int32_t>(pre_fproperties ? GPreFPropertiesVersion
                                                        : GCoreFPropertiesVersion),
              nullptr) == UASSET_OK);
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK);
        CHECK(added == index);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &added, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.object_name.index = N_OBJECT;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &added, nullptr) == UASSET_OK);
    return true;
}

bool analyze_stream(bool swapped, bool modern, bool pre_fproperties, const Bytes& stream,
                    const char* expected_path, const uasset_schema_match_struct_map_entry* maps,
                    std::uint32_t map_count, uasset_struct_property_report** out_report) {
    PackageOwner package(nullptr, uasset_package_release);
    if (!make_package(package, swapped, modern, pre_fproperties)) {
        return false;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, stream.data(), stream.size(),
                                    &export_index, nullptr) == UASSET_OK);
    uasset_tagged_stream_range range;
    std::memset(&range, 0, sizeof(range));
    range.offset = 0U;
    range.length = stream.size();
    range.export_index = export_index;
    range.class_stream = 0U;
    const uasset_status status = uasset_package_analyze_struct_property(
        package.get(), &range, 0U, expected_path, maps, map_count, 0U, out_report, nullptr);
    CHECK(status == UASSET_OK);
    return status == UASSET_OK;
}

bool text_contains(uasset_string* text, const char* fragment) {
    const std::string value(text->data == nullptr ? "" : text->data, text->length);
    const bool found = value.find(fragment) != std::string::npos;
    uasset_string_release(text);
    return found;
}

bool check_raw(uasset_struct_property_report* report, const std::uint8_t* expected, size_t size) {
    const std::uint8_t* data = nullptr;
    size_t actual_size = 0U;
    CHECK(uasset_struct_property_report_get_raw_value(report, &data, &actual_size, nullptr) ==
          UASSET_OK);
    CHECK(actual_size == size);
    if (actual_size == size && size != 0U) {
        CHECK(data != nullptr && std::memcmp(data, expected, size) == 0);
    }
    return actual_size == size;
}

void test_modern_direct_match(bool swapped) {
    Bytes stream;
    const Bytes value = {0x10U, 0x40U, 0x20U, 0x30U};
    const std::vector<TypeNode> nodes = {{N_STRUCT_PROPERTY, 1}, {N_NEW_STRUCT, 1}, {N_MYGAME, 0}};
    put_modern_tag(stream, swapped, N_FIELD, nodes, 0U, value);
    put_terminator(stream, swapped);
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, true, stream, "/Script/MyGame.NewStruct", nullptr, 0U,
                         &report));
    if (report == nullptr) {
        return;
    }
    uasset_struct_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_STRUCT_PROPERTY_KIND_STRUCT);
    CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_MATCHED);
    CHECK(info.serialization_mode == UASSET_STRUCT_SERIALIZATION_TAGGED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_RAW_VALUE_PRESERVED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_INSTANCE_VALUE);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_DIRECT_IDENTITY_MATCH);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_ORIGINAL_IDENTITY_PRESERVED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_LEGACY_PRE_FPROPERTIES_SCHEMA);
    CHECK(info.has_stored_struct_name == 1U && info.stored_struct_name.index == N_NEW_STRUCT);
    CHECK(info.has_stored_guid_name == 0U && info.has_stored_legacy_guid == 0U);
    CHECK(info.value_size == value.size() &&
          info.declared_size == static_cast<std::int32_t>(value.size()));
    uasset_string path;
    std::memset(&path, 0, sizeof(path));
    CHECK(uasset_struct_property_report_get_stored_path(report, &path, nullptr) == UASSET_OK);
    CHECK(path.data != nullptr && path.length == std::strlen("NewStruct(MyGame)") &&
          std::memcmp(path.data, "NewStruct(MyGame)", path.length) == 0);
    uasset_string_release(&path);
    uasset_string guid_name;
    std::memset(&guid_name, 0, sizeof(guid_name));
    CHECK(uasset_struct_property_report_get_stored_guid_name(report, &guid_name, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_string reason;
    std::memset(&reason, 0, sizeof(reason));
    CHECK(uasset_struct_property_report_get_reason(report, &reason, nullptr) == UASSET_OK);
    CHECK(text_contains(&reason, "matches"));
    check_raw(report, value.data(), value.size());
    uasset_struct_property_report_release(report);
}

void test_modern_guid_redirect(bool swapped) {
    Bytes stream;
    const Bytes value = {0x01U, 0x02U, 0x03U};
    const std::vector<TypeNode> nodes = {
        {N_STRUCT_PROPERTY, 2}, {N_OLD_STRUCT, 1}, {N_MYGAME, 0}, {N_GUID_TEXT, 0}};
    put_modern_tag(stream, swapped, N_FIELD, nodes, 0U, value);
    put_terminator(stream, swapped);
    uasset_schema_match_struct_map_entry map;
    std::memset(&map, 0, sizeof(map));
    map.struct_size = static_cast<std::uint32_t>(sizeof(map));
    map.kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID;
    map.stored_text = GGuidText;
    map.expected_path = "NewStruct";
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, false, stream, "/Script/MyGame.NewStruct", &map, 1U,
                         &report));
    if (report == nullptr) {
        return;
    }
    uasset_struct_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_REDIRECTED);
    CHECK(info.mapping_flags & UASSET_SCHEMA_MATCH_STRUCT_GUID);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_REDIRECTED_BY_MAP);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_ORIGINAL_IDENTITY_PRESERVED);
    CHECK(info.has_stored_guid_name == 1U && info.stored_guid_name.index == N_GUID_TEXT);
    uasset_string path;
    std::memset(&path, 0, sizeof(path));
    CHECK(uasset_struct_property_report_get_stored_path(report, &path, nullptr) == UASSET_OK);
    CHECK(path.data != nullptr && path.length == std::strlen("OldStruct(MyGame)") &&
          std::memcmp(path.data, "OldStruct(MyGame)", path.length) == 0);
    uasset_string_release(&path);
    uasset_string guid_name;
    std::memset(&guid_name, 0, sizeof(guid_name));
    CHECK(uasset_struct_property_report_get_stored_guid_name(report, &guid_name, nullptr) ==
          UASSET_OK);
    CHECK(guid_name.data != nullptr && guid_name.length == std::strlen(GGuidText) &&
          std::memcmp(guid_name.data, GGuidText, guid_name.length) == 0);
    uasset_string_release(&guid_name);
    check_raw(report, value.data(), value.size());
    uasset_struct_property_report_release(report);
}

void test_legacy_guid_redirect(bool swapped) {
    Bytes stream;
    const Bytes value = {0xDEU, 0xADU};
    put_legacy_struct_tag(stream, swapped, N_FIELD, N_OLD_STRUCT, value);
    put_terminator(stream, swapped);
    uasset_schema_match_struct_map_entry map;
    std::memset(&map, 0, sizeof(map));
    map.struct_size = static_cast<std::uint32_t>(sizeof(map));
    map.kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID;
    map.expected_path = "NewStruct";
    std::memcpy(map.stored_legacy_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes));
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, false, false, stream, "/Script/MyGame.NewStruct", &map, 1U,
                         &report));
    if (report == nullptr) {
        return;
    }
    uasset_struct_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_REDIRECTED);
    CHECK(info.mapping_flags & UASSET_SCHEMA_MATCH_STRUCT_GUID);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_REDIRECTED_BY_MAP);
    CHECK(info.modern == 0U && info.has_stored_legacy_guid == 1U);
    CHECK(std::memcmp(info.stored_legacy_guid, GLegacyGuidBytes, sizeof(GLegacyGuidBytes)) == 0);
    uasset_string path;
    std::memset(&path, 0, sizeof(path));
    CHECK(uasset_struct_property_report_get_stored_path(report, &path, nullptr) == UASSET_OK);
    CHECK(path.data != nullptr && path.length == std::strlen("OldStruct") &&
          std::memcmp(path.data, "OldStruct", path.length) == 0);
    uasset_string_release(&path);
    uasset_string guid_name;
    std::memset(&guid_name, 0, sizeof(guid_name));
    CHECK(uasset_struct_property_report_get_stored_guid_name(report, &guid_name, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_raw(report, value.data(), value.size());
    uasset_struct_property_report_release(report);
}

void test_core_variant_conversion(bool swapped) {
    Bytes value;
    put_f32_order(value, 1.0F, swapped);
    put_f32_order(value, -2.5F, swapped);
    put_f32_order(value, 3.25F, swapped);
    Bytes stream;
    const std::vector<TypeNode> nodes = {{N_STRUCT_PROPERTY, 1}, {N_VECTOR3F, 1}, {N_CORE, 0}};
    put_modern_tag(stream, swapped, N_FIELD, nodes, GBinaryFlag, value);
    put_terminator(stream, swapped);
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, false, stream, "/Script/CoreUObject.Vector", nullptr, 0U,
                         &report));
    if (report == nullptr) {
        return;
    }
    uasset_struct_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_SUPPORTED_CONVERSION);
    CHECK(info.serialization_mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_ATTEMPTED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_SUPPORTED);
    CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_REFUSED) == 0U);
    CHECK(info.conversion_status == UASSET_OK);
    uasset_string reason;
    std::memset(&reason, 0, sizeof(reason));
    CHECK(uasset_struct_property_report_get_reason(report, &reason, nullptr) == UASSET_OK);
    CHECK(text_contains(&reason, "conversion succeeded"));
    check_raw(report, value.data(), value.size());
    uasset_struct_property_report_release(report);
}

void test_custom_mismatch_requires_schema(bool swapped) {
    Bytes stream;
    const Bytes value(GUnknownBytes, GUnknownBytes + sizeof(GUnknownBytes));
    const std::vector<TypeNode> nodes = {{N_STRUCT_PROPERTY, 1}, {N_OLD_STRUCT, 1}, {N_MYGAME, 0}};
    put_modern_tag(stream, swapped, N_FIELD, nodes, 0U, value);
    put_terminator(stream, swapped);
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, false, stream, "/Script/MyGame.NewStruct", nullptr, 0U,
                         &report));
    if (report == nullptr) {
        return;
    }
    uasset_struct_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_CUSTOM_SCHEMA_REQUIRED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_ATTEMPTED);
    CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED);
    CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_SUPPORTED) == 0U);
    CHECK(info.conversion_status == UASSET_ERROR_SCHEMA_UNRESOLVED);
    uasset_string reason;
    std::memset(&reason, 0, sizeof(reason));
    CHECK(uasset_struct_property_report_get_reason(report, &reason, nullptr) == UASSET_OK);
    CHECK(text_contains(&reason, "schema"));
    check_raw(report, value.data(), value.size());
    uasset_struct_property_report_release(report);
}

void test_unknown_fallbacks(bool swapped) {
    const Bytes value(GUnknownBytes, GUnknownBytes + sizeof(GUnknownBytes));
    const std::vector<TypeNode> nodes = {{N_STRUCT_PROPERTY, 1}, {N_OLD_STRUCT, 1}, {N_MYGAME, 0}};
    Bytes tagged_stream;
    put_modern_tag(tagged_stream, swapped, N_FIELD, nodes, 0U, value);
    put_terminator(tagged_stream, swapped);
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, false, tagged_stream, nullptr, nullptr, 0U, &report));
    if (report != nullptr) {
        uasset_struct_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE);
        CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_SKIP_BY_TAG_SIZE);
        CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_RAW_VALUE_PRESERVED);
        CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_BINARY_OR_NATIVE) == 0U);
        uasset_string reason;
        std::memset(&reason, 0, sizeof(reason));
        CHECK(uasset_struct_property_report_get_reason(report, &reason, nullptr) == UASSET_OK);
        CHECK(text_contains(&reason, "tag Size"));
        check_raw(report, value.data(), value.size());
        uasset_struct_property_report_release(report);
    }

    Bytes binary_stream;
    put_modern_tag(binary_stream, swapped, N_FIELD, nodes, GBinaryFlag, value);
    put_terminator(binary_stream, swapped);
    report = nullptr;
    CHECK(analyze_stream(swapped, true, false, binary_stream, nullptr, nullptr, 0U, &report));
    if (report != nullptr) {
        uasset_struct_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_BINARY_PRESERVE_RAW);
        CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED);
        CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_SKIP_BY_TAG_SIZE) == 0U);
        CHECK(info.serialization_mode == UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY);
        uasset_string reason;
        std::memset(&reason, 0, sizeof(reason));
        CHECK(uasset_struct_property_report_get_reason(report, &reason, nullptr) == UASSET_OK);
        CHECK(text_contains(&reason, "preserved"));
        check_raw(report, value.data(), value.size());
        uasset_struct_property_report_release(report);
    }

    Bytes skipped_stream;
    put_modern_tag(skipped_stream, swapped, N_FIELD, nodes, GSkippedFlag, Bytes());
    put_terminator(skipped_stream, swapped);
    report = nullptr;
    CHECK(analyze_stream(swapped, true, false, skipped_stream, nullptr, nullptr, 0U, &report));
    if (report != nullptr) {
        uasset_struct_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_SKIPPED_SERIALIZE);
        CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_SKIPPED_SERIALIZE);
        CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_RAW_VALUE_PRESERVED) == 0U);
        const std::uint8_t* data = nullptr;
        size_t size = 1U;
        CHECK(uasset_struct_property_report_get_raw_value(report, &data, &size, nullptr) ==
              UASSET_OK);
        CHECK(data == nullptr && size == 0U);
        uasset_struct_property_report_release(report);
    }
}

void test_class_and_other_distinctions(bool swapped) {
    const Bytes value = {0x07U, 0x00U, 0x00U, 0x00U};
    Bytes class_stream;
    const std::vector<TypeNode> class_nodes = {{N_CLASS_PROPERTY, 0}};
    put_modern_tag(class_stream, swapped, N_FIELD, class_nodes, 0U, value);
    put_terminator(class_stream, swapped);
    uasset_struct_property_report* report = nullptr;
    CHECK(analyze_stream(swapped, true, false, class_stream, nullptr, nullptr, 0U, &report));
    if (report != nullptr) {
        uasset_struct_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_STRUCT_PROPERTY_KIND_CLASS_PROPERTY);
        CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_CLASS_PROPERTY);
        CHECK(info.flags & UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED);
        CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_INSTANCE_VALUE) == 0U);
        uasset_string path;
        std::memset(&path, 0, sizeof(path));
        CHECK(uasset_struct_property_report_get_stored_path(report, &path, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        check_raw(report, value.data(), value.size());
        uasset_struct_property_report_release(report);
    }

    Bytes other_stream;
    const std::vector<TypeNode> other_nodes = {{N_INT_PROPERTY, 0}};
    put_modern_tag(other_stream, swapped, N_FIELD, other_nodes, 0U, value);
    put_terminator(other_stream, swapped);
    report = nullptr;
    CHECK(analyze_stream(swapped, true, false, other_stream, nullptr, nullptr, 0U, &report));
    if (report != nullptr) {
        uasset_struct_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_struct_property_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_STRUCT_PROPERTY_KIND_OTHER);
        CHECK(info.resolution == UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_PROPERTY);
        CHECK((info.flags & UASSET_STRUCT_PROPERTY_FLAG_INSTANCE_VALUE) == 0U);
        check_raw(report, value.data(), value.size());
        uasset_struct_property_report_release(report);
    }
}

void test_invalid_arguments(void) {
    Bytes stream;
    const Bytes value = {0x01U, 0x02U};
    const std::vector<TypeNode> nodes = {{N_STRUCT_PROPERTY, 1}, {N_NEW_STRUCT, 1}, {N_MYGAME, 0}};
    put_modern_tag(stream, false, N_FIELD, nodes, 0U, value);
    put_terminator(stream, false);
    uasset_struct_property_report* sentinel =
        reinterpret_cast<uasset_struct_property_report*>(static_cast<std::uintptr_t>(1U));
    uasset_struct_property_report* report = sentinel;
    CHECK(uasset_package_analyze_struct_property(nullptr, nullptr, 0U, nullptr, nullptr, 0U, 0U,
                                                 &report,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);

    PackageOwner package(nullptr, uasset_package_release);
    CHECK(make_package(package, false, true, false));
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, stream.data(), stream.size(),
                                    &export_index, nullptr) == UASSET_OK);
    uasset_tagged_stream_range range;
    std::memset(&range, 0, sizeof(range));
    range.length = stream.size();
    range.export_index = export_index;
    uasset_schema_match_struct_map_entry conflict[2];
    std::memset(conflict, 0, sizeof(conflict));
    conflict[0].struct_size = static_cast<std::uint32_t>(sizeof(conflict[0]));
    conflict[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
    conflict[0].stored_text = "OldStruct";
    conflict[0].expected_path = "NewStruct";
    conflict[1] = conflict[0];
    conflict[1].expected_path = "OtherStruct";
    report = sentinel;
    CHECK(uasset_package_analyze_struct_property(package.get(), &range, 0U, "NewStruct", conflict,
                                                 2U, 0U, &report,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    report = sentinel;
    CHECK(uasset_package_analyze_struct_property(package.get(), &range, 0U, "", nullptr, 0U, 0U,
                                                 &report,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    uasset_struct_property_report_release(nullptr);
}

} // namespace

int main() {
    for (int endian = 0; endian < 2; ++endian) {
        const bool swapped = endian != 0;
        test_modern_direct_match(swapped);
        test_modern_guid_redirect(swapped);
        test_legacy_guid_redirect(swapped);
        test_core_variant_conversion(swapped);
        test_custom_mismatch_requires_schema(swapped);
        test_unknown_fallbacks(swapped);
        test_class_and_other_distinctions(swapped);
    }
    test_invalid_arguments();
    if (GFailures == 0) {
        std::printf("[PASS] unit.struct_property_diagnostics\n");
        return 0;
    }
    std::fprintf(stderr, "%d struct property diagnostic check(s) failed\n", GFailures);
    return 1;
}

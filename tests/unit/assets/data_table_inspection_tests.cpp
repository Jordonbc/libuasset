// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table_inspection.h>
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
    N_DATATABLE = 5,
    N_ROW_STRUCT = 6,
    N_ROW_STRUCT_PATH_NAME = 7,
    N_ROW_STRUCT_NAME_DEPRECATED = 8,
    N_IMPORT_OPTIONS = 9,
    N_CUSTOM_RAW = 10,
    N_OBJECT_PROPERTY = 11,
    N_STR_PROPERTY = 12,
    N_NAME_PROPERTY = 13,
    N_INT_PROPERTY = 14,
    N_UNKNOWN_PROPERTY = 15,
    N_ROW1 = 16,
    N_FIELD_UNKNOWN = 17,
    N_LEGACY_ROW_STRUCT = 18,
    N_COUNT = 19
};

constexpr const char* GNames[N_COUNT] = {"None",
                                         "/Script/CoreUObject",
                                         "Package",
                                         "Class",
                                         "/Script/Engine",
                                         "DataTable",
                                         "RowStruct",
                                         "RowStructPathName",
                                         "RowStructName_DEPRECATED",
                                         "ImportOptions",
                                         "CustomRaw",
                                         "ObjectProperty",
                                         "StrProperty",
                                         "NameProperty",
                                         "IntProperty",
                                         "UnknownProperty",
                                         "Row1",
                                         "FieldUnknown",
                                         "LegacyRowStruct"};
constexpr std::uint32_t GUe4Version = 522U;
constexpr std::uint32_t GUe5Version = 1012U;
constexpr std::uint32_t GUnknownBytes[] = {0xDEADBEEFU};
constexpr std::uint8_t GRowUnknownBytes[4] = {0x11U, 0x22U, 0x33U, 0x44U};

enum FixtureMode { FIXTURE_NORMAL = 0, FIXTURE_NULL_ROW_STRUCT = 1, FIXTURE_BAD_ROW_STRUCT = 2 };

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
    Bytes payload;
    Bytes data_section;
    Bytes row_stream;
    Bytes row_bytes;
    Bytes path_value;
    Bytes deprecated_value;
    Bytes options_value;
    Bytes custom_value;
    Bytes row_field_value;
    std::uint64_t data_offset = 0U;
    std::uint64_t script_end = 0U;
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

void put_name_order(Bytes& out, std::uint32_t name, bool swapped, std::uint32_t number = 0U) {
    put_u32_order(out, name, swapped);
    put_u32_order(out, number, swapped);
}

void put_fstring_order(Bytes& out, const char* text, bool swapped) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text));
    put_i32_order(out, static_cast<std::int32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    put_u8(out, 0U);
}

void put_modern_tag(Bytes& out, bool swapped, std::uint32_t property_name, std::uint32_t type_name,
                    const Bytes& value, std::uint8_t flags = 0U) {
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

bool make_fixture(Fixture& fixture, bool swapped, FixtureMode mode) {
    fixture.payload.clear();
    fixture.data_section.clear();
    fixture.row_stream.clear();
    fixture.row_bytes.clear();
    fixture.path_value.clear();
    fixture.deprecated_value.clear();
    fixture.options_value.clear();
    fixture.custom_value.clear();
    fixture.row_field_value.clear();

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
    import.object_name.index = N_DATATABLE;
    import.package_name.index = N_ENGINE;
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &import_index, nullptr) ==
          UASSET_OK);

    Bytes tags;
    if (mode == FIXTURE_NORMAL) {
        Bytes object_value;
        put_i32_order(object_value, -1, swapped);
        put_modern_tag(tags, swapped, N_ROW_STRUCT, N_OBJECT_PROPERTY, object_value);

        put_fstring_order(fixture.path_value, "row/path", swapped);
        put_modern_tag(tags, swapped, N_ROW_STRUCT_PATH_NAME, N_STR_PROPERTY, fixture.path_value);

        put_name_order(fixture.deprecated_value, N_LEGACY_ROW_STRUCT, swapped);
        put_modern_tag(tags, swapped, N_ROW_STRUCT_NAME_DEPRECATED, N_NAME_PROPERTY,
                       fixture.deprecated_value);

        put_fstring_order(fixture.options_value, "opts", swapped);
        put_modern_tag(tags, swapped, N_IMPORT_OPTIONS, N_STR_PROPERTY, fixture.options_value);

        const std::uint32_t custom_raw = GUnknownBytes[0];
        put_u32_order(fixture.custom_value, custom_raw, swapped);
        put_modern_tag(tags, swapped, N_CUSTOM_RAW, N_UNKNOWN_PROPERTY, fixture.custom_value);
    } else {
        Bytes row_struct_value;
        if (mode == FIXTURE_NULL_ROW_STRUCT) {
            put_i32_order(row_struct_value, 0, swapped);
            put_modern_tag(tags, swapped, N_ROW_STRUCT, N_OBJECT_PROPERTY, row_struct_value);
        } else {
            put_i32_order(row_struct_value, 3, swapped);
            put_modern_tag(tags, swapped, N_ROW_STRUCT, N_INT_PROPERTY, row_struct_value);
        }
    }

    fixture.row_field_value.assign(GRowUnknownBytes, GRowUnknownBytes + sizeof(GRowUnknownBytes));
    if (mode == FIXTURE_NORMAL) {
        put_modern_tag(fixture.row_stream, swapped, N_FIELD_UNKNOWN, N_UNKNOWN_PROPERTY,
                       fixture.row_field_value);
        put_terminator(fixture.row_stream, swapped);
        put_i32_order(fixture.data_section, 1, swapped);
        put_name_order(fixture.data_section, N_ROW1, swapped);
        fixture.data_section.insert(fixture.data_section.end(), fixture.row_stream.begin(),
                                    fixture.row_stream.end());
        put_name_order(fixture.row_bytes, N_ROW1, swapped);
        fixture.row_bytes.insert(fixture.row_bytes.end(), fixture.row_stream.begin(),
                                 fixture.row_stream.end());
    } else {
        put_i32_order(fixture.data_section, 0, swapped);
    }

    fixture.payload.push_back(0U); // Root class-control byte.
    fixture.payload.insert(fixture.payload.end(), tags.begin(), tags.end());
    put_terminator(fixture.payload, swapped);
    fixture.script_end = fixture.payload.size();
    put_i32_order(fixture.payload, 0, swapped); // Lazy GUID marker: false.
    fixture.data_offset = fixture.payload.size();
    fixture.payload.insert(fixture.payload.end(), fixture.data_section.begin(),
                           fixture.data_section.end());

    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = N_DATATABLE;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(fixture.script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &export_index, nullptr) == UASSET_OK);
    return true;
}

bool string_is(uasset_string* text, const char* expected) {
    const bool equal = text->data != nullptr && text->length == std::strlen(expected) &&
                       std::memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

bool bytes_are(const std::uint8_t* data, size_t size, const Bytes& expected) {
    return size == expected.size() &&
           (size == 0U || (data != nullptr && std::memcmp(data, expected.data(), size) == 0));
}

void check_property_value(uasset_data_table_inspection* report, std::uint32_t index,
                          std::uint32_t expected_kind, const std::string& expected_text) {
    uasset_property_value* value = nullptr;
    CHECK(uasset_data_table_inspection_get_property_value(report, index, &value, nullptr) ==
          UASSET_OK);
    CHECK(value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info node;
    std::memset(&node, 0, sizeof(node));
    CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
    CHECK(node.kind == expected_kind);
    if (expected_kind == UASSET_VALUE_FSTRING || expected_kind == UASSET_VALUE_UNKNOWN ||
        expected_kind == UASSET_VALUE_NAME) {
        if (expected_kind == UASSET_VALUE_FSTRING) {
            uasset_string text = {nullptr, 0U};
            CHECK(uasset_property_value_get_string(value, 0U, &text, nullptr) == UASSET_OK);
            CHECK(string_is(&text, expected_text.c_str()));
        } else if (expected_kind == UASSET_VALUE_NAME) {
            uasset_string text = {nullptr, 0U};
            CHECK(uasset_property_value_get_name_text(value, 0U, &text, nullptr) == UASSET_OK);
            CHECK(string_is(&text, expected_text.c_str()));
        }
    }
    if (expected_kind == UASSET_VALUE_OBJECT_REF) {
        CHECK(node.has_package_index != 0U && node.package_index == -1);
    }
    uasset_property_value_release(value);
}

void test_normal(bool swapped) {
    Fixture fixture;
    CHECK(make_fixture(fixture, swapped, FIXTURE_NORMAL));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_data_table_inspection* report = nullptr;
    CHECK(uasset_package_inspect_data_table(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_data_table_inspection_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_data_table_inspection_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.property_count == 5U && info.unclassified_property_count == 2U);
    CHECK(info.has_row_struct == 1U && info.row_struct_is_reference == 1U &&
          info.row_struct_is_null == 0U && info.row_struct_package_index == -1 &&
          info.row_struct_property_ordinal == 0U);
    CHECK(info.has_row_struct_path_name == 1U && info.row_struct_path_name_ordinal == 1U);
    CHECK(info.has_row_struct_name_deprecated == 1U &&
          info.row_struct_name_deprecated_ordinal == 2U);
    CHECK(info.legacy_gate_unresolved == 1U);
    CHECK(info.num_rows == 1 && info.row_count == 1U && info.rows_framing_valid == 1U &&
          info.rows_decode_status == static_cast<std::uint32_t>(UASSET_OK));
    CHECK(info.data_section_offset == fixture.data_offset &&
          info.data_section_size == fixture.data_section.size() &&
          info.data_section_preserved == 1U);
    const std::uint32_t expected_flags =
        UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_PRESENT |
        UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_REFERENCE |
        UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_PATH_NAME_PRESENT |
        UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_NAME_DEPRECATED_PRESENT |
        UASSET_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED |
        UASSET_DATA_TABLE_INSPECTION_RAW_PROPERTY_VALUES_PRESERVED |
        UASSET_DATA_TABLE_INSPECTION_UNCLASSIFIED_PROPERTIES_PRESENT |
        UASSET_DATA_TABLE_INSPECTION_DATA_SECTION_PRESENT |
        UASSET_DATA_TABLE_INSPECTION_ROWS_FRAMING_VALID |
        UASSET_DATA_TABLE_INSPECTION_ROW_BYTES_PRESERVED;
    CHECK((info.flags & expected_flags) == expected_flags);
    CHECK((info.flags & UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_NULL) == 0U);

    const std::uint32_t expected_roles[5] = {
        UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT, UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT_PATH_NAME,
        UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT_NAME_DEPRECATED,
        UASSET_DATA_TABLE_PROPERTY_UNCLASSIFIED, UASSET_DATA_TABLE_PROPERTY_UNCLASSIFIED};
    const char* const expected_names[5] = {
        "RowStruct", "RowStructPathName", "RowStructName_DEPRECATED", "ImportOptions", "CustomRaw"};
    const char* const expected_types[5] = {"ObjectProperty", "StrProperty", "NameProperty",
                                           "StrProperty", "UnknownProperty"};
    const Bytes* const expected_raw[5] = {nullptr, &fixture.path_value, &fixture.deprecated_value,
                                          &fixture.options_value, &fixture.custom_value};
    for (std::uint32_t index = 0U; index < 5U; ++index) {
        uasset_data_table_property_info property;
        std::memset(&property, 0, sizeof(property));
        CHECK(uasset_data_table_inspection_get_property(report, index, &property, nullptr) ==
              UASSET_OK);
        CHECK(property.struct_size == sizeof(property) && property.ordinal == index &&
              property.role == expected_roles[index]);
        CHECK(property.has_decoded_value == 1U &&
              property.value_decode_status == static_cast<std::uint32_t>(UASSET_OK));
        uasset_string name = {nullptr, 0U};
        CHECK(uasset_data_table_inspection_get_property_name(report, index, &name, nullptr) ==
              UASSET_OK);
        CHECK(string_is(&name, expected_names[index]));
        uasset_string type_name = {nullptr, 0U};
        CHECK(uasset_data_table_inspection_get_property_type_name(report, index, &type_name,
                                                                  nullptr) == UASSET_OK);
        CHECK(string_is(&type_name, expected_types[index]));
        const std::uint8_t* raw = nullptr;
        size_t raw_size = 0U;
        CHECK(uasset_data_table_inspection_get_property_raw_value(report, index, &raw, &raw_size,
                                                                  nullptr) == UASSET_OK);
        if (expected_raw[index] != nullptr) {
            CHECK(bytes_are(raw, raw_size, *expected_raw[index]));
        } else {
            Bytes object_value;
            put_i32_order(object_value, -1, swapped);
            CHECK(bytes_are(raw, raw_size, object_value));
        }
    }
    check_property_value(report, 0U, UASSET_VALUE_OBJECT_REF, "");
    check_property_value(report, 1U, UASSET_VALUE_FSTRING, "row/path");
    check_property_value(report, 2U, UASSET_VALUE_NAME, "LegacyRowStruct");
    check_property_value(report, 3U, UASSET_VALUE_FSTRING, "opts");
    check_property_value(report, 4U, UASSET_VALUE_UNKNOWN, "");

    const std::uint8_t* section = nullptr;
    size_t section_size = 0U;
    CHECK(uasset_data_table_inspection_get_data_section_raw(report, &section, &section_size,
                                                            nullptr) == UASSET_OK);
    CHECK(bytes_are(section, section_size, fixture.data_section));

    CHECK(uasset_data_table_inspection_row_count(report) == 1U);
    uasset_data_table_row_info row;
    std::memset(&row, 0, sizeof(row));
    CHECK(uasset_data_table_inspection_get_row(report, 0U, &row, nullptr) == UASSET_OK);
    CHECK(row.struct_size == sizeof(row) && row.ordinal == 0U && row.name.index == N_ROW1 &&
          row.stream_offset == fixture.data_offset + 4U + 8U &&
          row.stream_length == fixture.row_stream.size() && row.raw_offset == 4U &&
          row.raw_size == fixture.row_bytes.size());
    uasset_string row_name = {nullptr, 0U};
    CHECK(uasset_data_table_inspection_get_row_name(report, 0U, &row_name, nullptr) == UASSET_OK);
    CHECK(string_is(&row_name, "Row1"));
    const std::uint8_t* row_data = nullptr;
    size_t row_size = 0U;
    CHECK(uasset_data_table_inspection_get_row_raw_bytes(report, 0U, &row_data, &row_size,
                                                         nullptr) == UASSET_OK);
    CHECK(bytes_are(row_data, row_size, fixture.row_bytes));

    uasset_data_table_property_info invalid_property;
    std::memset(&invalid_property, 0, sizeof(invalid_property));
    CHECK(uasset_data_table_inspection_get_property(report, 5U, &invalid_property, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(invalid_property.struct_size == 0U);
    uasset_property_value* sentinel =
        reinterpret_cast<uasset_property_value*>(static_cast<std::uintptr_t>(1U));
    uasset_property_value* unchanged = sentinel;
    CHECK(uasset_data_table_inspection_get_property_value(report, 5U, &unchanged, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel);
    uasset_data_table_inspection_release(report);
}

void test_null_row_struct(bool swapped) {
    Fixture fixture;
    CHECK(make_fixture(fixture, swapped, FIXTURE_NULL_ROW_STRUCT));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_data_table_inspection* report = nullptr;
    CHECK(uasset_package_inspect_data_table(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_data_table_inspection_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_data_table_inspection_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.has_row_struct == 1U && info.row_struct_is_null == 1U &&
          info.row_struct_is_reference == 1U && info.row_struct_package_index == 0);
    CHECK(info.flags & UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_NULL);
    CHECK(info.num_rows == 0 && info.row_count == 0U && info.rows_framing_valid == 1U);
    const std::uint8_t* section = nullptr;
    size_t section_size = 0U;
    CHECK(uasset_data_table_inspection_get_data_section_raw(report, &section, &section_size,
                                                            nullptr) == UASSET_OK);
    CHECK(bytes_are(section, section_size, fixture.data_section));
    uasset_data_table_inspection_release(report);
}

void test_bad_row_struct(bool swapped) {
    Fixture fixture;
    CHECK(make_fixture(fixture, swapped, FIXTURE_BAD_ROW_STRUCT));
    if (fixture.package == nullptr) {
        return;
    }
    uasset_data_table_inspection* report = nullptr;
    CHECK(uasset_package_inspect_data_table(fixture.package.get(), 0U, &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_data_table_inspection_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_data_table_inspection_get_info(report, &info, nullptr) == UASSET_OK);
    CHECK(info.has_row_struct == 1U && info.row_struct_is_reference == 0U &&
          info.row_struct_is_null == 0U && info.row_struct_package_index == 0);
    CHECK(info.rows_framing_valid == 0U &&
          info.rows_decode_status ==
              static_cast<std::uint32_t>(UASSET_ERROR_UNSUPPORTED_OPERATION));
    CHECK(info.data_section_preserved == 1U &&
          info.data_section_size == fixture.data_section.size());
    const std::uint8_t* section = nullptr;
    size_t section_size = 0U;
    CHECK(uasset_data_table_inspection_get_data_section_raw(report, &section, &section_size,
                                                            nullptr) == UASSET_OK);
    CHECK(bytes_are(section, section_size, fixture.data_section));
    check_property_value(report, 0U, UASSET_VALUE_INT32, "");
    uasset_data_table_inspection_release(report);
}

void test_invalid_arguments() {
    uasset_data_table_inspection* sentinel =
        reinterpret_cast<uasset_data_table_inspection*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_inspection* report = sentinel;
    CHECK(uasset_package_inspect_data_table(nullptr, 0U, &report, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    uasset_data_table_inspection_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_data_table_inspection_get_info(nullptr, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(info.struct_size == 0U);
    const std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_data_table_inspection_get_data_section_raw(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 0U);
    uasset_data_table_inspection_release(nullptr);
}

} // namespace

int main() {
    test_normal(false);
    test_normal(true);
    test_null_row_struct(false);
    test_null_row_struct(true);
    test_bad_row_struct(false);
    test_bad_row_struct(true);
    test_invalid_arguments();
    if (GFailures == 0) {
        std::printf("[PASS] unit.data_table_inspection\n");
        return 0;
    }
    std::fprintf(stderr, "%d DataTable inspection check(s) failed\n", GFailures);
    return 1;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/world/world_asset_fixture.h"

namespace {
using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Builds one /Script/Engine.DataAsset export with caller-chosen script bounds. */
PackageOwner make_prefixed_data_asset(const std::vector<uint8_t>& payload, int64_t script_start,
                                      int64_t script_end) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* const names[] = {"None", "/Script/CoreUObject", "Class", "/Script/Engine",
                                 "DataAsset"};
    for (const char* name : names) {
        if (add_name(package.get(), name) == 0xFFFFFFFFU) {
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
    uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<int32_t>(import_index) - 1;
    entry.object_name.index = 4;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void test_asset_export_ordering_regions() {
    std::vector<uint8_t> prefixed = {0xAAU, 0xBBU, 0xCCU, 0xDDU};
    prefixed.push_back(0U); /* Root class-control byte. */
    tag_terminator(prefixed);
    const int64_t stream_start = 4;
    const int64_t stream_end = static_cast<int64_t>(prefixed.size());
    put_bool32(prefixed, false); /* Lazy GUID marker. */
    const size_t native_tail_offset = prefixed.size();
    prefixed.insert(prefixed.end(), {0x10U, 0x20U, 0x30U});
    PackageOwner package = make_prefixed_data_asset(prefixed, stream_start, stream_end);
    CHECK(package != nullptr);
    if (package) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(info.family == UASSET_ASSET_FAMILY_DATA_ASSET && info.has_property_frame == 1U);
        CHECK(info.has_native_prefix == 1U && info.native_prefix_size == 4U);
        CHECK(info.tagged_stream_offset == 4U && info.tagged_stream_length == 9U);
        CHECK(info.native_tail_offset == native_tail_offset);
        CHECK(info.has_opaque_native_block == 1U &&
              info.opaque_native_offset == native_tail_offset && info.opaque_native_size == 3U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
    }

    std::vector<uint8_t> plain;
    plain.push_back(0U);
    tag_terminator(plain);
    const int64_t plain_end = static_cast<int64_t>(plain.size());
    put_bool32(plain, false);
    PackageOwner plain_package = make_prefixed_data_asset(plain, 0, plain_end);
    CHECK(plain_package != nullptr);
    if (plain_package) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(plain_package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_native_prefix == 0U && info.native_prefix_size == 0U);
        CHECK(info.tagged_stream_offset == 0U && info.tagged_stream_length == 9U);
        CHECK(info.has_opaque_native_block == 0U);
    }
}

void test_asset_export_cooked_rejection() {
    std::vector<uint8_t> cooked_tail = {0x01U, 0x82U};
    put_bool32(cooked_tail, true);
    std::size_t script_end = 0U;
    const std::vector<uint8_t> cooked_payload = build_payload({}, cooked_tail, &script_end);
    PackageOwner cooked_package =
        make_class_package("/Script/Engine", "Texture2D", cooked_payload, script_end);
    CHECK(cooked_package != nullptr);
    if (cooked_package) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(cooked_package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 1U &&
              info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    std::vector<uint8_t> uncooked_tail = {0x00U, 0x00U};
    put_bool32(uncooked_tail, false);
    script_end = 0U;
    const std::vector<uint8_t> uncooked_payload = build_payload({}, uncooked_tail, &script_end);
    PackageOwner uncooked_package =
        make_class_package("/Script/Engine", "Texture2D", uncooked_payload, script_end);
    CHECK(uncooked_package != nullptr);
    if (uncooked_package) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(uncooked_package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 0U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
    }
    CHECK(uasset_asset_export_validate_uncooked(nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_data_table_row_struct() {
    const std::vector<std::string> extra = {"RowStruct", "ObjectProperty", "Row1", "A",
                                            "IntProperty"};
    const uint32_t kRowStruct = 5U;
    const uint32_t kObjectProperty = 6U;
    const uint32_t kRow1 = 7U;
    const uint32_t kA = 8U;
    const uint32_t kIntProperty = 9U;

    std::vector<uint8_t> row_stream;
    tag_int(row_stream, kA, kIntProperty, 5);
    tag_terminator(row_stream);
    std::vector<uint8_t> tail;
    put32(tail, 1U);
    put_name(tail, static_cast<int32_t>(kRow1));
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());

    std::vector<uint8_t> tags;
    tag_object(tags, kRowStruct, kObjectProperty, -1);
    std::size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "DataTable", payload, script_end, extra);
    CHECK(package != nullptr);
    if (package) {
        uasset_data_table_rows* rows = nullptr;
        CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) ==
              UASSET_OK);
        CHECK(rows != nullptr && uasset_data_table_rows_count(rows) == 1U);
        if (rows != nullptr) {
            uasset_data_table_row_struct_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_data_table_rows_get_row_struct(rows, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_property == 1U &&
                  info.is_null == 0U && info.package_index == -1 && info.property_ordinal == 0U);
            CHECK(uasset_data_table_rows_get_row_struct(rows, nullptr, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            uasset_data_table_rows_release(rows);
        }
        CHECK(uasset_data_table_rows_get_row_struct(nullptr, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    tags.clear();
    tag_object(tags, kRowStruct, kObjectProperty, 0);
    script_end = 0U;
    const std::vector<uint8_t> null_payload = build_payload(tags, tail, &script_end);
    PackageOwner null_package =
        make_class_package("/Script/Engine", "DataTable", null_payload, script_end, extra);
    CHECK(null_package != nullptr);
    if (null_package) {
        uasset_data_table_rows* rows = nullptr;
        CHECK(uasset_package_decode_data_table_rows(null_package.get(), 0U, &rows, nullptr) ==
              UASSET_OK);
        if (rows != nullptr) {
            uasset_data_table_row_struct_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_data_table_rows_get_row_struct(rows, &info, nullptr) == UASSET_OK);
            CHECK(info.has_property == 1U && info.is_null == 1U && info.package_index == 0);
            uasset_data_table_rows_release(rows);
        }
    }

    tags.clear();
    script_end = 0U;
    const std::vector<uint8_t> missing_payload = build_payload(tags, tail, &script_end);
    PackageOwner missing_package =
        make_class_package("/Script/Engine", "DataTable", missing_payload, script_end, extra);
    CHECK(missing_package != nullptr);
    if (missing_package) {
        uasset_data_table_rows* rows = nullptr;
        CHECK(uasset_package_decode_data_table_rows(missing_package.get(), 0U, &rows, nullptr) ==
              UASSET_OK);
        if (rows != nullptr) {
            uasset_data_table_row_struct_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_data_table_rows_get_row_struct(rows, &info, nullptr) == UASSET_OK);
            CHECK(info.has_property == 0U && info.is_null == 0U && info.package_index == 0 &&
                  info.property_ordinal == 0U);
            uasset_data_table_rows_release(rows);
        }
    }

    tags.clear();
    tag_int(tags, kRowStruct, kIntProperty, 3);
    script_end = 0U;
    const std::vector<uint8_t> invalid_payload = build_payload(tags, tail, &script_end);
    PackageOwner invalid_package =
        make_class_package("/Script/Engine", "DataTable", invalid_payload, script_end, extra);
    CHECK(invalid_package != nullptr);
    if (invalid_package) {
        uasset_data_table_rows* rows = nullptr;
        CHECK(uasset_package_decode_data_table_rows(invalid_package.get(), 0U, &rows, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(rows == nullptr);
    }
}

} // namespace

int main() {
    test_asset_export_ordering_regions();
    test_asset_export_cooked_rejection();
    test_data_table_row_struct();
    return GFailures == 0 ? 0 : 1;
}

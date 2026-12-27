// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_DATA_INSPECTION_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_DATA_INSPECTION_FIXTURES_H

/**
 * Synthetic DataAsset and DataTable inspection fixtures for allocation sweeps.
 *
 * Builds complete package snapshots whose success paths exercise non-empty
 * strings, decoded property values and row framing without real assets.
 */

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "support/allocation/allocation_assets_fixtures.h"

namespace allocation_data_inspection_fixtures {

using Bytes = allocation_assets_fixtures::Bytes;
using PackageOwner = allocation_assets_fixtures::PackageOwner;

constexpr std::uint32_t GScoreValue = 42U;
constexpr std::uint32_t GScoreName = 5U;
constexpr std::uint32_t GLabelName = 6U;
constexpr std::uint32_t GBundleName = 7U;
constexpr std::uint32_t GIntType = 8U;
constexpr std::uint32_t GStrType = 9U;
constexpr std::uint32_t GStructType = 10U;
constexpr std::uint32_t GBundleChildType = 11U;
constexpr std::uint32_t GBundleOrdinal = 2U;
constexpr std::uint8_t GBundleTagFlag = 0x08U;
constexpr std::uint8_t GBundleBytes[8] = {0xA1U, 0xA2U, 0xA3U, 0xA4U, 0xB1U, 0xB2U, 0xB3U, 0xB4U};

/** Builds a PrimaryDataAsset package with int, string and bundle properties. */
inline PackageOwner make_data_asset_package() {
    Bytes tags;
    world_asset_fixture::tag_int(tags, GScoreName, GIntType,
                                 static_cast<std::int32_t>(GScoreValue));
    Bytes label_value;
    world_asset_fixture::put_fstring(label_value, "Hello");
    world_asset_fixture::tag_leaf(tags, GLabelName, GStrType,
                                  static_cast<std::uint32_t>(label_value.size()), 0U);
    tags.insert(tags.end(), label_value.begin(), label_value.end());
    world_asset_fixture::put_name(tags, static_cast<std::int32_t>(GBundleName));
    world_asset_fixture::put_name(tags, static_cast<std::int32_t>(GStructType));
    world_asset_fixture::put32(tags, 1U);
    world_asset_fixture::put_name(tags, static_cast<std::int32_t>(GBundleChildType));
    world_asset_fixture::put32(tags, 1U);
    world_asset_fixture::put_name(tags, 3);
    world_asset_fixture::put32(tags, 0U);
    world_asset_fixture::put32(tags, static_cast<std::uint32_t>(sizeof(GBundleBytes)));
    tags.push_back(GBundleTagFlag);
    tags.insert(tags.end(), GBundleBytes, GBundleBytes + sizeof(GBundleBytes));
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    return world_asset_fixture::make_class_package(
        "/Script/Engine", "PrimaryDataAsset", payload, static_cast<std::int64_t>(script_end),
        {"Score", "Label", "AssetBundleData", "IntProperty", "StrProperty", "StructProperty",
         "BlueprintAssetData"});
}

enum DataTableNameIndex : std::uint32_t {
    DT_NONE = 0,
    DT_CORE = 1,
    DT_CLASS = 2,
    DT_ENGINE = 3,
    DT_DATATABLE = 4,
    DT_ROW_STRUCT = 5,
    DT_ROW_STRUCT_PATH_NAME = 6,
    DT_ROW_STRUCT_NAME_DEPRECATED = 7,
    DT_IMPORT_OPTIONS = 8,
    DT_CUSTOM_RAW = 9,
    DT_OBJECT_PROPERTY = 10,
    DT_STR_PROPERTY = 11,
    DT_NAME_PROPERTY = 12,
    DT_INT_PROPERTY = 13,
    DT_UNKNOWN_PROPERTY = 14,
    DT_ROW1 = 15,
    DT_FIELD_UNKNOWN = 16,
    DT_LEGACY_ROW_STRUCT = 17
};

/** Builds a DataTable inspection report fixture with five decoded tags. */
inline PackageOwner make_data_table_inspection_package() {
    Bytes tags;
    world_asset_fixture::tag_object(tags, DT_ROW_STRUCT, DT_OBJECT_PROPERTY, -1);
    Bytes path_value;
    world_asset_fixture::put_fstring(path_value, "row/path");
    world_asset_fixture::tag_leaf(tags, DT_ROW_STRUCT_PATH_NAME, DT_STR_PROPERTY,
                                  static_cast<std::uint32_t>(path_value.size()), 0U);
    tags.insert(tags.end(), path_value.begin(), path_value.end());
    world_asset_fixture::tag_name(tags, DT_ROW_STRUCT_NAME_DEPRECATED, DT_NAME_PROPERTY,
                                  static_cast<std::int32_t>(DT_LEGACY_ROW_STRUCT));
    Bytes options_value;
    world_asset_fixture::put_fstring(options_value, "opts");
    world_asset_fixture::tag_leaf(tags, DT_IMPORT_OPTIONS, DT_STR_PROPERTY,
                                  static_cast<std::uint32_t>(options_value.size()), 0U);
    tags.insert(tags.end(), options_value.begin(), options_value.end());
    world_asset_fixture::tag_leaf(tags, DT_CUSTOM_RAW, DT_UNKNOWN_PROPERTY, 4U, 0U);
    world_asset_fixture::put32(tags, 0xDEADBEEFU);

    Bytes row_stream;
    world_asset_fixture::tag_leaf(row_stream, DT_FIELD_UNKNOWN, DT_UNKNOWN_PROPERTY, 4U, 0U);
    world_asset_fixture::put32(row_stream, 0x11223344U);
    world_asset_fixture::put_name(row_stream, static_cast<std::int32_t>(DT_NONE));

    Bytes data_section;
    world_asset_fixture::put32(data_section, 1U);
    world_asset_fixture::put_name(data_section, static_cast<std::int32_t>(DT_ROW1));
    data_section.insert(data_section.end(), row_stream.begin(), row_stream.end());

    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, data_section, &script_end);
    PackageOwner package = world_asset_fixture::make_class_package(
        "/Script/Engine", "DataTable", payload, static_cast<std::int64_t>(script_end),
        {"RowStruct", "RowStructPathName", "RowStructName_DEPRECATED", "ImportOptions", "CustomRaw",
         "ObjectProperty", "StrProperty", "NameProperty", "IntProperty", "UnknownProperty", "Row1",
         "FieldUnknown", "LegacyRowStruct"});
    if (package) {
        package->package.summary.versions.ue4 = 522;
        package->package.summary.versions.ue5 = 1012;
    }
    return package;
}

} // namespace allocation_data_inspection_fixtures

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_DATA_INSPECTION_FIXTURES_H

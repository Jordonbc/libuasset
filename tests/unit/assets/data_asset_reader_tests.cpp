// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression << "\n";                  \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint32_t kEndianVariantCount = 2U;
constexpr std::uint32_t kExpectedExportIndex = 0U;
constexpr std::uint32_t kExpectedClassImportIndex = 0U;
constexpr std::int32_t kExportClassIndex = -1;
constexpr std::uint32_t kNameNone = 0U;
constexpr std::uint32_t kNameCoreObject = 1U;
constexpr std::uint32_t kNameClass = 2U;
constexpr std::uint32_t kNameEngine = 3U;
constexpr std::uint32_t kNameClassName = 4U;
constexpr std::uint32_t kNameScore = 5U;
constexpr std::uint32_t kNameLabel = 6U;
constexpr std::uint32_t kNameAssetBundleData = 7U;
constexpr std::uint32_t kNameIntProperty = 8U;
constexpr std::uint32_t kNameStrProperty = 9U;
constexpr std::uint32_t kNameStructProperty = 10U;
constexpr std::uint32_t kNameBundleStruct = 11U;
constexpr std::uint32_t kNameFieldCount = 12U;
constexpr std::int32_t kScoreValue = 42;
constexpr const char* kLabelValue = "Hello";
constexpr std::size_t kBundleValueSize = 8U;
constexpr std::uint8_t kBundleValue[kBundleValueSize] = {0xA1U, 0xA2U, 0xA3U, 0xA4U,
                                                         0xB1U, 0xB2U, 0xB3U, 0xB4U};
constexpr std::uint8_t kBinaryOrNativeSerializeFlag = 0x08U;
constexpr std::uint32_t kIntValueSize = 4U;
constexpr std::uint8_t kSentinelByte = 0xAAU;

void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void put_u32_order(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_i32_order(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_u32_order(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name_order(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
                    bool swapped) {
    put_u32_order(out, index, swapped);
    put_u32_order(out, number, swapped);
}

std::vector<std::uint8_t> fstring_order(const std::string& text, bool swapped) {
    std::vector<std::uint8_t> out;
    put_i32_order(out, static_cast<std::int32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
    return out;
}

void put_type_node_order(std::vector<std::uint8_t>& out, std::uint32_t name,
                         std::int32_t inner_count, bool swapped) {
    put_name_order(out, name, 0U, swapped);
    put_i32_order(out, inner_count, swapped);
}

void put_tag_order(std::vector<std::uint8_t>& out, std::uint32_t name,
                   const std::vector<std::uint32_t>& type_names,
                   const std::vector<std::int32_t>& inner_counts, std::uint32_t size,
                   std::uint8_t flags, const std::vector<std::uint8_t>& value, bool swapped) {
    put_name_order(out, name, 0U, swapped);
    for (std::size_t index = 0U; index < type_names.size(); ++index) {
        put_type_node_order(out, type_names[index], inner_counts[index], swapped);
    }
    put_i32_order(out, static_cast<std::int32_t>(size), swapped);
    put_u8(out, flags);
    out.insert(out.end(), value.begin(), value.end());
}

PackageOwner make_data_asset_package(bool swapped, const char* class_name, bool with_bundle) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    const char* names[kNameFieldCount] = {"None",           "/Script/CoreUObject",
                                          "Class",          "/Script/Engine",
                                          class_name,       "Score",
                                          "Label",          "AssetBundleData",
                                          "IntProperty",    "StrProperty",
                                          "StructProperty", "BlueprintAssetData"};
    for (std::uint32_t index = 0U; index < kNameFieldCount; ++index) {
        std::uint32_t actual = 0U;
        if (uasset_package_add_name(package.get(), names[index], &actual, nullptr) != UASSET_OK ||
            actual != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(kNameCoreObject);
    import.class_name.index = static_cast<std::int32_t>(kNameClass);
    import.outer_index = 0;
    import.object_name.index = static_cast<std::int32_t>(kNameClassName);
    import.package_name.index = static_cast<std::int32_t>(kNameEngine);
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK ||
        import_index != kExpectedClassImportIndex) {
        return PackageOwner(nullptr, uasset_package_release);
    }

    std::vector<std::uint8_t> payload;
    put_u8(payload, 0U);
    std::vector<std::uint8_t> score_value;
    put_i32_order(score_value, kScoreValue, swapped);
    put_tag_order(payload, kNameScore, std::vector<std::uint32_t>{kNameIntProperty},
                  std::vector<std::int32_t>{0}, kIntValueSize, 0U, score_value, swapped);
    const std::vector<std::uint8_t> label_value = fstring_order(kLabelValue, swapped);
    put_tag_order(payload, kNameLabel, std::vector<std::uint32_t>{kNameStrProperty},
                  std::vector<std::int32_t>{0}, static_cast<std::uint32_t>(label_value.size()), 0U,
                  label_value, swapped);
    if (with_bundle) {
        const std::vector<std::uint8_t> bundle_value(kBundleValue, kBundleValue + kBundleValueSize);
        put_tag_order(
            payload, kNameAssetBundleData,
            std::vector<std::uint32_t>{kNameStructProperty, kNameBundleStruct, kNameEngine},
            std::vector<std::int32_t>{1, 1, 0}, static_cast<std::uint32_t>(bundle_value.size()),
            kBinaryOrNativeSerializeFlag, bundle_value, swapped);
    }
    put_name_order(payload, kNameNone, 0U, swapped);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_i32_order(payload, 0, swapped); /* lazy GUID marker: no annotation */

    uasset_export_info entry{};
    entry.class_index = kExportClassIndex;
    entry.outer_index = 0;
    entry.object_name.index = static_cast<std::int32_t>(kNameClassName);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK ||
        export_index != kExpectedExportIndex) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    return package;
}

std::vector<std::uint8_t> expected_score_bytes(bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_i32_order(bytes, kScoreValue, swapped);
    return bytes;
}

void check_sentinel_info(const uasset_tagged_property_info& info) {
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
}

void test_primary_data_asset(bool swapped) {
    PackageOwner package = make_data_asset_package(swapped, "PrimaryDataAsset", true);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_data_asset* asset = nullptr;
    CHECK(uasset_package_decode_data_asset(package.get(), kExpectedExportIndex, &asset, &error) ==
          UASSET_OK);
    CHECK(asset != nullptr);
    if (!asset) {
        return;
    }
    uasset_data_asset_info info{};
    CHECK(uasset_data_asset_get_info(asset, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.family == UASSET_ASSET_FAMILY_PRIMARY_DATA_ASSET);
    CHECK(info.export_index == kExpectedExportIndex && info.property_count == 3U);
    CHECK(info.class_index == -1 && info.outer_index == 0);
    CHECK(info.object_name.index == static_cast<std::int32_t>(kNameClassName));
    CHECK(info.has_asset_bundle_data == 1U && info.asset_bundle_data_opaque == 1U);
    CHECK(info.asset_bundle_data_ordinal == 2U);
    CHECK(info.has_native_payload == 0U && info.native_tail_size == 0U);
    CHECK(info.is_class_default_object == 0U && info.has_lazy_guid_marker == 1U &&
          info.has_lazy_guid == 0U);
    CHECK(info.payload_size >= info.native_tail_offset);
    CHECK(info.tagged_stream_length > 0U);

    uasset_object_property_frame frame{};
    CHECK(uasset_data_asset_get_property_frame(asset, &frame, &error) == UASSET_OK);
    CHECK(frame.struct_size == sizeof(frame));
    CHECK(frame.stream.offset == info.tagged_stream_offset &&
          frame.stream.length == info.tagged_stream_length);
    CHECK(frame.native_tail_offset == info.native_tail_offset &&
          frame.is_class_default_object == 0U);
    uasset_string text{};
    CHECK(uasset_data_asset_get_class_path(asset, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "/Script/Engine.PrimaryDataAsset");
    uasset_string_release(&text);
    CHECK(uasset_data_asset_get_object_name(asset, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "PrimaryDataAsset");
    uasset_string_release(&text);
    CHECK(uasset_data_asset_get_object_path(asset, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "PrimaryDataAsset");
    uasset_string_release(&text);

    CHECK(uasset_data_asset_property_count(asset) == 3U);
    uasset_tagged_property_info tag_info{};
    CHECK(uasset_data_asset_get_property_info(asset, 0U, &tag_info, &error) == UASSET_OK);
    check_sentinel_info(tag_info);
    CHECK(uasset_data_asset_get_property_name(asset, 0U, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "Score");
    uasset_string_release(&text);
    CHECK(uasset_data_asset_get_property_name(asset, 1U, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "Label");
    uasset_string_release(&text);
    CHECK(uasset_data_asset_get_property_name(asset, 2U, &text, &error) == UASSET_OK);
    CHECK(text.data != nullptr && std::string(text.data) == "AssetBundleData");
    uasset_string_release(&text);

    uint8_t present = 0U;
    std::uint32_t ordinal = 99U;
    uasset_tagged_property_info found{};
    CHECK(uasset_data_asset_find_property(asset, "Label", &present, &ordinal, &found, &error) ==
          UASSET_OK);
    CHECK(present == 1U && ordinal == 1U);
    check_sentinel_info(found);
    CHECK(uasset_data_asset_find_property(asset, "AssetBundleData", &present, &ordinal, &found,
                                          &error) == UASSET_OK);
    CHECK(present == 1U && ordinal == 2U);
    check_sentinel_info(found);
    present = 1U;
    ordinal = 99U;
    uasset_tagged_property_info untouched = found;
    std::memset(&untouched, kSentinelByte, sizeof(untouched));
    found = untouched;
    CHECK(uasset_data_asset_find_property(asset, "MissingProperty", &present, &ordinal, &found,
                                          &error) == UASSET_OK);
    CHECK(present == 0U && ordinal == 99U && std::memcmp(&found, &untouched, sizeof(found)) == 0);

    const std::uint8_t* value_bytes = nullptr;
    std::size_t value_size = 0U;
    CHECK(uasset_data_asset_get_property_value_bytes(asset, 0U, &value_bytes, &value_size,
                                                     &error) == UASSET_OK);
    const std::vector<std::uint8_t> expected_score = expected_score_bytes(swapped);
    CHECK(value_size == expected_score.size() && value_bytes != nullptr &&
          std::memcmp(value_bytes, expected_score.data(), value_size) == 0);
    const std::vector<std::uint8_t> expected_label = fstring_order(kLabelValue, swapped);
    CHECK(uasset_data_asset_get_property_value_bytes(asset, 1U, &value_bytes, &value_size,
                                                     &error) == UASSET_OK);
    CHECK(value_size == expected_label.size() && value_bytes != nullptr &&
          std::memcmp(value_bytes, expected_label.data(), value_size) == 0);

    uint8_t bundle_present = 0U;
    std::uint32_t bundle_ordinal = 99U;
    uasset_tagged_property_info bundle_info{};
    const std::uint8_t* bundle_bytes = nullptr;
    std::size_t bundle_size = 0U;
    CHECK(uasset_data_asset_get_asset_bundle_data(asset, &bundle_present, &bundle_ordinal,
                                                  &bundle_info, &bundle_bytes, &bundle_size,
                                                  &error) == UASSET_OK);
    CHECK(bundle_present == 1U && bundle_ordinal == 2U);
    check_sentinel_info(bundle_info);
    CHECK(bundle_size == kBundleValueSize && bundle_bytes != nullptr &&
          std::memcmp(bundle_bytes, kBundleValue, kBundleValueSize) == 0);

    uasset_property_value* decoded = nullptr;
    CHECK(uasset_data_asset_decode_property_value(asset, 0U, &decoded, &error) == UASSET_OK);
    CHECK(decoded != nullptr);
    uasset_property_value_release(decoded);
    decoded = nullptr;
    CHECK(uasset_data_asset_decode_property_value(asset, 1U, &decoded, &error) == UASSET_OK);
    CHECK(decoded != nullptr);
    uasset_property_value_release(decoded);

    uasset_tagged_property_info sentinel_info{};
    std::memset(&sentinel_info, kSentinelByte, sizeof(sentinel_info));
    const uasset_tagged_property_info info_copy = sentinel_info;
    tag_info = sentinel_info;
    CHECK(uasset_data_asset_get_property_info(asset, 99U, &tag_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&tag_info, &info_copy, sizeof(tag_info)) == 0);
    const std::uint8_t* sentinel_data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    std::size_t sentinel_size = 77U;
    CHECK(uasset_data_asset_get_property_value_bytes(asset, 99U, &sentinel_data, &sentinel_size,
                                                     &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_data == reinterpret_cast<const std::uint8_t*>(0x1234U) && sentinel_size == 77U);
    uasset_data_asset_release(asset);
}

void test_plain_data_asset(bool swapped) {
    PackageOwner package = make_data_asset_package(swapped, "DataAsset", false);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_data_asset* asset = nullptr;
    CHECK(uasset_package_decode_data_asset(package.get(), kExpectedExportIndex, &asset, &error) ==
          UASSET_OK);
    CHECK(asset != nullptr);
    if (!asset) {
        return;
    }
    uasset_data_asset_info info{};
    CHECK(uasset_data_asset_get_info(asset, &info, &error) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_DATA_ASSET && info.property_count == 2U);
    CHECK(info.has_asset_bundle_data == 0U && info.asset_bundle_data_opaque == 0U);
    uint8_t present = 1U;
    std::uint32_t ordinal = 99U;
    uasset_tagged_property_info sentinel{};
    std::memset(&sentinel, kSentinelByte, sizeof(sentinel));
    uasset_tagged_property_info found = sentinel;
    const std::uint8_t* data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    std::size_t size = 77U;
    CHECK(uasset_data_asset_get_asset_bundle_data(asset, &present, &ordinal, &found, &data, &size,
                                                  &error) == UASSET_OK);
    CHECK(present == 0U && ordinal == 99U &&
          data == reinterpret_cast<const std::uint8_t*>(0x1234U) && size == 77U &&
          std::memcmp(&found, &sentinel, sizeof(found)) == 0);
    uasset_data_asset_release(asset);
}

void test_rejections() {
    PackageOwner package = make_data_asset_package(false, "Material", false);
    CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_error error{};
        uasset_data_asset* sentinel = reinterpret_cast<uasset_data_asset*>(0x1234U);
        uasset_data_asset* unchanged = sentinel;
        CHECK(uasset_package_decode_data_asset(package.get(), kExpectedExportIndex, &unchanged,
                                               &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(unchanged == sentinel);
        CHECK(uasset_package_decode_data_asset(package.get(), 99U, &unchanged, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(unchanged == sentinel);
        CHECK(uasset_package_decode_data_asset(nullptr, kExpectedExportIndex, &unchanged, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_data_asset(package.get(), kExpectedExportIndex, nullptr,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    }
    uasset_data_asset_release(nullptr);
    CHECK(uasset_data_asset_property_count(nullptr) == 0U);
    CHECK(uasset_data_asset_get_info(nullptr, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    const bool variants[kEndianVariantCount] = {false, true};
    for (std::uint32_t index = 0U; index < kEndianVariantCount; ++index) {
        test_primary_data_asset(variants[index]);
        test_plain_data_asset(variants[index]);
    }
    test_rejections();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.data_asset_reader\n";
        return 0;
    }
    std::cerr << GFailures << " DataAsset reader check(s) failed\n";
    return 1;
}

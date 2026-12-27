// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using world_asset_fixture::make_class_package;
using world_asset_fixture::put32;
using world_asset_fixture::put_name;

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kUe5Version = 1018U;
constexpr std::uint32_t kBlueprintEntries = 2U;
constexpr std::uint32_t kMetadataEntries = 2U;
constexpr std::uint32_t kNullEntry = 1U;
constexpr std::uint32_t kTrackCount = 2U;
constexpr std::uint32_t kSentinelConsumed = 0x1234U;
constexpr std::uint32_t kMetaDataArrayName = 5U;
constexpr std::uint32_t kNamePropertyName = 6U;
constexpr std::uint32_t kStrPropertyName = 7U;
constexpr std::uint32_t kKeyName = 8U;
constexpr std::uint32_t kValueFieldName = 9U;
constexpr std::uint32_t kArrayPropertyName = 10U;
constexpr std::uint32_t kStructPropertyName = 11U;
constexpr std::uint32_t kNoneName = 0U;

uasset_blueprint_format blueprint_format() {
    uasset_blueprint_format format{};
    format.struct_size = sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    return format;
}

void test_blueprint_pin_array_limits() {
    std::vector<std::uint8_t> payload;
    put32(payload, 0U);
    world_asset_fixture::PackageOwner package =
        make_class_package("/Script/Engine", "Asset", payload, 0);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;

    std::vector<std::uint8_t> data;
    put32(data, kBlueprintEntries);
    for (std::uint32_t index = 0U; index < kBlueprintEntries; ++index) {
        put32(data, kNullEntry);
    }
    const uasset_blueprint_format format = blueprint_format();

    package->package.limits.max_section_entries = 1U;
    uasset_blueprint_pin_list* pins = reinterpret_cast<uasset_blueprint_pin_list*>(0x1);
    uasset_blueprint_pin_list* const sentinel = pins;
    std::size_t consumed = kSentinelConsumed;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_pin_array(package.get(), data.data(), data.size(), &format, &pins,
                                            &consumed,
                                            &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(pins == sentinel && consumed == kSentinelConsumed);
    CHECK(std::strcmp(error.section, "blueprint") == 0);

    package->package.limits.max_section_entries = kBlueprintEntries;
    CHECK(uasset_blueprint_decode_pin_array(package.get(), data.data(), data.size(), &format, &pins,
                                            &consumed, &error) == UASSET_OK);
    CHECK(pins != nullptr && pins != sentinel && consumed == data.size());
    if (pins != nullptr && pins != sentinel) {
        CHECK(uasset_blueprint_pin_list_count(pins) == kBlueprintEntries);
        uasset_blueprint_pin_list_release(pins);
    }
}

void test_blueprint_variable_metadata_limits() {
    std::vector<std::uint8_t> element;
    world_asset_fixture::tag_name(element, kKeyName, kNamePropertyName, kValueFieldName, 0);
    std::vector<std::uint8_t> string_value;
    world_asset_fixture::put_fstring(string_value, "value");
    world_asset_fixture::tag_leaf(element, kValueFieldName, kStrPropertyName,
                                  static_cast<std::uint32_t>(string_value.size()), 0U);
    element.insert(element.end(), string_value.begin(), string_value.end());
    put_name(element, kNoneName);
    std::vector<std::uint8_t> array_value;
    put32(array_value, kMetadataEntries);
    for (std::uint32_t index = 0U; index < kMetadataEntries; ++index) {
        array_value.insert(array_value.end(), element.begin(), element.end());
    }
    std::vector<std::uint8_t> variable;
    world_asset_fixture::tag_array(variable, kMetaDataArrayName, kArrayPropertyName,
                                   kStructPropertyName, array_value);
    put_name(variable, kNoneName);

    world_asset_fixture::PackageOwner package =
        make_class_package("/Script/Engine", "Asset", variable, 0,
                           {"MetaDataArray", "NameProperty", "StrProperty", "Key", "Value",
                            "ArrayProperty", "StructProperty"});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    const uasset_blueprint_format format = blueprint_format();

    package->package.limits.max_metadata_entries = 1U;
    uasset_blueprint_variable* value = reinterpret_cast<uasset_blueprint_variable*>(0x1);
    uasset_blueprint_variable* const sentinel = value;
    std::size_t consumed = kSentinelConsumed;
    uasset_error error{};
    const uasset_status bounded = uasset_blueprint_decode_variable(
        package.get(), variable.data(), variable.size(), &format, &value, &consumed, &error);
    CHECK(bounded != UASSET_OK && value == sentinel && consumed == kSentinelConsumed);
    CHECK(std::strcmp(error.section, "blueprint") == 0);

    package->package.limits.max_metadata_entries = kMetadataEntries;
    CHECK(uasset_blueprint_decode_variable(package.get(), variable.data(), variable.size(), &format,
                                           &value, &consumed, &error) == UASSET_OK);
    CHECK(value != nullptr && value != sentinel && consumed == variable.size());
    if (value != nullptr && value != sentinel) {
        uasset_blueprint_variable_info info{};
        CHECK(uasset_blueprint_variable_get_info(value, &info, nullptr) == UASSET_OK);
        CHECK(info.metadata_count == kMetadataEntries);
        uasset_blueprint_variable_release(value);
    }
}

void test_anim_sequence_limits() {
    std::vector<std::uint8_t> tail;
    put32(tail, 1U);
    put32(tail, 0U);
    put32(tail, kTrackCount);
    for (std::uint32_t index = 0U; index < kTrackCount; ++index) {
        put32(tail, index);
        put32(tail, 0U);
    }
    put32(tail, 0U);
    put32(tail, 0U);
    std::vector<std::uint8_t> tags;
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        world_asset_fixture::build_payload(tags, tail, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/Engine", "AnimSequence", payload, static_cast<std::int64_t>(script_end));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;

    uasset_anim_sequence_compressed_info info{};
    std::memset(&info, 0xA5, sizeof(info));
    const uasset_anim_sequence_compressed_info info_sentinel = info;
    uasset_anim_compressed_data* data = reinterpret_cast<uasset_anim_compressed_data*>(0x1);
    uasset_anim_compressed_data* const data_sentinel = data;
    uasset_error error{};

    package->package.limits.max_section_entries = 1U;
    CHECK(uasset_package_decode_anim_sequence_compressed(package.get(), 0U, 0U, 0U, &info, &data,
                                                         &error) != UASSET_OK);
    CHECK(data == data_sentinel);
    CHECK(std::memcmp(&info, &info_sentinel, sizeof(info)) == 0);

    package->package.limits.max_section_entries = kTrackCount;
    CHECK(uasset_package_decode_anim_sequence_compressed(package.get(), 0U, 0U, 0U, &info, &data,
                                                         &error) == UASSET_OK);
    CHECK(data != nullptr && data != data_sentinel);
    if (data != nullptr && data != data_sentinel) {
        CHECK(info.header.track_map_count == kTrackCount);
        CHECK(uasset_anim_compressed_data_track_count(data) == kTrackCount);
        uasset_anim_compressed_data_release(data);
    }
}

} // namespace

int main() {
    test_blueprint_pin_array_limits();
    test_blueprint_variable_metadata_limits();
    test_anim_sequence_limits();
    return GFailures ? 1 : 0;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_sequence_bounds.h>
#include <libuasset/advanced/package/asset_preservation.h>
#include <libuasset/advanced/package/export_prefix.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/property/tagged_stock_struct.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/advanced/world/world_partition_registry.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/package/metadata_fixture.h"
#include "support/property/property_value_fixture.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint8_t kStaleByte = 0xA5U;
constexpr std::uintptr_t kSentinelPointer = 0x1234U;
constexpr std::size_t kSentinelLength = 7U;
constexpr std::uint32_t kSentinelTagCount = 123U;
constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::uint64_t kScriptEnd = 9U;
constexpr std::size_t kSimplePayloadSize = 13U;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale error");
    std::strcpy(error.section, "stale-section");
    std::strcpy(error.path, "stale.path");
    std::strcpy(error.limit, "stale-limit");
    error.no_output = 0U;
}

void check_error_cleared(const uasset_error& error) {
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.category[0] == '\0' && error.message[0] == '\0' && error.section[0] == '\0' &&
          error.path[0] == '\0' && error.limit[0] == '\0' && error.offset == 0U &&
          error.has_offset == 0U && error.no_output == 0U);
}

void check_failure(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
}

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

std::uint32_t add_name(uasset_package* package, const char* text) {
    std::uint32_t index = 0U;
    return uasset_package_add_name(package, text, &index, nullptr) == UASSET_OK ? index
                                                                                : UINT32_MAX;
}

PackageOwner make_export_package(const char* class_name, const std::uint8_t* tail,
                                 std::size_t tail_size, std::size_t* out_script_end) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    CHECK(owner != nullptr);
    if (owner == nullptr) {
        return owner;
    }
    owner->package.summary.versions.ue4 = kUe4Version;
    owner->package.summary.versions.ue5 = kUe5Version;
    const uasset_custom_version_key core_key = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
    CHECK(uasset_package_declare_custom_version(owner.get(), core_key, 273, nullptr) == UASSET_OK);
    const char* const names[] = {"None", "/Script/CoreUObject", "Class", "/Script/Engine"};
    for (const char* name : names) {
        CHECK(add_name(owner.get(), name) != UINT32_MAX);
    }
    const std::uint32_t class_index = add_name(owner.get(), class_name);
    const std::uint32_t asset_index = add_name(owner.get(), "Asset");
    CHECK(class_index != UINT32_MAX && asset_index != UINT32_MAX);
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.package_name.index = 3;
    import.has_package_name = 1U;
    import.object_name.index = static_cast<std::int32_t>(class_index);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(owner.get(), &import, &import_index, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, 0U);
    *out_script_end = payload.size();
    put_word(payload, 0U);
    if (tail != nullptr && tail_size != 0U) {
        payload.insert(payload.end(), tail, tail + tail_size);
    }
    uasset_export_info entry{};
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(asset_index);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(*out_script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(owner.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return owner;
}

void test_animation_bounds_invariants() {
    const std::uint8_t tail[4] = {0U, 0U, 0U, 0U}; // bSerializeCompressedData false.
    std::size_t script_end = 0U;
    PackageOwner package = make_export_package("AnimSequence", tail, sizeof(tail), &script_end);
    if (!package) {
        return;
    }
    CHECK(script_end == kScriptEnd);
    uasset_error error{};
    uasset_anim_sequence_compressed_bounds_info info{};
    std::memset(&info, kStaleByte, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(package.get(), 0U, 0U, 0U, &info,
                                                                 &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.has_compressed_data_flag == 1U &&
          info.has_compressed_data == 0U && info.has_framing == 0U);
    const uasset_anim_sequence_compressed_bounds_info sentinel = info;
    set_stale_error(error);
    CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(
              package.get(), 1U, 0U, 0U, &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);

    std::vector<std::uint8_t> block;
    put_word(block, 0U); // CompressedRawDataSize.
    put_word(block, 0U); // Track map count.
    put_word(block, 0U); // Curve count.
    put_word(block, 0U); // NumBytes.
    uasset_anim_compressed_bounds_info raw{};
    std::memset(&raw, kStaleByte, sizeof(raw));
    set_stale_error(error);
    CHECK(uasset_anim_compressed_inspect_bounds(0U, block.data(), block.size(), 0U, 0U, &raw,
                                                &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(raw.struct_size == sizeof(raw) &&
          (raw.flags & UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM) != 0U);
    const uasset_anim_compressed_bounds_info raw_sentinel = raw;
    set_stale_error(error);
    CHECK(uasset_anim_compressed_inspect_bounds(0U, nullptr, 1U, 0U, 0U, &raw, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&raw, &raw_sentinel, sizeof(raw)) == 0);
}

void test_tagged_stock_struct_invariants() {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    CHECK(owner != nullptr);
    if (!owner) {
        return;
    }
    owner->package.summary.versions.ue4 = kUe4Version;
    owner->package.summary.versions.ue5 = kUe5Version;
    for (const char* name : {"None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                             "StructProperty", "Transform", "Target"}) {
        CHECK(add_name(owner.get(), name) != UINT32_MAX);
    }
    std::vector<std::uint8_t> stream;
    put_name(stream, 8U); // Target.
    put_name(stream, 6U); // StructProperty.
    put_word(stream, 1U);
    put_name(stream, 7U); // Transform.
    put_word(stream, 1U);
    put_name(stream, 1U); // /Script/CoreUObject.
    put_word(stream, 0U);
    put_word(stream, 8U);
    stream.push_back(0U);
    put_name(stream, 0U); // Nested None terminator.
    put_name(stream, 0U); // Outer None terminator.
    uasset_export_info entry{};
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(owner.get(), &entry, stream.data(), stream.size(),
                                    &export_index, nullptr) == UASSET_OK);
    uasset_tagged_stream_range range{0U, stream.size(), 0U, 0U};
    uasset_error error{};
    uasset_tagged_stock_struct_info info{};
    std::memset(&info, kStaleByte, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_package_classify_tagged_stock_struct(owner.get(), &range, 0U, &info, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.kind == UASSET_TAGGED_STOCK_STRUCT_TRANSFORM &&
          info.stored_identity.index == 7 && info.dedicated_reader_available == 1U);
    const uasset_tagged_stock_struct_info sentinel = info;
    set_stale_error(error);
    CHECK(uasset_package_classify_tagged_stock_struct(owner.get(), &range, 1U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    set_stale_error(error);
    CHECK(uasset_package_classify_tagged_stock_struct(nullptr, &range, 0U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
}

void test_export_prefix_invariants() {
    std::size_t script_end = 0U;
    PackageOwner package = make_export_package("DataAsset", nullptr, 0U, &script_end);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_export_prefix_info info{};
    std::memset(&info, kStaleByte, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_package_detect_export_property_prefix(package.get(), 0U, &info, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) &&
          info.framing == UASSET_EXPORT_PREFIX_FRAMING_MODERN_OFFSETS && info.script_offset == 0U &&
          info.script_size == kScriptEnd && info.payload_size == kSimplePayloadSize);
    const uasset_export_prefix_info sentinel = info;
    set_stale_error(error);
    CHECK(uasset_package_detect_export_property_prefix(package.get(), 1U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    set_stale_error(error);
    CHECK(uasset_package_detect_export_property_prefix(nullptr, 0U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
}

void test_asset_preservation_invariants() {
    std::size_t script_end = 0U;
    PackageOwner package = make_export_package("DataAsset", nullptr, 0U, &script_end);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_asset_preservation_report* sentinel_report =
        reinterpret_cast<uasset_asset_preservation_report*>(kSentinelPointer);
    uasset_asset_preservation_report* report = sentinel_report;
    set_stale_error(error);
    CHECK(uasset_package_inspect_asset_preservation(package.get(), 1U, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel_report);

    set_stale_error(error);
    CHECK(uasset_package_inspect_asset_preservation(package.get(), 0U, &report, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(report != nullptr && report != sentinel_report);
    if (report == nullptr) {
        return;
    }
    uasset_asset_preservation_info info{};
    std::memset(&info, kStaleByte, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_info(report, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.export_index == 0U);
    const uasset_asset_preservation_info sentinel_info = info;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_info(nullptr, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel_info, sizeof(info)) == 0);

    uasset_package_summary_metadata summary_metadata{};
    std::memset(&summary_metadata, kStaleByte, sizeof(summary_metadata));
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_summary_metadata(report, &summary_metadata, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(summary_metadata.struct_size == sizeof(summary_metadata));
    uasset_asset_export_inspection inspection{};
    std::memset(&inspection, kStaleByte, sizeof(inspection));
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_asset_inspection(report, &inspection, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(inspection.struct_size == sizeof(inspection));
    CHECK(uasset_asset_preservation_custom_version_count(report) == 1U);
    uasset_custom_version_info success_version{};
    std::memset(&success_version, kStaleByte, sizeof(success_version));
    uasset_string success_key{};
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_custom_version(report, 0U, &success_version, &success_key,
                                                       nullptr, nullptr, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(success_version.struct_size == sizeof(success_version) &&
          success_version.version == 273 && success_key.data != nullptr && success_key.length > 0U);
    uasset_string_release(&success_key);
    CHECK(uasset_asset_preservation_custom_version_count(nullptr) == 0U);

    const std::uint8_t* payload_sentinel = reinterpret_cast<const std::uint8_t*>(kSentinelPointer);
    const std::uint8_t* payload_data = payload_sentinel;
    std::size_t payload_size = 0U;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_export_payload(report, &payload_data, &payload_size,
                                                       &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(payload_data != nullptr && payload_data != payload_sentinel &&
          payload_size == kSimplePayloadSize);

    const std::uint8_t* stream_sentinel = reinterpret_cast<const std::uint8_t*>(kSentinelPointer);
    const std::uint8_t* stream_data = stream_sentinel;
    std::size_t stream_size = 0U;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_tagged_stream(report, &stream_data, &stream_size, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(stream_data != nullptr && stream_data != stream_sentinel && stream_size != 0U);

    const std::uint8_t* opaque_sentinel = reinterpret_cast<const std::uint8_t*>(kSentinelPointer);
    const std::uint8_t* opaque_data = opaque_sentinel;
    std::size_t opaque_size = 0U;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_opaque_native(report, &opaque_data, &opaque_size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_failure(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(opaque_data == opaque_sentinel && opaque_size == 0U);

    const uasset_package_summary_metadata summary_sentinel = summary_metadata;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_summary_metadata(nullptr, &summary_metadata, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&summary_metadata, &summary_sentinel, sizeof(summary_metadata)) == 0);

    const uasset_asset_export_inspection inspection_sentinel = inspection;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_asset_inspection(nullptr, &inspection, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&inspection, &inspection_sentinel, sizeof(inspection)) == 0);

    const std::uint8_t* raw_sentinel = reinterpret_cast<const std::uint8_t*>(kSentinelPointer);
    const std::uint8_t* raw = raw_sentinel;
    size_t raw_size = 123U;
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_export_payload(nullptr, &raw, &raw_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw == raw_sentinel && raw_size == 123U);

    uasset_custom_version_info version{};
    std::memset(&version, kStaleByte, sizeof(version));
    const uasset_custom_version_info sentinel_version = version;
    uasset_string key{reinterpret_cast<char*>(kSentinelPointer), 5U};
    set_stale_error(error);
    CHECK(uasset_asset_preservation_get_custom_version(report, 1U, &version, &key, nullptr, nullptr,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&version, &sentinel_version, sizeof(version)) == 0 &&
          key.data == reinterpret_cast<char*>(kSentinelPointer) && key.length == 5U);
    uasset_asset_preservation_report_release(report);
}

void test_summary_metadata_invariants() {
    std::size_t script_end = 0U;
    PackageOwner package = make_export_package("DataAsset", nullptr, 0U, &script_end);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_package_summary_metadata metadata{};
    std::memset(&metadata, kStaleByte, sizeof(metadata));
    set_stale_error(error);
    CHECK(uasset_package_get_summary_metadata(package.get(), &metadata, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(metadata.struct_size == sizeof(metadata));
    const uasset_package_summary_metadata sentinel = metadata;
    set_stale_error(error);
    CHECK(uasset_package_get_summary_metadata(nullptr, &metadata, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&metadata, &sentinel, sizeof(metadata)) == 0);
}

void test_world_partition_registry_invariants() {
    std::size_t script_end = 0U;
    PackageOwner package = make_export_package("DataAsset", nullptr, 0U, &script_end);
    if (!package) {
        return;
    }
    libuasset::RegistryObjectEntry object;
    object.tags.resize(1U);
    libuasset::ValueResult<libuasset::FString> key =
        libuasset::FString::from_ascii("ActorMetaDataClass");
    libuasset::ValueResult<libuasset::FString> value =
        libuasset::FString::from_ascii("/Script/Engine.Actor");
    CHECK(key && value);
    if (!key || !value) {
        return;
    }
    object.tags[0].key = std::move(*key);
    object.tags[0].value = std::move(*value);
    package->package.asset_registry.present = true;
    package->package.asset_registry.objects.push_back(std::move(object));

    uasset_error error{};
    uasset_actor_registry_discovery* sentinel_discovery =
        reinterpret_cast<uasset_actor_registry_discovery*>(kSentinelPointer);
    uasset_actor_registry_discovery* discovery = sentinel_discovery;
    set_stale_error(error);
    CHECK(uasset_package_discover_actor_registry_metadata(nullptr, &discovery, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(discovery == sentinel_discovery);
    set_stale_error(error);
    CHECK(uasset_package_discover_actor_registry_metadata(package.get(), &discovery, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(discovery != nullptr && discovery != sentinel_discovery);
    if (discovery == nullptr) {
        return;
    }
    CHECK(uasset_actor_registry_discovery_match_count(discovery) == 1U);
    CHECK(uasset_actor_registry_discovery_match_count(nullptr) == 0U);
    uasset_actor_registry_discovery_info info{};
    std::memset(&info, kStaleByte, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_actor_registry_discovery_get_info(discovery, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.match_count == 1U && info.error_count == 1U);
    const uasset_actor_registry_discovery_info sentinel_info = info;
    set_stale_error(error);
    CHECK(uasset_actor_registry_discovery_get_info(nullptr, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel_info, sizeof(info)) == 0);

    uasset_actor_registry_match_info match{};
    uasset_string class_path{reinterpret_cast<char*>(kSentinelPointer), 3U};
    uasset_actor_metadata* metadata = reinterpret_cast<uasset_actor_metadata*>(kSentinelPointer);
    uasset_error match_error{};
    set_stale_error(match_error);
    set_stale_error(error);
    CHECK(uasset_actor_registry_discovery_get_match(discovery, 0U, &match, &class_path, &metadata,
                                                    &match_error, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(match.struct_size == sizeof(match) && match.object_index == 0U && match.has_error == 1U &&
          metadata == nullptr);
    CHECK(class_path.data != nullptr && class_path.length == std::strlen("/Script/Engine.Actor"));
    uasset_string_release(&class_path);
    CHECK(match_error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
          match_error.severity == UASSET_SEVERITY_ERROR && match_error.message[0] != '\0');

    std::memset(&match, kStaleByte, sizeof(match));
    const uasset_actor_registry_match_info sentinel_match = match;
    uasset_string sentinel_path{reinterpret_cast<char*>(kSentinelPointer), 3U};
    uasset_actor_metadata* sentinel_metadata =
        reinterpret_cast<uasset_actor_metadata*>(kSentinelPointer);
    uasset_error sentinel_match_error{};
    set_stale_error(sentinel_match_error);
    const uasset_error before_match_error = sentinel_match_error;
    set_stale_error(error);
    CHECK(uasset_actor_registry_discovery_get_match(discovery, 1U, &match, &sentinel_path,
                                                    &sentinel_metadata, &sentinel_match_error,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&match, &sentinel_match, sizeof(match)) == 0 &&
          sentinel_path.data == reinterpret_cast<char*>(kSentinelPointer) &&
          sentinel_path.length == 3U &&
          sentinel_metadata == reinterpret_cast<uasset_actor_metadata*>(kSentinelPointer) &&
          std::memcmp(&sentinel_match_error, &before_match_error, sizeof(sentinel_match_error)) ==
              0);
    uasset_actor_registry_discovery_release(discovery);
}

void test_metadata_object_key_invariants() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t count = uasset_package_metadata_object_count(package.get());
    CHECK(count > 0U);
    if (count == 0U) {
        return;
    }
    uasset_soft_path_decoded key{};
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_key(package.get(), 0U, &key, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(key.struct_size == sizeof(key));
    uasset_soft_path_decoded_release(&key);

    std::memset(&key, kStaleByte, sizeof(key));
    const uasset_soft_path_decoded sentinel = key;
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_key(package.get(), count, &key, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&key, &sentinel, sizeof(key)) == 0);
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_key(nullptr, 0U, &key, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&key, &sentinel, sizeof(key)) == 0);
}

void test_validation_report_with_value_invariants() {
    const char* names[] = {"Field", "IntProperty"};
    std::uint8_t payload[128] = {};
    std::uint8_t value_bytes[4] = {};
    pv_word(value_bytes, 0U, 42U);
    const pv_type_node node = {PV_FIRST + 1U, 0};
    std::size_t pos =
        pv_tag(payload, 0U, PV_FIRST, &node, 1U, 0U, value_bytes, sizeof(value_bytes));
    pos = pv_terminator(payload, pos);
    const std::size_t stream_length = pos;
    payload[pos++] = 0xE5U;
    pv_package fixture = pv_make_package(names, 2U, payload, pos, stream_length);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(pv_child(&fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_error error{};
    uasset_validation_report* sentinel =
        reinterpret_cast<uasset_validation_report*>(kSentinelPointer);
    uasset_validation_report* report = sentinel;
    set_stale_error(error);
    CHECK(uasset_package_validate_layers_with_value(fixture.package, value, &report, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(report != nullptr && report != sentinel);
    if (report != nullptr) {
        uasset_validation_layer_info layer{};
        std::memset(&layer, kStaleByte, sizeof(layer));
        set_stale_error(error);
        CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &layer, &error) == UASSET_OK);
        check_error_cleared(error);
        CHECK(layer.struct_size == sizeof(layer) &&
              layer.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
        uasset_validation_report_release(report);
    }
    report = sentinel;
    set_stale_error(error);
    CHECK(uasset_package_validate_layers_with_value(nullptr, value, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    uasset_property_value_release(value);
    pv_release(&fixture);
}

/** Verifies metadata and registry object reads commit outputs only on success. */
void test_metadata_section_object_read_invariants() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    const std::uint32_t metadata_count = uasset_package_metadata_object_count(package.get());
    CHECK(metadata_count > 0U);
    if (metadata_count > 0U) {
        const std::uint32_t expected_tags =
            static_cast<std::uint32_t>(package->package.metadata.object_entries[0].tags.size());
        uasset_string path{};
        std::uint32_t tag_count = kSentinelTagCount;
        set_stale_error(error);
        CHECK(uasset_package_get_metadata_object(package.get(), 0U, &path, &tag_count, &error) ==
              UASSET_OK);
        check_error_cleared(error);
        CHECK(path.data != nullptr && path.length != 0U && tag_count == expected_tags);
        uasset_string_release(&path);

        uasset_string path_sentinel{reinterpret_cast<char*>(kSentinelPointer), kSentinelLength};
        std::uint32_t tag_sentinel = kSentinelTagCount;
        set_stale_error(error);
        CHECK(uasset_package_get_metadata_object(package.get(), metadata_count, &path_sentinel,
                                                 &tag_sentinel,
                                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength && tag_sentinel == kSentinelTagCount);

        set_stale_error(error);
        CHECK(uasset_package_get_metadata_object(nullptr, 0U, &path_sentinel, &tag_sentinel,
                                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength && tag_sentinel == kSentinelTagCount);

        set_stale_error(error);
        CHECK(uasset_package_get_metadata_object(package.get(), 0U, &path_sentinel, nullptr,
                                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength);
    }

    const std::uint32_t registry_count = uasset_package_asset_registry_object_count(package.get());
    CHECK(registry_count > 0U);
    if (registry_count > 0U) {
        const std::uint32_t expected_tags =
            static_cast<std::uint32_t>(package->package.asset_registry.objects[0].tags.size());
        uasset_string path{};
        uasset_string class_name{};
        std::uint32_t tag_count = kSentinelTagCount;
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object(package.get(), 0U, &path, &class_name,
                                                       &tag_count, &error) == UASSET_OK);
        check_error_cleared(error);
        CHECK(path.data != nullptr && path.length != 0U && class_name.data != nullptr &&
              class_name.length != 0U && tag_count == expected_tags);
        uasset_string_release(&path);
        uasset_string_release(&class_name);

        uasset_string path_sentinel{reinterpret_cast<char*>(kSentinelPointer), kSentinelLength};
        uasset_string class_sentinel{reinterpret_cast<char*>(kSentinelPointer), kSentinelLength};
        std::uint32_t tag_sentinel = kSentinelTagCount;
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object(
                  package.get(), registry_count, &path_sentinel, &class_sentinel, &tag_sentinel,
                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength &&
              class_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              class_sentinel.length == kSentinelLength && tag_sentinel == kSentinelTagCount);

        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object(nullptr, 0U, &path_sentinel, &class_sentinel,
                                                       &tag_sentinel,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength &&
              class_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              class_sentinel.length == kSentinelLength && tag_sentinel == kSentinelTagCount);

        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object(package.get(), 0U, &path_sentinel, nullptr,
                                                       &tag_sentinel,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(path_sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
              path_sentinel.length == kSentinelLength && tag_sentinel == kSentinelTagCount);
    }
}

} // namespace

int main() {
    test_animation_bounds_invariants();
    test_tagged_stock_struct_invariants();
    test_export_prefix_invariants();
    test_asset_preservation_invariants();
    test_summary_metadata_invariants();
    test_world_partition_registry_invariants();
    test_metadata_object_key_invariants();
    test_metadata_section_object_read_invariants();
    test_validation_report_with_value_invariants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.read_api_invariants_asset_metadata\n");
        return 0;
    }
    std::fprintf(stderr, "%d asset/metadata read API invariant check(s) failed\n", GFailures);
    return 1;
}

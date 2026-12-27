// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/world/world_asset_fixture.h"

namespace {
using world_asset_fixture::add_name;
using world_asset_fixture::build_payload;
using world_asset_fixture::PackageOwner;
using world_asset_fixture::put_bool32;
using world_asset_fixture::tag_int;
using world_asset_fixture::tag_terminator;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::size_t kPrefixSize = 3U;
constexpr std::size_t kTailSize = 5U;
constexpr std::uint32_t kUnknownNameIndex = 5U;
constexpr std::uint32_t kIntTypeIndex = 6U;
constexpr std::int32_t kPropertyValue = 7;
constexpr std::uint32_t kLazyMarkerSize = 4U;
constexpr std::size_t kStripAndCookedSize = 6U;
constexpr std::size_t kSoundFlagsSize = 4U;
constexpr std::uint8_t kGlobalStripByte = 0x01U;
constexpr std::uint8_t kClassStripByte = 0x82U;
constexpr std::uint32_t kSoundCookedFlag = 0x1U;
constexpr std::uint64_t kExportedPayloadSize = 1234U;
constexpr std::int32_t kUnknownFamily = 77;
constexpr std::uint64_t kDataTableBadSize = 2U;

/** Creates a one-export package whose script range can include a native prefix. */
PackageOwner make_regions_package(const std::string& class_name,
                                  const std::vector<uint8_t>& payload, int64_t script_start,
                                  int64_t script_end, bool has_offsets,
                                  const std::vector<std::string>& extra_names = {}) {
    std::vector<std::string> names = {"None", "/Script/CoreUObject", "Class", "/Script/Engine",
                                      class_name};
    names.insert(names.end(), extra_names.begin(), extra_names.end());
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    for (const std::string& name : names) {
        if (add_name(package.get(), name.c_str()) == 0xFFFFFFFFU) {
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
    entry.has_script_offsets = has_offsets ? 1U : 0U;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

bool copy_payload(uasset_package* package, std::vector<uint8_t>& out) {
    const uint8_t* data = nullptr;
    std::size_t size = 0U;
    if (uasset_package_get_export_payload(package, 0U, &data, &size, nullptr) != UASSET_OK) {
        return false;
    }
    out.clear();
    if (size != 0U) {
        if (data == nullptr) {
            return false;
        }
        out.assign(data, data + size);
    }
    return true;
}

PackageOwner make_single_class_package(const std::string& class_name,
                                       const std::vector<uint8_t>& payload,
                                       std::size_t script_end) {
    return make_regions_package(class_name, payload, 0, static_cast<int64_t>(script_end), true);
}

void test_common_region_ordering_and_opaque_preservation() {
    std::vector<uint8_t> prefix = {0xAAU, 0xBBU, 0xCCU};
    std::vector<uint8_t> tags;
    tag_int(tags, kUnknownNameIndex, kIntTypeIndex, kPropertyValue);
    tag_terminator(tags);

    std::vector<uint8_t> payload = prefix;
    payload.push_back(0U); /* Root class-control byte. */
    payload.insert(payload.end(), tags.begin(), tags.end());
    const std::size_t script_end = payload.size();
    put_bool32(payload, false); /* Lazy GUID marker. */
    const std::size_t native_tail_offset = payload.size();
    payload.insert(payload.end(), {0x10U, 0x20U, 0x30U, 0x40U, 0x50U});
    CHECK(payload.size() ==
          prefix.size() + script_end - prefix.size() + kLazyMarkerSize + kTailSize);

    PackageOwner package = make_regions_package(
        "DataAsset", payload, static_cast<int64_t>(prefix.size()), static_cast<int64_t>(script_end),
        true, {"UnknownProperty", "IntProperty"});
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::vector<uint8_t> before;
    CHECK(copy_payload(package.get(), before) && before == payload);
    uasset_asset_export_inspection info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.family == UASSET_ASSET_FAMILY_DATA_ASSET && info.has_property_frame == 1U);
    CHECK(info.payload_size == payload.size());
    CHECK(info.has_native_prefix == 1U && info.has_opaque_native_prefix == 1U);
    CHECK(info.native_prefix_size == kPrefixSize);
    CHECK(info.tagged_stream_offset == kPrefixSize &&
          info.tagged_stream_length == script_end - kPrefixSize);
    CHECK(info.native_tail_offset == native_tail_offset);
    CHECK(info.has_opaque_native_block == 1U && info.opaque_native_offset == native_tail_offset &&
          info.opaque_native_size == kTailSize);
    CHECK(info.opaque_is_cooked_only == 0U);
    CHECK(info.tagged_property_count == 1U);
    CHECK(info.has_cooked_flag == 0U && info.is_cooked == 0U);
    CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
    CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
    std::vector<uint8_t> after;
    CHECK(copy_payload(package.get(), after) && after == before);

    std::vector<uint8_t> plain_tags;
    std::size_t plain_script_end = 0U;
    const std::vector<uint8_t> plain_payload = build_payload(plain_tags, {}, &plain_script_end);
    PackageOwner plain_package = make_regions_package("DataAsset", plain_payload, 0,
                                                      static_cast<int64_t>(plain_script_end), true);
    CHECK(plain_package != nullptr);
    if (plain_package) {
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(plain_package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.payload_size == plain_payload.size());
        CHECK(info.has_native_prefix == 0U && info.has_opaque_native_prefix == 0U);
        CHECK(info.native_prefix_size == 0U);
        CHECK(info.tagged_stream_offset == 0U && info.tagged_stream_length == plain_script_end);
        CHECK(info.has_opaque_native_block == 0U);
        CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
    }
}

void test_unframed_opaque_and_cooked_rejection() {
    const std::vector<uint8_t> opaque_payload = {0x01U, 0x02U, 0x03U};
    PackageOwner data_asset = make_regions_package("DataAsset", opaque_payload, 0, 0, false);
    CHECK(data_asset != nullptr);
    if (data_asset) {
        std::vector<uint8_t> before;
        CHECK(copy_payload(data_asset.get(), before));
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(data_asset.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_DATA_ASSET && info.has_property_frame == 0U);
        CHECK(info.payload_size == opaque_payload.size());
        CHECK(info.has_native_prefix == 0U && info.has_opaque_native_prefix == 0U);
        CHECK(info.tagged_stream_offset == 0U && info.tagged_stream_length == 0U);
        CHECK(info.has_opaque_native_block == 1U && info.opaque_native_offset == 0U &&
              info.opaque_native_size == opaque_payload.size());
        CHECK(info.opaque_is_cooked_only == 0U);
        CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
        std::vector<uint8_t> after;
        CHECK(copy_payload(data_asset.get(), after) && after == before);
    }

    PackageOwner texture_without_frame =
        make_regions_package("Texture2D", opaque_payload, 0, 0, false);
    CHECK(texture_without_frame != nullptr);
    if (texture_without_frame) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(texture_without_frame.get(), 0U, &info,
                                                  nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D && info.has_property_frame == 0U);
        CHECK(info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }
}

void test_texture_and_sound_cooked_checks() {
    std::vector<uint8_t> uncooked_tail = {kGlobalStripByte, kClassStripByte};
    put_bool32(uncooked_tail, false);
    std::size_t script_end = 0U;
    const std::vector<uint8_t> uncooked_payload = build_payload({}, uncooked_tail, &script_end);
    PackageOwner uncooked = make_single_class_package("Texture2D", uncooked_payload, script_end);
    CHECK(uncooked != nullptr);
    if (uncooked) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(uncooked.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D);
        CHECK(info.has_strip_flags == 1U && info.global_strip_flags == kGlobalStripByte &&
              info.class_strip_flags == kClassStripByte);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 0U);
        CHECK(info.opaque_is_cooked_only == 0U);
        CHECK(info.has_opaque_native_block == 1U && info.opaque_native_size == kStripAndCookedSize);
        CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
    }

    std::vector<uint8_t> cooked_tail = {kGlobalStripByte, kClassStripByte};
    put_bool32(cooked_tail, true);
    script_end = 0U;
    const std::vector<uint8_t> cooked_payload = build_payload({}, cooked_tail, &script_end);
    PackageOwner cooked = make_single_class_package("Texture2D", cooked_payload, script_end);
    CHECK(cooked != nullptr);
    if (cooked) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(cooked.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 1U);
        CHECK(info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    const std::vector<uint8_t> truncated_tail = {kGlobalStripByte, kClassStripByte};
    script_end = 0U;
    const std::vector<uint8_t> truncated_payload = build_payload({}, truncated_tail, &script_end);
    PackageOwner truncated = make_single_class_package("Texture2D", truncated_payload, script_end);
    CHECK(truncated != nullptr);
    if (truncated) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(truncated.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_strip_flags == 0U && info.has_cooked_flag == 0U);
        CHECK(info.has_opaque_native_block == 1U && info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    std::vector<uint8_t> bad_bool_tail = {kGlobalStripByte, kClassStripByte, 2U, 0U, 0U, 0U};
    script_end = 0U;
    const std::vector<uint8_t> bad_bool_payload = build_payload({}, bad_bool_tail, &script_end);
    PackageOwner bad_bool = make_single_class_package("Texture2D", bad_bool_payload, script_end);
    CHECK(bad_bool != nullptr);
    if (bad_bool) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(bad_bool.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.has_strip_flags == 0U && info.has_cooked_flag == 0U);
        CHECK(info.has_opaque_native_block == 1U && info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    const std::vector<uint8_t> sound_uncooked_tail = {0U, 0U, 0U, 0U};
    script_end = 0U;
    const std::vector<uint8_t> sound_uncooked_payload =
        build_payload({}, sound_uncooked_tail, &script_end);
    PackageOwner sound_uncooked =
        make_single_class_package("SoundWave", sound_uncooked_payload, script_end);
    CHECK(sound_uncooked != nullptr);
    if (sound_uncooked) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(sound_uncooked.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_sound_wave_flags == 1U && info.sound_wave_flags == 0U);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 0U &&
              info.opaque_is_cooked_only == 0U);
        CHECK(info.opaque_native_size == kSoundFlagsSize);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
    }

    std::vector<uint8_t> sound_cooked_tail = {kSoundCookedFlag, 0U, 0U, 0U};
    script_end = 0U;
    const std::vector<uint8_t> sound_cooked_payload =
        build_payload({}, sound_cooked_tail, &script_end);
    PackageOwner sound_cooked =
        make_single_class_package("SoundWave", sound_cooked_payload, script_end);
    CHECK(sound_cooked != nullptr);
    if (sound_cooked) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(sound_cooked.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_sound_wave_flags == 1U && info.sound_wave_flags == kSoundCookedFlag);
        CHECK(info.has_cooked_flag == 1U && info.is_cooked == 1U &&
              info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }

    const std::vector<uint8_t> sound_truncated_tail = {0U, 0U};
    script_end = 0U;
    const std::vector<uint8_t> sound_truncated_payload =
        build_payload({}, sound_truncated_tail, &script_end);
    PackageOwner sound_truncated =
        make_single_class_package("SoundWave", sound_truncated_payload, script_end);
    CHECK(sound_truncated != nullptr);
    if (sound_truncated) {
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(sound_truncated.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_sound_wave_flags == 0U && info.has_cooked_flag == 0U);
        CHECK(info.has_opaque_native_block == 1U && info.opaque_is_cooked_only == 1U);
        CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COOKED);
    }
}

void test_layout_validation_rejects_inconsistent_reports() {
    std::vector<uint8_t> tags;
    tag_terminator(tags);
    std::size_t script_end = 0U;
    std::vector<uint8_t> payload = {0xAAU};
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    script_end = payload.size();
    put_bool32(payload, false);
    payload.push_back(0x10U);
    PackageOwner package =
        make_regions_package("DataAsset", payload, 1, static_cast<int64_t>(script_end), true);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_asset_export_inspection info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
    CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
    CHECK(uasset_asset_export_validate_layout(nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_asset_export_inspection bad = info;
    bad.tagged_stream_length = info.payload_size + 1U;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.payload_size = info.payload_size - 1U;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.native_tail_offset = info.tagged_stream_offset;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.has_native_prefix = 0U;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.native_prefix_size = 0U;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.opaque_native_offset = info.payload_size;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.opaque_native_size = 0U;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bad = info;
    bad.has_data_table_section = 1U;
    bad.data_table_offset = info.native_tail_offset;
    bad.data_table_size = kDataTableBadSize;
    CHECK(uasset_asset_export_validate_layout(&bad, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_argument_and_output_invariants() {
    std::vector<uint8_t> tags;
    std::size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, {}, &script_end);
    PackageOwner package = make_single_class_package("DataAsset", payload, script_end);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_asset_export_inspection info;
    std::memset(&info, 0xA5, sizeof(info));
    info.struct_size = sizeof(info);
    info.family = kUnknownFamily;
    info.payload_size = kExportedPayloadSize;
    CHECK(uasset_package_inspect_asset_export(nullptr, 0U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(info.family == kUnknownFamily && info.payload_size == kExportedPayloadSize);
    CHECK(uasset_package_inspect_asset_export(package.get(), 99U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(info.family == kUnknownFamily && info.payload_size == kExportedPayloadSize);
    CHECK(uasset_package_inspect_asset_export(package.get(), 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_asset_export_validate_uncooked(nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_common_region_ordering_and_opaque_preservation();
    test_unframed_opaque_and_cooked_rejection();
    test_texture_and_sound_cooked_checks();
    test_layout_validation_rejects_inconsistent_reports();
    test_argument_and_output_invariants();
    return GFailures == 0 ? 0 : 1;
}

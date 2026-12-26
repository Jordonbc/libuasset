#include <cstdint>
#include <libuasset/advanced/package/name_types.h>
#include <cstring>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_sections.h"
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition_runtime.h>
#include <libuasset/advanced/world/world_serialization.h>

namespace {

int GFailures = 0;
/** Reduced package limits used to exercise world tile encode bounds deterministically. */
constexpr std::size_t kTightContainerElementLimit = 1U;
constexpr std::size_t kTightSectionEntryLimit = 0U;
constexpr std::size_t kOversizedLodCount = kTightContainerElementLimit + 1U;
constexpr std::uint32_t kInvalidLodStructSize = 0U;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_f32(std::vector<std::uint8_t>& out, float value, bool swapped) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    append_u32(out, bits, swapped);
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number,
                 bool swapped) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_ascii(std::vector<std::uint8_t>& out, std::string_view text, bool swapped) {
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

void append_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped) {
    append_i32(out, value ? 1 : 0, swapped);
}

libuasset::PackageFileVersion current_versions() {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    versions.licensee = 0;
    return versions;
}

libuasset::WorldTileInfo full_tile_info() {
    libuasset::WorldTileInfo info;
    info.position_x = 1;
    info.position_y = 2;
    info.position_z = 3;
    const float bounds[6] = {-1.0F, -2.0F, -3.5F, 4.5F, 5.5F, 6.5F};
    for (std::size_t index = 0U; index < 6U; ++index) {
        info.bounds[index] = bounds[index];
    }
    info.layer.name = libuasset::FString::from_ascii("LayerA");
    info.layer.reserved0 = 11;
    info.layer.reserved1_x = 22;
    info.layer.reserved1_y = 33;
    info.layer.streaming_distance = 44;
    info.layer.distance_streaming_enabled = true;
    info.hide_in_tile_view = true;
    info.parent_tile_package_name = libuasset::FString::from_ascii("ParentTile");
    info.lod_info.push_back(libuasset::WorldTileLodInfo{55, 0.5F, -0.25F, 66, 77});
    info.z_order = 88;
    return info;
}

std::vector<std::uint8_t> expected_world_tile(const libuasset::WorldTileInfo& info, bool swapped) {
    std::vector<std::uint8_t> out;
    append_i32(out, info.position_x, swapped);
    append_i32(out, info.position_y, swapped);
    append_i32(out, info.position_z, swapped);
    for (const float bound : info.bounds) {
        append_f32(out, bound, swapped);
    }
    append_ascii(out, info.layer.name.to_utf8(), swapped);
    append_i32(out, info.layer.reserved0, swapped);
    append_i32(out, info.layer.reserved1_x, swapped);
    append_i32(out, info.layer.reserved1_y, swapped);
    append_i32(out, info.layer.streaming_distance, swapped);
    append_bool32(out, info.layer.distance_streaming_enabled, swapped);
    append_bool32(out, info.hide_in_tile_view, swapped);
    append_ascii(out, info.parent_tile_package_name.to_utf8(), swapped);
    append_i32(out, static_cast<std::int32_t>(info.lod_info.size()), swapped);
    for (const libuasset::WorldTileLodInfo& lod : info.lod_info) {
        append_i32(out, lod.relative_streaming_distance, swapped);
        append_f32(out, lod.reserved0, swapped);
        append_f32(out, lod.reserved1, swapped);
        append_i32(out, lod.reserved2, swapped);
        append_i32(out, lod.reserved3, swapped);
    }
    append_i32(out, info.z_order, swapped);
    return out;
}

void test_world_tile_vectors() {
    for (const bool swapped : {false, true}) {
        const libuasset::WorldTileInfo info = full_tile_info();
        libuasset::WorldTileInfoSection section;
        section.present = true;
        section.info = info;
        libuasset::BinaryWriter writer(swapped);
        const libuasset::Status status =
            section.write(writer, current_versions(), libuasset::ParseLimits{});
        const std::vector<std::uint8_t> expected = expected_world_tile(info, swapped);
        CHECK(status.has_value() && writer.bytes() == expected);
        CHECK(expected.size() == 76U + 7U + 11U + 20U);

        std::vector<std::uint8_t> file(8U, 0U);
        file.insert(file.end(), expected.begin(), expected.end());
        libuasset::BinaryReader reader(file, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::WorldTileInfoSection parsed;
        const libuasset::Status read_status = parsed.read(
            reader, 8, current_versions(), file.size(), libuasset::ParseLimits{}, diagnostics);
        CHECK(read_status.has_value() && parsed.present && parsed.offset == 8U &&
              parsed.end_offset == file.size());
        CHECK(parsed.info.position_x == 1 && parsed.info.position_z == 3);
        CHECK(parsed.info.layer.name.to_utf8() == "LayerA" &&
              parsed.info.parent_tile_package_name.to_utf8() == "ParentTile");
        CHECK(parsed.info.layer.distance_streaming_enabled && parsed.info.hide_in_tile_view &&
              parsed.info.lod_info.size() == 1U && parsed.info.z_order == 88);

        libuasset::WorldTileInfo minimal;
        libuasset::WorldTileInfoSection minimal_section;
        minimal_section.info = minimal;
        libuasset::BinaryWriter minimal_writer(swapped);
        CHECK(minimal_section.write(minimal_writer, current_versions(), libuasset::ParseLimits{})
                  .has_value());
        CHECK(minimal_writer.bytes().size() == 76U);
        bool all_zero = true;
        for (const std::uint8_t byte : minimal_writer.bytes()) {
            all_zero = all_zero && byte == 0U;
        }
        CHECK(all_zero);
    }
}

void test_world_tile_gates_and_limits() {
    const libuasset::WorldTileInfo info = full_tile_info();
    libuasset::WorldTileInfoSection section;
    section.info = info;
    for (const bool swapped : {false, true}) {
        libuasset::PackageFileVersion older = current_versions();
        older.ue4 = 521;
        libuasset::BinaryWriter writer(swapped);
        writer.write_u8(0x5AU);
        const libuasset::Status older_status =
            section.write(writer, older, libuasset::ParseLimits{});
        CHECK(!older_status.has_value());
        if (!older_status) {
            const libuasset::Error& error = older_status.error();
            CHECK(error.category == libuasset::ErrorCategory::unsupported_operation &&
                  error.section == "world-tile-info" && error.path == "WorldTileInfoDataOffset" &&
                  error.limit == "minimum-ue4=522" && error.no_output &&
                  error.message.find("VER_UE4_WORLD_LEVEL_INFO_UPDATED") != std::string::npos &&
                  error.message.find("AbsolutePosition") != std::string::npos);
        }
        CHECK(writer.bytes().size() == 1U && writer.bytes()[0] == 0x5AU);

        libuasset::PackageFileVersion newer = current_versions();
        newer.ue4 = 523;
        libuasset::BinaryWriter newer_writer(swapped);
        const libuasset::Status newer_status =
            section.write(newer_writer, newer, libuasset::ParseLimits{});
        CHECK(!newer_status.has_value() &&
              newer_status.error().category == libuasset::ErrorCategory::unsupported_version &&
              newer_writer.bytes().empty());

        libuasset::PackageFileVersion unversioned = current_versions();
        unversioned.legacy_file_version = 0;
        unversioned.ue4 = 0;
        unversioned.ue5 = 0;
        unversioned.licensee = 0;
        libuasset::BinaryWriter unversioned_writer(swapped);
        const libuasset::Status unversioned_status =
            section.write(unversioned_writer, unversioned, libuasset::ParseLimits{});
        CHECK(!unversioned_status.has_value() &&
              unversioned_status.error().category ==
                  libuasset::ErrorCategory::unsupported_unversioned &&
              unversioned_writer.bytes().empty());
    }
    libuasset::ParseLimits tight;
    tight.max_container_elements = 0U;
    libuasset::BinaryWriter lod_writer(false);
    const libuasset::Status lod_status = section.write(lod_writer, current_versions(), tight);
    CHECK(!lod_status.has_value() &&
          lod_status.error().category == libuasset::ErrorCategory::invalid_argument &&
          lod_status.error().path == "LODInfo" && lod_writer.bytes().empty());

    tight = libuasset::ParseLimits{};
    tight.max_string_characters = 3U;
    libuasset::BinaryWriter string_writer(false);
    const libuasset::Status string_status = section.write(string_writer, current_versions(), tight);
    CHECK(!string_status.has_value() &&
          string_status.error().category == libuasset::ErrorCategory::invalid_argument &&
          string_status.error().path == "Layer.Name" && string_writer.bytes().empty());

    libuasset::WorldTileInfoSection inconsistent;
    inconsistent.info.layer.name.encoded_as_zero_length = true;
    inconsistent.info.layer.name.ansi = "bad";
    libuasset::BinaryWriter inconsistent_writer(false);
    const libuasset::Status inconsistent_status =
        inconsistent.write(inconsistent_writer, current_versions(), libuasset::ParseLimits{});
    CHECK(!inconsistent_status.has_value() &&
          inconsistent_status.error().category == libuasset::ErrorCategory::invalid_argument &&
          inconsistent_writer.bytes().empty());
}

struct BufferOwner {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    ~BufferOwner() {
        uasset_buffer_release(data);
    }
};

struct StringOwner {
    uasset_fstring_value* value = nullptr;
    ~StringOwner() {
        uasset_fstring_release(value);
    }
};

StringOwner make_ascii(const char* text) {
    StringOwner owner;
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_ANSI;
    view.units = std::strlen(text);
    view.ansi = reinterpret_cast<const std::uint8_t*>(text);
    CHECK(uasset_fstring_create(&view, &owner.value, nullptr) == UASSET_OK);
    return owner;
}

StringOwner make_wide() {
    static const std::uint16_t units[2] = {0x03A9U, 0x03B2U};
    StringOwner owner;
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_UTF16;
    view.units = 2U;
    view.utf16 = units;
    CHECK(uasset_fstring_create(&view, &owner.value, nullptr) == UASSET_OK);
    return owner;
}

void test_world_tile_c_api() {
    for (const bool swapped : {false, true}) {
        uasset_package* package = uasset_package_create(nullptr);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        package->package.summary.versions = current_versions();
        package->package.summary.byte_swapped = swapped;
        package->package.byte_swapped = swapped;
        const libuasset::WorldTileInfo info = full_tile_info();
        const StringOwner layer = make_ascii("LayerA");
        const StringOwner parent = make_ascii("ParentTile");
        uasset_world_tile_info public_info{};
        public_info.struct_size = sizeof(public_info);
        public_info.position_x = info.position_x;
        public_info.position_y = info.position_y;
        public_info.position_z = info.position_z;
        for (std::size_t index = 0U; index < 6U; ++index) {
            public_info.bounds[index] = info.bounds[index];
        }
        public_info.layer_reserved0 = info.layer.reserved0;
        public_info.layer_reserved1_x = info.layer.reserved1_x;
        public_info.layer_reserved1_y = info.layer.reserved1_y;
        public_info.layer_streaming_distance = info.layer.streaming_distance;
        public_info.layer_distance_streaming_enabled = 1U;
        public_info.hide_in_tile_view = 1U;
        public_info.z_order = info.z_order;
        public_info.lod_count = 1U;
        const uasset_world_tile_lod_info lod{sizeof(uasset_world_tile_lod_info), 55, 0.5F, -0.25F, 66, 77};
        BufferOwner encoded;
        const uasset_status status =
            uasset_package_encode_world_tile_info(package, &public_info, layer.value, parent.value,
                                              &lod, 1U, &encoded.data, &encoded.size, nullptr);
        const std::vector<std::uint8_t> expected = expected_world_tile(info, swapped);
        CHECK(status == UASSET_OK && encoded.size == expected.size() && encoded.data != nullptr &&
              std::memcmp(encoded.data, expected.data(), expected.size()) == 0);

        libuasset::PackageFileVersion old_versions = current_versions();
        old_versions.ue4 = 521;
        package->package.summary.versions = old_versions;
        uint8_t* untouched = reinterpret_cast<uint8_t*>(&GFailures);
        size_t untouched_size = 77U;
        uasset_error error{};
        CHECK(uasset_package_encode_world_tile_info(package, &public_info, layer.value, parent.value,
                                                &lod, 1U, &untouched, &untouched_size,
                                                &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 77U);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              std::string(error.section) == "world-tile-info" &&
              std::string(error.path) == "WorldTileInfoDataOffset");
        package->package.summary.versions = current_versions();

        untouched = reinterpret_cast<uint8_t*>(&GFailures);
        untouched_size = 77U;
        public_info.lod_count = 2U;
        CHECK(uasset_package_encode_world_tile_info(package, &public_info, layer.value, parent.value,
                                                &lod, 1U, &untouched, &untouched_size,
                                                nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 77U);

        /** Invalid second entry proves the count bound is checked before array access. */
        uasset_world_tile_lod_info oversized_lods[kOversizedLodCount] = {lod, lod};
        oversized_lods[kTightContainerElementLimit].struct_size = kInvalidLodStructSize;
        package->package.limits.max_container_elements = kTightContainerElementLimit;
        package->package.limits.max_section_entries = kTightSectionEntryLimit;
        untouched = reinterpret_cast<uint8_t*>(&GFailures);
        untouched_size = 77U;
        public_info.lod_count = static_cast<std::uint32_t>(kOversizedLodCount);
        uasset_error oversized_error{};
        CHECK(uasset_package_encode_world_tile_info(package, &public_info, layer.value, parent.value,
                                                oversized_lods, kOversizedLodCount, &untouched,
                                                &untouched_size,
                                                &oversized_error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 77U);
        CHECK(oversized_error.code == UASSET_ERROR_INVALID_ARGUMENT &&
              std::string(oversized_error.path) == "info.lod_count");

        /** A lower section-entry limit must not affect the container-count check. */
        package->package.limits.max_container_elements = kOversizedLodCount;
        public_info.lod_count = 1U;
        BufferOwner section_limit_bytes;
        CHECK(uasset_package_encode_world_tile_info(package, &public_info, layer.value, parent.value,
                                                &lod, 1U, &section_limit_bytes.data,
                                                &section_limit_bytes.size, nullptr) == UASSET_OK);
        package->package.limits = libuasset::ParseLimits{};

        const StringOwner wide = make_wide();
        public_info.lod_count = 0U;
        BufferOwner wide_bytes;
        CHECK(uasset_package_encode_world_tile_info(package, &public_info, wide.value, nullptr, nullptr,
                                                0U, &wide_bytes.data, &wide_bytes.size,
                                                nullptr) == UASSET_OK);
        if (wide_bytes.data != nullptr && wide_bytes.size >= 44U) {
            if (!swapped) {
                CHECK(wide_bytes.data[36] == 0xFDU && wide_bytes.data[37] == 0xFFU &&
                      wide_bytes.data[38] == 0xFFU && wide_bytes.data[39] == 0xFFU &&
                      wide_bytes.data[40] == 0xA9U && wide_bytes.data[41] == 0x03U);
            } else {
                CHECK(wide_bytes.data[36] == 0xFFU && wide_bytes.data[37] == 0xFFU &&
                      wide_bytes.data[38] == 0xFFU && wide_bytes.data[39] == 0xFDU &&
                      wide_bytes.data[40] == 0x03U && wide_bytes.data[41] == 0xA9U);
            }
        }
        if (wide_bytes.data == nullptr || wide_bytes.size < 40U) {
            CHECK(wide_bytes.data != nullptr && wide_bytes.size >= 40U);
        }
        uasset_package_release(package);
    }
}

uasset_world_tile_info_data make_public_tile_info() {
    uasset_world_tile_info_data info{};
    info.struct_size = sizeof(info);
    info.position_x = 7;
    info.position_y = -8;
    info.position_z = 9;
    const float bounds[6] = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
    for (std::size_t index = 0U; index < 6U; ++index) {
        info.bounds[index] = bounds[index];
    }
    info.layer_reserved0 = 10;
    info.layer_reserved1_x = 11;
    info.layer_reserved1_y = 12;
    info.layer_streaming_distance = 13;
    info.z_order = 14;
    info.layer_distance_streaming_enabled = 1U;
    info.hide_in_tile_view = 1U;
    info.has_3d_position = 1U;
    return info;
}

std::vector<std::uint8_t> expected_composition_tile(const uasset_name_ref& package_name,
                                                    const uasset_world_tile_info_data& info,
                                                    std::string_view layer_name,
                                                    std::string_view parent_name,
                                                    const std::vector<uasset_world_tile_lod_info>& lods,
                                                    const std::vector<uasset_name_ref>& lod_names,
                                                    std::uint32_t flags, bool swapped) {
    std::vector<std::uint8_t> out;
    append_name(out, package_name.index, package_name.number, swapped);
    append_i32(out, info.position_x, swapped);
    append_i32(out, info.position_y, swapped);
    if ((flags & 1U) != 0U) {
        append_i32(out, info.position_z, swapped);
    }
    for (const float bound : info.bounds) {
        append_f32(out, bound, swapped);
    }
    append_ascii(out, layer_name, swapped);
    append_i32(out, info.layer_reserved0, swapped);
    append_i32(out, info.layer_reserved1_x, swapped);
    append_i32(out, info.layer_reserved1_y, swapped);
    append_i32(out, info.layer_streaming_distance, swapped);
    append_bool32(out, info.layer_distance_streaming_enabled != 0U, swapped);
    if ((flags & 2U) != 0U) {
        append_bool32(out, info.hide_in_tile_view != 0U, swapped);
        append_ascii(out, parent_name, swapped);
    }
    append_i32(out, static_cast<std::int32_t>(lods.size()), swapped);
    for (const uasset_world_tile_lod_info& lod : lods) {
        append_i32(out, lod.relative_streaming_distance, swapped);
        append_f32(out, lod.reserved0, swapped);
        append_f32(out, lod.reserved1, swapped);
        append_i32(out, lod.reserved2, swapped);
        append_i32(out, lod.reserved3, swapped);
    }
    append_i32(out, info.z_order, swapped);
    append_i32(out, static_cast<std::int32_t>(lod_names.size()), swapped);
    for (const uasset_name_ref& name : lod_names) {
        append_name(out, name.index, name.number, swapped);
    }
    return out;
}

void test_world_composition_tile_c_api() {
    for (const bool swapped : {false, true}) {
        for (const std::uint32_t flags : {0U, 1U, 2U, 3U}) {
            uasset_world_tile_info_data info = make_public_tile_info();
            if ((flags & 1U) == 0U) {
                info.position_z = 0;
            }
            std::string parent;
            if ((flags & 2U) != 0U) {
                parent = "Parent";
            } else {
                info.hide_in_tile_view = 0U;
            }
            info.lod_count = 1U;
            const StringOwner layer = make_ascii("Layer");
            const StringOwner parent_value = make_ascii(parent.c_str());
            const std::vector<uasset_world_tile_lod_info> lods{
                {sizeof(uasset_world_tile_lod_info), 21, 0.25F, -1.5F, 22, 23}};
            const std::vector<uasset_name_ref> lod_names{{4, 0}, {5, 1}};
            const uasset_name_ref package_name{1, 0};
            BufferOwner bytes;
            uasset_error comp_error{};
            const uasset_status comp_status = uasset_world_composition_tile_encode(
                swapped ? 1U : 0U, flags, package_name, &info, layer.value, parent_value.value,
                lods.data(), lods.size(), lod_names.data(), lod_names.size(), &bytes.data,
                &bytes.size, &comp_error);
            CHECK(comp_status == UASSET_OK);

            const std::vector<std::uint8_t> expected = expected_composition_tile(
                package_name, info, "Layer", parent, lods, lod_names, flags, swapped);
            CHECK(bytes.data != nullptr && bytes.size == expected.size() &&
                  std::memcmp(bytes.data, expected.data(), expected.size()) == 0);
            if (bytes.data != nullptr && bytes.size == expected.size()) {
                uasset_world_composition_tile* decoded = nullptr;
                size_t consumed = 0U;
                CHECK(uasset_world_composition_tile_decode(swapped ? 1U : 0U, bytes.data, bytes.size,
                                                       flags, &decoded, &consumed,
                                                       nullptr) == UASSET_OK);
                CHECK(decoded != nullptr && consumed == expected.size());
                if (decoded != nullptr) {
                    uasset_world_tile_info_data decoded_info{};
                    CHECK(uasset_world_composition_tile_info(decoded, &decoded_info, nullptr) == UASSET_OK);
                    CHECK(decoded_info.position_x == info.position_x &&
                          decoded_info.position_y == info.position_y &&
                          decoded_info.position_z == info.position_z &&
                          decoded_info.z_order == info.z_order);
                    uasset_world_composition_tile_release(decoded);
                }
            }
        }
    }
    uasset_world_tile_info_data info = make_public_tile_info();
    uint8_t* untouched = reinterpret_cast<uint8_t*>(&GFailures);
    size_t untouched_size = 31U;
    uasset_error error{};
    CHECK(uasset_world_composition_tile_encode(0U, 4U, uasset_name_ref{1, 0}, &info, nullptr, nullptr,
                                           nullptr, 0U, nullptr, 0U, &untouched, &untouched_size,
                                           &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 31U);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          std::string(error.message).find("U-006") != std::string::npos);
    CHECK(uasset_world_composition_tile_encode(0U, 0U, uasset_name_ref{1, 0}, &info, nullptr, nullptr,
                                           nullptr, 0U, nullptr, 0U, &untouched, &untouched_size,
                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    info.position_z = 0;
    const StringOwner layer = make_ascii("Layer");
    const StringOwner parent = make_ascii("Parent");
    info.hide_in_tile_view = 0U;
    CHECK(uasset_world_composition_tile_encode(0U, 3U, uasset_name_ref{1, 0}, &info, layer.value,
                                           parent.value, nullptr, 0U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_OK);
    uasset_buffer_release(untouched);
    untouched = nullptr;
    info.hide_in_tile_view = 1U;
    CHECK(uasset_world_composition_tile_encode(0U, 1U, uasset_name_ref{1, 0}, &info, layer.value,
                                           parent.value, nullptr, 0U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_tile_info_data bad_info = info;
    bad_info.struct_size = 0U;
    untouched = reinterpret_cast<uint8_t*>(&GFailures);
    untouched_size = 31U;
    CHECK(uasset_world_composition_tile_encode(0U, 3U, uasset_name_ref{1, 0}, &bad_info, layer.value,
                                           parent.value, nullptr, 0U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_composition_tile_encode(0U, 3U, uasset_name_ref{1, 0}, &info, layer.value,
                                           parent.value, nullptr, 1U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_composition_tile_encode(2U, 3U, uasset_name_ref{1, 0}, &info, layer.value,
                                           parent.value, nullptr, 0U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    // Both singleton and batch APIs refuse lod_count disagreement in every case.
    uasset_world_tile_info_data mismatched = info;
    mismatched.position_z = 0;
    mismatched.hide_in_tile_view = 0;
    mismatched.lod_count = 2U;
    const uasset_world_tile_lod_info single_lod = {
        sizeof(uasset_world_tile_lod_info), 21, 0.25F, -1.5F, 22, 23};
    untouched = reinterpret_cast<uint8_t*>(&GFailures);
    untouched_size = 31U;
    CHECK(uasset_world_composition_tile_encode(0U, 3U, uasset_name_ref{1, 0}, &mismatched, layer.value,
                                           parent.value, &single_lod, 1U, nullptr, 0U, &untouched,
                                           &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_composition_tile_desc mismatch_tile{};
    mismatch_tile.struct_size = sizeof(mismatch_tile);
    mismatch_tile.package_name = uasset_name_ref{1, 0};
    mismatch_tile.info = mismatched;
    mismatch_tile.layer_name = layer.value;
    mismatch_tile.parent_name = parent.value;
    mismatch_tile.lods = &single_lod;
    mismatch_tile.lod_count = 1U;
    mismatch_tile.lod_names = nullptr;
    mismatch_tile.lod_name_count = 0U;
    CHECK(uasset_world_composition_tiles_encode(0U, 3U, &mismatch_tile, 1U, &untouched, &untouched_size,
                                            nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    mismatch_tile.lod_count = 0U;
    mismatched.lod_count = 0U;
    mismatch_tile.info = mismatched;
    mismatch_tile.lods = nullptr;
    CHECK(uasset_world_composition_tiles_encode(0U, 3U, &mismatch_tile, 1U, &untouched, &untouched_size,
                                            nullptr) == UASSET_OK);
    uasset_buffer_release(untouched);

    mismatch_tile.lod_count = 0U;
    mismatch_tile.info.lod_count = 0U;
    mismatch_tile.lods = nullptr;
    const uasset_name_ref bad_names[1] = {{-1, 0}};
    mismatch_tile.lod_names = bad_names;
    mismatch_tile.lod_name_count = 1U;
    untouched = reinterpret_cast<uint8_t*>(&GFailures);
    untouched_size = 31U;
    CHECK(uasset_world_composition_tiles_encode(0U, 3U, &mismatch_tile, 1U, &untouched, &untouched_size,
                                            nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 31U);
}

void test_level_helpers_c_api() {
    for (const bool swapped : {false, true}) {
        const std::vector<int32_t> refs{1, -2, 3};
        BufferOwner actors;
        CHECK(uasset_level_native_actors_encode(swapped ? 1U : 0U, refs.data(), refs.size(), 0U,
                                            &actors.data, &actors.size, nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected;
        append_i32(expected, 3, swapped);
        for (const int32_t ref : refs) {
            append_i32(expected, ref, swapped);
        }
        CHECK(actors.data != nullptr && actors.size == expected.size() &&
              std::memcmp(actors.data, expected.data(), expected.size()) == 0);
        uasset_level_actors_info decoded{};
        size_t consumed = 0U;
        CHECK(uasset_level_native_actors_decode(swapped ? 1U : 0U, actors.data, actors.size, 0U,
                                            &decoded, &consumed, nullptr) == UASSET_OK);
        CHECK(decoded.actor_count == 3U && consumed == actors.size);
        for (std::uint32_t index = 0U; index < 3U; ++index) {
            int32_t ref = 0;
            CHECK(uasset_level_native_actor_ref(actors.data, actors.size, swapped ? 1U : 0U, index,
                                            &ref, nullptr) == UASSET_OK &&
                  ref == refs[index]);
        }
        uint8_t* untouched = reinterpret_cast<uint8_t*>(&GFailures);
        size_t untouched_size = 12U;
        CHECK(uasset_level_native_actors_encode(swapped ? 1U : 0U, refs.data(), refs.size(), 1U,
                                            &untouched, &untouched_size,
                                            nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 12U);
        CHECK(uasset_level_native_actors_encode(2U, refs.data(), refs.size(), 0U, &untouched,
                                            &untouched_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
    const std::uint32_t words[8] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U,
                                    0x55555555U, 0x66666666U, 0x77777777U, 0x88888888U};
    for (const bool swapped : {false, true}) {
        BufferOwner pair;
        CHECK(uasset_actor_instance_guid_encode(swapped ? 1U : 0U, words, &pair.data, &pair.size,
                                            nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected;
        for (const std::uint32_t word : words) {
            append_u32(expected, word, swapped);
        }
        CHECK(pair.data != nullptr && pair.size == 32U &&
              std::memcmp(pair.data, expected.data(), expected.size()) == 0);
        std::uint32_t decoded[8] = {0};
        size_t consumed = 0U;
        CHECK(uasset_actor_instance_guid_decode(swapped ? 1U : 0U, pair.data, pair.size, decoded,
                                            &consumed, nullptr) == UASSET_OK);
        CHECK(consumed == 32U && std::memcmp(decoded, words, sizeof(words)) == 0);

        BufferOwner single;
        CHECK(uasset_level_instance_actor_guid_encode(swapped ? 1U : 0U, words, &single.data,
                                                  &single.size, nullptr) == UASSET_OK);
        CHECK(single.data != nullptr && single.size == 16U &&
              std::memcmp(single.data, expected.data(), 16U) == 0);
        std::uint32_t decoded_single[4] = {0};
        consumed = 0U;
        CHECK(uasset_level_instance_actor_guid_decode(swapped ? 1U : 0U, single.data, single.size,
                                                  decoded_single, &consumed, nullptr) == UASSET_OK);
        CHECK(consumed == 16U && std::memcmp(decoded_single, words, 16U) == 0);
    }
    uint8_t* untouched = reinterpret_cast<uint8_t*>(&GFailures);
    size_t untouched_size = 9U;
    CHECK(uasset_actor_instance_guid_encode(0U, nullptr, &untouched, &untouched_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_level_instance_actor_guid_encode(2U, words, &untouched, &untouched_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 9U);
}

void test_data_layer_names_c_api() {
    for (const bool swapped : {false, true}) {
        const std::vector<uasset_name_ref> names{{4, 0}, {5, 2}};
        for (const std::uint8_t flag : {0U, 1U}) {
            BufferOwner bytes;
            CHECK(uasset_wp_data_layer_names_encode(swapped ? 1U : 0U, flag, names.data(), names.size(),
                                                &bytes.data, &bytes.size, nullptr) == UASSET_OK);
            std::vector<std::uint8_t> expected;
            append_bool32(expected, flag != 0U, swapped);
            append_i32(expected, 2, swapped);
            for (const uasset_name_ref& name : names) {
                append_name(expected, name.index, name.number, swapped);
            }
            CHECK(bytes.data != nullptr && bytes.size == expected.size() &&
                  std::memcmp(bytes.data, expected.data(), expected.size()) == 0);
            uasset_wp_data_layer_names* decoded = nullptr;
            size_t consumed = 0U;
            CHECK(uasset_wp_data_layer_names_decode(swapped ? 1U : 0U, bytes.data, bytes.size, &decoded,
                                                &consumed, nullptr) == UASSET_OK &&
                  decoded != nullptr && consumed == expected.size());
            if (decoded != nullptr) {
                uint8_t decoded_flag = 0xFFU;
                CHECK(uasset_wp_data_layer_names_flag(decoded, &decoded_flag, nullptr) == UASSET_OK &&
                      decoded_flag == flag);
                CHECK(uasset_wp_data_layer_names_count(decoded) == 2U);
                uasset_name_ref name{};
                CHECK(uasset_wp_data_layer_names_get(decoded, 1U, &name, nullptr) == UASSET_OK &&
                      name.index == 5 && name.number == 2);
                uasset_wp_data_layer_names_release(decoded);
            }
        }
    }
    uint8_t* untouched = reinterpret_cast<uint8_t*>(&GFailures);
    size_t untouched_size = 21U;
    const uasset_name_ref name{1, 0};
    CHECK(uasset_wp_data_layer_names_encode(0U, 2U, &name, 1U, &untouched, &untouched_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_wp_data_layer_names_encode(0U, 0U, nullptr, 1U, &untouched, &untouched_size,
                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_wp_data_layer_names_encode(2U, 0U, &name, 1U, &untouched, &untouched_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched == reinterpret_cast<uint8_t*>(&GFailures) && untouched_size == 21U);
}

} // namespace

int main() {
    test_world_tile_vectors();
    test_world_tile_gates_and_limits();
    test_world_tile_c_api();
    test_world_composition_tile_c_api();
    test_level_helpers_c_api();
    test_data_layer_names_c_api();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.world_serialization\n";
        return 0;
    }
    std::cerr << GFailures << " world serialization check(s) failed\n";
    return 1;
}

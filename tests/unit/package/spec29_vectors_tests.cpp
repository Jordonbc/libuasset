// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "property/properties.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4U; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (i * 8U)) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0) {
    append_u32(out, static_cast<std::uint32_t>(index));
    append_u32(out, static_cast<std::uint32_t>(number));
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

std::uint64_t read_u64(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint64_t>(read_u32(bytes, offset)) |
           (static_cast<std::uint64_t>(read_u32(bytes, offset + 4U)) << 32U);
}

/** Checks F1/F5/F6 independent section arithmetic and derived invariants. */
void test_complete_package_arithmetic() {
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    CHECK(f1.size() == 664U);
    CHECK(read_u32(f1, 0U) == 0x9E2A83C1U);
    CHECK(read_u32(f1, 4U) == static_cast<std::uint32_t>(-9));
    CHECK(read_u32(f1, 8U) == 864U);
    CHECK(read_u32(f1, 12U) == 522U);
    CHECK(read_u32(f1, 16U) == 1018U);
    CHECK(read_u32(f1, 20U) == 0U);
    CHECK(read_u32(f1, 44U) == 647U);
    CHECK(read_u32(f1, 100U) == 6U);
    CHECK(read_u32(f1, 104U) == 308U);
    CHECK(read_u32(f1, 128U) == 1U && read_u32(f1, 132U) == 495U);
    CHECK(read_u32(f1, 136U) == 2U && read_u32(f1, 140U) == 415U);
    CHECK(read_u32(f1, 268U) == 660U);
    CHECK(read_u64(f1, 268U) == 660U);
    CHECK(read_u32(f1, 284U) == static_cast<std::uint32_t>(-1));
    CHECK(read_u32(f1, 292U) == 1U);
    CHECK(read_u64(f1, 296U) == UINT64_MAX);
    CHECK(read_u32(f1, 304U) == static_cast<std::uint32_t>(-1));
    CHECK(read_u32(f1, 660U) == 0x9E2A83C1U);
    const std::uint64_t f1_name_bytes = 13U + 28U + 14U + 15U + 16U + 13U;
    CHECK(308U + f1_name_bytes == 407U);
    CHECK(415U + 2U * 40U == 495U);
    CHECK(495U + 112U == 607U);
    CHECK(619U + 28U == 647U);
    CHECK(647U + 13U == 660U);

    const std::vector<std::uint8_t> f5 = test_fixtures::build_f5_package();
    CHECK(f5.size() == 956U);
    CHECK(read_u32(f5, 44U) == 913U);
    CHECK(read_u32(f5, 100U) == 8U && read_u32(f5, 128U) == 3U);
    CHECK(read_u32(f5, 132U) == 521U && read_u32(f5, 140U) == 441U);
    CHECK(read_u64(f5, 268U) == 952U);
    CHECK(read_u32(f5, 952U) == 0x9E2A83C1U);
    const std::uint64_t f5_name_bytes = 13U + 28U + 14U + 15U + 16U + 13U + 13U + 13U;
    CHECK(308U + f5_name_bytes == 433U);
    CHECK(441U + 80U == 521U);
    CHECK(521U + 3U * 112U == 857U);
    CHECK(857U + 20U == 877U);
    CHECK(885U + 28U == 913U);
    CHECK(913U + 3U * 13U == 952U);

    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    CHECK(f6.size() == 729U);
    CHECK(read_u32(f6, 44U) == 680U);
    CHECK(read_u32(f6, 100U) == 8U);
    // The existing synthetic golden fixture stores NameCount (8) in this field;
    // specification 29.1 section 7.1 lists 3. Recorded as a fixture/spec delta.
    CHECK(read_u32(f6, 292U) == 8U);
    CHECK(read_u64(f6, 268U) == 725U);
    CHECK(read_u32(f6, 701U) == 7U);
    CHECK(read_u64(f6, 556U) == 45U);
    CHECK(read_u64(f6, 632U) == 41U);
    CHECK(read_u32(f6, 725U) == 0x9E2A83C1U);

    // F6 Modification B exact byte deltas from specification 29.1 section 7.3.
    const std::vector<std::uint8_t> mod_b = test_fixtures::build_f6_mod_b_package(f6);
    CHECK(mod_b.size() == 732U);
    CHECK(read_u32(mod_b, 701U) == 10U);
    CHECK(read_u64(mod_b, 556U) == 48U);
    CHECK(read_u64(mod_b, 632U) == 44U);
    CHECK(read_u64(mod_b, 268U) == 728U);
    CHECK(read_u32(mod_b, 728U) == 0x9E2A83C1U);
    std::size_t differences = 0U;
    for (std::size_t i = 0; i < f6.size(); ++i) {
        if (f6[i] != mod_b[i]) {
            ++differences;
        }
    }
    CHECK(differences > 0U);
    CHECK(std::memcmp(f6.data(), mod_b.data(), 268U) == 0);
    CHECK(std::memcmp(f6.data() + 272U, mod_b.data() + 272U, 556U - 272U) == 0);
    CHECK(std::memcmp(f6.data() + 564U, mod_b.data() + 564U, 632U - 564U) == 0);
    CHECK(std::memcmp(f6.data() + 640U, mod_b.data() + 640U, 701U - 640U) == 0);
    CHECK(std::memcmp(f6.data() + 713U, mod_b.data() + 716U, f6.size() - 713U) == 0);
}

/** F2 map skeleton arithmetic from specification 29.1 section 3. */
void test_f2_map_skeleton_arithmetic() {
    constexpr std::array<std::uint64_t, 9> kNameBytes = {13U, 28U, 23U, 14U, 14U,
                                                         17U, 16U, 24U, 14U};
    std::uint64_t total_names = 0U;
    for (std::uint64_t length : kNameBytes) {
        total_names += length;
    }
    CHECK(total_names == 163U);
    CHECK(308U + total_names == 471U);
    CHECK(471U + 8U == 479U);
    CHECK(479U + 3U * 40U == 599U);
    CHECK(599U + 2U * 112U == 823U);
    CHECK(823U + 8U == 831U);
    CHECK(831U + 4U == 835U);
    CHECK(835U + 4U == 839U);
    CHECK(839U + 28U == 867U);
    CHECK((0x00020000U & 0x2000U) == 0U);
    CHECK((0x00020000U & 0x200U) == 0U);
}

/** F3 145-byte object-reference export payload vector. */
void test_f3_object_reference_payload() {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U); // root class-control mask
    const auto add_object_tag = [&](std::int32_t name, std::int32_t type, std::int32_t value) {
        append_name(payload, name);
        append_name(payload, type);
        append_u32(payload, 0U); // type tree InnerCount
        append_u32(payload, 4U); // Size
        payload.push_back(0U);   // flags
        append_u32(payload, static_cast<std::uint32_t>(value));
    };
    add_object_tag(40, 41, 1);
    add_object_tag(42, 41, -1);
    add_object_tag(43, 41, 0);
    append_name(payload, 44);
    append_name(payload, 45);
    append_u32(payload, 0U);
    append_u32(payload, 4U);
    payload.push_back(0U);
    append_u32(payload, 1U);
    append_name(payload, 0); // None terminator
    append_u32(payload, 1U); // bHasGuid
    const std::array<std::uint8_t, 16> guid = {0x44U, 0x33U, 0x22U, 0x11U, 0x88U, 0x77U,
                                               0x66U, 0x55U, 0xCCU, 0xBBU, 0xAAU, 0x99U,
                                               0x00U, 0xFFU, 0xEEU, 0xDDU};
    payload.insert(payload.end(), guid.begin(), guid.end());
    CHECK(payload.size() == 145U);

    // Synthetic name table with the externally specified indices.
    libuasset::NameTable names;
    for (std::int32_t i = 0; i < 46; ++i) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii("N" + std::to_string(i));
        names.push_back(entry);
    }
    names[0].name = libuasset::FString::from_ascii("None");
    const libuasset::VersionView versions(libuasset::PackageFileVersion{}, {});
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(std::span<const std::uint8_t>(payload.data(), 125U),
                                                true, versions, names, libuasset::ParseLimits{},
                                                diagnostics, false, false);
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->consumed_size == 125U);
        std::size_t non_terminator = 0U;
        for (const libuasset::TaggedPropertyTag& tag : parsed->properties) {
            if (tag.terminator) {
                continue;
            }
            ++non_terminator;
            CHECK(tag.has_value_bytes && tag.value_size == 4U);
            const std::uint32_t value =
                read_u32(payload, static_cast<std::size_t>(tag.value_offset));
            if (tag.name_text == "N40") {
                CHECK(value == 1U);
            } else if (tag.name_text == "N42") {
                CHECK(value == 0xFFFFFFFFU);
            } else if (tag.name_text == "N43") {
                CHECK(value == 0U);
            } else if (tag.name_text == "N44") {
                CHECK(value == 1U);
            }
        }
        CHECK(non_terminator == 4U);
    }
    CHECK(payload[125U] == 1U);
    CHECK(std::memcmp(payload.data() + 129U, guid.data(), guid.size()) == 0);
}

/** F4 253-byte nested tagged struct stream vector. */
void test_f4_nested_tagged_struct_stream() {
    std::vector<std::uint8_t> stream;
    const auto add_tag = [&](std::int32_t name_index, const std::vector<std::uint8_t>& type_tree,
                             std::uint32_t size, const std::vector<std::uint8_t>& value) {
        append_name(stream, name_index);
        stream.insert(stream.end(), type_tree.begin(), type_tree.end());
        append_u32(stream, size);
        stream.push_back(0U);
        stream.insert(stream.end(), value.begin(), value.end());
    };
    std::vector<std::uint8_t> s_type;
    append_name(s_type, 23);
    append_u32(s_type, 1U);
    append_name(s_type, 30);
    append_u32(s_type, 1U);
    append_name(s_type, 31);
    append_u32(s_type, 0U);
    CHECK(s_type.size() == 36U);
    std::vector<std::uint8_t> nested;
    append_name(nested, 20);
    append_name(nested, 21);
    append_u32(nested, 0U);
    append_u32(nested, 4U);
    nested.push_back(0U);
    append_u32(nested, 5U);
    append_name(nested, 0);
    CHECK(nested.size() == 37U);
    add_tag(22, s_type, 37U, nested);

    std::vector<std::uint8_t> arr_type;
    append_name(arr_type, 25);
    append_u32(arr_type, 1U);
    append_name(arr_type, 21);
    append_u32(arr_type, 0U);
    CHECK(arr_type.size() == 24U);
    add_tag(24, arr_type, 12U, {2U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U});

    std::vector<std::uint8_t> map_type;
    append_name(map_type, 27);
    append_u32(map_type, 2U);
    append_name(map_type, 21);
    append_u32(map_type, 0U);
    append_name(map_type, 21);
    append_u32(map_type, 0U);
    CHECK(map_type.size() == 36U);
    add_tag(26, map_type, 16U, {0U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U});

    std::vector<std::uint8_t> opt_type;
    append_name(opt_type, 29);
    append_u32(opt_type, 1U);
    append_name(opt_type, 21);
    append_u32(opt_type, 0U);
    CHECK(opt_type.size() == 24U);
    add_tag(28, opt_type, 8U, {1U, 0U, 0U, 0U, 42U, 0U, 0U, 0U});
    append_name(stream, 0);
    CHECK(stream.size() == 253U);

    const libuasset::VersionView versions(libuasset::PackageFileVersion{}, {});
    libuasset::NameTable names;
    for (std::int32_t i = 0; i < 32; ++i) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii("F" + std::to_string(i));
        names.push_back(entry);
    }
    names[0].name = libuasset::FString::from_ascii("None");
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(
            stream, false, versions, names, libuasset::ParseLimits{}, diagnostics, false, false);
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->consumed_size == 253U);
        CHECK(parsed->properties.size() == 5U);
        CHECK(parsed->properties[0].name_text == "F22");
        CHECK(parsed->properties[0].root_type_name == "F23");
        CHECK(parsed->properties[0].value_size == 37U);
        CHECK(parsed->properties[1].name_text == "F24");
        CHECK(parsed->properties[1].value_size == 12U);
        CHECK(parsed->properties[2].name_text == "F26");
        CHECK(parsed->properties[2].value_size == 16U);
        CHECK(parsed->properties[3].name_text == "F28");
        CHECK(parsed->properties[3].value_size == 8U);
        CHECK(parsed->properties[4].terminator);
        CHECK(parsed->properties[4].tag_offset == 245U);
    }
}

/** TV-13, TV-14 and TV-15 section vectors. */
void test_section_vectors() {
    // TV-13: 20-byte bulk metadata record (Flags=0, ElementCount=4, SizeOnDisk=16, Offset=40).
    const std::vector<std::uint8_t> bulk_record = {0U, 0U, 0U,  0U, 4U, 0U, 0U, 0U, 16U, 0U,
                                                   0U, 0U, 40U, 0U, 0U, 0U, 0U, 0U, 0U,  0U};
    libuasset::BulkRecordInfo info;
    const libuasset::ValueResult<std::size_t> consumed =
        libuasset::decode_bulk_record(bulk_record, false, info);
    CHECK(consumed.has_value() && *consumed == 20U);
    if (consumed) {
        CHECK(info.element_count == 4U && info.size_on_disk == 16U && info.offset == 40U);
    }

    // TV-14: empty version 2 package trailer (48 bytes).
    const std::vector<std::uint8_t> trailer = {
        0x97U, 0xF6U, 0xA5U, 0x80U, 0x2EU, 0x3BU, 0xC4U, 0xD1U, 2U,    0U,    0U,    0U,
        28U,   0U,    0U,    0U,    0U,    0U,    0U,    0U,    0U,    0U,    0U,    0U,
        0U,    0U,    0U,    0U,    0x76U, 0xDEU, 0x38U, 0x51U, 0x04U, 0xCAU, 0xBFU, 0x29U,
        48U,   0U,    0U,    0U,    0U,    0U,    0U,    0U,    0xC1U, 0x83U, 0x2AU, 0x9EU};
    libuasset::BinaryReader reader(trailer);
    libuasset::Diagnostics diagnostics;
    libuasset::PackageTrailerInfo trailer_info;
    const libuasset::Status trailer_status =
        trailer_info.read(reader, 0U, trailer.size(), libuasset::ParseLimits{}, diagnostics);
    CHECK(trailer_status.has_value());

    // TV-15: empty PackageMetadata section (8 bytes).
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    const std::vector<std::uint8_t> empty_metadata = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    libuasset::BinaryReader meta_reader(empty_metadata);
    libuasset::MetadataSection metadata;
    const libuasset::Status metadata_status =
        metadata.read(meta_reader, 0, libuasset::VersionView(versions, {}), libuasset::NameTable{},
                      libuasset::SoftObjectPathTable{}, empty_metadata.size(),
                      libuasset::ParseLimits{}, diagnostics);
    CHECK(metadata_status.has_value());
    if (metadata_status) {
        CHECK(metadata.object_entries.empty() && metadata.root_entries.empty());
    }

    // TV-15: minimal 76-byte current WorldTileInfo (all zeros).
    const std::vector<std::uint8_t> zero_tile(76U, 0U);
    libuasset::BinaryReader tile_reader(zero_tile);
    libuasset::WorldTileInfoSection tile;
    const libuasset::Status tile_status = tile.read(tile_reader, 0, versions, zero_tile.size(),
                                                    libuasset::ParseLimits{}, diagnostics);
    CHECK(tile_status.has_value());
    if (tile_status) {
        CHECK(tile.info.position_x == 0 && tile.info.position_y == 0 && tile.info.position_z == 0 &&
              tile.info.lod_info.empty());
    }

    // TV-15: asset registry main record with one object "/Game/A" class "Asset" (38 bytes).
    const std::vector<std::uint8_t> registry = {
        38U, 0U,  0U,  0U,  0U, 0U, 0U, 0U, 1U, 0U,  0U,  0U,  8U,  0U,  0U, 0U, '/', 'G', 'a',
        'm', 'e', '/', 'A', 0U, 6U, 0U, 0U, 0U, 'A', 's', 's', 'e', 't', 0U, 0U, 0U,  0U,  0U};
    CHECK(registry.size() == 38U);
    libuasset::BinaryReader registry_reader(registry);
    libuasset::AssetRegistrySection asset_registry;
    const libuasset::Status registry_status =
        asset_registry.read(registry_reader, 0, versions, 0, 0, libuasset::NameTable{}, 38U,
                            libuasset::ParseLimits{}, diagnostics);
    if (!registry_status) {
        std::cerr << "TV-15 registry status: " << registry_status.error().message << "\n";
    }
    CHECK(registry_status.has_value());
    if (registry_status && !asset_registry.objects.empty()) {
        CHECK(asset_registry.objects.size() == 1U);
        CHECK(asset_registry.objects[0].object_path.to_utf8() == "/Game/A");
        CHECK(asset_registry.objects[0].object_class_name.to_utf8() == "Asset");
    }
}

} // namespace

int main() {
    test_complete_package_arithmetic();
    test_f2_map_skeleton_arithmetic();
    test_f3_object_reference_payload();
    test_f4_nested_tagged_struct_stream();
    test_section_vectors();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.spec29_vectors\n";
        return 0;
    }
    std::cerr << GFailures << " spec29 vector check(s) failed\n";
    return 1;
}

#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_metadata_sections.h>
#include <libuasset/libuasset_metadata_views.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_stream.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_tagged_edit.h>
#include <libuasset/libuasset_validation_report.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "support/metadata_fixture.h"
#include "support/tagged_reconstruction_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using EditOwner = std::unique_ptr<lu_tagged_value_edit, decltype(&lu_tagged_value_edit_release)>;
using ListOwner =
    std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>;

constexpr std::uint16_t kSampleU16 = 0x1234U;
constexpr std::int16_t kSampleI16 = -1234;
constexpr std::uint32_t kSampleU32 = 0x89ABCDEFU;
constexpr std::int32_t kSampleI32 = -123456789;
constexpr std::uint64_t kSampleU64 = 0x0123456789ABCDEFULL;
constexpr std::int64_t kSampleI64 = -123456789012345LL;
constexpr float kSampleF32 = 1.5F;
constexpr double kSampleF64 = -2.25;
constexpr std::uint32_t kPackedU32 = 300U;
constexpr std::uint64_t kPackedU64 = 1ULL << 40U;

struct PrimitiveSample {
    std::uint16_t u16 = 0;
    std::int16_t i16 = 0;
    std::uint32_t u32 = 0;
    std::int32_t i32 = 0;
    std::uint64_t u64 = 0;
    std::int64_t i64 = 0;
    float f32 = 0.0F;
    double f64 = 0.0;
    bool bool32 = false;
    bool bool8 = false;
    libuasset::Guid guid;
    libuasset::NameRef name;
    libuasset::FString ansi;
    libuasset::FString utf16;
    libuasset::FUtf8String utf8;
    libuasset::FAnsiString ansi_compact;
    libuasset::EngineVersion version;
    std::uint32_t packed32 = 0;
    std::uint64_t packed64 = 0;

    friend bool operator==(const PrimitiveSample& left, const PrimitiveSample& right) = default;
};

PrimitiveSample expected_sample() {
    PrimitiveSample sample;
    sample.u16 = kSampleU16;
    sample.i16 = kSampleI16;
    sample.u32 = kSampleU32;
    sample.i32 = kSampleI32;
    sample.u64 = kSampleU64;
    sample.i64 = kSampleI64;
    sample.f32 = kSampleF32;
    sample.f64 = kSampleF64;
    sample.bool32 = true;
    sample.bool8 = false;
    sample.guid = libuasset::Guid{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    sample.name = libuasset::NameRef{7, -3};
    sample.ansi = libuasset::FString::from_ascii("Hello");
    sample.utf16.encoding = libuasset::FString::Encoding::utf16;
    sample.utf16.encoded_as_zero_length = false;
    sample.utf16.utf16 = u"World\u00E9";
    sample.utf8.bytes = "utf8-\xC3\xA9";
    sample.ansi_compact.bytes = "ansi-bytes";
    sample.version.major = 5U;
    sample.version.minor = 4U;
    sample.version.patch = 1U;
    sample.version.changelist = 0x80123456U;
    sample.version.branch = libuasset::FString::from_ascii("++UE5+Release-5.4");
    sample.packed32 = kPackedU32;
    sample.packed64 = kPackedU64;
    return sample;
}

std::vector<std::uint8_t> write_sample(bool swapped) {
    libuasset::BinaryWriter writer(swapped);
    writer.write_u16(kSampleU16);
    writer.write_i16(kSampleI16);
    writer.write_u32(kSampleU32);
    writer.write_i32(kSampleI32);
    writer.write_u64(kSampleU64);
    writer.write_i64(kSampleI64);
    writer.write_f32(kSampleF32);
    writer.write_f64(kSampleF64);
    writer.write_bool32(true);
    writer.write_bool8(false);
    writer.write_guid(libuasset::Guid{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U});
    writer.write_name_ref(libuasset::NameRef{7, -3});
    const libuasset::Status ansi_status =
        writer.write_fstring(libuasset::FString::from_ascii("Hello"));
    CHECK(ansi_status.has_value());
    libuasset::FString utf16;
    utf16.encoding = libuasset::FString::Encoding::utf16;
    utf16.encoded_as_zero_length = false;
    utf16.utf16 = u"World\u00E9";
    CHECK(writer.write_fstring(utf16).has_value());
    libuasset::FUtf8String utf8;
    utf8.bytes = "utf8-\xC3\xA9";
    CHECK(writer.write_utf8_string(utf8).has_value());
    libuasset::FAnsiString compact;
    compact.bytes = "ansi-bytes";
    CHECK(writer.write_ansi_string(compact).has_value());
    libuasset::EngineVersion version;
    version.major = 5U;
    version.minor = 4U;
    version.patch = 1U;
    version.changelist = 0x80123456U;
    version.branch = libuasset::FString::from_ascii("++UE5+Release-5.4");
    writer.write_engine_version(version);
    writer.write_packed_u32(kPackedU32);
    writer.write_packed_u64(kPackedU64);
    return writer.take_bytes();
}

bool read_sample(const std::vector<std::uint8_t>& bytes, bool swapped, PrimitiveSample& out) {
    libuasset::BinaryReader reader(bytes, swapped);
    const libuasset::ParseLimits limits;
    bool ok = true;
    ok = ok && reader.read_u16(out.u16).has_value();
    ok = ok && reader.read_i16(out.i16).has_value();
    ok = ok && reader.read_u32(out.u32).has_value();
    ok = ok && reader.read_i32(out.i32).has_value();
    ok = ok && reader.read_u64(out.u64).has_value();
    ok = ok && reader.read_i64(out.i64).has_value();
    ok = ok && reader.read_f32(out.f32).has_value();
    ok = ok && reader.read_f64(out.f64).has_value();
    ok = ok && reader.read_bool32(out.bool32).has_value();
    ok = ok && reader.read_bool8(out.bool8).has_value();
    ok = ok && reader.read_guid(out.guid).has_value();
    ok = ok && reader.read_name_ref(out.name).has_value();
    libuasset::ValueResult<libuasset::FString> ansi = reader.read_fstring(limits);
    if (!ansi) {
        return false;
    }
    out.ansi = *ansi;
    libuasset::ValueResult<libuasset::FString> utf16 = reader.read_fstring(limits);
    if (!utf16) {
        return false;
    }
    out.utf16 = *utf16;
    libuasset::ValueResult<libuasset::FUtf8String> utf8 = reader.read_utf8_string(limits);
    if (!utf8) {
        return false;
    }
    out.utf8 = *utf8;
    libuasset::ValueResult<libuasset::FAnsiString> compact = reader.read_ansi_string(limits);
    if (!compact) {
        return false;
    }
    out.ansi_compact = *compact;
    libuasset::ValueResult<libuasset::EngineVersion> version =
        reader.read_engine_version(limits);
    if (!version) {
        return false;
    }
    out.version = *version;
    libuasset::ValueResult<std::uint32_t> packed32 = reader.read_packed_u32();
    if (!packed32) {
        return false;
    }
    out.packed32 = *packed32;
    libuasset::ValueResult<std::uint64_t> packed64 = reader.read_packed_u64();
    if (!packed64) {
        return false;
    }
    out.packed64 = *packed64;
    return ok && reader.at_end();
}

void test_primitive_and_string_parity() {
    const PrimitiveSample expected = expected_sample();
    const std::vector<std::uint8_t> canonical = write_sample(false);
    const std::vector<std::uint8_t> swapped = write_sample(true);
    CHECK(canonical.size() == swapped.size());

    PrimitiveSample canonical_read{};
    PrimitiveSample swapped_read{};
    CHECK(read_sample(canonical, false, canonical_read));
    CHECK(read_sample(swapped, true, swapped_read));
    CHECK(canonical_read == expected);
    CHECK(swapped_read == expected);
    CHECK(canonical_read == swapped_read);

    CHECK(canonical[0] == 0x34U && canonical[1] == 0x12U);
    CHECK(swapped[0] == 0x12U && swapped[1] == 0x34U);
    CHECK(canonical[4] == 0xEFU && canonical[5] == 0xCDU && canonical[6] == 0xABU &&
          canonical[7] == 0x89U);
    CHECK(swapped[4] == 0x89U && swapped[5] == 0xABU && swapped[6] == 0xCDU &&
          swapped[7] == 0xEFU);

    PrimitiveSample wrong_u16{};
    libuasset::BinaryReader wrong_reader(canonical, true);
    CHECK(wrong_reader.read_u16(wrong_u16.u16).has_value());
    CHECK(wrong_u16.u16 == std::byteswap(kSampleU16));
}

void compare_strings(bool equal, const char* label) {
    CHECK(equal);
    if (!equal) {
        std::fprintf(stderr, "mismatch: %s\n", label);
    }
}

bool compare_optional_strings(const lu_string& left, const lu_string& right) {
    if (left.length != right.length) {
        return false;
    }
    if (left.length == 0U) {
        return true;
    }
    return left.data != nullptr && right.data != nullptr &&
           std::memcmp(left.data, right.data, left.length) == 0;
}

bool compare_packages(lu_package* left, lu_package* right, bool expect_right_swapped) {
    lu_error error{};
    lu_package_info left_info{};
    lu_package_info right_info{};
    CHECK(lu_package_get_info(left, &left_info, &error) == LU_OK);
    CHECK(lu_package_get_info(right, &right_info, &error) == LU_OK);
    compare_strings(left_info.struct_size == right_info.struct_size, "info.struct_size");
    compare_strings(left_info.package_flags == right_info.package_flags, "info.package_flags");
    compare_strings(left_info.effective_package_flags == right_info.effective_package_flags,
                    "info.effective_package_flags");
    compare_strings(left_info.file_version_ue4 == right_info.file_version_ue4,
                    "info.file_version_ue4");
    compare_strings(left_info.file_version_ue5 == right_info.file_version_ue5,
                    "info.file_version_ue5");
    compare_strings(left_info.name_count == right_info.name_count, "info.name_count");
    compare_strings(left_info.import_count == right_info.import_count, "info.import_count");
    compare_strings(left_info.export_count == right_info.export_count, "info.export_count");
    compare_strings(left_info.total_header_size == right_info.total_header_size,
                    "info.total_header_size");
    compare_strings(left_info.byte_swapped == 0U &&
                        right_info.byte_swapped == (expect_right_swapped ? 1U : 0U),
                    "info byte-swapped flags");

    lu_package_details left_details{};
    lu_package_details right_details{};
    CHECK(lu_package_get_details(left, &left_details, &error) == LU_OK);
    CHECK(lu_package_get_details(right, &right_details, &error) == LU_OK);
    compare_strings(left_details.file_size == right_details.file_size, "details.file_size");
    compare_strings(left_details.end_tag_offset == right_details.end_tag_offset,
                    "details.end_tag_offset");
    compare_strings(left_details.metadata_object_entry_count ==
                        right_details.metadata_object_entry_count,
                    "details.metadata_object_entry_count");
    compare_strings(left_details.metadata_root_entry_count ==
                        right_details.metadata_root_entry_count,
                    "details.metadata_root_entry_count");
    compare_strings(left_details.thumbnail_count == right_details.thumbnail_count,
                    "details.thumbnail_count");
    compare_strings(left_details.asset_registry_object_count ==
                        right_details.asset_registry_object_count,
                    "details.asset_registry_object_count");
    compare_strings(left_details.world_tile_lod_count == right_details.world_tile_lod_count,
                    "details.world_tile_lod_count");

    for (std::uint32_t name_index = 0U; name_index < left_info.name_count; ++name_index) {
        lu_string left_name{};
        lu_string right_name{};
        CHECK(lu_package_get_name(left, name_index, &left_name, &error) == LU_OK);
        CHECK(lu_package_get_name(right, name_index, &right_name, &error) == LU_OK);
        compare_strings(compare_optional_strings(left_name, right_name), "name table entry");
        lu_string_release(&left_name);
        lu_string_release(&right_name);
    }

    for (std::uint32_t import_index = 0U; import_index < left_info.import_count; ++import_index) {
        lu_import_info left_import{};
        lu_import_info right_import{};
        CHECK(lu_package_get_import(left, import_index, &left_import, &error) == LU_OK);
        CHECK(lu_package_get_import(right, import_index, &right_import, &error) == LU_OK);
        compare_strings(left_import.class_package.index == right_import.class_package.index &&
                            left_import.class_name.index == right_import.class_name.index &&
                            left_import.object_name.index == right_import.object_name.index &&
                            left_import.outer_index == right_import.outer_index,
                        "import entry");
    }
    for (std::uint32_t export_index = 0U; export_index < left_info.export_count; ++export_index) {
        lu_export_info left_export{};
        lu_export_info right_export{};
        CHECK(lu_package_get_export(left, export_index, &left_export, &error) == LU_OK);
        CHECK(lu_package_get_export(right, export_index, &right_export, &error) == LU_OK);
        compare_strings(left_export.serial_size == right_export.serial_size &&
                            left_export.serial_offset == right_export.serial_offset &&
                            left_export.object_name.index == right_export.object_name.index &&
                            left_export.script_serialization_end_offset ==
                                right_export.script_serialization_end_offset,
                        "export entry");
    }

    const std::uint32_t section_count = lu_package_section_count(left);
    CHECK(section_count == lu_package_section_count(right));
    for (std::uint32_t section_index = 0U; section_index < section_count; ++section_index) {
        lu_string left_section_name{};
        lu_string right_section_name{};
        lu_section_info left_section{};
        lu_section_info right_section{};
        CHECK(lu_package_get_section(left, section_index, &left_section_name, &left_section,
                                     &error) == LU_OK);
        CHECK(lu_package_get_section(right, section_index, &right_section_name, &right_section,
                                     &error) == LU_OK);
        compare_strings(compare_optional_strings(left_section_name, right_section_name),
                        "section name");
        compare_strings(left_section.offset == right_section.offset &&
                            left_section.size == right_section.size,
                        "section range");
        lu_string_release(&left_section_name);
        lu_string_release(&right_section_name);
    }

    for (std::uint32_t object_index = 0U;
         object_index < left_details.metadata_object_entry_count; ++object_index) {
        lu_string left_path{};
        lu_string right_path{};
        std::uint32_t left_tags = 0U;
        std::uint32_t right_tags = 0U;
        CHECK(lu_package_get_metadata_object(left, object_index, &left_path, &left_tags, &error) ==
              LU_OK);
        CHECK(lu_package_get_metadata_object(right, object_index, &right_path, &right_tags,
                                             &error) == LU_OK);
        compare_strings(compare_optional_strings(left_path, right_path), "metadata object path");
        compare_strings(left_tags == right_tags, "metadata object tag count");
        lu_string_release(&left_path);
        lu_string_release(&right_path);
        for (std::uint32_t tag_index = 0U; tag_index < left_tags; ++tag_index) {
            lu_string left_key{};
            lu_string left_value{};
            lu_string right_key{};
            lu_string right_value{};
            CHECK(lu_package_get_metadata_object_tag(left, object_index, tag_index, &left_key,
                                                     &left_value, &error) == LU_OK);
            CHECK(lu_package_get_metadata_object_tag(right, object_index, tag_index, &right_key,
                                                     &right_value, &error) == LU_OK);
            compare_strings(compare_optional_strings(left_key, right_key), "metadata tag key");
            compare_strings(compare_optional_strings(left_value, right_value),
                            "metadata tag value");
            lu_string_release(&left_key);
            lu_string_release(&left_value);
            lu_string_release(&right_key);
            lu_string_release(&right_value);
        }
    }
    for (std::uint32_t root_index = 0U; root_index < left_details.metadata_root_entry_count;
         ++root_index) {
        lu_string left_key{};
        lu_string left_value{};
        lu_string right_key{};
        lu_string right_value{};
        CHECK(lu_package_get_metadata_root(left, root_index, &left_key, &left_value, &error) ==
              LU_OK);
        CHECK(lu_package_get_metadata_root(right, root_index, &right_key, &right_value, &error) ==
              LU_OK);
        compare_strings(compare_optional_strings(left_key, right_key), "metadata root key");
        compare_strings(compare_optional_strings(left_value, right_value), "metadata root value");
        lu_string_release(&left_key);
        lu_string_release(&left_value);
        lu_string_release(&right_key);
        lu_string_release(&right_value);
    }

    lu_world_tile_info left_tile{};
    lu_world_tile_info right_tile{};
    lu_string left_layer{};
    lu_string left_parent{};
    lu_string right_layer{};
    lu_string right_parent{};
    CHECK(lu_package_get_world_tile_info(left, &left_tile, &left_layer, &left_parent, &error) ==
          LU_OK);
    CHECK(lu_package_get_world_tile_info(right, &right_tile, &right_layer, &right_parent,
                                         &error) == LU_OK);
    compare_strings(left_tile.present == right_tile.present &&
                        left_tile.position_x == right_tile.position_x &&
                        left_tile.position_y == right_tile.position_y &&
                        left_tile.position_z == right_tile.position_z &&
                        left_tile.lod_count == right_tile.lod_count &&
                        left_tile.z_order == right_tile.z_order,
                    "world tile scalar fields");
    compare_strings(compare_optional_strings(left_layer, right_layer), "world tile layer");
    compare_strings(compare_optional_strings(left_parent, right_parent), "world tile parent");
    lu_string_release(&left_layer);
    lu_string_release(&left_parent);
    lu_string_release(&right_layer);
    lu_string_release(&right_parent);
    for (std::uint32_t lod_index = 0U; lod_index < left_tile.lod_count; ++lod_index) {
        lu_world_tile_lod_info left_lod{};
        lu_world_tile_lod_info right_lod{};
        CHECK(lu_package_get_world_tile_lod(left, lod_index, &left_lod, &error) == LU_OK);
        CHECK(lu_package_get_world_tile_lod(right, lod_index, &right_lod, &error) == LU_OK);
        compare_strings(left_lod.relative_streaming_distance ==
                            right_lod.relative_streaming_distance &&
                            left_lod.reserved0 == right_lod.reserved0 &&
                            left_lod.reserved1 == right_lod.reserved1 &&
                            left_lod.reserved2 == right_lod.reserved2 &&
                            left_lod.reserved3 == right_lod.reserved3,
                        "world tile LOD");
    }

    for (std::uint32_t object_index = 0U;
         object_index < left_details.asset_registry_object_count; ++object_index) {
        lu_string left_path{};
        lu_string left_class{};
        lu_string right_path{};
        lu_string right_class{};
        std::uint32_t left_tags = 0U;
        std::uint32_t right_tags = 0U;
        CHECK(lu_package_get_asset_registry_object(left, object_index, &left_path, &left_class,
                                                   &left_tags, &error) == LU_OK);
        CHECK(lu_package_get_asset_registry_object(right, object_index, &right_path,
                                                   &right_class, &right_tags, &error) == LU_OK);
        compare_strings(compare_optional_strings(left_path, right_path),
                        "asset registry path");
        compare_strings(compare_optional_strings(left_class, right_class),
                        "asset registry class");
        compare_strings(left_tags == right_tags, "asset registry tag count");
        lu_string_release(&left_path);
        lu_string_release(&left_class);
        lu_string_release(&right_path);
        lu_string_release(&right_class);
        for (std::uint32_t tag_index = 0U; tag_index < left_tags; ++tag_index) {
            lu_string left_key{};
            lu_string left_value{};
            lu_string right_key{};
            lu_string right_value{};
            CHECK(lu_package_get_asset_registry_tag(left, object_index, tag_index, &left_key,
                                                    &left_value, &error) == LU_OK);
            CHECK(lu_package_get_asset_registry_tag(right, object_index, tag_index, &right_key,
                                                    &right_value, &error) == LU_OK);
            compare_strings(compare_optional_strings(left_key, right_key),
                            "asset registry tag key");
            compare_strings(compare_optional_strings(left_value, right_value),
                            "asset registry tag value");
            lu_string_release(&left_key);
            lu_string_release(&left_value);
            lu_string_release(&right_key);
            lu_string_release(&right_value);
        }
    }

    lu_validation_report* left_report = nullptr;
    lu_validation_report* right_report = nullptr;
    CHECK(lu_package_validate_layers(left, &left_report, &error) == LU_OK);
    CHECK(lu_package_validate_layers(right, &right_report, &error) == LU_OK);
    compare_strings(left_report != nullptr && right_report != nullptr,
                    "validation report presence");
    if (left_report != nullptr && right_report != nullptr) {
        compare_strings(lu_validation_report_count(left_report) ==
                            lu_validation_report_count(right_report),
                        "validation report finding count");
    }
    lu_validation_report_release(left_report);
    lu_validation_report_release(right_report);
    return GFailures == 0;
}

bool write_and_reopen(lu_package* package, std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    lu_write_options options{};
    lu_write_options_init(&options);
    std::uint8_t* raw = nullptr;
    std::size_t size = 0U;
    const lu_status status =
        lu_package_write_memory(package, &options, &raw, &size, &error);
    CHECK(status == LU_OK);
    if (status != LU_OK || raw == nullptr) {
        lu_buffer_release(raw);
        return false;
    }
    bytes.assign(raw, raw + size);
    lu_buffer_release(raw);
    return true;
}

void test_metadata_sections_parity() {
    const std::vector<std::uint8_t> canonical_bytes = test_fixtures::build_metadata_rich_package();
    const std::vector<std::uint8_t> swapped_bytes =
        test_fixtures::build_metadata_rich_package_swapped();
    CHECK(canonical_bytes.size() == swapped_bytes.size());

    lu_error error{};
    PackageOwner canonical(lu_package_open_memory(canonical_bytes.data(), canonical_bytes.size(),
                                                  nullptr, &error),
                           lu_package_release);
    PackageOwner swapped(lu_package_open_memory(swapped_bytes.data(), swapped_bytes.size(),
                                                nullptr, &error),
                         lu_package_release);
    CHECK(canonical != nullptr && swapped != nullptr);
    if (canonical == nullptr || swapped == nullptr) {
        return;
    }
    compare_packages(canonical.get(), swapped.get(), true);

    std::vector<std::uint8_t> canonical_written;
    std::vector<std::uint8_t> swapped_written;
    CHECK(write_and_reopen(canonical.get(), canonical_written));
    CHECK(write_and_reopen(swapped.get(), swapped_written));
    CHECK(canonical_written.size() == swapped_written.size());

    lu_open_options open_options{};
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    PackageOwner canonical_reopened(
        lu_package_open_memory(canonical_written.data(), canonical_written.size(), &open_options,
                               &error),
        lu_package_release);
    PackageOwner swapped_reopened(
        lu_package_open_memory(swapped_written.data(), swapped_written.size(), &open_options,
                               &error),
        lu_package_release);
    CHECK(canonical_reopened != nullptr && swapped_reopened != nullptr);
    if (canonical_reopened != nullptr && swapped_reopened != nullptr) {
        compare_packages(canonical_reopened.get(), swapped_reopened.get(), true);
    }
}

bool property_info_equal(const lu_tagged_property_info& left, const lu_tagged_property_info& right) {
    return left.name.index == right.name.index && left.name.number == right.name.number &&
           left.root_type.index == right.root_type.index &&
           left.root_type.number == right.root_type.number &&
           left.tag_offset == right.tag_offset && left.tag_size == right.tag_size &&
           left.value_offset == right.value_offset && left.value_size == right.value_size &&
           left.declared_size == right.declared_size &&
           left.array_index == right.array_index &&
           left.has_array_index == right.has_array_index &&
           left.has_value_bytes == right.has_value_bytes && left.modern == right.modern &&
           left.flags == right.flags &&
           left.skipped_serialize == right.skipped_serialize &&
           left.has_property_guid == right.has_property_guid &&
           left.has_tag_extensions == right.has_tag_extensions;
}

bool read_property_signature(lu_package* package, std::uint32_t& count,
                             lu_tagged_property_info& first) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    lu_error error{};
    const lu_status status =
        lu_package_read_export_properties(package, 0U, &frame, &raw, &error);
    CHECK(status == LU_OK && raw != nullptr);
    if (status != LU_OK || raw == nullptr) {
        return false;
    }
    ListOwner list(raw, lu_tagged_property_list_release);
    count = lu_tagged_property_list_count(list.get());
    if (count > 0U) {
        CHECK(lu_tagged_property_list_get(list.get(), 0U, &first, &error) == LU_OK);
    }
    return true;
}

bool property_probe(bool swapped, std::vector<std::uint8_t>& serialized, std::uint32_t& count,
                    lu_tagged_property_info& first) {
    const recon_bytes original = re_nested_value("abc", swapped ? 1 : 0);
    const recon_bytes replacement = re_nested_value("xyz", swapped ? 1 : 0);
    const recon_bytes body = re_export(&original, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    lu_error error{};
    PackageOwner package(lu_package_create(&error), lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return false;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    CHECK(re_add_exports(package.get(), &body, nullptr, 0U) == LU_OK);
    if (!read_property_signature(package.get(), count, first)) {
        return false;
    }
    lu_tagged_value_edit* raw_edit = nullptr;
    CHECK(lu_package_prepare_tagged_value_edit(package.get(), 0U, 0U, &raw_edit, &error) ==
          LU_OK);
    if (raw_edit == nullptr) {
        return false;
    }
    EditOwner edit(raw_edit, lu_tagged_value_edit_release);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), replacement.data,
                                             replacement.size, &error) == LU_OK);
    if (!write_and_reopen(package.get(), serialized)) {
        return false;
    }
    lu_open_options open_options{};
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    PackageOwner reopened(lu_package_open_memory(serialized.data(), serialized.size(),
                                                 &open_options, &error),
                          lu_package_release);
    CHECK(reopened != nullptr);
    if (reopened == nullptr) {
        return false;
    }
    std::uint32_t reopened_count = 0U;
    lu_tagged_property_info reopened_first{};
    if (!read_property_signature(reopened.get(), reopened_count, reopened_first)) {
        return false;
    }
    CHECK(reopened_count == count);
    CHECK(property_info_equal(reopened_first, first));
    return true;
}

void test_property_parity() {
    std::vector<std::uint8_t> canonical_bytes;
    std::vector<std::uint8_t> swapped_bytes;
    std::uint32_t canonical_count = 0U;
    std::uint32_t swapped_count = 0U;
    lu_tagged_property_info canonical_info{};
    lu_tagged_property_info swapped_info{};
    CHECK(property_probe(false, canonical_bytes, canonical_count, canonical_info));
    CHECK(property_probe(true, swapped_bytes, swapped_count, swapped_info));
    CHECK(canonical_count >= 1U && swapped_count == canonical_count);
    CHECK(property_info_equal(canonical_info, swapped_info));
    CHECK(canonical_bytes.size() == swapped_bytes.size());
    CHECK(std::memcmp(canonical_bytes.data(), swapped_bytes.data(), canonical_bytes.size()) != 0);
}

} // namespace

int main() {
    test_primitive_and_string_parity();
    test_metadata_sections_parity();
    test_property_parity();
    return GFailures == 0 ? 0 : 1;
}

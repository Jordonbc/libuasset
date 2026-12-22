#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "binary_types.h"
#include "error.h"
#include "package.h"
#include "package_summary.h"
#include "package_writer.h"
#include "support/golden_packages.h"
#include "versioning.h"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)
#define CHECK_FAIL(result, category)                                                                 \
    do {                                                                                             \
        CHECK(!(result).has_value());                                                                \
        if (!(result)) {                                                                             \
            CHECK((result).error().category == (category));                                          \
        }                                                                                            \
    } while (false)

libuasset::ValueResult<libuasset::PackageSummary> parse_summary(
    const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0);
}

void append_fstring_ascii(std::vector<std::uint8_t>& out, const std::string& text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0);
}

void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}

void append_engine_version(std::vector<std::uint8_t>& out,
                           const libuasset::EngineVersion& version) {
    append_u16(out, version.major);
    append_u16(out, version.minor);
    append_u16(out, version.patch);
    append_u32(out, version.changelist);
    append_fstring_ascii(out, version.branch.to_utf8());
}

std::uint32_t read_u32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4U > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

std::int32_t read_i32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::int32_t>(read_u32_le(bytes, offset));
}

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > bytes.size()) {
        return;
    }
    for (std::size_t index = 0; index < 4U; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void swap_u16_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 2U <= bytes.size()) {
        std::swap(bytes[offset], bytes[offset + 1U]);
    }
}

void swap_u32_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4U <= bytes.size()) {
        for (std::size_t index = 0; index < 2U; ++index) {
            std::swap(bytes[offset + index], bytes[offset + 3U - index]);
        }
    }
}

void swap_u64_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 8U <= bytes.size()) {
        for (std::size_t index = 0; index < 4U; ++index) {
            std::swap(bytes[offset + index], bytes[offset + 7U - index]);
        }
    }
}

struct CustomVersionSpec {
    libuasset::Guid key;
    std::int32_t version = 0;
    std::string friendly_name;
};

struct SummarySpec {
    std::int32_t raw_legacy = -9, legacy = -9, ue3 = 864, ue4 = 522, ue5 = 1018, licensee = 0;
    std::uint32_t flags = 0;
    std::int32_t total_header_size = 0;
    std::array<std::uint8_t, 20> saved_hash{};
    std::string package_name, localization_id;
    std::vector<CustomVersionSpec> custom_versions;
    std::int32_t name_count = 0, name_offset = 0, soft_path_count = 0, soft_path_offset = 0;
    std::int32_t gatherable_count = 0, gatherable_offset = 0;
    std::int32_t export_count = 0, export_offset = 0, import_count = 0, import_offset = 0;
    std::int32_t cell_export_count = 0, cell_export_offset = 0, cell_import_count = 0;
    std::int32_t cell_import_offset = 0, metadata_offset = 0, depends_offset = 0;
    std::int32_t soft_ref_count = 0, soft_ref_offset = 0, searchable_offset = 0;
    std::int32_t thumbnail_offset = 0, ith_count = 0, ith_offset = 0;
    libuasset::Guid legacy_guid, persistent_guid;
    std::vector<std::pair<std::int32_t, std::int32_t>> generations;
    libuasset::EngineVersion saved_by, compatible;
    std::int32_t engine_changelist = 0, num_texture_allocations = 0;
    std::uint32_t compression_flags = 0, package_source = 0;
    std::int32_t asset_registry_offset = 0, world_tile_offset = 0;
    std::int64_t bulk_data_start = 0, payload_toc_offset = -1;
    std::int32_t preload_count = -1, preload_offset = 0, names_referenced = 0;
    std::int32_t data_resource_offset = -1;
};

std::vector<std::uint8_t> build_summary(const SummarySpec& spec) {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, spec.raw_legacy);
    if (spec.legacy != -4) { append_i32(out, spec.ue3); }
    append_i32(out, spec.ue4);
    if (spec.legacy <= -8) { append_i32(out, spec.ue5); }
    append_i32(out, spec.licensee);
    const std::int32_t effective_ue5 = spec.legacy <= -8 ? spec.ue5 : 0;
    const bool saved_hash_gate = effective_ue5 >= libuasset::ue5_version::kPackageSavedHash;
    if (saved_hash_gate) {
        out.insert(out.end(), spec.saved_hash.begin(), spec.saved_hash.end());
        append_i32(out, spec.total_header_size);
    }
    if (spec.legacy != -1) {
        append_i32(out, static_cast<std::int32_t>(spec.custom_versions.size()));
        for (const CustomVersionSpec& entry : spec.custom_versions) {
            if (spec.legacy == -2) {
                append_u32(out, entry.key.d);
                append_i32(out, entry.version);
            } else {
                append_guid(out, entry.key);
                append_i32(out, entry.version);
                if (spec.legacy > -6) { append_fstring_ascii(out, entry.friendly_name); }
            }
        }
    }
    if (!saved_hash_gate) { append_i32(out, spec.total_header_size); }
    append_fstring_ascii(out, spec.package_name);
    append_u32(out, spec.flags);
    append_i32(out, spec.name_count);
    append_i32(out, spec.name_offset);
    if (effective_ue5 >= libuasset::ue5_version::kAddSoftObjectPathList) {
        append_i32(out, spec.soft_path_count); append_i32(out, spec.soft_path_offset);
    }
    const bool filtered = (spec.flags & libuasset::package_flags::kFilterEditorOnly) != 0U;
    if (!filtered && spec.ue4 >= libuasset::ue4_version::kLocalizationId) {
        append_fstring_ascii(out, spec.localization_id);
    }
    if (spec.ue4 >= libuasset::ue4_version::kSerializeTextInPackages) {
        append_i32(out, spec.gatherable_count); append_i32(out, spec.gatherable_offset);
    }
    append_i32(out, spec.export_count);
    append_i32(out, spec.export_offset);
    append_i32(out, spec.import_count);
    append_i32(out, spec.import_offset);
    if (effective_ue5 >= libuasset::ue5_version::kVerseCells) {
        append_i32(out, spec.cell_export_count); append_i32(out, spec.cell_export_offset);
        append_i32(out, spec.cell_import_count); append_i32(out, spec.cell_import_offset);
    }
    if (effective_ue5 >= libuasset::ue5_version::kMetadataSerializationOffset) {
        append_i32(out, spec.metadata_offset);
    }
    append_i32(out, spec.depends_offset);
    if (spec.ue4 >= libuasset::ue4_version::kSoftPackageReferences) {
        append_i32(out, spec.soft_ref_count); append_i32(out, spec.soft_ref_offset);
    }
    if (spec.ue4 >= libuasset::ue4_version::kSearchableNames) {
        append_i32(out, spec.searchable_offset);
    }
    append_i32(out, spec.thumbnail_offset);
    if (effective_ue5 >= libuasset::ue5_version::kImportTypeHierarchies) {
        append_i32(out, spec.ith_count); append_i32(out, spec.ith_offset);
    }
    if (!saved_hash_gate) { append_guid(out, spec.legacy_guid); }
    if (!filtered && spec.ue4 >= libuasset::ue4_version::kPackageOwner) {
        append_guid(out, spec.persistent_guid);
        if (spec.ue4 < libuasset::ue4_version::kNonOuterPackageImport) {
            append_zeros(out, 16U);
        }
    }
    append_i32(out, static_cast<std::int32_t>(spec.generations.size()));
    for (const std::pair<std::int32_t, std::int32_t>& generation : spec.generations) {
        append_i32(out, generation.first); append_i32(out, generation.second);
    }
    if (spec.ue4 >= libuasset::ue4_version::kEngineVersionObject) {
        append_engine_version(out, spec.saved_by);
        if (spec.ue4 >= libuasset::ue4_version::kCompatibleEngineVersion) {
            append_engine_version(out, spec.compatible);
        }
    } else {
        append_i32(out, spec.engine_changelist);
    }
    append_u32(out, spec.compression_flags);
    append_i32(out, 0);
    append_u32(out, spec.package_source);
    append_i32(out, 0);
    if (spec.legacy > -7) { append_i32(out, spec.num_texture_allocations); }
    append_i32(out, spec.asset_registry_offset);
    append_u64(out, static_cast<std::uint64_t>(spec.bulk_data_start));
    if (spec.ue4 >= libuasset::ue4_version::kWorldLevelInfo) {
        append_i32(out, spec.world_tile_offset);
    }
    if (spec.ue4 >= libuasset::ue4_version::kChunkIdsArray) {
        append_i32(out, 0);
    } else if (spec.ue4 >= libuasset::ue4_version::kAddedChunkId) {
        append_i32(out, -1);
    }
    if (spec.ue4 >= libuasset::ue4_version::kPreloadDependencies) {
        append_i32(out, spec.preload_count); append_i32(out, spec.preload_offset);
    }
    if (effective_ue5 >= libuasset::ue5_version::kNamesReferencedFromExportData) {
        append_i32(out, spec.names_referenced);
    }
    if (effective_ue5 >= libuasset::ue5_version::kPayloadToc) {
        append_u64(out, static_cast<std::uint64_t>(spec.payload_toc_offset));
    }
    if (effective_ue5 >= libuasset::ue5_version::kDataResources) {
        append_i32(out, spec.data_resource_offset);
    }
    return out;
}

std::vector<std::uint8_t> convert_f1_to_swapped(const std::vector<std::uint8_t>& input) {
    CHECK(input.size() == test_fixtures::kF1Size);
    std::vector<std::uint8_t> out = input;
    const std::size_t u32_offsets[] = {0, 4, 8, 12, 16, 20, 44, 48, 92, 248, 252, 256, 260,
                                       264, 276, 280, 284, 288, 292, 304};
    for (std::size_t offset : u32_offsets) {
        swap_u32_at(out, offset);
    }
    for (std::size_t entry = 0; entry < 2U; ++entry) {
        const std::size_t base = 52U + entry * 20U;
        for (std::size_t word = 0; word < 5U; ++word) {
            swap_u32_at(out, base + word * 4U);
        }
    }
    for (std::size_t offset = 96U; offset < 220U; offset += 4U) {
        swap_u32_at(out, offset);
    }
    const std::size_t engine_offsets[] = {220, 222, 224, 226, 230, 234, 236, 238, 242, 246};
    for (std::size_t index = 0; index < 10U; ++index) {
        if (index % 5U == 0U || index % 5U == 1U || index % 5U == 2U) {
            swap_u16_at(out, engine_offsets[index]);
        } else {
            swap_u32_at(out, engine_offsets[index]);
        }
    }
    swap_u64_at(out, 268U);
    swap_u64_at(out, 296U);
    std::size_t position = 308U;
    for (std::size_t entry = 0; entry < 6U; ++entry) {
        const std::int32_t length = read_i32_le(input, position);
        swap_u32_at(out, position);
        const std::size_t hashes = position + 4U + static_cast<std::size_t>(length);
        swap_u16_at(out, hashes); swap_u16_at(out, hashes + 2U);
        position = hashes + 4U;
    }
    CHECK(position == 407U);
    for (std::size_t offset = 407U; offset < 415U; offset += 4U) { swap_u32_at(out, offset); }
    for (std::size_t entry = 0; entry < 2U; ++entry) {
        for (std::size_t offset = 0; offset < 40U; offset += 4U) {
            swap_u32_at(out, 415U + entry * 40U + offset);
        }
        const std::size_t base = 495U + entry * 112U;
        for (std::size_t offset = 0; offset < 28U; offset += 4U) {
            swap_u32_at(out, base + offset);
        }
        swap_u64_at(out, base + 28U); swap_u64_at(out, base + 36U);
        for (std::size_t offset = 44U; offset < 96U; offset += 4U) {
            swap_u32_at(out, base + offset);
        }
        swap_u64_at(out, base + 96U); swap_u64_at(out, base + 104U);
    }
    swap_u32_at(out, 607U); swap_u32_at(out, 611U); swap_u32_at(out, 615U);
    swap_u64_at(out, 619U);
    for (std::size_t offset = 627U; offset < 647U; offset += 4U) { swap_u32_at(out, offset); }
    swap_u32_at(out, 648U); swap_u32_at(out, 652U);
    swap_u32_at(out, 656U); swap_u32_at(out, 660U);
    return out;
}

void test_swapped_package() {
    const std::vector<std::uint8_t> little = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> swapped = convert_f1_to_swapped(little);
    CHECK(swapped.size() == little.size());
    CHECK(read_u32_le(swapped, 0U) == libuasset::kPackageFileTagSwapped);
    CHECK(read_u32_le(swapped, test_fixtures::kF1EndTagOffset) == libuasset::kPackageFileTagSwapped);
    libuasset::ValueResult<libuasset::PackageSummary> left = parse_summary(little);
    libuasset::ValueResult<libuasset::PackageSummary> right = parse_summary(swapped);
    CHECK(left.has_value() && right.has_value());
    if (left && right) {
        CHECK(!left->byte_swapped && right->byte_swapped);
        CHECK(right->tag == libuasset::kPackageFileTag);
        CHECK(right->raw_legacy_file_version == left->raw_legacy_file_version);
        CHECK(right->versions.legacy_file_version == left->versions.legacy_file_version);
        CHECK(right->versions.ue4 == left->versions.ue4 && right->versions.ue5 == left->versions.ue5);
        CHECK(right->saved_hash == left->saved_hash && right->package_flags == left->package_flags);
        CHECK(right->total_header_size == left->total_header_size);
        CHECK(right->custom_versions.size() == left->custom_versions.size());
        CHECK(right->name_count == left->name_count && right->name_offset == left->name_offset);
        CHECK(right->export_count == left->export_count && right->export_offset == left->export_offset);
        CHECK(right->import_count == left->import_count && right->import_offset == left->import_offset);
        CHECK(right->asset_registry_data_offset == left->asset_registry_data_offset);
        CHECK(right->bulk_data_start_offset == left->bulk_data_start_offset);
        CHECK(right->generations == left->generations);
        CHECK(right->saved_by_engine_version == left->saved_by_engine_version);
        CHECK(right->compatible_with_engine_version == left->compatible_with_engine_version);
        CHECK(right->summary_end_offset == left->summary_end_offset);
        libuasset::BinaryWriter summary_writer(true);
        CHECK(libuasset::write_package_summary(summary_writer, *right).has_value());
        CHECK(summary_writer.size() == test_fixtures::kF1SummarySize);
        if (summary_writer.size() == test_fixtures::kF1SummarySize) {
            CHECK(std::equal(summary_writer.bytes().begin(), summary_writer.bytes().end(),
                             swapped.begin()));
        }
    }

    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> little_package =
        libuasset::load_package_from_memory(little, open_options);
    libuasset::ValueResult<libuasset::Package> swapped_package =
        libuasset::load_package_from_memory(swapped, open_options);
    CHECK(little_package.has_value() && swapped_package.has_value());
    if (little_package && swapped_package) {
        CHECK(!little_package->byte_swapped && swapped_package->byte_swapped);
        CHECK(swapped_package->summary.byte_swapped);
        CHECK(swapped_package->names.entries().size() == little_package->names.entries().size());
        for (std::size_t index = 0; index < swapped_package->names.entries().size(); ++index) {
            CHECK(swapped_package->names.entries()[index].name.to_utf8() ==
                  little_package->names.entries()[index].name.to_utf8());
        }
        CHECK(swapped_package->imports.entries().size() == little_package->imports.entries().size());
        CHECK(swapped_package->exports.entries().size() == little_package->exports.entries().size());
        if (swapped_package->exports.entries().size() == 1U) {
            CHECK(swapped_package->exports.entries()[0].serial_size ==
                  little_package->exports.entries()[0].serial_size);
            CHECK(swapped_package->exports.entries()[0].serial_offset ==
                  little_package->exports.entries()[0].serial_offset);
            CHECK(swapped_package->exports.entries()[0].script_serialization_end_offset ==
                  little_package->exports.entries()[0].script_serialization_end_offset);
        }
        std::span<const std::uint8_t> little_payload;
        std::span<const std::uint8_t> swapped_payload;
        CHECK(little_package->get_export_payload(0, little_payload));
        CHECK(swapped_package->get_export_payload(0, swapped_payload));
        CHECK(std::equal(little_payload.begin(), little_payload.end(), swapped_payload.begin(),
                         swapped_payload.end()));
        CHECK(swapped_package->asset_registry.dependency.present ==
              little_package->asset_registry.dependency.present);
        CHECK(swapped_package->end_tag_offset == little_package->end_tag_offset);
        libuasset::WriteOptions write_options;
        write_options.verify_after_write = true;
        write_options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*swapped_package, write_options);
        CHECK(written.has_value());
        if (written) {
            CHECK(written->bytes.size() == swapped.size());
            CHECK(read_u32_le(written->bytes, 0U) == libuasset::kPackageFileTagSwapped);
            CHECK(read_u32_le(written->bytes, test_fixtures::kF1EndTagOffset) ==
                  libuasset::kPackageFileTagSwapped);
            std::vector<std::uint8_t> zeroed = written->bytes;
            for (std::size_t index = 24U; index < 44U; ++index) { zeroed[index] = 0; }
            CHECK(zeroed == swapped);
            bool nonzero_hash = false;
            for (std::size_t index = 24U; index < 44U; ++index) {
                nonzero_hash = nonzero_hash || written->bytes[index] != 0U;
            }
            CHECK(nonzero_hash);
            libuasset::OpenOptions verify_options;
            verify_options.verify_saved_hash = true;
            libuasset::ValueResult<libuasset::Package> reloaded =
                libuasset::load_package_from_memory(written->bytes, verify_options);
            CHECK(reloaded.has_value());
            if (reloaded) { CHECK(reloaded->byte_swapped && reloaded->saved_hash_verified); }
        }
    }
}

void test_legacy_summary_variants() {
    {
        SummarySpec spec;
        spec.raw_legacy = -4; spec.legacy = -4; spec.ue4 = 400; spec.ue5 = 0;
        spec.package_name = "Legacy4";
        spec.custom_versions.push_back(CustomVersionSpec{libuasset::kCoreObjectVersionKey, 4, "Core"});
        spec.asset_registry_offset = 0x1234; spec.bulk_data_start = 0x1122334455667788LL;
        spec.package_source = 0xDEADBEEFU;
        const std::vector<std::uint8_t> bytes = build_summary(spec);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(!parsed->versions.legacy_ue3_field_present && parsed->versions.legacy_ue3_version == 0);
            CHECK(!parsed->versions.ue5_field_present && parsed->versions.ue5 == 0);
            CHECK(parsed->versions.ue4 == 400 && parsed->package_name.to_utf8() == "Legacy4");
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key == libuasset::kCoreObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].friendly_name.to_utf8() == "Core");
            }
            CHECK(parsed->has_num_texture_allocations);
            CHECK(parsed->asset_registry_data_offset == 0x1234);
            CHECK(parsed->bulk_data_start_offset == 0x1122334455667788LL);
            CHECK(parsed->package_source == 0xDEADBEEFU && parsed->summary_end_offset == bytes.size());
        }
    }
    for (const std::int32_t legacy : {-6, -7, -8}) {
        SummarySpec spec;
        spec.raw_legacy = legacy; spec.legacy = legacy; spec.ue4 = 400;
        spec.ue5 = legacy == -8 ? 1000 : 0;
        spec.asset_registry_offset = 0x2345; spec.bulk_data_start = 0x0102030405060708LL;
        spec.num_texture_allocations = 0x55;
        spec.custom_versions.push_back(CustomVersionSpec{libuasset::kEditorObjectVersionKey, 3, ""});
        const std::vector<std::uint8_t> bytes = build_summary(spec);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->versions.legacy_file_version == legacy);
            CHECK(parsed->versions.ue5_field_present == (legacy == -8));
            CHECK(parsed->versions.ue5 == (legacy == -8 ? 1000 : 0));
            CHECK(parsed->has_num_texture_allocations == (legacy > -7));
            CHECK(parsed->num_texture_allocations == (legacy > -7 ? 0x55 : 0));
            CHECK(parsed->asset_registry_data_offset == 0x2345);
            CHECK(parsed->bulk_data_start_offset == 0x0102030405060708LL);
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key == libuasset::kEditorObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].version == 3);
                CHECK(!parsed->custom_versions.entries()[0].has_friendly_name);
            }
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
    {
        libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 0x40);
        CHECK(packed.has_value());
        if (packed) {
            SummarySpec spec;
            spec.raw_legacy = *packed;
            const std::vector<std::uint8_t> bytes = build_summary(spec);
            libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
            CHECK(parsed.has_value());
            if (parsed) {
                CHECK(parsed->raw_legacy_file_version == *packed);
                CHECK(parsed->legacy_unpacked.legacy_file_version == -9);
                CHECK(parsed->legacy_unpacked.offset_table_offset == 0x40 &&
                      parsed->legacy_unpacked.had_packed_offset);
                CHECK(parsed->versions.legacy_file_version == -9 &&
                      parsed->summary_end_offset == bytes.size());
            }
        }
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u32_le(bytes, 4U, 0x000000F7U);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->raw_legacy_file_version == 0x000000F7);
            CHECK(parsed->legacy_unpacked.legacy_file_version == -9);
            CHECK(!parsed->legacy_unpacked.had_packed_offset &&
                  parsed->versions.legacy_file_version == -9);
        }
    }
}

void test_version_and_flag_rejections() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    struct VersionPatch {
        std::size_t offset;
        std::uint32_t value;
    };
    const VersionPatch bad_versions[] = {
        {12U, 213U}, {12U, 523U}, {16U, 999U}, {16U, 1019U},
        {4U, 0U}, {4U, static_cast<std::uint32_t>(-10)}, {20U, 1U},
    };
    for (const VersionPatch& test_case : bad_versions) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, test_case.offset, test_case.value);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, 12U, 0U); patch_u32_le(bytes, 16U, 0U); patch_u32_le(bytes, 20U, 0U);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_unversioned);
        patch_u32_le(bytes, 16U, 1018U);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
    }
    {
        SummarySpec spec;
        spec.ue4 = 214; spec.ue5 = 0; spec.package_source = 0xABCDU;
        const std::vector<std::uint8_t> bytes = build_summary(spec);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->versions.ue4 == 214 && !parsed->has_legacy_engine_changelist);
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
    const std::uint32_t cooked_flags[] = {
        libuasset::package_flags::kLoadUncooked,
        libuasset::package_flags::kCookGenerated,
        libuasset::package_flags::kLoadUncooked | libuasset::package_flags::kCookGenerated,
        libuasset::package_flags::kCooked | libuasset::package_flags::kFilterEditorOnly |
            libuasset::package_flags::kLoadUncooked | libuasset::package_flags::kCookGenerated,
    };
    for (const std::uint32_t flags : cooked_flags) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, 96U, flags);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_cooked);
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(golden, libuasset::OpenOptions{});
    CHECK(loaded.has_value());
    if (loaded) {
        for (const std::uint32_t flags : cooked_flags) {
            const libuasset::Status status = loaded->set_package_flags(flags);
            CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_cooked);
        }
        const libuasset::Status unversioned =
            loaded->set_package_flags(libuasset::package_flags::kUnversionedProperties);
        CHECK_FAIL(unversioned, libuasset::ErrorCategory::unsupported_unversioned);
        CHECK(loaded->set_package_flags(libuasset::package_flags::kContainsMap).has_value());
        CHECK(loaded->summary.package_flags == libuasset::package_flags::kContainsMap);
    }
}

void test_historical_engine_version_correction() {
    struct CorrectionCase {
        std::int32_t ue4;
        std::uint32_t changelist;
        bool expect_licensee;
    };
    const CorrectionCase cases[] = {
        {521, 0x80000000U | 12740027U, false},
        {521, 0x80000000U | 12740026U, true},
        {522, 0x80000000U | 12740027U, true},
    };
    for (const CorrectionCase& test_case : cases) {
        SummarySpec spec;
        spec.ue4 = test_case.ue4; spec.ue5 = 0;
        spec.saved_by.major = 4; spec.saved_by.minor = 26; spec.saved_by.patch = 0;
        spec.saved_by.changelist = test_case.changelist; spec.compatible = spec.saved_by;
        const std::vector<std::uint8_t> bytes = build_summary(spec);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->saved_by_engine_version.is_licensee_build() == test_case.expect_licensee);
            CHECK(parsed->compatible_with_engine_version.is_licensee_build() ==
                  test_case.expect_licensee);
            CHECK(parsed->saved_by_engine_version.changelist_number() ==
                  (test_case.changelist & 0x7FFFFFFFU));
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
}

std::vector<std::uint8_t> build_f2_header_skeleton() {
    SummarySpec summary;
    summary.flags = libuasset::package_flags::kContainsMap;
    summary.total_header_size = 867;
    summary.name_count = 9; summary.name_offset = 308;
    summary.soft_path_offset = 471; summary.gatherable_offset = 471;
    summary.export_count = 2; summary.export_offset = 599;
    summary.import_count = 3; summary.import_offset = 479;
    summary.cell_export_offset = 823; summary.cell_import_offset = 823;
    summary.metadata_offset = 471; summary.depends_offset = 823;
    summary.soft_ref_offset = 831; summary.searchable_offset = 831;
    summary.ith_offset = 835; summary.asset_registry_offset = 839;
    summary.preload_offset = 867; summary.names_referenced = 1;
    summary.custom_versions.push_back(CustomVersionSpec{libuasset::kCoreObjectVersionKey, 4, ""});
    summary.custom_versions.push_back(CustomVersionSpec{libuasset::kEditorObjectVersionKey, 3, ""});
    summary.generations.push_back(std::make_pair(2, 9));
    std::vector<std::uint8_t> out = build_summary(summary);
    CHECK(out.size() == 308U);
    const char* names[] = {"None", "/Script/CoreUObject", "/Script/Engine", "Class",
                           "Level", "MapWorld", "Package", "PersistentLevel", "World"};
    for (const char* name : names) {
        append_fstring_ascii(out, name);
        append_zeros(out, 4U);
    }
    append_zeros(out, 8U);
    for (std::size_t entry = 0; entry < 3U; ++entry) {
        append_u32(out, 1U); append_u32(out, 0U);
        append_u32(out, entry == 0U ? 6U : 3U); append_u32(out, 0U);
        append_i32(out, entry == 0U ? 0 : -1);
        append_u32(out, entry == 0U ? 2U : (entry == 1U ? 8U : 4U));
        append_zeros(out, 16U);
    }
    for (std::size_t entry = 0; entry < 2U; ++entry) {
        append_i32(out, entry == 0U ? -2 : -3); append_i32(out, 0); append_i32(out, 0);
        append_i32(out, entry == 0U ? 0 : 1);
        append_u32(out, entry == 0U ? 5U : 7U); append_u32(out, 0U);
        append_u64(out, 0U); append_u64(out, 867U);
        append_zeros(out, 32U);
        append_i32(out, -1);
        append_zeros(out, 16U);
        append_u64(out, 0U); append_u64(out, 0U);
    }
    append_zeros(out, 8U); append_zeros(out, 4U); append_zeros(out, 4U);
    append_u64(out, 867U);
    append_u32(out, 0U); append_u32(out, 2U); append_u32(out, 3U);
    append_u32(out, 0U); append_u32(out, 0U);
    CHECK(out.size() == 867U);
    return out;
}

void test_f2_map_header_skeleton() {
    const std::vector<std::uint8_t> f2 = build_f2_header_skeleton();
    CHECK(f2.size() == 867U);
    CHECK(read_u32_le(f2, 0U) == libuasset::kPackageFileTag);
    CHECK(read_u32_le(f2, 96U) == 0x00020000U);
    libuasset::BinaryReader reader(f2);
    libuasset::ValueResult<libuasset::PackageSummary> parsed =
        libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                        libuasset::SummaryReadOptions{});
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->package_flags == 0x00020000U);
        CHECK(parsed->name_count == 9 && parsed->name_offset == 308);
        CHECK(parsed->soft_object_paths_offset == 471);
        CHECK(parsed->gatherable_text_data_offset == 471);
        CHECK(parsed->export_count == 2 && parsed->export_offset == 599);
        CHECK(parsed->import_count == 3 && parsed->import_offset == 479);
        CHECK(parsed->cell_export_offset == 823 && parsed->cell_import_offset == 823);
        CHECK(parsed->metadata_offset == 471 && parsed->depends_offset == 823);
        CHECK(parsed->soft_package_references_offset == 831);
        CHECK(parsed->searchable_names_offset == 831);
        CHECK(parsed->import_type_hierarchies_offset == 835);
        CHECK(parsed->asset_registry_data_offset == 839);
        CHECK(parsed->preload_dependency_count == -1 && parsed->preload_dependency_offset == 867);
        CHECK(parsed->names_referenced_from_export_data_count == 1);
        CHECK(parsed->payload_toc_offset == -1 && parsed->data_resource_offset == -1);
        CHECK(parsed->total_header_size == 867);
        CHECK(parsed->generations.size() == 1U);
        if (parsed->generations.size() == 1U) {
            CHECK(parsed->generations[0] == libuasset::GenerationInfo{2, 9});
        }
        CHECK(reader.position() == 308U);
    }
    libuasset::ValueResult<libuasset::Package> loaded = libuasset::load_package_from_memory(
        f2, libuasset::OpenOptions{});
    CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
}

void test_path_classification_and_split_segments(const std::filesystem::path& work_dir) {
    struct PathCase {
        const char* path;
        libuasset::ErrorCategory expected;
    };
    const PathCase cases[] = {
        {"asset.uasset", libuasset::ErrorCategory::none},
        {"asset.umap", libuasset::ErrorCategory::none},
        {"asset.uexp", libuasset::ErrorCategory::unsupported_segment},
        {"asset.ubulk", libuasset::ErrorCategory::unsupported_segment},
        {"asset.uptnl", libuasset::ErrorCategory::unsupported_segment},
        {"asset.m.ubulk", libuasset::ErrorCategory::unsupported_segment},
        {"ASSET.UEXP", libuasset::ErrorCategory::unsupported_segment},
        {"asset.pak", libuasset::ErrorCategory::unsupported_container},
        {"asset.utoc", libuasset::ErrorCategory::unsupported_container},
        {"asset.ucas", libuasset::ErrorCategory::unsupported_container},
        {"asset.upayload", libuasset::ErrorCategory::unsupported_container},
        {"asset.utxt", libuasset::ErrorCategory::unsupported_text_format},
        {"asset.utxtmap", libuasset::ErrorCategory::unsupported_text_format},
        {"ASSET.UTXTMAP", libuasset::ErrorCategory::unsupported_text_format},
    };    for (const PathCase& path_case : cases) {
        const libuasset::Status status =
            libuasset::classify_package_path(std::filesystem::path(path_case.path));
        CHECK(status.has_value() == (path_case.expected == libuasset::ErrorCategory::none));
        if (!status) { CHECK(status.error().category == path_case.expected); }
    }
    std::error_code error;
    std::filesystem::remove_all(work_dir, error);
    std::filesystem::create_directories(work_dir, error);
    CHECK(!error);
    const std::filesystem::path base = work_dir / "sample.uasset";
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::ofstream stream(base, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(golden.data()),
                     static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(stream));
    }
    CHECK(libuasset::check_split_segments(base).has_value());
    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> base_loaded =
        libuasset::load_package_from_file(base, open_options);
    CHECK(base_loaded.has_value());
    if (base_loaded) { CHECK(base_loaded->summary.name_count == 6); }
    const char* suffixes[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk"};
    for (const char* suffix : suffixes) {
        std::filesystem::path sibling = work_dir / "sample";
        sibling += suffix;
        {
            std::ofstream stream(sibling, std::ios::binary | std::ios::trunc);
            stream.put('x');
            CHECK(static_cast<bool>(stream));
        }
        const libuasset::Status sibling_status = libuasset::check_split_segments(base);
        CHECK_FAIL(sibling_status, libuasset::ErrorCategory::unsupported_segment);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_file(base, open_options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_segment);
        std::filesystem::remove(sibling, error);
    }
    libuasset::ValueResult<libuasset::Package> missing_loaded =
        libuasset::load_package_from_file(work_dir / "missing.uasset", open_options);
    CHECK_FAIL(missing_loaded, libuasset::ErrorCategory::io_error);
    libuasset::ValueResult<libuasset::Package> missing_pak =
        libuasset::load_package_from_file(work_dir / "missing.pak", open_options);
    CHECK_FAIL(missing_pak, libuasset::ErrorCategory::unsupported_container);
    std::filesystem::remove_all(work_dir, error);
}

void test_truncated_summaries() {
    libuasset::OpenOptions options;
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> short_input(31U, 0);
    const std::vector<std::uint8_t> truncated(golden.begin(), golden.begin() + 100);
    const std::vector<std::uint8_t> missing_tail(
        golden.begin(),
        golden.begin() + static_cast<std::ptrdiff_t>(test_fixtures::kF1EndTagOffset));
    const std::vector<std::uint8_t> empty;
    const std::vector<std::uint8_t>* inputs[] = {&empty, &short_input, &truncated,
                                                 &missing_tail};
    for (const std::vector<std::uint8_t>* input : inputs) {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(*input, options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path work_dir;
    if (argc > 1) {
        work_dir = std::filesystem::path(argv[1]);
        work_dir += ".d";
    } else {
        work_dir = std::filesystem::temp_directory_path() / "libuasset_package_format_matrix";
    }
    test_swapped_package();
    test_legacy_summary_variants();
    test_version_and_flag_rejections();
    test_historical_engine_version_correction();
    test_f2_map_header_skeleton();
    test_path_classification_and_split_segments(work_dir);
    test_truncated_summaries();
    if (g_failures == 0) {
        std::cout << "[PASS] unit.package_format_matrix\n";
        return 0;
    }
    std::cerr << g_failures << " package format matrix check(s) failed\n";
    return 1;
}

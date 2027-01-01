// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/byte_source.h"
#include "package/package.h"
#include "package/package_section_inspection.h"
#include "package/package_sections.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kLegacyVersionField = 4U;
constexpr std::size_t kTotalHeaderField = 44U;
constexpr std::size_t kPackageFlagsField = 96U;
constexpr std::size_t kNameOffsetField = 104U;
constexpr std::size_t kSoftPathsOffsetField = 112U;
constexpr std::size_t kLocalizationLengthField = 116U;
constexpr std::size_t kImportOffsetField = 140U;
constexpr std::size_t kPreloadCountField = 284U;
constexpr std::size_t kPreloadOffsetField = 288U;
constexpr std::size_t kF1NameOffset = 308U;
constexpr std::size_t kF1ImportOffset = 415U;

class RecordingSource final : public libuasset::ByteSource {
  public:
    explicit RecordingSource(std::vector<std::uint8_t> bytes,
                             std::uint64_t fail_offset = UINT64_MAX)
        : bytes_(std::move(bytes)), fail_offset_(fail_offset) {}

    std::uint64_t size() const noexcept override {
        return static_cast<std::uint64_t>(bytes_.size());
    }

    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > bytes_.size() || dst.size() > bytes_.size() - offset) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                      "test source bounds", "byte-source", offset));
        }
        if (fail_offset_ != UINT64_MAX && offset <= fail_offset_ &&
            fail_offset_ < offset + dst.size()) {
            return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::io_error,
                                                         "injected source failure", "byte-source",
                                                         offset));
        }
        if (!dst.empty()) {
            std::memcpy(dst.data(), bytes_.data() + offset, dst.size());
            reads_.emplace_back(offset, static_cast<std::uint64_t>(dst.size()));
        }
        return {};
    }

    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& reads() const noexcept {
        return reads_;
    }

  private:
    std::vector<std::uint8_t> bytes_;
    std::uint64_t fail_offset_ = UINT64_MAX;
    mutable std::vector<std::pair<std::uint64_t, std::uint64_t>> reads_;
};

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void patch_i32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value) {
    patch_u32(bytes, offset, static_cast<std::uint32_t>(value));
}

void patch_i64(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int64_t value) {
    for (std::size_t index = 0U; index < 8U; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((static_cast<std::uint64_t>(value) >> (index * 8U)) & 0xFFU);
    }
}

void write_spot_header(std::vector<std::uint8_t>& bytes, std::size_t offset,
                       std::uint64_t overflow_offset, std::uint32_t size_low) {
    bytes[offset] = 'S';
    bytes[offset + 1U] = 'P';
    bytes[offset + 2U] = 'O';
    bytes[offset + 3U] = 'T';
    bytes[offset + 4U] = 1U;
    bytes[offset + 5U] = 16U;
    bytes[offset + 6U] = static_cast<std::uint8_t>((overflow_offset >> 32U) & 0xFFU);
    bytes[offset + 7U] = static_cast<std::uint8_t>((overflow_offset >> 40U) & 0xFFU);
    patch_u32(bytes, offset + 8U, static_cast<std::uint32_t>(overflow_offset & 0xFFFFFFFFULL));
    patch_u32(bytes, offset + 12U, size_low);
}

bool reads_within(const RecordingSource& source, std::uint64_t limit) {
    for (const std::pair<std::uint64_t, std::uint64_t>& read : source.reads()) {
        if (read.first + read.second > limit) {
            return false;
        }
    }
    return true;
}

bool no_read_crosses(const RecordingSource& source, std::uint64_t boundary) {
    for (const std::pair<std::uint64_t, std::uint64_t>& read : source.reads()) {
        if (read.first < boundary && read.first + read.second > boundary) {
            return false;
        }
    }
    return true;
}

void test_summary_narrowing_and_probe_bounds() {
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kTotalHeaderField, 128);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 128U));
    }
    for (const std::int32_t total_header : {0, -1, 1024}) {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kTotalHeaderField, total_header);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 48U));
        uasset_error open_error{};
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
        CHECK(package == nullptr);
        CHECK(open_error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kPackageFlagsField,
                  static_cast<std::int32_t>(libuasset::package_flags::kFilterEditorOnly));
        patch_i32(bytes, kLocalizationLengthField, 500);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        CHECK(reads_within(*source, static_cast<std::uint64_t>(kF1NameOffset)));
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kLocalizationLengthField, 200);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(result.error().section == "binary-reader");
        }
        CHECK(reads_within(*source, static_cast<std::uint64_t>(kF1NameOffset)));
        CHECK(no_read_crosses(*source, kF1NameOffset));
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kPackageFlagsField,
                  static_cast<std::int32_t>(libuasset::package_flags::kFilterEditorOnly));
        const std::shared_ptr<RecordingSource> source =
            std::make_shared<RecordingSource>(bytes, 120U);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::io_error);
        }
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kNameOffsetField, 116);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 116U));
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, 132U, 152);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 152U));
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, 264U, 268);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
            libuasset::inspect_package_sections_source(source, 0U, libuasset::ParseLimits{});
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 268U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 116U, 1);
        patch_i32(bytes, 120U, 124);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{});
        CHECK(result.has_value());
        CHECK(!*result);
        CHECK(reads_within(*source, 124U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 120U, 1);
        patch_i32(bytes, 124U, 132);
        patch_i32(bytes, 128U, 132);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{});
        CHECK(result.has_value());
        CHECK(!*result);
        CHECK(reads_within(*source, 132U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 116U, 0);
        patch_i32(bytes, 120U, 0);
        patch_i32(bytes, 124U, 1);
        patch_i32(bytes, 128U, 132);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{}, true);
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 132U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 120U, 1);
        patch_i32(bytes, 124U, 132);
        patch_i32(bytes, 128U, 0);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{}, true);
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 132U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 116U, 0);
        patch_i32(bytes, 120U, 0);
        patch_i32(bytes, 124U, 1);
        patch_i32(bytes, 128U, 134);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{}, true);
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 132U));
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = -9;
        summary.versions.ue4 = 522;
        summary.versions.ue5 = 1018;
        summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
        summary.name_count = 0;
        summary.soft_object_paths_count = 0;
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i32(bytes, 116U, 0);
        patch_i32(bytes, 120U, 0);
        patch_i32(bytes, 124U, 1);
        patch_i32(bytes, 128U, 128);
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        libuasset::BinaryReader reader(source, 0U, bytes.size());
        CHECK(reader.seek(116U).has_value());
        const libuasset::ValueResult<bool> result =
            libuasset::summary_filter_fields_present_after_flags(summary, reader,
                                                                 libuasset::ParseLimits{}, true);
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(reads_within(*source, 132U));
        CHECK(source->reads().size() == 7U);
        CHECK(!source->reads().empty());
        CHECK(!source->reads().empty() && source->reads().back().first == 128U &&
              source->reads().back().second == 4U);
    }
}

void test_alias_and_stale_empty_offsets() {
    {
        const std::int32_t import_offset = static_cast<std::int32_t>(kF1ImportOffset);
        const std::uint32_t selections[] = {
            UASSET_INSPECTION_NAMES | UASSET_INSPECTION_IMPORTS,
            UASSET_INSPECTION_NAMES | UASSET_INSPECTION_DEPENDS,
            UASSET_INSPECTION_IMPORTS,
            UASSET_INSPECTION_DEPENDS,
            UASSET_INSPECTION_NAMES | UASSET_INSPECTION_EXPORTS,
        };
        for (std::uint32_t selection : selections) {
            std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
            patch_i32(bytes, 164U, import_offset);
            uasset_error error{};
            uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
                bytes.data(), bytes.size(), selection, nullptr, &error);
            CHECK(inspection == nullptr);
            CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(std::string(error.section) == "section-inspection");
        }
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kImportOffsetField, static_cast<std::int32_t>(kF1NameOffset));
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORTS),
            nullptr, &error);
        CHECK(inspection == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.section) == "section-inspection");
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kSoftPathsOffsetField, 320);
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES),
            nullptr, &error);
        CHECK(inspection != nullptr);
        if (inspection != nullptr) {
            CHECK(uasset_package_inspection_name_count(inspection) == 6U);
            uasset_package_inspection_release(inspection);
        }
    }
}

void test_preload_and_primary_spot_boundaries() {
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_i32(bytes, kPreloadCountField, 2);
        patch_i32(bytes, kPreloadOffsetField, 490);
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(),
            static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES), nullptr, &error);
        CHECK(inspection == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.section) == "preload-dependencies");
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 384);
        CHECK(packed.has_value());
        if (packed) {
            patch_u32(bytes, kLegacyVersionField, static_cast<std::uint32_t>(*packed));
        }
        write_spot_header(bytes, 384U, 0U, 64U);
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE),
            nullptr, &error);
        CHECK(inspection == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.section) == "offset-table");
    }
}

void test_spot_overflow_into_header() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    const libuasset::ValueResult<std::int32_t> packed =
        libuasset::pack_legacy_file_version(-9, 384);
    CHECK(packed.has_value());
    if (packed) {
        patch_u32(bytes, kLegacyVersionField, static_cast<std::uint32_t>(*packed));
    }
    write_spot_header(bytes, 384U, 64U, 16U);
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
        libuasset::inspect_package_sections_source(source, libuasset::kInspectionOffsetTable,
                                                   libuasset::ParseLimits{});
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(result.error().section == "offset-table");
    }
    CHECK(reads_within(*source, static_cast<std::uint64_t>(bytes.size())));
}

void test_spot_overflow_capped_before_trailer() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> trailer = test_fixtures::trailer::attach_trailer(
        bytes, test_fixtures::trailer::build_trailer(2, {}, {}));
    bytes = trailer;
    libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 312);
    CHECK(packed.has_value());
    if (packed) {
        patch_u32(bytes, kLegacyVersionField, static_cast<std::uint32_t>(*packed));
    }
    write_spot_header(bytes, 312U, 664U, 16U);
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
        libuasset::inspect_package_sections_source(source, libuasset::kInspectionOffsetTable,
                                                   libuasset::ParseLimits{});
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(result.error().section == "offset-table");
    }
    CHECK(reads_within(*source, 660U));
}

std::size_t thumbnail_file_offset_field(const std::vector<std::uint8_t>& bytes,
                                        std::size_t table_offset) {
    std::size_t cursor = table_offset + 4U;
    for (int string_index = 0; string_index < 2; ++string_index) {
        std::uint32_t length = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            length |= static_cast<std::uint32_t>(bytes[cursor + byte]) << (8U * byte);
        }
        cursor += 4U + static_cast<std::size_t>(static_cast<std::int32_t>(length));
    }
    return cursor;
}

void test_registry_main_record_crossing() {
    std::vector<std::uint8_t> bytes(256U, 0U);
    patch_i64(bytes, 64U, -1);
    patch_i32(bytes, 72U, 1);
    patch_i32(bytes, 76U, 40);
    for (std::size_t index = 80U; index < 120U; ++index) {
        bytes[index] = static_cast<std::uint8_t>('X');
    }
    bytes[119U] = 0U;
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    libuasset::BinaryReader reader(source, 0U, 256U);
    libuasset::PackageFileVersion versions;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::AssetRegistrySection section;
    const std::uint64_t starts[] = {100U};
    const libuasset::Status status =
        section.read(reader, 64, versions, 0, 0, names, 240U, limits, diagnostics, false, starts);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
    CHECK(reads_within(*source, 100U));
}

void append_fstring_at(std::vector<std::uint8_t>& bytes, std::size_t offset, const char* text) {
    const std::size_t length = std::strlen(text) + 1U;
    patch_i32(bytes, offset, static_cast<std::int32_t>(length));
    for (std::size_t index = 0U; index < length; ++index) {
        bytes[offset + 4U + index] = static_cast<std::uint8_t>(text[index]);
    }
}

void test_thumbnail_sibling_payload_bound() {
    std::vector<std::uint8_t> bytes(320U, 0U);
    constexpr std::size_t kFirstPayload = 100U;
    constexpr std::size_t kSecondPayload = 160U;
    constexpr std::size_t kTableOffset = 200U;
    patch_i32(bytes, kFirstPayload, 1);
    patch_i32(bytes, kFirstPayload + 4U, 1);
    patch_i32(bytes, kFirstPayload + 8U, 64);
    patch_i32(bytes, kSecondPayload, 1);
    patch_i32(bytes, kSecondPayload + 4U, 1);
    patch_i32(bytes, kSecondPayload + 8U, 4);
    bytes[kSecondPayload + 12U] = 1U;
    patch_i32(bytes, kTableOffset, 2);
    std::size_t cursor = kTableOffset + 4U;
    for (std::size_t entry = 0U; entry < 2U; ++entry) {
        append_fstring_at(bytes, cursor, "Blueprint");
        cursor += 4U + 10U;
        append_fstring_at(bytes, cursor, "A");
        cursor += 4U + 2U;
        patch_i32(bytes, cursor,
                  static_cast<std::int32_t>(entry == 0U ? kFirstPayload : kSecondPayload));
        cursor += 4U;
    }
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    libuasset::BinaryReader reader(source, 0U, bytes.size());
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::ThumbnailSection section;
    const std::uint64_t starts[] = {kTableOffset};
    const libuasset::Status status = section.read(reader, static_cast<std::int32_t>(kTableOffset),
                                                  320U, limits, diagnostics, starts);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
    CHECK(no_read_crosses(*source, kSecondPayload));
}

void test_thumbnail_payload_bound() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    const libuasset::ThumbnailTableEntry& entry = loaded->thumbnails.entries[0];
    const std::uint64_t payload_offset = entry.original_payload_offset;
    const std::uint64_t table_offset =
        static_cast<std::uint64_t>(loaded->summary.thumbnail_table_offset);
    CHECK(payload_offset + 12U < table_offset);
    const std::int32_t oversized =
        static_cast<std::int32_t>((table_offset - payload_offset - 12U) + 1U);
    patch_i32(bytes, static_cast<std::size_t>(payload_offset + 8U), oversized);
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
        libuasset::inspect_package_sections_source(source, libuasset::kInspectionThumbnails,
                                                   libuasset::ParseLimits{});
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
    }
    CHECK(no_read_crosses(*source, table_offset));

    const std::size_t file_offset_field =
        thumbnail_file_offset_field(bytes, static_cast<std::size_t>(table_offset));
    const std::int32_t import_offset = loaded->summary.import_offset;
    CHECK(import_offset > 0);
    std::vector<std::uint8_t> alias_bytes = test_fixtures::build_metadata_rich_package();
    patch_i32(alias_bytes, file_offset_field, import_offset);
    const std::shared_ptr<RecordingSource> alias_source =
        std::make_shared<RecordingSource>(alias_bytes);
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> alias_result =
        libuasset::inspect_package_sections_source(alias_source, libuasset::kInspectionThumbnails,
                                                   libuasset::ParseLimits{});
    CHECK(!alias_result.has_value());
    if (!alias_result) {
        CHECK(alias_result.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(alias_result.error().section == "thumbnails");
    }

    std::vector<std::uint8_t> summary_bytes = test_fixtures::build_metadata_rich_package();
    const std::uint64_t summary_end =
        static_cast<std::uint64_t>(loaded->summary.summary_end_offset);
    patch_i32(summary_bytes, file_offset_field, 16);
    const std::shared_ptr<RecordingSource> summary_source =
        std::make_shared<RecordingSource>(summary_bytes);
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> summary_result =
        libuasset::inspect_package_sections_source(summary_source, libuasset::kInspectionThumbnails,
                                                   libuasset::ParseLimits{});
    CHECK(!summary_result.has_value());
    if (!summary_result) {
        CHECK(summary_result.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(summary_result.error().section == "thumbnails");
    }
    (void)summary_end;
}

void write_registry_dependency(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    patch_i32(bytes, offset, 0);
    patch_i32(bytes, offset + 4U, 0);
    patch_i32(bytes, offset + 8U, 0);
    patch_i32(bytes, offset + 12U, 0);
    patch_i32(bytes, offset + 16U, 0);
}

void test_registry_dependency_bounds() {
    libuasset::PackageFileVersion versions;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    struct Case {
        std::int64_t dependency_offset;
        bool expect_ok;
    };
    const Case cases[] = {{160, true}, {72, false}, {100, false}, {16, false}};
    for (const Case& test_case : cases) {
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i64(bytes, 64U, test_case.dependency_offset);
        patch_i32(bytes, 72U, 0);
        write_registry_dependency(bytes, 160U);
        write_registry_dependency(bytes, 72U);
        write_registry_dependency(bytes, 100U);
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable names;
        libuasset::ParseLimits limits;
        libuasset::Diagnostics diagnostics;
        libuasset::AssetRegistrySection section;
        const std::uint64_t starts[] = {100U};
        const libuasset::Status status = section.read(reader, 64, versions, 0, 0, names, 240U,
                                                      limits, diagnostics, false, starts);
        CHECK(status.has_value() == test_case.expect_ok);
        if (test_case.expect_ok) {
            CHECK(section.dependency.present);
            CHECK(section.dependency.offset == 160U);
        } else {
            CHECK(!status &&
                  status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        std::vector<std::uint8_t> bytes(256U, 0U);
        patch_i64(bytes, 64U, 160U);
        patch_i32(bytes, 72U, 0);
        write_registry_dependency(bytes, 160U);
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable names;
        libuasset::ParseLimits limits;
        libuasset::Diagnostics diagnostics;
        libuasset::AssetRegistrySection section;
        const libuasset::Status status =
            section.read(reader, 64, versions, 0, 0, names, 96U, limits, diagnostics, false);
        CHECK(!status && status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(status.error().section == "asset-registry-dependencies");
    }
}

} // namespace

int main() {
    test_summary_narrowing_and_probe_bounds();
    test_alias_and_stale_empty_offsets();
    test_preload_and_primary_spot_boundaries();
    test_spot_overflow_into_header();
    test_spot_overflow_capped_before_trailer();
    test_registry_main_record_crossing();
    test_thumbnail_sibling_payload_bound();
    test_thumbnail_payload_bound();
    test_registry_dependency_bounds();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_bounds\n";
        return 0;
    }
    return 1;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "validation/alignment_inspection.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kFileSize = 204U;
constexpr std::uint64_t kSummaryEnd = 9U;
constexpr std::uint64_t kPrimaryOffset = 12U;
constexpr std::uint64_t kTableBlockBytes = 16U;
constexpr std::uint64_t kOverflowOffset = 40U;
constexpr std::uint64_t kNameOffset = 60U;
constexpr std::uint64_t kNameEnd = 70U;
constexpr std::uint64_t kGatherableOffset = 70U;
constexpr std::uint64_t kGatherableEnd = 76U;
constexpr std::uint64_t kImportOffset = 80U;
constexpr std::uint64_t kImportEnd = 90U;
constexpr std::uint64_t kExportOffset = 90U;
constexpr std::uint64_t kExportEnd = 100U;
constexpr std::uint64_t kDependsOffset = 100U;
constexpr std::uint64_t kDependsEnd = 104U;
constexpr std::uint64_t kThumbnailTableOffset = 110U;
constexpr std::uint64_t kThumbnailTableEnd = 118U;
constexpr std::uint64_t kThumbnailPayload0Offset = 120U;
constexpr std::uint64_t kThumbnailPayload0End = 124U;
constexpr std::uint64_t kThumbnailPayload1Offset = 125U;
constexpr std::uint64_t kThumbnailPayload1End = 130U;
constexpr std::uint64_t kRegistryOffset = 130U;
constexpr std::uint64_t kRegistryEnd = 140U;
constexpr std::uint64_t kRegistryDepOffset = 140U;
constexpr std::uint64_t kRegistryDepEnd = 150U;
constexpr std::uint64_t kWorldTileOffset = 150U;
constexpr std::uint64_t kWorldTileEnd = 160U;
constexpr std::uint64_t kPreloadOffset = 160U;
constexpr std::uint64_t kPreloadEnd = 168U;
constexpr std::uint64_t kExportPayload0Offset = 176U;
constexpr std::uint64_t kExportPayload0Size = 5U;
constexpr std::uint64_t kExportPayload1Offset = 181U;
constexpr std::uint64_t kExportPayload1Size = 3U;
constexpr std::int64_t kBulkStartOffset = 185;
constexpr std::uint64_t kEndTagOffset = 200U;
constexpr std::size_t kExpectedSpanCount = 18U;
constexpr std::uint64_t kAlignedPadPrimaryOffset = 16U;
constexpr std::uint64_t kMisalignedPrimaryOffset = 13U;
constexpr std::uint64_t kFourByteAlignment = 4U;
constexpr std::uint8_t kPatternMask = 0xFFU;
constexpr std::uint8_t kPatternStride = 7U;
constexpr std::uint8_t kPatternBias = 3U;

libuasset::Package make_source_package(std::uint64_t summary_end, std::uint64_t primary_offset,
                                       bool overflow) {
    libuasset::Package package;
    package.loaded_from_source = true;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kFileSize), 0U);
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::uint8_t>(
            (static_cast<std::uint64_t>(index) * kPatternStride + kPatternBias) & kPatternMask);
    }
    package.original_bytes = libuasset::ByteStorage(std::move(bytes));
    package.summary.total_header_size = static_cast<std::int32_t>(kEndTagOffset);
    package.summary.summary_end_offset = summary_end;
    package.summary.bulk_data_start_offset = kBulkStartOffset;
    package.summary_range = libuasset::SectionRange{0U, summary_end, true};
    package.offset_table.present = true;
    package.offset_table.offset = primary_offset;
    package.offset_table.end_offset = primary_offset + kTableBlockBytes;
    const std::uint64_t primary_end = primary_offset + kTableBlockBytes;
    package.offset_table.table_ranges.push_back(
        libuasset::OffsetTableRange{primary_offset, primary_end});
    package.offset_table.table_offsets.push_back(primary_offset);
    if (overflow) {
        package.offset_table.table_ranges.push_back(
            libuasset::OffsetTableRange{kOverflowOffset, kOverflowOffset + kTableBlockBytes});
        package.offset_table.table_offsets.push_back(kOverflowOffset);
    }
    package.name_range = libuasset::SectionRange{kNameOffset, kNameEnd, true};
    package.gatherable_range = libuasset::SectionRange{kGatherableOffset, kGatherableEnd, true};
    package.import_range = libuasset::SectionRange{kImportOffset, kImportEnd, true};
    package.export_range = libuasset::SectionRange{kExportOffset, kExportEnd, true};
    package.depends_range = libuasset::SectionRange{kDependsOffset, kDependsEnd, true};
    package.thumbnail_table_range =
        libuasset::SectionRange{kThumbnailTableOffset, kThumbnailTableEnd, true};
    package.thumbnail_payload_ranges.push_back(
        libuasset::SectionRange{kThumbnailPayload0Offset, kThumbnailPayload0End, true});
    package.thumbnail_payload_ranges.push_back(
        libuasset::SectionRange{kThumbnailPayload1Offset, kThumbnailPayload1End, true});
    package.registry_main_range = libuasset::SectionRange{kRegistryOffset, kRegistryEnd, true};
    package.registry_dep_range = libuasset::SectionRange{kRegistryDepOffset, kRegistryDepEnd, true};
    package.world_tile_range = libuasset::SectionRange{kWorldTileOffset, kWorldTileEnd, true};
    package.preload_range = libuasset::SectionRange{kPreloadOffset, kPreloadEnd, true};
    libuasset::ExportEntry first;
    first.serial_offset = static_cast<std::int64_t>(kExportPayload0Offset);
    first.serial_size = static_cast<std::int64_t>(kExportPayload0Size);
    package.exports.entries().push_back(first);
    libuasset::ExportEntry second;
    second.serial_offset = static_cast<std::int64_t>(kExportPayload1Offset);
    second.serial_size = static_cast<std::int64_t>(kExportPayload1Size);
    package.exports.entries().push_back(second);
    package.original_export_offsets.push_back(first.serial_offset);
    package.original_export_offsets.push_back(second.serial_offset);
    package.original_export_sizes.push_back(first.serial_size);
    package.original_export_sizes.push_back(second.serial_size);
    package.end_tag_offset = kEndTagOffset;
    return package;
}

std::vector<uasset_alignment_span_info> read_spans(const uasset_package* package) {
    std::vector<uasset_alignment_span_info> spans;
    const uint32_t count = uasset_package_alignment_span_count(package);
    spans.resize(count);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_error error{};
        const uasset_status status =
            uasset_package_get_alignment_span(package, index, &spans[index], &error);
        CHECK(status == UASSET_OK);
    }
    return spans;
}

const uasset_alignment_span_info* find_span(const std::vector<uasset_alignment_span_info>& spans,
                                            uint32_t kind, uint32_t item_index) {
    for (const uasset_alignment_span_info& span : spans) {
        if (span.kind == kind && span.item_index == item_index) {
            return &span;
        }
    }
    return nullptr;
}

void test_span_inspection_and_report() {
    libuasset::Package package = make_source_package(kSummaryEnd, kPrimaryOffset, true);
    const std::vector<std::uint8_t> original = package.original_bytes.copy();
    const std::vector<libuasset::AlignmentSpan> internal_spans =
        libuasset::collect_alignment_spans(package);
    CHECK(internal_spans.size() == kExpectedSpanCount);
    const libuasset::AlignmentReport report = libuasset::inspect_package_alignment(package);
    CHECK(report.applicable && report.alignment_checks_passed);
    CHECK(report.offset_table_present && report.offset_table_block_count == 2U);
    CHECK(report.alignment_padding_count == 1U);
    CHECK(report.file_size == kFileSize);
    CHECK(report.summary_end_offset == kSummaryEnd);
    CHECK(report.offset_table_offset == kPrimaryOffset);
    CHECK(report.offset_table_end_offset == kPrimaryOffset + kTableBlockBytes);
    CHECK(report.bulk_data_start_offset == kBulkStartOffset);
    CHECK(report.spans.size() == kExpectedSpanCount);
    CHECK(libuasset::validate_package_alignment(package).has_value());

    uasset_package handle{};
    handle.package = std::move(package);
    const std::vector<uasset_alignment_span_info> spans = read_spans(&handle);
    CHECK(spans.size() == kExpectedSpanCount);
    if (spans.size() == kExpectedSpanCount) {
        CHECK(spans[0].kind == UASSET_ALIGNMENT_SPAN_SUMMARY && spans[0].offset == 0U &&
              spans[0].size == kSummaryEnd && spans[0].aligned == 1U &&
              spans[0].requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE);
        CHECK(spans[1].kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING &&
              spans[1].offset == kSummaryEnd && spans[1].size == kPrimaryOffset - kSummaryEnd &&
              spans[1].requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE);
        CHECK(spans[2].kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY &&
              spans[2].offset == kPrimaryOffset && spans[2].size == kTableBlockBytes &&
              spans[2].requirement == UASSET_ALIGNMENT_REQUIREMENT_4_BYTE &&
              spans[2].aligned == 1U);
        CHECK(spans[3].kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_OVERFLOW &&
              spans[3].offset == kOverflowOffset && spans[3].item_index == 0U &&
              spans[3].requirement == UASSET_ALIGNMENT_REQUIREMENT_4_BYTE &&
              spans[3].aligned == 1U);
        for (std::size_t index = 4U; index < spans.size(); ++index) {
            CHECK(spans[index].requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE &&
                  spans[index].aligned == 1U);
        }
    }
    const uasset_alignment_span_info* name = find_span(spans, UASSET_ALIGNMENT_SPAN_NAME_TABLE, 0U);
    CHECK(name != nullptr && name->offset == kNameOffset && name->size == kNameEnd - kNameOffset);
    const uasset_alignment_span_info* payload0 =
        find_span(spans, UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD, 0U);
    const uasset_alignment_span_info* payload1 =
        find_span(spans, UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD, 1U);
    CHECK(payload0 != nullptr && payload0->offset == kExportPayload0Offset &&
          payload0->size == kExportPayload0Size &&
          payload0->requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE);
    CHECK(payload1 != nullptr && payload1->offset == kExportPayload1Offset &&
          payload1->size == kExportPayload1Size && (payload1->offset % kFourByteAlignment) != 0U &&
          payload1->aligned == 1U);
    const uasset_alignment_span_info* thumb0 =
        find_span(spans, UASSET_ALIGNMENT_SPAN_THUMBNAIL_PAYLOAD, 0U);
    const uasset_alignment_span_info* thumb1 =
        find_span(spans, UASSET_ALIGNMENT_SPAN_THUMBNAIL_PAYLOAD, 1U);
    CHECK(thumb0 != nullptr && thumb0->offset == kThumbnailPayload0Offset);
    CHECK(thumb1 != nullptr && thumb1->offset == kThumbnailPayload1Offset &&
          (thumb1->offset % kFourByteAlignment) != 0U && thumb1->aligned == 1U);
    CHECK(find_span(spans, UASSET_ALIGNMENT_SPAN_SOFT_OBJECT_PATHS, 0U) == nullptr);
    CHECK(find_span(spans, UASSET_ALIGNMENT_SPAN_METADATA, 0U) == nullptr);

    uasset_alignment_report_info public_report{};
    uasset_error error{};
    CHECK(uasset_package_get_alignment_report(&handle, &public_report, &error) == UASSET_OK);
    CHECK(public_report.struct_size == sizeof(public_report));
    CHECK(public_report.applicable == 1U && public_report.alignment_checks_passed == 1U);
    CHECK(public_report.offset_table_present == 1U && public_report.offset_table_block_count == 2U);
    CHECK(public_report.alignment_padding_count == 1U &&
          public_report.span_count == kExpectedSpanCount);
    CHECK(public_report.file_size == kFileSize);
    CHECK(public_report.summary_end_offset == kSummaryEnd);
    CHECK(public_report.offset_table_offset == kPrimaryOffset);
    CHECK(public_report.offset_table_end_offset == kPrimaryOffset + kTableBlockBytes);
    CHECK(public_report.bulk_data_start_offset == kBulkStartOffset);
    CHECK(uasset_package_validate_alignment(&handle, &error) == UASSET_OK);
    CHECK(handle.package.original_bytes.copy() == original);
}

void test_unspecified_gap_not_classified_as_padding() {
    libuasset::Package package = make_source_package(kSummaryEnd, kAlignedPadPrimaryOffset, true);
    const libuasset::AlignmentReport report = libuasset::inspect_package_alignment(package);
    CHECK(report.applicable && report.alignment_checks_passed);
    CHECK(report.alignment_padding_count == 0U);
    CHECK(report.offset_table_offset == kAlignedPadPrimaryOffset);
    bool has_padding = false;
    for (const libuasset::AlignmentSpan& span : report.spans) {
        if (span.kind == libuasset::AlignmentSpanKind::offset_table_padding) {
            has_padding = true;
        }
    }
    CHECK(!has_padding);
    CHECK(libuasset::validate_package_alignment(package).has_value());
}

void test_misaligned_offset_table_rejected_by_validation() {
    libuasset::Package package = make_source_package(kSummaryEnd, kMisalignedPrimaryOffset, true);
    const libuasset::AlignmentReport report = libuasset::inspect_package_alignment(package);
    CHECK(report.applicable && !report.alignment_checks_passed);
    CHECK(report.alignment_padding_count == 0U);
    const libuasset::Status status = libuasset::validate_package_alignment(package);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(status.error().offset == kMisalignedPrimaryOffset);
    }

    uasset_package handle{};
    handle.package = std::move(package);
    const std::vector<uasset_alignment_span_info> spans = read_spans(&handle);
    const uasset_alignment_span_info* primary =
        find_span(spans, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY, 0U);
    CHECK(primary != nullptr && primary->offset == kMisalignedPrimaryOffset &&
          primary->requirement == UASSET_ALIGNMENT_REQUIREMENT_4_BYTE && primary->aligned == 0U);
    uasset_error error{};
    CHECK(uasset_package_validate_alignment(&handle, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.offset == kMisalignedPrimaryOffset);
}

void test_invalid_arguments_and_non_source_package() {
    libuasset::Package empty;
    empty.programmatic = true;
    uasset_package handle{};
    handle.package = std::move(empty);
    CHECK(uasset_package_alignment_span_count(&handle) == 0U);
    CHECK(uasset_package_alignment_span_count(nullptr) == 0U);
    uasset_alignment_span_info span{};
    std::memset(&span, 0x5A, sizeof(span));
    const uasset_alignment_span_info sentinel_span = span;
    uasset_error error{};
    CHECK(uasset_package_get_alignment_span(nullptr, 0U, &span, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&span, &sentinel_span, sizeof(span)) == 0);
    CHECK(uasset_package_get_alignment_span(nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_alignment_report_info report{};
    std::memset(&report, 0x5A, sizeof(report));
    const uasset_alignment_report_info sentinel_report = report;
    CHECK(uasset_package_get_alignment_report(nullptr, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&report, &sentinel_report, sizeof(report)) == 0);
    CHECK(uasset_package_get_alignment_report(nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_alignment(nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_package_get_alignment_report(&handle, &report, &error) == UASSET_OK);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.applicable == 0U && report.alignment_checks_passed == 0U);
    CHECK(report.offset_table_present == 0U && report.span_count == 0U);
    CHECK(report.file_size == 0U && report.summary_end_offset == 0U);
    CHECK(report.bulk_data_start_offset == -1);
    CHECK(uasset_package_get_alignment_span(&handle, 0U, &span, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&span, &sentinel_span, sizeof(span)) == 0);
    CHECK(uasset_package_validate_alignment(&handle, &error) == UASSET_OK);

    libuasset::Package source = make_source_package(kSummaryEnd, kPrimaryOffset, true);
    uasset_package source_handle{};
    source_handle.package = std::move(source);
    CHECK(uasset_package_get_alignment_span(&source_handle, 18U, &span, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_alignment_span_count(&source_handle) == kExpectedSpanCount);
}

} // namespace

int main() {
    test_span_inspection_and_report();
    test_unspecified_gap_not_classified_as_padding();
    test_misaligned_offset_table_rejected_by_validation();
    test_invalid_arguments_and_non_source_package();
    if (GFailures == 0) {
        std::printf("[PASS] unit.alignment_inspection\n");
        return 0;
    }
    std::fprintf(stderr, "%d alignment inspection check(s) failed\n", GFailures);
    return 1;
}

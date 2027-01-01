// SPDX-License-Identifier: MPL-2.0

#include "package/package_section_validation.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "package/package.h"
#include "package/package_sections.h"

namespace libuasset {

namespace {

/** ELocMetadataType discriminator values documented by specification 18. */
constexpr std::int32_t GLocMetadataNoneType = 0;
constexpr std::int32_t GLocMetadataBoolType = 1;
constexpr std::int32_t GLocMetadataStringType = 2;
constexpr std::int32_t GLocMetadataArrayType = 3;
constexpr std::int32_t GLocMetadataObjectType = 4;

static_assert(GLocMetadataNoneType == 0 && GLocMetadataBoolType == 1 &&
                  GLocMetadataStringType == 2 && GLocMetadataArrayType == 3 &&
                  GLocMetadataObjectType == 4,
              "LocMetadata type discriminators must match specification 18");

/** Fixed serialized header size of one FObjectThumbnail payload. */
constexpr std::uint64_t GThumbnailPayloadHeaderSize = 12U;

/** Named offset-table row FourCC values documented by specification 02. */
constexpr std::array<char, 4> GRowNameMap = {'n', 'm', 'a', 'p'};
constexpr std::array<char, 4> GRowSoftObjectPaths = {'s', 'o', 'b', 'j'};
constexpr std::array<char, 4> GRowGatherableText = {'t', 'e', 'x', 't'};
constexpr std::array<char, 4> GRowImportMap = {'i', 'm', 'a', 'p'};
constexpr std::array<char, 4> GRowExportMap = {'e', 'm', 'a', 'p'};
constexpr std::array<char, 4> GRowDependsMap = {'d', 'm', 'a', 'p'};
constexpr std::array<char, 4> GRowSoftPackageRefs = {'s', 'r', 'e', 'f'};
constexpr std::array<char, 4> GRowExportPayloads = {'u', 'e', 'x', 'p'};
constexpr std::array<char, 4> GRowBulkData = {'b', 'u', 'l', 'k'};

/** Serialized size of the trailing package end tag in bytes. */
constexpr std::uint64_t GOffsetTableEndTagSize = 4U;

/** Builds a malformed-structure validation error with path and limit fields. */
Error section_validation_error(std::string message, std::string_view section, std::string_view path,
                               std::string limit, std::uint64_t offset, bool has_offset) {
    Error error =
        make_error(ErrorCategory::malformed_structure, std::move(message), std::string(section));
    error.path = std::string(path);
    error.limit = std::move(limit);
    if (has_offset) {
        error.offset = offset;
        error.has_offset = true;
    }
    return error;
}

} // namespace

Status validate_section_field_offset(std::int32_t offset, std::uint64_t header_limit,
                                     std::string_view section, std::string_view field) {
    if (offset < 0) {
        return std::unexpected(section_validation_error(std::string(field) + " is negative (" +
                                                            std::to_string(offset) + ")",
                                                        section, field, "minimum=0", 0U, false));
    }
    if (offset != 0 && static_cast<std::uint64_t>(offset) > header_limit) {
        const std::uint64_t value = static_cast<std::uint64_t>(offset);
        return std::unexpected(section_validation_error(
            std::string(field) + " " + std::to_string(value) + " is outside the header limit " +
                std::to_string(header_limit),
            section, field, "maximum=header_limit=" + std::to_string(header_limit), value, true));
    }
    return {};
}

Status validate_nonnegative_section_count(std::int32_t count, std::string_view section,
                                          std::string_view field) {
    if (count < 0) {
        return std::unexpected(section_validation_error(std::string(field) + " is negative (" +
                                                            std::to_string(count) + ")",
                                                        section, field, "minimum=0", 0U, false));
    }
    return {};
}

Status validate_section_unsigned_field_offset(std::uint64_t offset, std::uint64_t header_limit,
                                              std::string_view section, std::string_view field) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            section_validation_error(std::string(field) + " " + std::to_string(offset) +
                                         " is negative or exceeds the signed int32 offset range",
                                     section, field, "range=0..2147483647", offset, true));
    }
    return validate_section_field_offset(static_cast<std::int32_t>(offset), header_limit, section,
                                         field);
}

Status validate_section_count_limit(std::int32_t count, std::uint64_t max_entries,
                                    std::string_view section, std::string_view field) {
    const Status nonnegative = validate_nonnegative_section_count(count, section, field);
    if (!nonnegative) {
        return nonnegative;
    }
    const std::uint64_t value = static_cast<std::uint64_t>(count);
    if (value > max_entries) {
        return std::unexpected(section_validation_error(
            std::string(field) + " " + std::to_string(value) + " exceeds configured limit " +
                std::to_string(max_entries),
            section, field, "maximum=" + std::to_string(max_entries), 0U, false));
    }
    return {};
}

Status validate_section_range_bounds(std::uint64_t offset, std::uint64_t length,
                                     std::uint64_t limit, std::string_view section,
                                     std::string_view field) {
    if (offset > limit) {
        return std::unexpected(section_validation_error(
            std::string(field) + " offset " + std::to_string(offset) +
                " exceeds containing limit " + std::to_string(limit),
            section, field, "maximum=" + std::to_string(limit), offset, true));
    }
    if (length > limit - offset) {
        return std::unexpected(section_validation_error(
            std::string(field) + " span [" + std::to_string(offset) + ", +" +
                std::to_string(length) + ") exceeds containing limit " + std::to_string(limit),
            section, field,
            "maximum=" + std::to_string(length > limit - offset ? limit - offset : 0U), offset,
            true));
    }
    return {};
}

std::uint64_t section_upper_bound(std::uint64_t section_offset, std::uint64_t header_limit,
                                  std::span<const std::uint64_t> section_starts) {
    std::uint64_t bound = header_limit;
    for (std::uint64_t start : section_starts) {
        if (start > section_offset && start < bound) {
            bound = start;
        }
    }
    return bound;
}

Status validate_unsectioned_offset(std::uint64_t offset, std::uint64_t lower_limit,
                                   std::uint64_t header_limit,
                                   std::span<const std::uint64_t> section_starts,
                                   std::string_view section) {
    if (offset < lower_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(section) + " offset " +
                                              std::to_string(offset) +
                                              " lies inside the package summary",
                                          std::string(section), offset));
    }
    if (offset > header_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(section) + " offset " +
                                              std::to_string(offset) + " is outside the header",
                                          std::string(section), offset));
    }
    std::uint32_t matches = 0U;
    for (std::uint64_t start : section_starts) {
        if (start == offset) {
            ++matches;
        }
    }
    if (matches != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(section) + " offset " +
                                              std::to_string(offset) + " aliases an active section",
                                          std::string(section), offset));
    }
    return {};
}

Status validate_loc_metadata_value_type(std::int32_t type, std::uint64_t offset) {
    constexpr const char* kLocMetadataSection = "loc-metadata";
    constexpr const char* kLocMetadataPath = "LocMetadataValue.Type";
    constexpr const char* kLocMetadataLimit = "Boolean=1|String=2|Array=3|Object=4";
    if (type == GLocMetadataNoneType) {
        return std::unexpected(section_validation_error(
            "LocMetadata value type None (0) is invalid on load", kLocMetadataSection,
            kLocMetadataPath, kLocMetadataLimit, offset, true));
    }
    if (type < GLocMetadataBoolType || type > GLocMetadataObjectType) {
        return std::unexpected(section_validation_error(
            "LocMetadata value type " + std::to_string(type) +
                " is outside the supported range [1,4]",
            kLocMetadataSection, kLocMetadataPath, kLocMetadataLimit, offset, true));
    }
    return {};
}

Status validate_thumbnail_section_structure(const ThumbnailSection& section) {
    constexpr const char* kThumbnailSection = "thumbnails";
    if (!section.present) {
        return {};
    }
    if (section.entries.empty()) {
        return {};
    }
    if (section.offset == 0U) {
        return std::unexpected(section_validation_error(
            "Thumbnail table offset is zero while thumbnail entries are present", kThumbnailSection,
            "ThumbnailTableOffset", "nonzero-required-for-present-table", 0U, false));
    }
    for (std::size_t index = 0U; index < section.entries.size(); ++index) {
        const ThumbnailTableEntry& entry = section.entries[index];
        const ObjectThumbnail& thumbnail = entry.thumbnail;
        const std::string path_prefix = "thumbnails[" + std::to_string(index) + "]";
        if (thumbnail.width < 0) {
            return std::unexpected(section_validation_error(
                path_prefix + ".ImageWidth is negative (" + std::to_string(thumbnail.width) + ")",
                kThumbnailSection, path_prefix + ".ImageWidth", "minimum=0",
                entry.original_payload_offset, true));
        }
        if (thumbnail.height < 0) {
            return std::unexpected(section_validation_error(
                path_prefix + ".ImageHeight is negative after normalization (" +
                    std::to_string(thumbnail.height) + ")",
                kThumbnailSection, path_prefix + ".ImageHeight", "minimum=0",
                entry.original_payload_offset, true));
        }
        if ((thumbnail.width == 0) != (thumbnail.height == 0)) {
            return std::unexpected(section_validation_error(
                path_prefix + " has mismatched zero width/height (" +
                    std::to_string(thumbnail.width) + "x" + std::to_string(thumbnail.height) + ")",
                kThumbnailSection, path_prefix + ".ImageWidth/ImageHeight",
                "zero-width-and-height-paired", entry.original_payload_offset, true));
        }
        if (thumbnail.width == 0 && !thumbnail.compressed_data.empty()) {
            return std::unexpected(section_validation_error(
                path_prefix + " has zero dimensions but carries " +
                    std::to_string(thumbnail.compressed_data.size()) + " image bytes",
                kThumbnailSection, path_prefix + ".CompressedImageData",
                "empty-when-zero-dimensions", entry.original_payload_offset, true));
        }
        if (entry.original_payload_offset == 0U) {
            return std::unexpected(section_validation_error(
                path_prefix + ".FileOffset must be nonzero for a stored thumbnail payload",
                kThumbnailSection, path_prefix + ".FileOffset", "minimum=1",
                entry.original_payload_offset, true));
        }
        if (entry.original_payload_size < GThumbnailPayloadHeaderSize) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload size " + std::to_string(entry.original_payload_size) +
                    " is smaller than the fixed thumbnail header",
                kThumbnailSection, path_prefix + ".FileOffset",
                "minimum=" + std::to_string(GThumbnailPayloadHeaderSize),
                entry.original_payload_offset, true));
        }
        const std::uint64_t max_offset =
            std::numeric_limits<std::uint64_t>::max() - entry.original_payload_size;
        if (entry.original_payload_offset > max_offset) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload range overflows 64-bit offsets", kThumbnailSection,
                path_prefix + ".FileOffset", "checked-range", entry.original_payload_offset, true));
        }
        const std::uint64_t payload_end =
            entry.original_payload_offset + entry.original_payload_size;
        if (entry.original_payload_offset >= section.offset || payload_end > section.offset) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload range [" + std::to_string(entry.original_payload_offset) +
                    ", " + std::to_string(payload_end) + ") is not before ThumbnailTableOffset " +
                    std::to_string(section.offset),
                kThumbnailSection, path_prefix + ".FileOffset", "payload-range-before-table-offset",
                entry.original_payload_offset, true));
        }
    }
    return {};
}

namespace {

/** Known section-row families interpreted by the offset-table span validator. */
enum class OffsetRowKind : std::uint8_t {
    unknown = 0,
    name_map,
    soft_object_paths,
    gatherable_text,
    imports,
    exports,
    depends,
    soft_package_references,
    export_payloads,
    bulk_data,
};

/** Classifies one offset-table row by its documented FourCC. */
OffsetRowKind classify_offset_row(const OffsetTableRow& row) noexcept {
    if (row.fourcc == GRowNameMap) {
        return OffsetRowKind::name_map;
    }
    if (row.fourcc == GRowSoftObjectPaths) {
        return OffsetRowKind::soft_object_paths;
    }
    if (row.fourcc == GRowGatherableText) {
        return OffsetRowKind::gatherable_text;
    }
    if (row.fourcc == GRowImportMap) {
        return OffsetRowKind::imports;
    }
    if (row.fourcc == GRowExportMap) {
        return OffsetRowKind::exports;
    }
    if (row.fourcc == GRowDependsMap) {
        return OffsetRowKind::depends;
    }
    if (row.fourcc == GRowSoftPackageRefs) {
        return OffsetRowKind::soft_package_references;
    }
    if (row.fourcc == GRowExportPayloads) {
        return OffsetRowKind::export_payloads;
    }
    if (row.fourcc == GRowBulkData) {
        return OffsetRowKind::bulk_data;
    }
    return OffsetRowKind::unknown;
}

/** Returns the printable FourCC text of one offset-table row. */
std::string offset_row_fourcc(const OffsetTableRow& row) {
    return std::string(row.fourcc.data(), row.fourcc.size());
}

/** Builds a structured malformed error for one offset-table row. */
Error offset_row_error(std::size_t index, const OffsetTableRow& row, std::string message,
                       std::string field, std::string limit) {
    const std::uint64_t wire_offset = row.wire_offset != 0U ? row.wire_offset : row.offset;
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message), "offset-table",
                             wire_offset);
    error.path = "offset-table.rows[" + std::to_string(index) + "]." + std::move(field);
    error.limit = std::move(limit);
    error.no_output = true;
    return error;
}

/** Formats an expected/actual span pair for structured limits. */
std::string span_limit(std::uint64_t expected_offset, std::uint64_t expected_end,
                       const OffsetTableRow& row) {
    return "expected_offset=" + std::to_string(expected_offset) +
           "|expected_end=" + std::to_string(expected_end) +
           "|actual_offset=" + std::to_string(row.offset) +
           "|actual_end=" + std::to_string(row.offset + row.size);
}

/** Validates one known header-section row against its decoded range. */
Status validate_header_offset_row(const OffsetTableRow& row, std::size_t index,
                                  std::string_view section_name, const SectionRange& range,
                                  bool included) {
    if (!included || row.size == 0U) {
        return {};
    }
    const std::string fourcc = offset_row_fourcc(row);
    if (range.end < range.offset) {
        return std::unexpected(offset_row_error(index, row,
                                                "Offset table row '" + fourcc +
                                                    "' targets an inverted " +
                                                    std::string(section_name) + " range",
                                                "Span", "decoded_range_end>=decoded_range_offset"));
    }
    if (!range.present || range.end == range.offset) {
        return std::unexpected(
            offset_row_error(index, row,
                             "Offset table row '" + fourcc + "' has a nonempty span for absent " +
                                 std::string(section_name) + " section",
                             "Span",
                             "expected=absent|actual_offset=" + std::to_string(row.offset) +
                                 "|actual_end=" + std::to_string(row.offset + row.size)));
    }
    if (row.offset != range.offset || row.size != range.size()) {
        return std::unexpected(offset_row_error(
            index, row,
            "Offset table row '" + fourcc + "' span [" + std::to_string(row.offset) + ", " +
                std::to_string(row.offset + row.size) + ") does not match decoded " +
                std::string(section_name) + " span [" + std::to_string(range.offset) + ", " +
                std::to_string(range.end) + ")",
            "Span", span_limit(range.offset, range.end, row)));
    }
    return {};
}

/** Validates the uexp row against the combined decoded export-payload spans. */
Status validate_export_payload_offset_row(const Package& package, const OffsetTableRow& row,
                                          std::size_t index, bool included) {
    if (!included || row.size == 0U) {
        return {};
    }
    const ExportTable& exports = package.exports;
    bool has_payload = false;
    std::uint64_t min_offset = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_end = 0U;
    for (const ExportEntry& entry : exports) {
        if (entry.serial_offset < 0 || entry.serial_size < 0) {
            return std::unexpected(offset_row_error(
                index, row,
                "Offset table row 'uexp' cannot be matched because an export has a "
                "negative SerialOffset or SerialSize",
                "Span", "export_serial_offset>=0|export_serial_size>=0"));
        }
        if (entry.serial_size == 0) {
            continue;
        }
        const std::uint64_t offset = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
        if (offset > std::numeric_limits<std::uint64_t>::max() - size) {
            return std::unexpected(offset_row_error(
                index, row, "Export payload span overflows 64-bit offsets while validating 'uexp'",
                "Span", "checked-64-bit-range"));
        }
        const std::uint64_t end = offset + size;
        min_offset = std::min(min_offset, offset);
        max_end = std::max(max_end, end);
        has_payload = true;
    }
    if (!has_payload) {
        return std::unexpected(offset_row_error(
            index, row,
            "Offset table row 'uexp' has a nonempty span but no export payload bytes "
            "are decoded",
            "Span",
            "expected=absent|actual_offset=" + std::to_string(row.offset) +
                "|actual_end=" + std::to_string(row.offset + row.size)));
    }
    if (row.offset != min_offset || row.size != max_end - min_offset) {
        return std::unexpected(
            offset_row_error(index, row,
                             "Offset table row 'uexp' span [" + std::to_string(row.offset) + ", " +
                                 std::to_string(row.offset + row.size) +
                                 ") does not match the decoded export payload span [" +
                                 std::to_string(min_offset) + ", " + std::to_string(max_end) + ")",
                             "Span", span_limit(min_offset, max_end, row)));
    }
    return {};
}

/** Validates the bulk row against the decoded bulk/tail region boundaries. */
Status validate_bulk_offset_row(const Package& package, const OffsetTableRow& row,
                                std::size_t index, bool included) {
    if (!included || row.size == 0U) {
        return {};
    }
    const std::int64_t bulk_start = package.summary.bulk_data_start_offset;
    if (bulk_start <= 0) {
        return std::unexpected(offset_row_error(
            index, row,
            "Offset table row 'bulk' has a nonempty span but BulkDataStartOffset is an "
            "absent/zero sentinel",
            "Span",
            "BulkDataStartOffset>=1|expected=absent|actual_offset=" + std::to_string(row.offset) +
                "|actual_end=" + std::to_string(row.offset + row.size)));
    }
    const std::uint64_t start = static_cast<std::uint64_t>(bulk_start);
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    std::uint64_t data_end = package.end_tag_offset != 0U ? package.end_tag_offset : file_size;
    if (file_size != 0U && data_end > file_size) {
        data_end = file_size;
    }
    for (const OffsetTableRange& range : package.offset_table.table_ranges) {
        if (range.offset >= start && range.offset < data_end) {
            data_end = range.offset;
        }
    }
    if (data_end <= start) {
        return std::unexpected(offset_row_error(
            index, row,
            "Offset table row 'bulk' has a nonempty span but the decoded bulk/tail region is "
            "empty or inverted",
            "Span",
            "expected=absent|BulkDataStartOffset=" + std::to_string(start) + "|data_end=" +
                std::to_string(data_end) + "|actual_offset=" + std::to_string(row.offset) +
                "|actual_end=" + std::to_string(row.offset + row.size)));
    }
    if (row.offset != start || row.size != data_end - start) {
        return std::unexpected(
            offset_row_error(index, row,
                             "Offset table row 'bulk' span [" + std::to_string(row.offset) + ", " +
                                 std::to_string(row.offset + row.size) +
                                 ") does not match the decoded bulk/tail span [" +
                                 std::to_string(start) + ", " + std::to_string(data_end) + ")",
                             "Span", span_limit(start, data_end, row)));
    }
    return {};
}

/** Half-open span used for known-row overlap detection. */
struct ValidatedRowSpan {
    std::uint64_t offset = 0;
    std::uint64_t end = 0;
    std::size_t index = 0;
    OffsetRowKind kind = OffsetRowKind::unknown;
};

} // namespace

Status validate_offset_table_row_spans(const Package& package,
                                       const OffsetTableValidationScope& scope) {
    if (!package.offset_table.present || package.offset_table.rows.empty()) {
        return {};
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    std::uint64_t tag_extent = 0U;
    if (package.end_tag_offset != 0U &&
        package.end_tag_offset <=
            std::numeric_limits<std::uint64_t>::max() - GOffsetTableEndTagSize) {
        tag_extent = package.end_tag_offset + GOffsetTableEndTagSize;
    }
    const std::uint64_t extent = std::max(file_size, tag_extent);
    for (std::size_t index = 0U; index < package.offset_table.rows.size(); ++index) {
        const OffsetTableRow& row = package.offset_table.rows[index];
        if (row.fourcc == std::array<char, 4>{}) {
            continue;
        }
        if (row.size == 0U) {
            continue;
        }
        if (row.offset > std::numeric_limits<std::uint64_t>::max() - row.size) {
            return std::unexpected(offset_row_error(index, row,
                                                    "Offset table row '" + offset_row_fourcc(row) +
                                                        "' span overflows 64-bit offsets",
                                                    "Span", "checked-64-bit-range"));
        }
        if (extent != 0U && (row.offset > extent || row.size > extent - row.offset)) {
            return std::unexpected(offset_row_error(
                index, row,
                "Offset table row '" + offset_row_fourcc(row) + "' span exceeds package bounds",
                "Span",
                "file_extent=" + std::to_string(extent) +
                    "|minimum_offset=0|maximum_end=" + std::to_string(extent)));
        }
    }
    for (std::size_t index = 0U; index < package.offset_table.rows.size(); ++index) {
        const OffsetTableRow& row = package.offset_table.rows[index];
        switch (classify_offset_row(row)) {
        case OffsetRowKind::name_map: {
            const Status status = validate_header_offset_row(row, index, "name table",
                                                             package.name_range, scope.name);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::soft_object_paths: {
            const Status status = validate_header_offset_row(
                row, index, "soft object paths", package.soft_path_range, scope.soft_object_paths);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::gatherable_text: {
            const Status status = validate_header_offset_row(
                row, index, "gatherable text", package.gatherable_range, scope.gatherable_text);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::imports: {
            const Status status = validate_header_offset_row(row, index, "import table",
                                                             package.import_range, scope.imports);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::exports: {
            const Status status = validate_header_offset_row(row, index, "export table",
                                                             package.export_range, scope.exports);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::depends: {
            const Status status = validate_header_offset_row(row, index, "depends map",
                                                             package.depends_range, scope.depends);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::soft_package_references: {
            const Status status =
                validate_header_offset_row(row, index, "soft package references",
                                           package.soft_ref_range, scope.soft_package_references);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::export_payloads: {
            const Status status =
                validate_export_payload_offset_row(package, row, index, scope.export_payloads);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::bulk_data: {
            const Status status = validate_bulk_offset_row(package, row, index, scope.bulk_data);
            if (!status) {
                return status;
            }
            break;
        }
        case OffsetRowKind::unknown:
            break;
        }
    }
    std::vector<ValidatedRowSpan> spans;
    spans.reserve(package.offset_table.rows.size());
    for (std::size_t index = 0U; index < package.offset_table.rows.size(); ++index) {
        const OffsetTableRow& row = package.offset_table.rows[index];
        const OffsetRowKind kind = classify_offset_row(row);
        if (kind == OffsetRowKind::unknown || row.fourcc == std::array<char, 4>{} ||
            row.size == 0U) {
            continue;
        }
        spans.push_back(ValidatedRowSpan{row.offset, row.offset + row.size, index, kind});
    }
    std::sort(spans.begin(), spans.end(),
              [](const ValidatedRowSpan& left, const ValidatedRowSpan& right) {
                  return left.offset < right.offset ||
                         (left.offset == right.offset && left.index < right.index);
              });
    for (std::size_t position = 1U; position < spans.size(); ++position) {
        const ValidatedRowSpan& previous = spans[position - 1U];
        const ValidatedRowSpan& current = spans[position];
        if (current.offset < previous.end) {
            const OffsetTableRow& current_row = package.offset_table.rows[current.index];
            return std::unexpected(offset_row_error(
                current.index, current_row,
                "Offset table rows " + std::to_string(previous.index) + " and " +
                    std::to_string(current.index) + " overlap at offset " +
                    std::to_string(current.offset),
                "Span",
                "nonoverlapping|previous=[" + std::to_string(previous.offset) + ", " +
                    std::to_string(previous.end) + ")|actual=[" + std::to_string(current.offset) +
                    ", " + std::to_string(current.end) + ")"));
        }
    }
    return {};
}

} // namespace libuasset

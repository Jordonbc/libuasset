// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "core/error.h"

namespace libuasset {

struct Package;
struct ThumbnailSection;

/**
 * Selects which offset-table row families are validated against decoded ranges.
 *
 * Selective section inspection may load only a subset of package sections; a
 * family must be disabled when its decoded range was not produced by the
 * current read. Full package loads and layered validation reports enable all
 * families.
 */
struct OffsetTableValidationScope {
    /** Validate the nmap row against the decoded name-table range. */
    bool name = true;
    /** Validate the sobj row against the decoded soft-object-path range. */
    bool soft_object_paths = true;
    /** Validate the text row against the decoded gatherable-text range. */
    bool gatherable_text = true;
    /** Validate the imap row against the decoded import-table range. */
    bool imports = true;
    /** Validate the emap row against the decoded export-table range. */
    bool exports = true;
    /** Validate the dmap row against the decoded depends-map range. */
    bool depends = true;
    /** Validate the sref row against the decoded soft-package-reference range. */
    bool soft_package_references = true;
    /** Validate the uexp row against the combined decoded export-payload spans. */
    bool export_payloads = true;
    /** Validate the bulk row against the bulk/tail region boundaries. */
    bool bulk_data = true;
};

/**
 * Validates an optional signed section offset against header bounds.
 *
 * A zero offset means the section is absent and is accepted. Negative offsets
 * and positive offsets beyond header_limit are rejected as malformed.
 *
 * @param offset Section offset read from the summary.
 * @param header_limit End of the package header region.
 * @param section Logical section name used in diagnostics.
 * @param field Summary or structure field name used in diagnostics.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_section_field_offset(std::int32_t offset, std::uint64_t header_limit,
                                     std::string_view section, std::string_view field);

/**
 * Validates that a section count or table-size count is nonnegative.
 *
 * @param count Signed count value.
 * @param section Logical section name used in diagnostics.
 * @param field Field name used in diagnostics.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_nonnegative_section_count(std::int32_t count, std::string_view section,
                                          std::string_view field);

/**
 * Validates an unsigned section offset that originated from a signed summary field.
 *
 * Values above INT32_MAX indicate a negative signed field after widening and are
 * rejected; otherwise bounds are checked like validate_section_field_offset.
 */
Status validate_section_unsigned_field_offset(std::uint64_t offset, std::uint64_t header_limit,
                                              std::string_view section, std::string_view field);

/**
 * Validates a signed section count against zero and a configured maximum.
 *
 * Negative counts and counts above max_entries are rejected with structured
 * path and limit diagnostics.
 */
Status validate_section_count_limit(std::int32_t count, std::uint64_t max_entries,
                                    std::string_view section, std::string_view field);

/**
 * Validates that offset + length fits within a containing limit without overflow.
 *
 * Offsets beyond limit and ranges crossing limit are rejected as malformed.
 */
Status validate_section_range_bounds(std::uint64_t offset, std::uint64_t length,
                                     std::uint64_t limit, std::string_view section,
                                     std::string_view field);

/**
 * Returns the smallest active section start strictly after section_offset.
 *
 * Returns header_limit when no active start lies between section_offset and
 * header_limit.
 *
 * @param section_offset Offset whose next active boundary is requested.
 * @param header_limit Fallback upper bound.
 * @param section_starts Active section starts.
 * @return Smallest matching active start or header_limit.
 */
std::uint64_t section_upper_bound(std::uint64_t section_offset, std::uint64_t header_limit,
                                  std::span<const std::uint64_t> section_starts);

/**
 * Validates an indirectly referenced section offset against known lower and
 * upper bounds and active section starts.
 *
 * @param offset Indirect offset to validate.
 * @param lower_limit Minimum permitted offset.
 * @param header_limit Maximum permitted offset.
 * @param section_starts Active section starts that offset must not alias.
 * @param section Section name used in diagnostics.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_unsectioned_offset(std::uint64_t offset, std::uint64_t lower_limit,
                                   std::uint64_t header_limit,
                                   std::span<const std::uint64_t> section_starts,
                                   std::string_view section);

/**
 * Validates an ELocMetadataType discriminator decoded inside a metadata object.
 *
 * Accepted values are Boolean (1), String (2), Array (3) and Object (4).
 * None (0) and values outside the documented range are rejected as malformed.
 *
 * @param type Decoded metadata value type.
 * @param offset Byte offset of the type field in the package buffer.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_loc_metadata_value_type(std::int32_t type, std::uint64_t offset);

/**
 * Validates decoded thumbnail payload dimensions and table-relative placement.
 *
 * Thumbnail payloads must precede the table at ThumbnailTableOffset. Width and
 * height are nonnegative after JPEG height normalization; zero dimensions must
 * appear together as the no-image marker and must not carry image bytes.
 *
 * @param section Decoded thumbnail section.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_thumbnail_section_structure(const ThumbnailSection& section);

/**
 * Validates all physical primary/overflow offset-table block spans.
 *
 * Each block must be a non-inverted, in-bounds span that does not overlap the
 * package summary, decoded header sections, thumbnail payloads, export payload
 * spans (current or preserved original offsets), package end tag, trailer, or
 * another offset-table block. Zero-length blocks are ignored.
 *
 * @param package Package supplying decoded offset-table blocks and package layout.
 * @return Empty Status when consistent, or malformed_structure Error with
 *         offset-table range path, conflict limit and file offset.
 */
Status validate_offset_table_physical_ranges(const Package& package);

/**
 * Validates decoded offset-table row spans against decoded package ranges.
 *
 * Known FourCC rows must match their corresponding decoded header section,
 * combined export payload span or bulk/tail region exactly. Zero-size rows are
 * treated as empty placeholders; unknown FourCC rows remain subject only to
 * the file-bounds validation performed while decoding the table. Inverted,
 * overlapping, out-of-bounds and wrong spans produce structured malformed
 * errors with row path, expected range limit and file offset.
 *
 * @param package Package supplying the decoded offset table and section ranges.
 * @param scope Selects the row families whose decoded ranges are available.
 * @return Empty Status when consistent, or malformed_structure Error.
 */
Status validate_offset_table_row_spans(const Package& package,
                                       const OffsetTableValidationScope& scope = {});

} // namespace libuasset

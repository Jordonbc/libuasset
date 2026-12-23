#pragma once

#include <cstdint>
#include <string_view>

#include "error.h"

namespace libuasset {

struct ThumbnailSection;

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

} // namespace libuasset

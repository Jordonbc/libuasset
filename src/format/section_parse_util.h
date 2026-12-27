// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_sections.h"

namespace libuasset {

/**
 * Reads a signed 32-bit section entry count and validates it as non-negative
 * and at most limits.max_section_entries.
 *
 * @param reader Reader positioned at the count.
 * @param count Receives the decoded count on success.
 * @param section Section name used in diagnostics.
 * @param limits Parsing limits.
 * @return Empty Status on success, or malformed_structure Error.
 */
Status read_limited_count(BinaryReader& reader, std::int32_t& count, std::string_view section,
                          const ParseLimits& limits);
/**
 * Reads a signed 32-bit collection count with reusable bounded validation.
 *
 * Rejects negative counts, counts above max_entries, and counts whose minimum
 * serialized span (count * min_element_bytes, checked overflow-safely) exceeds
 * remaining input.
 *
 * @param reader Reader positioned at the count.
 * @param count Receives the decoded count on success.
 * @param min_element_bytes Minimum serialized bytes per element (zero allowed).
 * @param max_entries Maximum allowed entry count.
 * @param section Section name used in diagnostics.
 * @return Empty Status on success, or malformed_structure Error.
 */
Status read_bounded_collection_count(BinaryReader& reader, std::int32_t& count,
                                     std::uint64_t min_element_bytes, std::size_t max_entries,
                                     std::string_view section);

/**
 * Combines a high byte and low uint32 into a 40-bit unsigned value.
 */
std::uint64_t combine_40(std::uint8_t high, std::uint32_t low) noexcept;
/**
 * Reads a big-endian uint32 from bytes at offset without bounds checking.
 */
std::uint32_t read_big_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept;
/**
 * Reads a big-endian uint64 from bytes at offset without bounds checking.
 */
std::uint64_t read_big_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept;

/**
 * Reads a serialized TBitArray from the reader.
 *
 * Validates non-negative/expected bit count, word bounds, and warns when
 * unused slack bits in the final word are nonzero.
 *
 * @param reader Reader positioned at the bit array.
 * @param array Receives the decoded bit array.
 * @param expected_bits Expected NumBits, or negative to skip the check.
 * @param section Section name used in diagnostics.
 * @param limits Parsing limits.
 * @param diagnostics Receives non-fatal warnings.
 * @return Empty Status on success, or malformed_structure Error.
 */
Status read_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                      std::string_view section, const ParseLimits& limits,
                      Diagnostics& diagnostics);
/**
 * Serializes a TBitArray, masking unused bits in the final word.
 *
 * @param writer Destination writer.
 * @param array Bit array to serialize; must have non-negative num_bits and
 *        enough words for the bit count.
 * @param section Section name used in diagnostics.
 * @return Empty Status on success, or invalid_argument Error.
 */
Status write_bit_array(BinaryWriter& writer, const BitArray& array, std::string_view section);

} // namespace libuasset

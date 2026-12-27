// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "package/package_summary.h"

namespace libuasset {

/** Size of the stored SavedHash BLAKE3 prefix in bytes. */
inline constexpr std::size_t kSavedHashSize = 20U;

/**
 * Stored SavedHash field location and coverage range.
 *
 * Specifications/03-Package-Summary.md section 8 defines coverage as
 * [0, coverage_end) where coverage_end is PayloadTocOffset when a trailer is
 * present and the file size otherwise.
 */
struct SavedHashCoverage {
    /** True when the summary carries a SavedHash field. */
    bool present = false;
    /** True when field_offset and coverage_end are valid for the file size. */
    bool valid = false;
    /** File offset of the stored SavedHash field. */
    std::uint64_t field_offset = 0;
    /** Exclusive end offset of the hashed [0, coverage_end) byte range. */
    std::uint64_t coverage_end = 0;
};

/** Outcome of recomputing the stored SavedHash. */
enum class SavedHashCheckStatus {
    /** Summary does not carry a SavedHash field. */
    absent,
    /** Recomputed digest matches the stored digest. */
    verified,
    /** Recomputed digest differs from the stored digest. */
    mismatch,
    /** SavedHash field or coverage range is outside the package bounds. */
    invalid_range,
};

/** Recomputed SavedHash coverage, digest and comparison outcome. */
struct SavedHashCheck {
    /** Verification outcome. */
    SavedHashCheckStatus status = SavedHashCheckStatus::absent;
    /** Field location and coverage range used for verification. */
    SavedHashCoverage coverage;
    /** Recomputed 20-byte BLAKE3 prefix; zero when not computed. */
    std::array<std::uint8_t, kSavedHashSize> computed{};
};

/**
 * Resolves the SavedHash field offset and hashed coverage range.
 *
 * @param summary Parsed package summary.
 * @param file_size Available package byte count.
 * @return Coverage metadata; valid is false when the field or range does not
 *         fit the supplied bounds.
 */
SavedHashCoverage compute_saved_hash_coverage(const PackageSummary& summary,
                                              std::uint64_t file_size);

/**
 * Computes the SavedHash digest over the stored coverage range with the hash
 * field bytes treated as zero without copying or mutating the input.
 *
 * Callers must validate the range with compute_saved_hash_coverage first.
 *
 * @param bytes Package bytes covering the complete hashed range.
 * @param field_offset File offset of the 20-byte SavedHash field.
 * @param coverage_end Exclusive end offset of the hashed range.
 * @return 20-byte BLAKE3 prefix, or all zeros when the range is invalid.
 */
std::array<std::uint8_t, kSavedHashSize>
compute_saved_hash_digest(std::span<const std::uint8_t> bytes, std::uint64_t field_offset,
                          std::uint64_t coverage_end);

/**
 * Verifies the stored SavedHash against the supplied package bytes.
 *
 * @param summary Parsed package summary.
 * @param bytes Original package bytes.
 * @return Verification outcome, coverage and recomputed digest.
 */
SavedHashCheck check_saved_hash(const PackageSummary& summary, std::span<const std::uint8_t> bytes);

} // namespace libuasset

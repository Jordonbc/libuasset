// SPDX-License-Identifier: MPL-2.0

#include "format/saved_hash.h"

#include "core/blake3.h"

namespace libuasset {

SavedHashCoverage compute_saved_hash_coverage(const PackageSummary& summary,
                                              std::uint64_t file_size) {
    SavedHashCoverage coverage;
    coverage.present = summary.has_saved_hash;
    if (!coverage.present) {
        return coverage;
    }
    coverage.field_offset = summary.saved_hash_offset;
    const std::uint64_t hash_end = summary.payload_toc_offset > 0
                                       ? static_cast<std::uint64_t>(summary.payload_toc_offset)
                                       : file_size;
    coverage.coverage_end = hash_end;
    if (hash_end > file_size || coverage.field_offset > hash_end ||
        kSavedHashSize > hash_end - coverage.field_offset) {
        return coverage;
    }
    coverage.valid = true;
    return coverage;
}

std::array<std::uint8_t, kSavedHashSize>
compute_saved_hash_digest(std::span<const std::uint8_t> bytes, std::uint64_t field_offset,
                          std::uint64_t coverage_end) {
    std::array<std::uint8_t, kSavedHashSize> digest{};
    if (coverage_end > bytes.size() || field_offset > coverage_end ||
        kSavedHashSize > coverage_end - field_offset) {
        return digest;
    }
    return blake3_20_with_zeroed_range(bytes.first(static_cast<std::size_t>(coverage_end)),
                                       static_cast<std::size_t>(field_offset), kSavedHashSize);
}

SavedHashCheck check_saved_hash(const PackageSummary& summary,
                                std::span<const std::uint8_t> bytes) {
    SavedHashCheck check;
    check.coverage = compute_saved_hash_coverage(summary, bytes.size());
    if (!summary.has_saved_hash) {
        check.status = SavedHashCheckStatus::absent;
        return check;
    }
    if (!check.coverage.valid) {
        check.status = SavedHashCheckStatus::invalid_range;
        return check;
    }
    check.computed =
        compute_saved_hash_digest(bytes, check.coverage.field_offset, check.coverage.coverage_end);
    check.status = check.computed == summary.saved_hash ? SavedHashCheckStatus::verified
                                                        : SavedHashCheckStatus::mismatch;
    return check;
}

} // namespace libuasset

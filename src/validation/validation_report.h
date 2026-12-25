#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "format/saved_hash.h"
#include "package/package.h"

namespace libuasset {

inline constexpr std::uint32_t GStructuralLayer = 0U;
inline constexpr std::uint32_t GSemanticLayer = 1U;
inline constexpr std::uint32_t GCompatibilityLayer = 2U;
inline constexpr std::size_t GLayerCount = 3U;

/** Independent SavedHash verification outcome for a validation report. */
enum class SavedHashReportState : std::uint8_t {
    /** Summary does not carry a SavedHash field. */
    absent,
    /** SavedHash field is present but verification was not requested. */
    unverified,
    /** Recomputed digest matches the stored SavedHash. */
    verified,
    /** Recomputed digest differs from the stored SavedHash. */
    mismatch,
    /** SavedHash field or coverage range is outside package bounds. */
    invalid,
    /** Package bytes are not available for read-only recomputation. */
    unsupported,
};

/** One layered validation finding with its assigned layer. */
struct ValidationReportEntry {
    /** Validation layer index. */
    std::uint32_t layer = 0U;
    /** Finding diagnostic. */
    Diagnostic diagnostic;
};

/** SavedHash field location, coverage, and verification summary. */
struct ValidationReportSavedHash {
    /** Verification outcome. */
    SavedHashReportState state = SavedHashReportState::absent;
    /** File offset of the stored 20-byte SavedHash field. */
    std::uint64_t field_offset = 0U;
    /** Start offset of the hashed coverage range. */
    std::uint64_t coverage_offset = 0U;
    /** Byte length of the hashed coverage range. */
    std::uint64_t coverage_size = 0U;
    /** Stored digest; zero-filled when absent. */
    std::array<std::uint8_t, kSavedHashSize> stored_hash{};
    /** Recomputed digest; zero when not computed. */
    std::array<std::uint8_t, kSavedHashSize> computed_hash{};
};

/** Internal options controlling optional validation report checks. */
struct ValidationReportOptions {
    /** Nonzero requests SavedHash coverage validation and digest verification. */
    bool verify_saved_hash = false;
    /** Validation policy controlling semantic findings. */
    ValidationMode validation_mode = ValidationMode::lenient;
};

/** Complete layered report data detached from the C ABI representation. */
struct ValidationReport {
    /** Findings ordered by layer and insertion order within each layer. */
    std::vector<ValidationReportEntry> entries;
    /** SavedHash metadata and verification outcome. */
    ValidationReportSavedHash saved_hash;
};

/**
 * Builds a read-only layered validation report for a parsed package.
 *
 * Rechecks loaded-package structural invariants, merges recorded package and
 * supplied value diagnostics, runs semantic consistency and soft-dependency
 * checks, verifies SavedHash when requested, and classifies compatibility
 * constraints. The package is not modified and no external package is loaded.
 *
 * @param package Parsed package to validate.
 * @param value_diagnostics Optional additional diagnostics from a decoded
 * property value snapshot.
 * @param options Report options controlling policy and SavedHash verification.
 * @return Layer-ordered report before C ABI conversion.
 */
ValidationReport build_validation_report(const Package& package,
                                         std::span<const Diagnostic> value_diagnostics,
                                         const ValidationReportOptions& options);

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset {

/**
 * Preservation level guaranteed by a completed write
 * (Specifications/24-Round-Trip-Preservation.md section 1).
 */
enum class PreservationLevel : std::uint8_t {
    /** Verified byte-for-byte equality with the source package. */
    byte_identical = 0,
    /** Unmodified semantic content and unknown/opaque bytes preserved. */
    structurally_preserving = 1,
    /** Logical content preserved; representation may normalize. */
    semantic = 2,
};

/**
 * Options controlling package serialization.
 */
struct WriteOptions {
    /** True to re-parse and self-validate the serialized bytes. */
    bool verify_after_write = true;
    /** True to also verify the stored SavedHash during self-validation. */
    bool verify_saved_hash = true;
    /**
     * True to permit relocating unmodified opaque export payloads and opaque
     * tail regions (pre-bulk gap and bulk data) whose absolute offset
     * references cannot be rewritten. Relocation is performed at caller risk.
     */
    bool allow_opaque_export_relocation = false;
};

/**
 * Result of serializing a package.
 */
struct WriteResult {
    /** Complete serialized package bytes. */
    std::vector<std::uint8_t> bytes;
    /** True when the package was loaded from source and output equals it byte-for-byte. */
    bool byte_identical_to_source = false;
    /** Explicit preservation level guaranteed for this output. */
    PreservationLevel preservation_level = PreservationLevel::semantic;
};

/**
 * Validates write-time invariants for a programmatic package before serialization.
 *
 * Checks the object graph, preload dependencies, DependsMap indexes/count,
 * name references, and soft-path references so invalid programmatic packages
 * cannot serialize even when re-parse verification is disabled.
 *
 * @param package Programmatic package to validate.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_programmatic_package(const Package& package);

/**
 * Serializes a package to bytes.
 *
 * Rejects packages with unversioned/cooked flags, zero global versions,
 * legacy compression fields, or an offset table whose tail offsets would
 * become stale. Preserves original layout/tail when possible and otherwise
 * computes a canonical layout; unmodified opaque export relocation and
 * relocation of opaque pre-bulk/bulk tail regions are rejected unless
 * options.allow_opaque_export_relocation is true (at caller risk). Programmatic
 * packages are always validated before bytes are produced. Arbitrary opaque
 * export payload bytes are preserved as opaque data bounded by their declared
 * SerialOffset/SerialSize and script spans; no schema/content decoding is
 * performed for them. When options.verify_after_write is true the result is
 * re-parsed and validated.
 *
 * @param package Package to serialize.
 * @param options Serialization and verification options.
 * @return Serialized bytes, or Error describing the failure.
 */
ValueResult<WriteResult> serialize_package(const Package& package,
                                           const WriteOptions& options = {});

/** Preflight with the ordinary writer, refusing any layout change to a loaded source. */
ValueResult<WriteResult> serialize_stationary_package(const Package& package);
/**
 * Returns a copy of the original bytes of a source-loaded package.
 *
 * @param package Package that must have been loaded from source.
 * @return Copy of original_bytes, or unsupported_operation Error for a
 *         programmatic package.
 */
ValueResult<std::vector<std::uint8_t>> serialize_original_buffer(const Package& package);

} // namespace libuasset

#pragma once

#include <cstdint>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "package.h"

namespace libuasset {

/**
 * Options controlling package serialization.
 */
struct WriteOptions {
    /** True to re-parse and self-validate the serialized bytes. */
    bool verify_after_write = true;
    /** True to also verify the stored SavedHash during self-validation. */
    bool verify_saved_hash = true;
    /** True to permit relocating unmodified opaque export payloads. */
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
};

/**
 * Serializes a package to bytes.
 *
 * Rejects packages with unversioned/cooked flags, zero global versions,
 * legacy compression fields, or an offset table whose tail offsets would
 * become stale. Preserves original layout/tail when possible and otherwise
 * computes a canonical layout; unmodified opaque export relocation is rejected
 * unless options.allow_opaque_export_relocation is true. When
 * options.verify_after_write is true the result is re-parsed and validated.
 *
 * @param package Package to serialize.
 * @param options Serialization and verification options.
 * @return Serialized bytes, or Error describing the failure.
 */
ValueResult<WriteResult> serialize_package(const Package& package,
                                           const WriteOptions& options = {});
/**
 * Returns a copy of the original bytes of a source-loaded package.
 *
 * @param package Package that must have been loaded from source.
 * @return Copy of original_bytes, or unsupported_operation Error for a
 *         programmatic package.
 */
ValueResult<std::vector<std::uint8_t>> serialize_original_buffer(const Package& package);

} // namespace libuasset

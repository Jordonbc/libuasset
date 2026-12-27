// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/error.h"
#include "format/binary_io.h"

namespace libuasset {

/**
 * Creates a reader limited to the remaining header region starting at offset.
 *
 * Verifies offset is inside the header and minimum_size bytes fit before
 * header_limit.
 *
 * @param source Reader over the package buffer.
 * @param offset Header-relative start offset.
 * @param header_limit End of the header region.
 * @param section Section name used in diagnostics.
 * @param minimum_size Minimum required bytes at offset.
 * @param out Receives the bounded reader on success.
 * @return Empty Status on success, or malformed_structure Error.
 */
inline Status make_header_reader(BinaryReader& source, std::uint64_t offset,
                                 std::uint64_t header_limit, std::string_view section,
                                 std::uint64_t minimum_size, BinaryReader& out) {
    if (offset >= source.size() || offset >= header_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(section) + " offset " +
                                              std::to_string(offset) + " is outside the header",
                                          std::string(section), offset));
    }
    if (minimum_size > header_limit - offset) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       std::string(section) + " minimum size exceeds remaining header",
                       std::string(section), offset));
    }
    ValueResult<BinaryReader> reader = source.reader_at(offset, header_limit - offset);
    if (!reader) {
        return std::unexpected(reader.error());
    }
    out = *reader;
    return {};
}

/**
 * Creates a reader for a file-bounded slice at offset with the given length.
 *
 * @param source Reader over the package buffer.
 * @param offset Slice start offset.
 * @param length Slice length in bytes.
 * @param section Section name used in diagnostics.
 * @param out Receives the slice reader on success.
 * @return Empty Status on success, or malformed_structure Error if out of bounds.
 */
inline Status make_reader_at(BinaryReader& source, std::uint64_t offset, std::uint64_t length,
                             std::string_view section, BinaryReader& out) {
    ValueResult<BinaryReader> reader = source.reader_at(offset, length);
    if (!reader) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(section) + " range [" +
                                              std::to_string(offset) + ", +" +
                                              std::to_string(length) + ") exceeds file bounds",
                                          std::string(section), offset));
    }
    out = *reader;
    return {};
}

} // namespace libuasset

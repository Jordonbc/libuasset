#pragma once

#include <cstdint>
#include <string_view>

#include "binary_io.h"
#include "error.h"

namespace libuasset {

/**
 * Creates a reader limited to the remaining header region starting at offset.
 *
 * Thin wrapper delegating to make_header_reader.
 *
 * @param source Reader over the package buffer.
 * @param offset Header-relative start offset.
 * @param header_limit End of the header region.
 * @param section Section name used in diagnostics.
 * @param minimum_size Minimum required bytes at offset.
 * @param out Receives the bounded reader on success.
 * @return Empty Status on success, or malformed_structure Error.
 */
Status read_header_limited_reader(BinaryReader& source, std::uint64_t offset,
                                  std::uint64_t header_limit, std::string_view section,
                                  std::uint64_t minimum_size, BinaryReader& out);

} // namespace libuasset

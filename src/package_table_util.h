#pragma once

#include <cstdint>
#include <string_view>

#include "binary_io.h"
#include "error.h"

namespace libuasset {

Status read_header_limited_reader(BinaryReader& source, std::uint64_t offset,
                                  std::uint64_t header_limit, std::string_view section,
                                  std::uint64_t minimum_size, BinaryReader& out);

} // namespace libuasset

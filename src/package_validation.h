#pragma once

#include <cstdint>

#include "binary_io.h"
#include "error.h"
#include "limits.h"
#include "package.h"

namespace libuasset {

Status validate_object_graph(Package& package);
Status validate_preload_dependencies(const Package& package);
Status validate_export_ranges(const Package& package, std::uint64_t file_size);
Status load_preload_dependencies(Package& package, BinaryReader& reader,
                                 std::uint64_t header_limit, const ParseLimits& limits);

} // namespace libuasset

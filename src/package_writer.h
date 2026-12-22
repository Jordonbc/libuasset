#pragma once

#include <cstdint>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "package.h"

namespace libuasset {

struct WriteOptions {
    bool verify_after_write = true;
    bool verify_saved_hash = true;
    bool allow_opaque_export_relocation = false;
};

struct WriteResult {
    std::vector<std::uint8_t> bytes;
    bool byte_identical_to_source = false;
};

ValueResult<WriteResult> serialize_package(const Package& package,
                                           const WriteOptions& options = {});
ValueResult<std::vector<std::uint8_t>> serialize_original_buffer(const Package& package);

} // namespace libuasset

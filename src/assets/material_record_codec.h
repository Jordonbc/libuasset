// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset::asset_write_detail {

/** Cached-material stream gate and input bytes. */
struct MaterialCachedStreamInput {
    bool has_saved_cached_data_gate = false;
    bool saved_cached_data = false;
    const std::uint8_t* cached_struct_stream = nullptr;
    std::size_t cached_struct_stream_size = 0U;
};

/**
 * Encodes the UMaterialInterface cached-data prefix and validates its exact
 * tagged struct stream.
 *
 * @param package Package supplying byte order, versions, names and limits.
 * @param input Caller gate, bool and optional tagged struct stream.
 * @param section Logical section recorded on errors.
 * @return Encoded bytes or invalid_argument/malformed_property Error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_material_cached_stream(const Package& package, const MaterialCachedStreamInput& input,
                              const char* section);

} // namespace libuasset::asset_write_detail

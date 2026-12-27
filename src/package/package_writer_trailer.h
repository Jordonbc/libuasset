// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Serializes a staged version 1 or 2 package trailer.
 *
 * Local entries must already contain valid method-None encoded payloads.
 * OffsetInFile values for local entries are computed sequentially relative to
 * the trailer payload-data start; referenced and virtualized fields are
 * validated. Returns the complete trailer bytes; local entry offsets are
 * relative to the trailer payload-data start.
 *
 * @param package Package supplying byte order and staged trailer state.
 * @return Trailer bytes or an invalid_argument/unsupported_version error.
 */
ValueResult<std::vector<std::uint8_t>> assemble_authored_trailer(const Package& package);

} // namespace libuasset

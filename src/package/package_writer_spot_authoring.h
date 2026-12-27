// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "package/package_writer_layout.h"

namespace libuasset {

/** Validate the scope of canonical primary SPOT authoring independently of the C ABI. */
Status validate_primary_spot_authoring(const Package& package);

/**
 * Return the canonical header prefix length. For opt-in fresh packages, align
 * after the summary, reserve the complete primary table and set its packed offset.
 */
ValueResult<std::uint64_t> plan_primary_spot(const Package& package, PackageSummary& summary,
                                             std::uint64_t summary_length);

/**
 * Emit the planned primary SPOT into the already sized header, deriving each
 * named row from final canonical section boundaries without moving any source bytes.
 */
Status emit_primary_spot(const PackageSummary& summary, const HeaderOffsets& offsets,
                         const HeaderBlobs& blobs, std::uint64_t exports_end, bool swapped,
                         std::span<std::uint8_t> header);

} // namespace libuasset

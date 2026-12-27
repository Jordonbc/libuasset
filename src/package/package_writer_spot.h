// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"
#include "package/package.h"
#include "package/package_writer_layout.h"

namespace libuasset {

/** A verified original SPOT table may have one payload row that needs retargeting. */
struct SpotResizePlan {
    /** Parsed payload row in the source package, or null for name/import-only tables. */
    const OffsetTableRow* payload_row = nullptr;
};

/** Checks original layout, known row spans, and payload-remapping preconditions. */
ValueResult<SpotResizePlan> plan_spot_resize(const Package& package, const HeaderOffsets& offsets,
                                             bool original_layout);

/** Verifies preserved header bytes and patches only the proved payload row's span. */
Status finish_spot_resize(const Package& package, const SpotResizePlan& plan,
                          const ExportTable& final_exports, std::uint64_t end_tag_offset,
                          std::span<std::uint8_t> header);

/** Writes the two 40-bit span fields in one already identified v1 uexp row. */
Status patch_spot_payload_span(std::span<std::uint8_t> row, bool swapped, std::uint64_t offset,
                               std::uint64_t size);

} // namespace libuasset

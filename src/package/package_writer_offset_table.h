// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_writer_layout.h"

namespace libuasset {

/** Final location and size of a rebuilt primary offset table. */
struct OffsetTableRebuildPlan {
    /** Absolute file offset of the rebuilt table. */
    std::uint64_t table_offset = 0U;
    /** Serialized byte size of the rebuilt table including its header. */
    std::uint64_t table_size = 0U;
};

/**
 * Counts fixed-name rows that will be emitted for the final section geometry.
 *
 * @param package Package supplying export and bulk presence.
 * @param blobs Final section blobs.
 * @return Number of nonempty documented rows.
 */
std::uint64_t required_offset_table_rows(const Package& package, const HeaderBlobs& blobs);

/**
 * True when rebuilding would need more primary row slots than the source table.
 *
 * Malformed source tables return false; layout changes then fail closed later
 * in plan_offset_table_rebuild when the table is validated for a rewrite.
 *
 * @param package Loaded package with a parsed primary table.
 * @param blobs Final section blobs.
 * @return True when the existing primary table cannot hold all rows.
 */
bool offset_table_requires_growth(const Package& package, const HeaderBlobs& blobs);

/**
 * Validates a source primary offset table and plans its canonical rebuild.
 *
 * Only a single primary version-1 table with 16-byte entries, no overflow
 * chain, reserved zero rows and known non-overlapping spans matching parsed
 * sections/exports/bulk may be rebuilt. Unknown rows, malformed auto fields,
 * wrong spans and growth beyond original capacity in original layout are
 * refused with preservation errors.
 *
 * @param package Loaded package with a parsed offset table.
 * @param blobs Final section blobs.
 * @param original_layout True when original section offsets are preserved.
 * @param canonical_summary_end Summary end used for aligned table placement.
 * @return Table placement and size, or a preservation/malformed error.
 */
ValueResult<OffsetTableRebuildPlan> plan_offset_table_rebuild(const Package& package,
                                                              const HeaderBlobs& blobs,
                                                              bool original_layout,
                                                              std::uint64_t canonical_summary_end);

/**
 * Serializes the final primary offset table from actual final section offsets.
 *
 * Rows are emitted for nmap, sobj, text, imap, emap, dmap, sref, uexp and
 * bulk when their span is nonempty. Every 40-bit offset/size and span bound is
 * validated before bytes are returned.
 *
 * @param package Package supplying byte order and table capacity.
 * @param blobs Final section blobs.
 * @param offsets Final header section coordinates including table placement.
 * @param exports_end End of the contiguous export payload region.
 * @param bulk_start Final BulkDataStartOffset-equivalent region start.
 * @param end_tag Final trailing end-tag offset.
 * @param out Receives the complete table blob.
 * @return Empty Status on success or a preservation error.
 */
Status build_offset_table_blob(const Package& package, const HeaderBlobs& blobs,
                               const HeaderOffsets& offsets, std::uint64_t exports_end,
                               std::uint64_t bulk_start, std::uint64_t end_tag,
                               std::vector<std::uint8_t>& out);

} // namespace libuasset

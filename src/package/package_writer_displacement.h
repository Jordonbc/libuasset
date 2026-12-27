// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>
#include <vector>

#include "package/package_writer_layout.h"

namespace libuasset {

/** Independently computed final entries and end of a fully proved export body. */
struct ProvedObjectDisplacement {
    std::vector<ExportEntry> exports;
    std::uint64_t body_end = 0;
    /** Size of the reconstructed bulk-region bytes following body_end. */
    std::uint64_t bulk_region_size = 0;
    HeaderOffsets layout;
    bool original_layout = false;
};

/**
 * Prove actual canonical source geometry, header ownership and offset-free
 * exact native UObject values before moving or resizing any loaded export.
 *
 * Accepts any number of proved export growth/shrink replacements and both the
 * original header placement and a canonical header rebuild (for example after
 * appending name table entries), provided every original and replacement
 * export is proved offset-independent and all unrelated header/body bytes are
 * accounted for. Never authorizes moving opaque export bytes, bulk regions,
 * opaque tail bytes, unknown header gaps or offset-table packages.
 */
ValueResult<ProvedObjectDisplacement>
prove_object_displacement(const Package& package, const HeaderBlobs& blobs,
                          const HeaderOffsets& offsets, bool using_original_layout,
                          std::span<const std::span<const std::uint8_t>> payloads);

/** Re-check the actual header/entries, summary fields and final body positions before any output.
 */
Status verify_object_displacement_header(const Package& package,
                                         const ProvedObjectDisplacement& proof,
                                         const HeaderBlobs& blobs,
                                         const ExportTable& actual_exports,
                                         std::uint64_t bulk_start, std::uint64_t end_tag,
                                         std::span<const std::uint8_t> header);

} // namespace libuasset

#pragma once

#include <span>
#include <vector>

#include "package_writer_layout.h"

namespace libuasset {

/** Independently computed final entries and end of a fully proved export body. */
struct ProvedObjectDisplacement {
    std::vector<ExportEntry> exports;
    std::uint64_t body_end = 0;
};

/**
 * Prove actual canonical source geometry, header ownership and offset-free
 * exact native UObject values before moving an existing export's bytes.
 * Accepts only a single explicit export growth; never authorizes
 * moving opaque bytes, bulk, SPOT rows, unknown sections, gaps or a trailer.
 */
ValueResult<ProvedObjectDisplacement>
prove_object_displacement(const Package& package, const HeaderBlobs& blobs,
                           const HeaderOffsets& offsets, bool using_original_layout,
                           std::span<const std::span<const std::uint8_t>> payloads);

/** Re-check the actual header/entries and final body positions before any output. */
Status verify_object_displacement_header(const Package& package,
                                         const ProvedObjectDisplacement& proof,
                                         const ExportTable& actual_exports,
                                         std::uint64_t bulk_start, std::uint64_t end_tag,
                                         std::span<const std::uint8_t> header);

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_writer_layout.h"

namespace libuasset {

/** One custom-version query made by serialization code. */
struct UsedCustomVersion {
    /** Custom version GUID key queried during serialization. */
    Guid key;
    /** True when the key was present in the package summary at query time. */
    bool present = false;
    /** Queried version value when present is true. */
    std::int32_t version = 0;
};

/**
 * Collects custom-version gates consulted by writer serialization paths.
 *
 * Mirrors the custom-version queries performed while writing soft object
 * path tables, inline metadata paths and gatherable text dev notes. Each
 * distinct queried key is recorded once with the query-time presence/value.
 *
 * @param package Package being serialized.
 * @param blobs Final section blobs describing which paths are emitted.
 * @param out Receives queried custom-version records.
 */
void collect_writer_custom_version_usage(const Package& package, const HeaderBlobs& blobs,
                                         std::vector<UsedCustomVersion>& out);

/**
 * Verifies every queried custom version remains present/stable in the final
 * summary and is not newer than the writer's registered support bounds.
 *
 * @param finalized Finalized summary that will be serialized.
 * @param used Custom-version queries harvested during serialization.
 * @param summary_offset Absolute file offset of the summary start.
 * @return Empty Status or a structured custom-version validation Error.
 */
Status validate_used_custom_versions(const PackageSummary& finalized,
                                     const std::vector<UsedCustomVersion>& used,
                                     std::uint64_t summary_offset = 0U);

/** Final write geometry checked before output is published. */
struct FinalWriteGeometry {
    /** Offset of the trailing 4-byte package end tag. */
    std::uint64_t end_tag_offset = 0U;
    /** Final first byte of any export payload region. */
    std::uint64_t exports_start = 0U;
    /** Final bulk region start (equal to end tag when empty). */
    std::uint64_t bulk_start = 0U;
    /** True when output ends with a package trailer after the end tag. */
    bool output_trailer = false;
    /** Summary PayloadTocOffset value written for the final output. */
    std::int64_t payload_toc_offset = -1;
};

/**
 * Validates final writer invariants before bytes are exposed to callers.
 *
 * Checks version-gated custom version validity, summary counts/header bounds,
 * section blob bounds/non-overlap, export offset/script ranges, data-resource
 * absence, end tag placement, and trailer/end-of-file placement.
 *
 * @param package Source package being written.
 * @param summary Final summary fields written into the header.
 * @param final_exports Final export table carrying emitted offsets/sizes.
 * @param headers Final header section offsets.
 * @param blobs Final serialized section blobs.
 * @param output Complete output bytes including end tag and any trailer.
 * @param geometry Final body/trailer geometry.
 * @return Empty Status or a structured write-time validation Error.
 */
Status
validate_final_write_invariants(const Package& package, const PackageSummary& summary,
                                const ExportTable& final_exports, const HeaderOffsets& offsets,
                                const HeaderBlobs& blobs, std::span<const std::uint8_t> output,
                                const FinalWriteGeometry& geometry,
                                const std::vector<UsedCustomVersion>& used_custom_versions = {});

} // namespace libuasset

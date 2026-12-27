// SPDX-License-Identifier: MPL-2.0

#include "package/package_export_append.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace libuasset {

namespace {

/** Snapshot and no-throw rollback for an interrupted export table append. */
struct ExportAppendCheckpoint {
    /** Original export table entry count. */
    std::size_t export_count = 0U;
    /** Original payload override count. */
    std::size_t override_count = 0U;
    /** Original dependency list count. */
    std::size_t depends_count = 0U;
    /** Original loaded-append proof count. */
    std::size_t proof_count = 0U;
    /** Original summary export count. */
    std::int32_t summary_export_count = 0;
    /** Original export-data name boundary. */
    std::int32_t export_data_name_boundary = 0;
    /** Original dependency-map presence flag. */
    bool depends_present = false;
    /** Original package modified flag. */
    bool modified = false;
};

ExportAppendCheckpoint capture_export_append(const Package& package) {
    ExportAppendCheckpoint checkpoint;
    checkpoint.export_count = package.exports.entries().size();
    checkpoint.override_count = package.export_payload_overrides.size();
    checkpoint.depends_count = package.depends_map.export_dependencies.size();
    checkpoint.proof_count = package.loaded_export_append_proofs.size();
    checkpoint.summary_export_count = package.summary.export_count;
    checkpoint.export_data_name_boundary = package.summary.names_referenced_from_export_data_count;
    checkpoint.depends_present = package.depends_map.present;
    checkpoint.modified = package.modified;
    return checkpoint;
}

void rollback_export_append(Package& package, const ExportAppendCheckpoint& checkpoint) noexcept {
    while (package.exports.entries().size() > checkpoint.export_count) {
        package.exports.entries().pop_back();
    }
    while (package.export_payload_overrides.size() > checkpoint.override_count) {
        package.export_payload_overrides.pop_back();
    }
    while (package.depends_map.export_dependencies.size() > checkpoint.depends_count) {
        package.depends_map.export_dependencies.pop_back();
    }
    while (package.loaded_export_append_proofs.size() > checkpoint.proof_count) {
        package.loaded_export_append_proofs.pop_back();
    }
    package.summary.export_count = checkpoint.summary_export_count;
    package.summary.names_referenced_from_export_data_count = checkpoint.export_data_name_boundary;
    package.depends_map.present = checkpoint.depends_present;
    package.modified = checkpoint.modified;
}

} // namespace

ValueResult<std::uint32_t> append_export_entry(Package& package, const ExportEntry& entry,
                                               std::span<const std::uint8_t> payload) {
    const LoadedExportAppendProof proof =
        package.programmatic ? LoadedExportAppendProof::none
                             : LoadedExportAppendProof::canonical_offset_independent_uobject;
    const ExportAppendCheckpoint checkpoint = capture_export_append(package);
    std::uint32_t index = 0;
    Status status;
    try {
        status = package.add_export(entry, payload, index, proof);
    } catch (...) {
        rollback_export_append(package, checkpoint);
        throw;
    }
    if (!status) {
        rollback_export_append(package, checkpoint);
        Error error = status.error();
        return std::unexpected(std::move(error));
    }
    return index;
}

} // namespace libuasset

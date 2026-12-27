// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Writer preflight that proves one staged export payload replacement. */
enum class ExportPreflightLayout {
    /** Ordinary writer; an authorized size change may relocate layout. */
    ordinary,
    /** Stationary writer; any layout change is refused. */
    stationary,
};

/**
 * Restores precisely one selected export when a staged payload commit is
 * abandoned, including a previous override and package-wide bookkeeping.
 *
 * The transaction owns the package mutation window: it captures the selected
 * export entry, the exact override slot and count, and the modified/name
 * boundary markers before any change, and restores them all on destruction
 * unless commit() was called.
 */
class ExportResizeTransaction {
  public:
    /** Captures the current package state for export_index. */
    ExportResizeTransaction(Package& source, std::size_t index) noexcept;

    ExportResizeTransaction(const ExportResizeTransaction&) = delete;
    ExportResizeTransaction& operator=(const ExportResizeTransaction&) = delete;

    /** Restores the captured state when the commit was not marked successful. */
    ~ExportResizeTransaction();

    /** Keeps the staged replacement as the new package state. */
    void commit() noexcept;

  private:
    Package& package_;
    std::size_t index_;
    ExportEntry original_entry_;
    std::size_t original_override_count_;
    bool original_modified_;
    std::int32_t original_name_boundary_;
    std::vector<std::uint8_t> original_override_;
    /** True when the captured package override slot held a value. */
    bool original_override_present_ = false;
    bool committed_ = false;
};

/**
 * Stages one export payload replacement with explicit authoritative script
 * bounds and publishes it only after the selected writer preflight proves the
 * resulting package.
 *
 * Same-width edits retain their existing script start and end; callers with
 * new bounds pass those bounds explicitly. Any rejected replacement, failed
 * preflight, or exception leaves the package exactly as captured.
 */
Status commit_export_resize(Package& source, std::uint32_t export_index,
                            std::span<const std::uint8_t> replacement, std::int64_t script_start,
                            std::int64_t script_end, ExportPreflightLayout layout);

} // namespace libuasset

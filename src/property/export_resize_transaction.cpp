// SPDX-License-Identifier: MPL-2.0

#include "property/export_resize_transaction.h"

#include <utility>

#include "package/package_writer.h"

namespace libuasset {

ExportResizeTransaction::ExportResizeTransaction(Package& source, std::size_t index) noexcept
    : package_(source), index_(index), original_entry_(source.exports.entries()[index]),
      original_override_count_(source.export_payload_overrides.size()),
      original_modified_(source.modified),
      original_name_boundary_(source.summary.names_referenced_from_export_data_count) {
    if (index_ < original_override_count_) {
        original_override_present_ = package_.export_payload_overrides[index_].has_value();
        if (original_override_present_) {
            original_override_ = std::move(package_.export_payload_overrides[index_].value());
        }
    }
}

ExportResizeTransaction::~ExportResizeTransaction() {
    if (committed_) {
        return;
    }
    package_.exports.entries()[index_] = original_entry_;
    package_.modified = original_modified_;
    package_.summary.names_referenced_from_export_data_count = original_name_boundary_;
    if (index_ < original_override_count_) {
        if (original_override_present_) {
            package_.export_payload_overrides[index_].emplace(std::move(original_override_));
        } else {
            package_.export_payload_overrides[index_].reset();
        }
    }
    if (package_.export_payload_overrides.size() > original_override_count_) {
        package_.export_payload_overrides.resize(original_override_count_);
    }
}

void ExportResizeTransaction::commit() noexcept {
    committed_ = true;
}

Status commit_export_resize(Package& source, std::uint32_t export_index,
                            std::span<const std::uint8_t> replacement, std::int64_t script_start,
                            std::int64_t script_end, ExportPreflightLayout layout) {
    ExportResizeTransaction transaction(source, export_index);
    const Status applied =
        source.set_export_payload(export_index, replacement, script_start, script_end);
    if (!applied) {
        return applied;
    }
    const ValueResult<WriteResult> proof = layout == ExportPreflightLayout::stationary
                                               ? serialize_stationary_package(source)
                                               : serialize_package(source);
    if (!proof) {
        return std::unexpected(proof.error());
    }
    transaction.commit();
    return {};
}

} // namespace libuasset

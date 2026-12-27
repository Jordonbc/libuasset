// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_editor.h>

#include <array>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/editor_bulk_data.h"
#include "package/package.h"

namespace {

using libuasset::BulkRecordInfo;
using libuasset::EditorBulkPlacement;
using libuasset::EditorBulkValidation;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "bulk-editor";

/** True when a flag bit is set. */
bool has_flag(std::uint32_t flags, std::uint32_t bit) noexcept {
    return (flags & bit) != 0U;
}

/** Reports one placement rejection with structured path and limit context. */
uasset_status placement_error(uasset_error* error, uasset_status status, const char* description,
                              const char* path, const char* limit) noexcept {
    const uasset_status result = tagged_error(error, status, description, GSection);
    if (error != nullptr) {
        libuasset::c_api_detail::copy_c_string(error->path, sizeof(error->path), path);
        libuasset::c_api_detail::copy_c_string(error->limit, sizeof(error->limit), limit);
    }
    return result;
}

} // namespace

uasset_status uasset_editor_bulk_payload_content_id(const uint8_t* data, size_t size,
                                                    uint8_t out_content_id[20],
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_content_id == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Content-id input and output pointer are required", GSection);
            }
            const std::span<const std::uint8_t> payload =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const std::array<std::uint8_t, 20> digest =
                libuasset::editor_bulk_payload_content_id(payload);
            std::memcpy(out_content_id, digest.data(), digest.size());
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk content-id failure");
}

uasset_status uasset_editor_bulk_data_encode(const uasset_editor_bulk_data_info* info,
                                             uint8_t swapped, uint8_t* out, size_t out_capacity,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Info, output buffer and consumed pointer are required",
                                    GSection);
            }
            libuasset::EditorBulkDataInfo internal;
            internal.flags = info->flags;
            for (std::size_t index = 0U; index < internal.bulk_data_id_words.size(); ++index) {
                internal.bulk_data_id_words[index] = info->bulk_data_id_words[index];
            }
            for (std::size_t index = 0U; index < internal.payload_content_id.size(); ++index) {
                internal.payload_content_id[index] = info->payload_content_id[index];
            }
            internal.payload_size = info->payload_size;
            internal.has_offset_in_file = info->has_offset_in_file != 0U;
            internal.offset_in_file = info->offset_in_file;
            internal.has_unknown_flags = info->has_unknown_flags != 0U;
            internal.is_transient_flags_present = info->is_transient_flags_present != 0U;
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_editor_bulk_data(internal, swapped != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->size() > out_capacity) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is too small for encoded editor bulk prefix",
                                    GSection);
            }
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk data encode failure");
}

uasset_status uasset_bulk_record_validate_placement_support(const uasset_bulk_record_info* record,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Record is required",
                                    GSection);
            }
            BulkRecordInfo internal;
            internal.flags = record->flags;
            internal.is_compressed = record->is_compressed != 0U;
            const libuasset::Status support = libuasset::validate_bulk_placement_support(internal);
            if (!support) {
                const libuasset::Error& failure = support.error();
                return placement_error(
                    error, libuasset::c_api_detail::status_from_category(failure.category),
                    failure.message.c_str(), failure.path.c_str(), failure.limit.c_str());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected bulk placement support validation failure");
}

uasset_status uasset_editor_bulk_classify(uint8_t swapped, const uint8_t* data, size_t size,
                                          uint64_t stream_position_after_record,
                                          uasset_editor_bulk_placement_info* out,
                                          size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            EditorBulkPlacement placement;
            ValueResult<std::size_t> consumed = libuasset::classify_editor_bulk(
                bytes, swapped != 0U, stream_position_after_record, placement);
            if (!consumed) {
                return set_error(error, consumed.error());
            }
            uasset_editor_bulk_placement_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.branch = static_cast<uint32_t>(placement.branch);
            result.flags = placement.flags;
            result.has_offset_in_file = placement.has_offset_in_file ? 1U : 0U;
            result.has_conflicting_trailer_virtualized_flags =
                placement.conflicting_trailer_virtualized ? 1U : 0U;
            result.legacy_file_is_compressed = placement.legacy_file_is_compressed ? 1U : 0U;
            result.offset_in_file = placement.offset_in_file;
            result.payload_size = placement.payload_size;
            result.payload_at_offset_in_file = placement.payload_at_offset_in_file ? 1U : 0U;
            result.requires_trailer_lookup = placement.requires_trailer_lookup ? 1U : 0U;
            result.requires_external_source = placement.requires_external_source ? 1U : 0U;
            *out = result;
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk classification failure");
}

uasset_status uasset_package_validate_editor_bulk_data(const uasset_package* package,
                                                       uint8_t swapped, const uint8_t* data,
                                                       size_t size,
                                                       uint64_t stream_position_after_record,
                                                       uasset_editor_bulk_validation_info* out,
                                                       size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            EditorBulkValidation validation;
            ValueResult<std::size_t> consumed = libuasset::validate_editor_bulk_in_package(
                package->package, bytes, swapped != 0U, stream_position_after_record, validation);
            if (!consumed) {
                return set_error(error, consumed.error());
            }
            uasset_editor_bulk_validation_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.branch = static_cast<uint32_t>(validation.placement.branch);
            result.resolution = static_cast<uint32_t>(validation.resolution);
            result.flags = validation.placement.flags;
            result.has_offset_in_file = validation.placement.has_offset_in_file ? 1U : 0U;
            result.payload_content_id_verified = validation.payload_content_id_verified ? 1U : 0U;
            result.has_trailer_entry = validation.has_trailer_entry ? 1U : 0U;
            result.offset_in_file = validation.placement.offset_in_file;
            result.payload_size = validation.placement.payload_size;
            result.trailer_entry_index = validation.trailer_entry_index;
            result.payload_file_offset = validation.payload_file_offset;
            result.stored_payload_offset = validation.stored_payload_offset;
            result.stored_payload_size = validation.stored_payload_size;
            *out = result;
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk payload validation failure");
}

uasset_status uasset_editor_bulk_legacy_conversion_flags(uint32_t legacy_bulk_flags,
                                                         uint8_t legacy_key_was_guid_derived,
                                                         uint32_t* out_editor_flags,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_editor_flags == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output flags are required", GSection);
            }
            *out_editor_flags = libuasset::legacy_editor_bulk_flags(
                legacy_bulk_flags, legacy_key_was_guid_derived != 0U);
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk legacy conversion failure");
}

uasset_status uasset_package_validate_bulk_record(const uasset_package* package,
                                                  uint32_t export_index,
                                                  const uasset_bulk_record_info* record,
                                                  uint64_t record_offset,
                                                  uint64_t* out_payload_file_offset,
                                                  uint64_t* out_payload_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || record == nullptr || out_payload_file_offset == nullptr ||
                out_payload_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, record and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            if (record->offset < 0) {
                return placement_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                       "Bulk record offset is negative", "BulkRecord.Offset",
                                       "minimum=0");
            }
            if (record->size_on_disk < 0) {
                return placement_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                       "Bulk record size on disk is negative",
                                       "BulkRecord.SizeOnDisk", "minimum=0");
            }
            BulkRecordInfo internal;
            internal.flags = record->flags;
            internal.element_count = record->element_count;
            internal.size_on_disk = record->size_on_disk;
            internal.offset = record->offset;
            internal.is_compressed = record->is_compressed != 0U;
            const libuasset::Status support = libuasset::validate_bulk_placement_support(internal);
            if (!support) {
                return set_error(error, support.error());
            }
            const std::uint64_t payload_size = static_cast<std::uint64_t>(record->size_on_disk);
            if (has_flag(record->flags, libuasset::bulk_flags::kForceInlinePayload)) {
                const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
                std::span<const std::uint8_t> payload;
                if (!source.get_export_payload(export_index, payload)) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Export payload is unavailable", GSection);
                }
                const std::size_t record_size = libuasset::bulk_record_wire_size(internal);
                if (record_offset > payload.size() ||
                    record_size > payload.size() - record_offset) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Bulk record extends past the export payload", GSection);
                }
                const std::uint64_t relative = record_offset + record_size;
                if (payload_size > payload.size() - relative) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Inline bulk payload extends past the export payload",
                                        GSection);
                }
                const std::int64_t serial_offset = entry.serial_offset;
                if (serial_offset < 0) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Export payload file offset is negative", GSection);
                }
                const std::uint64_t file_offset =
                    static_cast<std::uint64_t>(serial_offset) + relative;
                if (source.loaded_from_source &&
                    (file_offset > source.original_bytes.size() ||
                     payload_size > source.original_bytes.size() - file_offset)) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Inline bulk payload lies outside the package file",
                                        GSection);
                }
                *out_payload_file_offset = file_offset;
                *out_payload_size = payload_size;
                return UASSET_OK;
            }
            if (!has_flag(record->flags, libuasset::bulk_flags::kPayloadAtEndOfFile)) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Bulk record has no supported placement flag", GSection);
            }
            ValueResult<std::uint64_t> resolved = libuasset::resolve_bulk_payload_offset(
                internal, source.summary.bulk_data_start_offset, source.summary.versions.ue5);
            if (!resolved) {
                return set_error(error, resolved.error());
            }
            if (!source.loaded_from_source) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "File-range validation requires a loaded package", GSection);
            }
            const libuasset::BulkPayloadBounds bounds =
                libuasset::bulk_payload_bounds_for_package(source);
            ValueResult<libuasset::BulkPayloadRange> span =
                libuasset::validate_bulk_payload_range(internal, *resolved, bounds);
            if (!span) {
                return set_error(error, span.error());
            }
            *out_payload_file_offset = span->file_offset;
            *out_payload_size = span->size_on_disk;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk payload validation failure");
}

uasset_status uasset_package_get_bulk_payload(const uasset_package* package, uint32_t export_index,
                                              const uasset_bulk_record_info* record,
                                              uint64_t record_offset, const uint8_t** out_data,
                                              size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || record == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, record and outputs are required", GSection);
            }
            uint64_t file_offset = 0U;
            uint64_t payload_size = 0U;
            const uasset_status validation = uasset_package_validate_bulk_record(
                package, export_index, record, record_offset, &file_offset, &payload_size, error);
            if (validation != UASSET_OK) {
                return validation;
            }
            const libuasset::Package& source = package->package;
            const uint8_t* payload_data = nullptr;
            const size_t size = static_cast<size_t>(payload_size);
            if (size != 0U) {
                if (has_flag(record->flags, libuasset::bulk_flags::kForceInlinePayload)) {
                    std::span<const std::uint8_t> payload;
                    if (!source.get_export_payload(export_index, payload)) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Export payload is unavailable", GSection);
                    }
                    BulkRecordInfo metadata;
                    metadata.flags = record->flags;
                    const std::size_t record_size = libuasset::bulk_record_wire_size(metadata);
                    const std::size_t relative =
                        static_cast<std::size_t>(record_offset) + record_size;
                    if (relative > payload.size() || size > payload.size() - relative) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Inline bulk payload lies outside the export payload",
                                            GSection);
                    }
                    payload_data = payload.data() + relative;
                } else {
                    const std::size_t offset = static_cast<std::size_t>(file_offset);
                    if (!source.loaded_from_source || file_offset > source.original_bytes.size() ||
                        size > source.original_bytes.size() - offset) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Bulk payload lies outside the package file", GSection);
                    }
                    payload_data = source.original_bytes.data() + offset;
                }
            }
            *out_data = payload_data;
            *out_size = size;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk payload access failure");
}

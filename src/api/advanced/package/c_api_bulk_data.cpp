// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>

#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/bulk_data.h"

namespace {

using libuasset::BulkPayloadBounds;
using libuasset::BulkPayloadRange;
using libuasset::BulkPlacement;
using libuasset::BulkRecordInfo;
using libuasset::EditorBulkDataInfo;
using libuasset::Error;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "bulk-data";

/** Fills documented FEditorBulkData semantic flag booleans from raw flags. */
void fill_editor_flag_fields(std::uint32_t flags, uasset_editor_bulk_data_info& out) noexcept {
    out.is_virtualized = (flags & UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED) != 0U ? 1U : 0U;
    out.has_payload_sidecar_file =
        (flags & UASSET_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE) != 0U ? 1U : 0U;
    out.references_legacy_file =
        (flags & UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE) != 0U ? 1U : 0U;
    out.legacy_file_is_compressed =
        (flags & UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED) != 0U ? 1U : 0U;
    out.disable_payload_compression =
        (flags & UASSET_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION) != 0U ? 1U : 0U;
    out.legacy_key_was_guid_derived =
        (flags & UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED) != 0U ? 1U : 0U;
    out.has_registered = (flags & UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED) != 0U ? 1U : 0U;
    out.is_torn_off = (flags & UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF) != 0U ? 1U : 0U;
    out.references_workspace_domain =
        (flags & UASSET_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN) != 0U ? 1U : 0U;
    out.stored_in_package_trailer =
        (flags & UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER) != 0U ? 1U : 0U;
    out.is_cooked = (flags & UASSET_EDITOR_BULK_FLAG_IS_COOKED) != 0U ? 1U : 0U;
    out.was_detached = (flags & UASSET_EDITOR_BULK_FLAG_WAS_DETACHED) != 0U ? 1U : 0U;
}

/** Maps internal placement classification to the public enumeration. */
std::uint32_t public_placement(BulkPlacement placement) noexcept {
    switch (placement) {
    case BulkPlacement::none:
        return UASSET_BULK_PLACEMENT_NONE;
    case BulkPlacement::inline_payload:
        return UASSET_BULK_PLACEMENT_INLINE;
    case BulkPlacement::end_of_package:
        return UASSET_BULK_PLACEMENT_END_OF_PACKAGE;
    case BulkPlacement::separate_file:
        return UASSET_BULK_PLACEMENT_SEPARATE_FILE;
    case BulkPlacement::workspace_domain:
        return UASSET_BULK_PLACEMENT_WORKSPACE_DOMAIN;
    case BulkPlacement::unknown:
        return UASSET_BULK_PLACEMENT_UNKNOWN;
    }
    return UASSET_BULK_PLACEMENT_UNKNOWN;
}

/** Converts public record metadata into the internal decoder model. */
BulkRecordInfo internal_record(const uasset_bulk_record_info& source) noexcept {
    BulkRecordInfo record;
    record.flags = source.flags;
    record.element_count = source.element_count;
    record.size_on_disk = source.size_on_disk;
    record.offset = source.offset;
    record.has_bad_data_version = source.has_bad_data_version != 0U;
    record.bad_data_version = source.bad_data_version;
    record.has_duplicate = source.has_duplicate != 0U;
    record.duplicate_flags = source.duplicate_flags;
    record.duplicate_size_on_disk = source.duplicate_size_on_disk;
    record.duplicate_offset = source.duplicate_offset;
    record.is_compressed = source.is_compressed != 0U;
    record.has_unknown_flags = source.has_unknown_flags != 0U;
    switch (source.placement) {
    case UASSET_BULK_PLACEMENT_NONE:
        record.placement = BulkPlacement::none;
        break;
    case UASSET_BULK_PLACEMENT_INLINE:
        record.placement = BulkPlacement::inline_payload;
        break;
    case UASSET_BULK_PLACEMENT_END_OF_PACKAGE:
        record.placement = BulkPlacement::end_of_package;
        break;
    case UASSET_BULK_PLACEMENT_SEPARATE_FILE:
        record.placement = BulkPlacement::separate_file;
        break;
    case UASSET_BULK_PLACEMENT_WORKSPACE_DOMAIN:
        record.placement = BulkPlacement::workspace_domain;
        break;
    default:
        record.placement = BulkPlacement::unknown;
        break;
    }
    return record;
}

} // namespace

uasset_status uasset_bulk_record_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                        uasset_bulk_record_info* out, size_t* out_consumed,
                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output and input pointers are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            BulkRecordInfo decoded;
            ValueResult<std::size_t> consumed =
                libuasset::decode_bulk_record(bytes, swapped != 0U, decoded);
            if (!consumed) {
                return set_error(error, consumed.error());
            }
            uasset_bulk_record_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.flags = decoded.flags;
            result.element_count = decoded.element_count;
            result.size_on_disk = decoded.size_on_disk;
            result.offset = decoded.offset;
            result.has_bad_data_version = decoded.has_bad_data_version ? 1U : 0U;
            result.bad_data_version = decoded.bad_data_version;
            result.has_duplicate = decoded.has_duplicate ? 1U : 0U;
            result.duplicate_flags = decoded.duplicate_flags;
            result.duplicate_size_on_disk = decoded.duplicate_size_on_disk;
            result.duplicate_offset = decoded.duplicate_offset;
            result.placement = public_placement(decoded.placement);
            result.is_compressed = decoded.is_compressed ? 1U : 0U;
            result.has_unknown_flags = decoded.has_unknown_flags ? 1U : 0U;
            *out = result;
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk record decode failure");
}

uasset_status uasset_bulk_record_validate_payload_support(const uasset_bulk_record_info* record,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Bulk record metadata is required", GSection);
            }
            const BulkRecordInfo internal = internal_record(*record);
            const libuasset::Status status = libuasset::validate_bulk_payload_support(internal);
            if (!status) {
                return set_error(error, status.error());
            }
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected bulk payload validation failure");
}

uasset_status uasset_editor_bulk_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uasset_editor_bulk_data_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output and input pointers are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            EditorBulkDataInfo decoded;
            ValueResult<std::size_t> consumed =
                libuasset::decode_editor_bulk_data(bytes, swapped != 0U, decoded);
            if (!consumed) {
                return set_error(error, consumed.error());
            }
            uasset_editor_bulk_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.flags = decoded.flags;
            for (std::size_t index = 0; index < 4U; ++index) {
                result.bulk_data_id_words[index] = decoded.bulk_data_id_words[index];
            }
            std::memcpy(result.payload_content_id, decoded.payload_content_id.data(),
                        sizeof(result.payload_content_id));
            result.payload_size = decoded.payload_size;
            result.has_offset_in_file = decoded.has_offset_in_file ? 1U : 0U;
            result.offset_in_file = decoded.offset_in_file;
            result.has_unknown_flags = decoded.has_unknown_flags ? 1U : 0U;
            result.is_transient_flags_present = decoded.is_transient_flags_present ? 1U : 0U;
            fill_editor_flag_fields(decoded.flags, result);
            *out = result;
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected editor bulk data decode failure");
}

uasset_status uasset_package_resolve_bulk_payload_offset(const uasset_package* package,
                                                         const uasset_bulk_record_info* record,
                                                         uint64_t* out_file_offset,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || record == nullptr || out_file_offset == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, record and output are required", GSection);
            }
            const BulkRecordInfo internal = internal_record(*record);
            const libuasset::Package& source = package->package;
            ValueResult<std::uint64_t> resolved = libuasset::resolve_bulk_payload_offset(
                internal, source.summary.bulk_data_start_offset, source.summary.versions.ue5);
            if (!resolved) {
                return set_error(error, resolved.error());
            }
            const BulkPayloadBounds bounds = libuasset::bulk_payload_bounds_for_package(source);
            ValueResult<BulkPayloadRange> span =
                libuasset::validate_bulk_payload_range(internal, *resolved, bounds);
            if (!span) {
                return set_error(error, span.error());
            }
            *out_file_offset = span->file_offset;
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected bulk payload offset resolution failure");
}

uasset_status uasset_package_replace_bulk_region(uasset_package* package, const uint8_t* data,
                                                 size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and bulk data bytes are required", GSection);
            }
            std::vector<std::uint8_t> replacement;
            if (size != 0U) {
                replacement.assign(data, data + size);
            }
            package->package.bulk_region_override = true;
            package->package.staged_bulk_region = std::move(replacement);
            package->package.modified = true;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk region replacement failure");
}

uasset_status uasset_bulk_record_normalize_uncooked_flags(uint32_t stored_flags, uint32_t placement,
                                                          uint32_t* out_flags,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_flags == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Flag output pointer is required", GSection);
            }
            BulkPlacement internal = BulkPlacement::unknown;
            if (placement == UASSET_BULK_PLACEMENT_INLINE)
                internal = BulkPlacement::inline_payload;
            else if (placement == UASSET_BULK_PLACEMENT_END_OF_PACKAGE)
                internal = BulkPlacement::end_of_package;
            else
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Uncooked normalization requires inline or end-of-package placement", GSection);
            std::uint32_t normalized = 0U;
            const libuasset::Status status =
                libuasset::normalize_uncooked_bulk_flags(stored_flags, internal, normalized);
            if (!status)
                return set_error(error, status.error());
            *out_flags = normalized;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk flag normalization failure");
}

uasset_status uasset_bulk_record_encode_uncooked(const uasset_bulk_record_info* record,
                                                 uint8_t swapped, uint32_t placement,
                                                 const uint8_t* payload, size_t payload_size,
                                                 uint8_t* out, size_t out_capacity,
                                                 size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr || out == nullptr || out_consumed == nullptr ||
                (payload == nullptr && payload_size != 0U)) {
                return tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Record, payload, output buffer and consumed pointer are required", GSection);
            }
            BulkPlacement internal = BulkPlacement::unknown;
            if (placement == UASSET_BULK_PLACEMENT_INLINE)
                internal = BulkPlacement::inline_payload;
            else if (placement == UASSET_BULK_PLACEMENT_END_OF_PACKAGE)
                internal = BulkPlacement::end_of_package;
            else
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Uncooked encoding requires inline or end-of-package placement",
                                    GSection);
            const std::span<const std::uint8_t> payload_span =
                payload == nullptr ? std::span<const std::uint8_t>()
                                   : std::span<const std::uint8_t>(payload, payload_size);
            const BulkRecordInfo converted = internal_record(*record);
            ValueResult<std::vector<std::uint8_t>> encoded = libuasset::encode_uncooked_bulk_record(
                converted, internal, payload_span, swapped != 0U);
            if (!encoded)
                return set_error(error, encoded.error());
            if (encoded->size() > out_capacity)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is too small for encoded bulk record", GSection);
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected uncooked bulk record encode failure");
}

uasset_status uasset_bulk_record_encode(const uasset_bulk_record_info* record, uint8_t swapped,
                                        uint8_t* out, size_t out_capacity, size_t* out_consumed,
                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Record, output buffer and consumed pointer are required",
                                    GSection);
            }
            const BulkRecordInfo internal = internal_record(*record);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_bulk_record(internal, swapped != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->size() > out_capacity) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is too small for encoded bulk record", GSection);
            }
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected bulk record encode failure");
}

uasset_status uasset_bulk_compressed_framing_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size,
                                                    uasset_bulk_compressed_framing_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            ValueResult<libuasset::BulkCompressedFraming> decoded =
                libuasset::decode_bulk_compressed_framing(bytes, swapped != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_bulk_compressed_framing_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.format = static_cast<std::uint32_t>(decoded->format);
            result.chunk_size = decoded->chunk_size;
            result.summary_compressed_size = decoded->summary_compressed_size;
            result.summary_uncompressed_size = decoded->summary_uncompressed_size;
            result.has_compressor_name = decoded->has_compressor_name ? 1U : 0U;
            result.compressor_name.index = decoded->compressor_name.index;
            result.compressor_name.number = decoded->compressor_name.number;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            result.opaque_tail_size = decoded->opaque_tail_size;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected compressed bulk framing decode failure");
}

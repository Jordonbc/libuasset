// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>

#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_bulk_record_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/bulk_data.h"

namespace {

using libuasset::BulkCompressedChunkInput;
using libuasset::BulkCompressedEncodeDesc;
using libuasset::BulkCompressedFormat;
using libuasset::BulkPayloadBounds;
using libuasset::BulkPayloadRange;
using libuasset::BulkPlacement;
using libuasset::BulkRecordInfo;
using libuasset::EditorBulkDataInfo;
using libuasset::Error;
using libuasset::ValueResult;
using libuasset::c_api_detail::bulk_placement_from_public;
using libuasset::c_api_detail::bulk_record_fits_public;
using libuasset::c_api_detail::bulk_record_from_public;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::public_bulk_record;
using libuasset::c_api_detail::public_bulk_record_ext;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::valid_bulk_record_ext_size;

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

/** Builds public metadata while rejecting duplicate sizes outside the legacy int32 field. */
bool fill_legacy_record(const BulkRecordInfo& decoded, uasset_bulk_record_info& result,
                        uasset_error* error) {
    if (!bulk_record_fits_public(decoded)) {
        set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                          "Duplicate size exceeds int32; use uasset_bulk_record_decode_ext",
                          GSection);
        return false;
    }
    result = public_bulk_record(decoded);
    return true;
}

} // namespace

uasset_status uasset_bulk_record_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                        uasset_bulk_record_info* out, size_t* out_consumed,
                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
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
            if (!fill_legacy_record(decoded, result, error)) {
                return UASSET_ERROR_UNSUPPORTED_OPERATION;
            }
            *out = result;
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected bulk record decode failure");
}

uasset_status uasset_bulk_record_decode_ext(uint8_t swapped, const uint8_t* data, size_t size,
                                            uasset_bulk_record_info_ext* out, size_t* out_consumed,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U) ||
                !valid_bulk_record_ext_size(out->base.struct_size)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Extended output and input pointers are required",
                                         GSection);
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
            *out = public_bulk_record_ext(decoded);
            *out_consumed = *consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected extended bulk record decode failure");
}

uasset_status uasset_bulk_record_validate_payload_support(const uasset_bulk_record_info* record,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Bulk record metadata is required", GSection);
            }
            const BulkRecordInfo internal = bulk_record_from_public(*record);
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
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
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
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Package, record and output are required", GSection);
            }
            const BulkRecordInfo internal = bulk_record_from_public(*record);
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
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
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
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Flag output pointer is required", GSection);
            }
            const BulkPlacement internal = bulk_placement_from_public(placement);
            if (internal != BulkPlacement::inline_payload &&
                internal != BulkPlacement::end_of_package) {
                return set_bounded_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Uncooked normalization requires inline or end-of-package placement", GSection);
            }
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
                return set_bounded_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Record, payload, output buffer and consumed pointer are required", GSection);
            }
            const BulkPlacement internal = bulk_placement_from_public(placement);
            if (internal != BulkPlacement::inline_payload &&
                internal != BulkPlacement::end_of_package) {
                return set_bounded_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Uncooked encoding requires inline or end-of-package placement", GSection);
            }
            const std::span<const std::uint8_t> payload_span =
                payload == nullptr ? std::span<const std::uint8_t>()
                                   : std::span<const std::uint8_t>(payload, payload_size);
            const BulkRecordInfo converted = bulk_record_from_public(*record);
            ValueResult<std::vector<std::uint8_t>> encoded = libuasset::encode_uncooked_bulk_record(
                converted, internal, payload_span, swapped != 0U);
            if (!encoded)
                return set_error(error, encoded.error());
            if (encoded->size() > out_capacity)
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Output buffer is too small for encoded bulk record",
                                         GSection);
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
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Record, output buffer and consumed pointer are required",
                                         GSection);
            }
            const BulkRecordInfo internal = bulk_record_from_public(*record);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_bulk_record(internal, swapped != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->size() > out_capacity) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Output buffer is too small for encoded bulk record",
                                         GSection);
            }
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected bulk record encode failure");
}

uasset_status uasset_bulk_record_encode_ext(const uasset_bulk_record_info_ext* record,
                                            uint8_t swapped, uint8_t* out, size_t out_capacity,
                                            size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (record == nullptr || out == nullptr || out_consumed == nullptr ||
                !valid_bulk_record_ext_size(record->base.struct_size)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Extended record, output buffer and consumed pointer are "
                                         "required",
                                         GSection);
            }
            const BulkRecordInfo internal = bulk_record_from_public(*record);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_bulk_record(internal, swapped != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->size() > out_capacity) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Output buffer is too small for encoded bulk record",
                                         GSection);
            }
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected extended bulk record encode failure");
}

uasset_status uasset_bulk_compressed_framing_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size,
                                                    uasset_bulk_compressed_framing_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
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

uasset_status uasset_bulk_compressed_stream_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, int64_t expected_size,
                                                   uint8_t allow_partial, uint8_t require_zlib,
                                                   uasset_bulk_compressed_stream_info* info,
                                                   uasset_bulk_compressed_chunk_info* out_chunks,
                                                   size_t out_chunks_capacity,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr || (data == nullptr && size != 0U) ||
                (out_chunks == nullptr && out_chunks_capacity != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Stream input, info and chunk storage are required",
                                         GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const libuasset::ValueResult<libuasset::BulkCompressedStreamInfo> decoded =
                libuasset::decode_bulk_compressed_stream(bytes, swapped != 0U, expected_size,
                                                         allow_partial != 0U, require_zlib != 0U,
                                                         GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (decoded->chunks.size() > out_chunks_capacity) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Chunk output capacity is too small", GSection);
            }
            uasset_bulk_compressed_stream_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.format = static_cast<std::uint32_t>(decoded->format);
            result.field_swapped = decoded->field_swapped ? 1U : 0U;
            result.compressor_index = decoded->compressor_index;
            result.has_custom_compressor_name = decoded->has_custom_compressor_name ? 1U : 0U;
            result.compression_format = static_cast<std::uint32_t>(decoded->compression_format);
            result.compression_format_valid = decoded->compression_format_valid ? 1U : 0U;
            result.chunk_size = decoded->chunk_size;
            result.summary_compressed_size = decoded->summary_compressed_size;
            result.summary_uncompressed_size = decoded->summary_uncompressed_size;
            result.consumed = decoded->consumed;
            copy_c_string(result.custom_compressor_name, sizeof(result.custom_compressor_name),
                          decoded->custom_compressor_name);
            result.chunk_count = decoded->chunks.size();
            result.out_chunks = out_chunks;
            result.out_chunks_capacity = out_chunks_capacity;
            for (std::size_t index = 0U; index < decoded->chunks.size(); ++index) {
                out_chunks[index].struct_size =
                    static_cast<std::uint32_t>(sizeof(uasset_bulk_compressed_chunk_info));
                out_chunks[index].compressed_size = decoded->chunks[index].compressed_size;
                out_chunks[index].uncompressed_size = decoded->chunks[index].uncompressed_size;
                out_chunks[index].payload_offset = decoded->chunks[index].payload_offset;
            }
            *info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected compressed bulk stream decode failure");
}

uasset_status uasset_bulk_compressed_stream_encode(const uasset_bulk_compressed_encode_desc* desc,
                                                   uint8_t* out, size_t out_capacity,
                                                   size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || out_size == nullptr || (out == nullptr && out_capacity != 0U) ||
                (desc->chunks == nullptr && desc->chunk_count != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Encoding description and outputs are required", GSection);
            }
            std::vector<BulkCompressedChunkInput> chunks;
            chunks.reserve(desc->chunk_count);
            for (std::size_t index = 0U; index < desc->chunk_count; ++index) {
                const uasset_bulk_compressed_chunk_input& source = desc->chunks[index];
                if ((source.compressed_data == nullptr && source.compressed_size != 0U) ||
                    source.uncompressed_size < 0) {
                    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             "Chunk input is invalid", GSection);
                }
                chunks.push_back(BulkCompressedChunkInput{
                    source.compressed_data == nullptr
                        ? std::span<const std::uint8_t>()
                        : std::span<const std::uint8_t>(source.compressed_data,
                                                        source.compressed_size),
                    source.uncompressed_size});
            }
            BulkCompressedEncodeDesc internal;
            internal.format = desc->format == UASSET_BULK_COMPRESSED_FORMAT_V2
                                  ? BulkCompressedFormat::v2
                                  : BulkCompressedFormat::legacy_v1;
            internal.chunk_size = desc->chunk_size;
            internal.chunks = chunks;
            internal.swapped = desc->swapped != 0U;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_bulk_compressed_stream(internal, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (out != nullptr) {
                if (encoded->size() > out_capacity) {
                    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             "Output buffer is too small for encoded stream",
                                             GSection);
                }
                std::memcpy(out, encoded->data(), encoded->size());
            }
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected compressed bulk stream encode failure");
}

uint32_t uasset_bulk_compression_format_from_flags(uint32_t flags) {
    return static_cast<std::uint32_t>(libuasset::compression_format_from_deprecated_flags(flags));
}

uint32_t uasset_bulk_v2_compressor_format(uint8_t index, const char* custom_name) {
    return static_cast<std::uint32_t>(libuasset::compression_format_from_v2_name(
        index, custom_name == nullptr ? std::string_view() : std::string_view(custom_name)));
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_sequence_bounds.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "anim-compressed-bounds";
constexpr std::uint32_t GByteFlagMask = 0xFFU;

/** Builds one malformed-structure error with a section tag. */
uasset_status malformed(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, message, GSection);
}

} // namespace

uasset_status uasset_anim_compressed_inspect_bounds(uint8_t swapped, const uint8_t* data,
                                                    size_t size, uint8_t ddc_curve_names,
                                                    uint8_t has_bulk_flag_gate,
                                                    uasset_anim_compressed_bounds_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input bytes and output are required", GSection);
            }
            uasset_anim_compressed_header_info header;
            std::memset(&header, 0, sizeof(header));
            header.struct_size = static_cast<std::uint32_t>(sizeof(header));
            size_t consumed = 0U;
            const uasset_status header_status = uasset_anim_compressed_header_decode(
                (swapped & GByteFlagMask) != 0U ? 1U : 0U, data, size, ddc_curve_names,
                has_bulk_flag_gate, &header, &consumed, error);
            if (header_status != UASSET_OK) {
                return header_status;
            }
            uasset_anim_compressed_bounds_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.header = header;
            result.header.struct_size = static_cast<std::uint32_t>(sizeof(result.header));
            const std::uint64_t total = static_cast<std::uint64_t>(size);
            std::uint64_t tail_offset = 0U;
            if (header.uses_bulk_data_for_load != 0U) {
                result.flags |= UASSET_ANIM_COMPRESSED_BOUNDS_BULK_RECORD;
                if (header.has_bulk_record == 0U) {
                    return malformed(error, "Bulk animation path lacks a decoded bulk record");
                }
                if (header.bulk_record_offset > total ||
                    header.bulk_record_size > total - header.bulk_record_offset) {
                    return malformed(error, "Bulk animation record exceeds available input");
                }
                const std::uint64_t record_end =
                    header.bulk_record_offset + header.bulk_record_size;
                if (header.bulk_record.placement == UASSET_BULK_PLACEMENT_INLINE) {
                    if (header.bulk_record.size_on_disk < 0 ||
                        static_cast<std::uint64_t>(header.bulk_record.size_on_disk) >
                            total - record_end) {
                        return malformed(error, "Inline bulk payload exceeds available input");
                    }
                    result.bulk_inline_payload_offset = record_end;
                    result.bulk_inline_payload_size =
                        static_cast<std::uint64_t>(header.bulk_record.size_on_disk);
                    result.flags |= UASSET_ANIM_COMPRESSED_BOUNDS_BULK_INLINE_PAYLOAD;
                    tail_offset = record_end + result.bulk_inline_payload_size;
                } else {
                    tail_offset = record_end;
                }
            } else {
                if (header.byte_stream_offset > total ||
                    static_cast<std::uint64_t>(header.num_bytes) >
                        total - header.byte_stream_offset) {
                    return malformed(error, "Inline animation byte stream exceeds input");
                }
                result.flags |= UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM;
                result.byte_stream_size = static_cast<std::uint64_t>(header.num_bytes);
                tail_offset = header.byte_stream_offset + result.byte_stream_size;
            }
            if (tail_offset > total) {
                return malformed(error, "Animation opaque tail offset exceeds input");
            }
            result.opaque_tail_offset = tail_offset;
            result.opaque_tail_size = total - tail_offset;
            if (result.opaque_tail_size != 0U) {
                result.flags |= UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected compressed animation bounds failure");
}

uasset_status uasset_package_inspect_anim_sequence_compressed_bounds(
    const uasset_package* package, uint32_t export_index, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, uasset_anim_sequence_compressed_bounds_info* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            uasset_anim_sequence_compressed_info sequence;
            std::memset(&sequence, 0, sizeof(sequence));
            sequence.struct_size = static_cast<std::uint32_t>(sizeof(sequence));
            uasset_anim_compressed_data* data = nullptr;
            const uasset_status sequence_status = uasset_package_decode_anim_sequence_compressed(
                package, export_index, ddc_curve_names, has_bulk_flag_gate, &sequence, &data,
                error);
            uasset_anim_compressed_data_release(data);
            if (sequence_status != UASSET_OK) {
                return sequence_status;
            }
            uasset_anim_sequence_compressed_bounds_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_compressed_data_flag = sequence.has_compressed_data_flag;
            result.has_compressed_data = sequence.has_compressed_data;
            result.flag_offset = sequence.flag_offset;
            if (sequence.has_compressed_data != 0U) {
                const std::uint8_t* payload = nullptr;
                size_t payload_size = 0U;
                const uasset_status payload_status =
                    uasset_package_get_export_payload(const_cast<uasset_package*>(package),
                                                      export_index, &payload, &payload_size, error);
                if (payload_status != UASSET_OK) {
                    return payload_status;
                }
                if (sequence.compressed_data_offset > payload_size) {
                    return malformed(error, "Compressed animation offset exceeds export payload");
                }
                uasset_package_info package_info;
                std::memset(&package_info, 0, sizeof(package_info));
                package_info.struct_size = static_cast<std::uint32_t>(sizeof(package_info));
                const uasset_status info_status = uasset_package_get_info(
                    const_cast<uasset_package*>(package), &package_info, error);
                if (info_status != UASSET_OK) {
                    return info_status;
                }
                const std::size_t start = static_cast<std::size_t>(sequence.compressed_data_offset);
                const uasset_status bounds_status = uasset_anim_compressed_inspect_bounds(
                    package_info.byte_swapped, payload + start, payload_size - start,
                    ddc_curve_names, has_bulk_flag_gate, &result.framing, error);
                if (bounds_status != UASSET_OK) {
                    return bounds_status;
                }
                result.compressed_data_offset = sequence.compressed_data_offset;
                result.has_framing = 1U;
                result.flags = result.framing.flags;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected AnimSequence compressed-bounds inspection failure");
}

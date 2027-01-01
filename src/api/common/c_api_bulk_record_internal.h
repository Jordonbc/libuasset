// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <cstring>
#include <limits>

#include "api/common/c_api_internal.h"
#include "package/bulk_data.h"
#include <libuasset/advanced/package/bulk_data.h>

namespace libuasset::c_api_detail {

/**
 * Maps a public uasset_bulk_placement value to the internal enum.
 *
 * Unknown values map to BulkPlacement::unknown.
 *
 * @param placement Public placement value.
 * @return Corresponding internal placement classification.
 */
inline BulkPlacement bulk_placement_from_public(std::uint32_t placement) noexcept {
    switch (placement) {
    case UASSET_BULK_PLACEMENT_NONE:
        return BulkPlacement::none;
    case UASSET_BULK_PLACEMENT_INLINE:
        return BulkPlacement::inline_payload;
    case UASSET_BULK_PLACEMENT_END_OF_PACKAGE:
        return BulkPlacement::end_of_package;
    case UASSET_BULK_PLACEMENT_SEPARATE_FILE:
        return BulkPlacement::separate_file;
    case UASSET_BULK_PLACEMENT_WORKSPACE_DOMAIN:
        return BulkPlacement::workspace_domain;
    default:
        return BulkPlacement::unknown;
    }
}

/**
 * Maps an internal placement classification to the public value.
 *
 * @param placement Internal placement classification.
 * @return Public uasset_bulk_placement value.
 */
inline std::uint32_t bulk_placement_to_public(BulkPlacement placement) noexcept {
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

/**
 * Converts public record metadata into the internal decoder model.
 *
 * @param source Public bulk record description.
 * @return Converted internal bulk record metadata.
 */
inline BulkRecordInfo bulk_record_from_public(const uasset_bulk_record_info& source) noexcept {
    BulkRecordInfo record;
    record.flags = source.flags;
    record.element_count = source.element_count;
    record.size_on_disk = source.size_on_disk;
    record.offset = source.offset;
    record.has_bad_data_version = source.has_bad_data_version != 0U;
    record.bad_data_version = source.bad_data_version;
    record.has_duplicate = source.has_duplicate != 0U;
    record.duplicate_flags = source.duplicate_flags;
    record.duplicate_size_on_disk = static_cast<std::int64_t>(source.duplicate_size_on_disk);
    record.duplicate_offset = source.duplicate_offset;
    record.placement = bulk_placement_from_public(source.placement);
    record.is_compressed = source.is_compressed != 0U;
    record.has_unknown_flags = source.has_unknown_flags != 0U;
    return record;
}

/**
 * Converts extended public record metadata into the internal decoder model.
 *
 * The 64-bit duplicate size takes precedence when nonzero.
 *
 * @param source Extended public bulk record description.
 * @return Converted internal bulk record metadata.
 */
inline BulkRecordInfo bulk_record_from_public(const uasset_bulk_record_info_ext& source) noexcept {
    BulkRecordInfo record = bulk_record_from_public(source.base);
    record.duplicate_size_on_disk =
        source.duplicate_size_on_disk_64 != 0
            ? source.duplicate_size_on_disk_64
            : static_cast<std::int64_t>(source.base.duplicate_size_on_disk);
    return record;
}

/**
 * Reports whether the duplicate size fits the legacy int32 public field.
 *
 * @param record Internal bulk record metadata.
 * @return True when there is no duplicate or its size fits int32.
 */
inline bool bulk_record_fits_public(const BulkRecordInfo& record) noexcept {
    return !record.has_duplicate ||
           (record.duplicate_size_on_disk >= std::numeric_limits<std::int32_t>::min() &&
            record.duplicate_size_on_disk <= std::numeric_limits<std::int32_t>::max());
}

/**
 * Builds public metadata from an internal bulk record.
 *
 * When the duplicate size exceeds int32 the legacy field is zeroed
 * deterministically; callers that must reject such records check
 * bulk_record_fits_public first. All struct fields and padding are zeroed and
 * struct_size is set.
 *
 * @param record Internal bulk record metadata.
 * @return Filled public bulk record metadata.
 */
inline uasset_bulk_record_info public_bulk_record(const BulkRecordInfo& record) noexcept {
    uasset_bulk_record_info result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.flags = record.flags;
    result.element_count = record.element_count;
    result.size_on_disk = record.size_on_disk;
    result.offset = record.offset;
    result.has_bad_data_version = record.has_bad_data_version ? 1U : 0U;
    result.bad_data_version = record.bad_data_version;
    result.has_duplicate = record.has_duplicate ? 1U : 0U;
    result.duplicate_flags = record.duplicate_flags;
    result.duplicate_size_on_disk = bulk_record_fits_public(record)
                                        ? static_cast<std::int32_t>(record.duplicate_size_on_disk)
                                        : 0;
    result.duplicate_offset = record.duplicate_offset;
    result.placement = bulk_placement_to_public(record.placement);
    result.is_compressed = record.is_compressed ? 1U : 0U;
    result.has_unknown_flags = record.has_unknown_flags ? 1U : 0U;
    return result;
}

/**
 * Builds extended public metadata with the full 64-bit duplicate size.
 *
 * @param record Internal bulk record metadata.
 * @return Filled extended public bulk record metadata.
 */
inline uasset_bulk_record_info_ext public_bulk_record_ext(const BulkRecordInfo& record) noexcept {
    uasset_bulk_record_info_ext result;
    std::memset(&result, 0, sizeof(result));
    result.base = public_bulk_record(record);
    result.duplicate_size_on_disk_64 = record.duplicate_size_on_disk;
    result.reserved3 = bulk_record_fits_public(record) ? 0U : UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY;
    return result;
}

/**
 * Reports whether a public extended record struct_size is acceptable.
 *
 * The extended structure starts with the legacy base record, so its leading
 * struct_size describes at least the base layout; shorter values are rejected.
 *
 * @param struct_size Caller-supplied struct_size value.
 * @return True when struct_size is 0 or at least sizeof(uasset_bulk_record_info).
 */
inline bool valid_bulk_record_ext_size(std::uint32_t struct_size) noexcept {
    return struct_size == 0U || struct_size >= sizeof(uasset_bulk_record_info);
}

} // namespace libuasset::c_api_detail

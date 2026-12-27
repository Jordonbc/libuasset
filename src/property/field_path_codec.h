// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package_tables.h"
#include "property/typed_property_access.h"

namespace libuasset {
struct Package;
}

namespace libuasset::field_path_detail {

/** Maximum serialized FieldPath segment count representable as a non-negative i32. */
inline constexpr std::uint32_t GFieldPathMaxCount = 0x7FFFFFFFU;

/** Private decoded FieldPath metadata before public C output allocation. */
struct DecodedFieldPath {
    /** True when the stored owner gate serialized an owner package index. */
    bool owner_serialized = false;
    /** True when a single None segment or null owner normalized the path empty. */
    bool normalized_empty = false;
    /** Serialized owner package index, or 0 when absent/null. */
    std::int32_t owner_package_index = 0;
    /** Classification of the serialized owner package index. */
    PackageIndexKind owner_kind = PackageIndexKind::null_reference;
    /** Zero-based owner table index, or -1 when absent/null. */
    std::int32_t owner_table_index = -1;
    /** Validated segment FName references in serialized order. */
    std::vector<NameRef> segments;
    /** Resolved display path. */
    std::string path;
};

/** C-neutral FieldPath encoding request. */
struct FieldPathSpec {
    /** Stored owner package index; 0 when no owner applies. */
    std::int32_t owner_package_index = 0;
    /** Validated segment FName references in serialized order. */
    std::span<const NameRef> segments;
};

/**
 * Reports whether stored package versions serialize the FieldPath owner.
 *
 * @param package Source package supplying stored versions.
 * @return True when the FortniteMain or Release owner gate is met.
 */
bool field_path_owner_serialized(const Package& package);

/**
 * Locates one plain FieldPathProperty value region in a caller-declared stream.
 *
 * @param package Source package.
 * @param range Private caller-declared tagged stream range.
 * @param ordinal Root-stream property ordinal.
 * @return Borrowed value bytes or a field-path error.
 */
ValueResult<std::span<const std::uint8_t>>
locate_field_path_value(const Package& package, PropertyStreamRange range, std::uint32_t ordinal);

/**
 * Decodes one serialized FieldPathProperty value.
 *
 * @param package Source package supplying versions, names, tables and limits.
 * @param bytes Caller-bounded FieldPath value bytes.
 * @return Decoded private metadata or a field-path error.
 */
ValueResult<DecodedFieldPath> decode_field_path_value(const Package& package,
                                                      std::span<const std::uint8_t> bytes);

/**
 * Validates a FieldPath segment count against wire and container limits.
 *
 * @param package Source package supplying parsing limits.
 * @param count Requested segment count.
 * @return Empty Status when the count is encodable.
 */
Status validate_field_path_segment_count(const Package& package, std::uint64_t count);

/**
 * Encodes one FieldPathProperty value using package versions, names and limits.
 *
 * @param package Source package supplying versions, names, tables and limits.
 * @param spec Validated owner and segment description.
 * @return Encoded value bytes or a field-path error.
 */
ValueResult<std::vector<std::uint8_t>> encode_field_path_value(const Package& package,
                                                               const FieldPathSpec& spec);

} // namespace libuasset::field_path_detail

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"

namespace libuasset {

/** Private sentinel for an absent schema node index. */
inline constexpr std::uint32_t GSchemaNoIndex = UINT32_MAX;

/** Private semantic kind of one decoded external field extra. */
enum class SchemaExtraKind : std::uint32_t {
    /** One uint8 value. */
    uint8 = 0U,
    /** Signed 16-bit value. */
    int16 = 1U,
    /** Unsigned 16-bit value. */
    uint16 = 2U,
    /** Signed 32-bit value. */
    int32 = 3U,
    /** Unsigned 32-bit value. */
    uint32 = 4U,
    /** Signed 64-bit value. */
    int64 = 5U,
    /** Unsigned 64-bit value. */
    uint64 = 6U,
    /** IEEE binary32 value. */
    float32 = 7U,
    /** IEEE binary64 value. */
    float64 = 8U,
    /** Strict 32-bit archive boolean. */
    bool32 = 9U,
    /** Validated FName reference. */
    fname = 10U,
    /** Validated signed package index. */
    package_ref = 11U,
    /** Nested SerializeSingleField child. */
    nested_field = 12U,
};

/** Private semantic slot of one validated external package reference. */
enum class SchemaPackageRefSlot : std::uint32_t {
    /** Keep the validated reference only in the extra value record. */
    generic = 0U,
    /** Also expose it as the field node's primary object_ref. */
    primary = 1U,
    /** Also expose it as the field node's secondary_object_ref. */
    secondary = 2U,
};

/** Private semantic storage for one decoded external field extra. */
struct SchemaExtraRecord {
    /** Semantic extra kind. */
    SchemaExtraKind kind = SchemaExtraKind::uint8;
    /** Nested field role. */
    std::uint32_t role = 0U;
    /** Child schema node index for nested extras, else GSchemaNoIndex. */
    std::uint32_t child_node_index = GSchemaNoIndex;
    /** Resolved FName value for FNAME extras. */
    NameRef name{};
    /** Validated signed package index for PACKAGE_REF extras. */
    std::int32_t package_ref = 0;
    /** Numeric value for unsigned integer/uint8 extras. */
    std::uint64_t unsigned_value = 0U;
    /** Numeric value for signed integer extras. */
    std::int64_t signed_value = 0;
    /** Floating-point value for FLOAT32/FLOAT64 extras. */
    double floating_value = 0.0;
    /** Boolean value for BOOL32 extras. */
    bool bool_value = false;
    /** True when name is populated. */
    bool has_name = false;
    /** True when package_ref is populated. */
    bool has_package_ref = false;
};

/** One validated external extra descriptor copied from a registration. */
struct ExternalExtraSpec {
    /** Extra wire kind. */
    SchemaExtraKind kind = SchemaExtraKind::uint8;
    /** Nested field role. */
    std::uint32_t role = 0U;
    /** Package reference slot policy. */
    SchemaPackageRefSlot slot = SchemaPackageRefSlot::generic;
};

/** Registered external field type layout. */
struct ExternalFieldSpec {
    /** Serialized type FName text. */
    std::string type_name;
    /** Ordered extra descriptors. */
    std::vector<ExternalExtraSpec> extras;
};

/** Owned registry state behind uasset_schema_registry. */
struct SchemaRegistry {
    /** Registered field layouts. */
    std::vector<ExternalFieldSpec> fields;

    /** Finds a registered layout by exact type name, or nullptr. */
    const ExternalFieldSpec* find(const std::string& type_name) const noexcept;
};

/** Private semantic result of parsing external field extras. */
struct ExternalFieldExtraResult {
    /** Decoded extra records in wire order. */
    std::vector<SchemaExtraRecord> extras;
    /** Primary raw package index carried by extras. */
    std::int32_t object_ref = 0;
    /** Nonzero when object_ref is populated. */
    std::uint8_t has_object_ref = 0U;
    /** Secondary raw package index carried by extras. */
    std::int32_t secondary_object_ref = 0;
    /** Nonzero when secondary_object_ref is populated. */
    std::uint8_t has_secondary_object_ref = 0U;
};

/**
 * Parses a sequence of external extras for one schema field node.
 *
 * @param reader Package-byte-order reader positioned after the FProperty base.
 * @param package Package supplying names and package-index bounds.
 * @param limits Parsing limits.
 * @param spec External layout descriptor sequence.
 * @param result Receives decoded extras and primary/secondary object refs.
 * @param parse_nested Callback parsing one nested SerializeSingleField child.
 * @return Empty Status on success or a malformed_property error.
 */
Status parse_external_field_extras(
    BinaryReader& reader, const Package& package, const ParseLimits& limits,
    const ExternalFieldSpec& spec, ExternalFieldExtraResult& result,
    const std::function<Status(std::uint32_t role, std::uint32_t& child_index)>& parse_nested);

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/property_values.h"
#include "schema/schema_node_view.h"

namespace libuasset::immutable_struct {

/** Bounds shared by immutable schema construction and value decoding/encoding. */
inline constexpr std::uint32_t GMaxSchemaFields = 4096U;
inline constexpr std::uint32_t GMaxFieldArrayDim = 4096U;
inline constexpr std::size_t GMaxSchemaDepth = 32U;
inline constexpr std::uint64_t GValueNodeBudget = 65536U;

/** Resolved immutable field schema in property-link order. */
struct FieldSchema {
    /** Resolved field name text. */
    std::string name;
    /** Direct value property type descriptor. */
    PropertyTypeSpec type;
    /** Static array dimension count; expanded in order. */
    std::uint32_t array_dim = 1U;
    /** Expanded leaf value count of one element of this field. */
    std::uint64_t nested_values = 1U;
    /** Nested immutable struct fields when supplied explicitly. */
    std::vector<FieldSchema> nested;
};

/** Builds immutable field schemas from a decoded schema node view. */
Status build_fields_from_schema(const Package& package, const schema_detail::SchemaNodeView& schema,
                                std::uint32_t struct_node_index, std::vector<FieldSchema>& out);

} // namespace libuasset::immutable_struct

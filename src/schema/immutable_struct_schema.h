#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/property_values.h"

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/schema/schema.h>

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

/** Parses caller-supplied immutable field descriptors with bounded recursion. */
Status parse_field_descriptors(const Package& package, const uasset_struct_field_desc* fields,
                               std::uint32_t field_count, std::vector<FieldSchema>& out);

/** Builds immutable field schemas from a standalone schema property list. */
Status build_fields_from_schema(const Package& package, const uasset_schema_list* schema,
                                std::uint32_t struct_node_index, std::vector<FieldSchema>& out);

/** Builds immutable field schemas from a decoded native UStruct snapshot. */
Status build_fields_from_native_schema(const Package& package,
                                       const uasset_native_object* schema_object,
                                       std::uint32_t struct_node_index,
                                       std::vector<FieldSchema>& out);

/** Encodes ordered direct field values into an untagged immutable struct region. */
Status encode_immutable_fields(const Package& package, const std::vector<FieldSchema>& fields,
                               const uasset_struct_field_value* values, std::uint32_t value_count,
                               std::vector<std::uint8_t>& out);

} // namespace libuasset::immutable_struct

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "error.h"
#include "package.h"
#include "property_values.h"

#include "libuasset/libuasset_native_object.h"
#include "libuasset/libuasset_schema.h"

namespace libuasset::immutable_struct {

/** Resolved immutable field schema in property-link order. */
struct FieldSchema {
    /** Resolved field name text. */
    std::string name;
    /** Direct value property type descriptor. */
    PropertyTypeSpec type;
    /** Static array dimension count; expanded in order. */
    std::uint32_t array_dim = 1U;
    /** Nested immutable struct fields when supplied explicitly. */
    std::vector<FieldSchema> nested;
};

/** Builds immutable field schemas from a standalone schema property list. */
Status build_fields_from_schema(const Package& package, const lu_schema_list* schema,
                                std::uint32_t struct_node_index,
                                std::vector<FieldSchema>& out);

/** Builds immutable field schemas from a decoded native UStruct snapshot. */
Status build_fields_from_native_schema(const Package& package,
                                       const lu_native_object* schema_object,
                                       std::uint32_t struct_node_index,
                                       std::vector<FieldSchema>& out);

} // namespace libuasset::immutable_struct

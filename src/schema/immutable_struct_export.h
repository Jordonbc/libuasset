// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "schema/immutable_struct_schema.h"

namespace libuasset::immutable_struct {

/** One borrowed raw field value in property-link order. */
struct FieldValue {
    /** Borrowed package-order value bytes. */
    std::span<const std::uint8_t> bytes;
};

/** Validates that expanded fields expect exactly value_count direct values. */
Status validate_immutable_field_value_count(const std::vector<FieldSchema>& fields,
                                            std::size_t value_count);

/** Encodes ordered direct field values into an untagged immutable struct region. */
Status encode_immutable_fields(const Package& package, const std::vector<FieldSchema>& fields,
                               const std::vector<FieldValue>& values,
                               std::vector<std::uint8_t>& out);

} // namespace libuasset::immutable_struct

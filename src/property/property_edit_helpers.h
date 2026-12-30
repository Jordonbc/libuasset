// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"
#include "core/numeric_types.h"
#include "package/package.h"

namespace libuasset::property_edit_detail {

/** True for the four-byte package-index reference property root types. */
bool is_reference_property_type(std::string_view name) noexcept;

/** Resolves one canonical object path or null request to a package index. */
ValueResult<std::int32_t> resolve_reference_index(const Package& package, bool is_null,
                                                  const std::string& path, const char* section);

/** Semantic kind of a numeric edit input; unrelated kinds fail conversion. */
enum class NumericEditInputKind : std::uint8_t {
    unrelated = 0,
    signed_integer = 1,
    unsigned_integer = 2,
    floating_point = 3,
};

/** Provides typed signed/unsigned/float inputs for numeric scalar conversion. */
struct NumericEditInput {
    NumericEditInputKind kind = NumericEditInputKind::unrelated;
    std::int64_t signed_integer = 0;
    std::uint64_t unsigned_integer = 0;
    float float_bits = 0.0F;
    double floating_point = 0.0;
};

/** Converts a typed numeric edit into the target numeric scalar kind. */
ValueResult<NumericValue> convert_numeric_edit(const NumericEditInput& input,
                                               const NumericType& type, const char* section);

} // namespace libuasset::property_edit_detail

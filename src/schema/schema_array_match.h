#pragma once

#include <cstdint>
#include <string_view>

#include <libuasset/advanced/schema/schema_match.h>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "property/properties.h"

namespace libuasset {

/** Match flag indicating a valid in-range array index (LU_SCHEMA_MATCH_ARRAY_INDEX). */
inline constexpr std::uint32_t GSchemaArrayIndexMatchFlag =
    static_cast<std::uint32_t>(LU_SCHEMA_MATCH_ARRAY_INDEX);

/** Converts one public C ABI name reference to the internal representation. */
inline NameRef schema_match_from_public(lu_name_ref reference) noexcept {
    NameRef result;
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Converts one internal name reference to the public C ABI representation. */
inline lu_name_ref schema_match_to_public(const NameRef& reference) noexcept {
    lu_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Result of checking a property tag's array index against a schema dimension. */
struct SchemaArrayIndexMatch {
    /** LU_SCHEMA_MATCH_ARRAY_INDEX when the index is within the dimension. */
    std::uint32_t flags = 0U;
    /** True when a positive dimension exists but the index lies outside it. */
    bool out_of_range = false;
};

/**
 * Evaluates a tagged property's array index against a schema array dimension.
 *
 * @param array_dim Schema ArrayDim value.
 * @param has_array_index Whether the tag stores a modern ArrayIndex.
 * @param array_index Stored index, or zero when absent.
 * @return Match flags and out-of-range outcome.
 */
inline SchemaArrayIndexMatch match_schema_array_index(std::int32_t array_dim, bool has_array_index,
                                                      std::int32_t array_index) noexcept {
    SchemaArrayIndexMatch result;
    if (array_dim <= 0) {
        return result;
    }
    const std::int32_t index = has_array_index ? array_index : 0;
    if (index >= 0 && index < array_dim) {
        result.flags = GSchemaArrayIndexMatchFlag;
        return result;
    }
    result.out_of_range = true;
    return result;
}

/** Fixed-capacity formatted limit text without heap allocation. */
struct SchemaArrayDimLimitText {
    /** NUL-terminated "schema.array_dim[<dim>]" text. */
    char text[40]{};
};

/** Formats "schema.array_dim[<dim>]" using only stack storage. */
inline SchemaArrayDimLimitText format_schema_array_dim_limit(std::int32_t dim) noexcept {
    SchemaArrayDimLimitText out;
    constexpr std::string_view prefix = "schema.array_dim[";
    std::size_t position = 0U;
    for (const char value : prefix) {
        out.text[position++] = value;
    }
    const bool negative = dim < 0;
    if (negative) {
        out.text[position++] = '-';
    }
    std::uint32_t magnitude = negative
                                  ? static_cast<std::uint32_t>(-(static_cast<std::int64_t>(dim)))
                                  : static_cast<std::uint32_t>(dim);
    char digits[10]{};
    std::size_t digit_count = 0U;
    if (magnitude == 0U) {
        digits[digit_count++] = '0';
    } else {
        while (magnitude != 0U) {
            digits[digit_count++] = static_cast<char>('0' + (magnitude % 10U));
            magnitude /= 10U;
        }
    }
    while (digit_count != 0U) {
        out.text[position++] = digits[--digit_count];
    }
    out.text[position++] = ']';
    out.text[position] = '\0';
    return out;
}

/** Returns a structured out-of-range ArrayIndex failure with no output committed. */
inline lu_status schema_array_index_error(lu_error* error, const TaggedPropertyTag& tag,
                                          std::int32_t dim) noexcept {
    const SchemaArrayDimLimitText limit = format_schema_array_dim_limit(dim);
    const lu_status status = c_api_detail::set_bounded_error(
        error, LU_ERROR_MALFORMED_PROPERTY,
        "Property ArrayIndex is outside the resolved schema ArrayDim", "schema-match");
    if (error != nullptr) {
        error->offset = tag.tag_offset;
        error->has_offset = 1U;
        c_api_detail::copy_c_string(error->path, sizeof(error->path), "property.array_index");
        c_api_detail::copy_c_string(error->limit, sizeof(error->limit), limit.text);
    }
    return status;
}

} // namespace libuasset

#pragma once

#include <cstdint>
#include <libuasset/advanced/package/name_types.h>
#include <string_view>

#include <libuasset/advanced/schema/schema_match.h>

#include "core/error.h"
#include "property/properties.h"

namespace libuasset {

/** Match flag indicating a valid in-range array index (UASSET_SCHEMA_MATCH_ARRAY_INDEX). */
inline constexpr std::uint32_t GSchemaArrayIndexMatchFlag =
    static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_ARRAY_INDEX);

/** Converts one public C ABI name reference to the internal representation. */
inline NameRef schema_match_from_public(uasset_name_ref reference) noexcept {
    NameRef result;
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Converts one internal name reference to the public C ABI representation. */
inline uasset_name_ref schema_match_to_public(const NameRef& reference) noexcept {
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Result of checking a property tag's array index against a schema dimension. */
struct SchemaArrayIndexMatch {
    /** UASSET_SCHEMA_MATCH_ARRAY_INDEX when the index is within the dimension. */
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
inline Error schema_array_index_error(const TaggedPropertyTag& tag, std::int32_t dim) {
    const SchemaArrayDimLimitText limit = format_schema_array_dim_limit(dim);
    return make_error(ErrorCategory::malformed_property,
        "Property ArrayIndex is outside the resolved schema ArrayDim", "schema-match",
        tag.tag_offset, "property.array_index", limit.text);
}

} // namespace libuasset

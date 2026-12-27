// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

#include <libuasset/advanced/package/limits.h>

#include "core/parse_limits.h"

namespace libuasset::c_api_detail {

/** Converts one public unsigned limit value, using the default for zero. */
inline bool convert_public_limit(std::uint64_t value, std::size_t default_value,
                                 std::size_t& out) noexcept {
    if (value == 0U) {
        out = default_value;
        return true;
    }
    if (value > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return false;
    }
    out = static_cast<std::size_t>(value);
    return true;
}

/**
 * Validates and converts optional public parse limits into internal limits.
 *
 * A NULL pointer or zero struct_size selects compiled defaults; zero fields
 * select each field's default. A nonzero struct_size smaller than the public
 * structure or a nonzero reserved field is malformed. Values too large for a
 * platform size_t are rejected.
 *
 * @param limits Optional public limit structure.
 * @param out Receives validated internal limits.
 * @return True when limits are valid or absent, false when malformed.
 */
inline bool parse_public_parse_limits(const uasset_parse_limits* limits,
                                      ParseLimits& out) noexcept {
    const ParseLimits defaults{};
    out = defaults;
    if (limits == nullptr) {
        return true;
    }
    constexpr std::size_t GLegacySize = offsetof(uasset_parse_limits, max_value_nodes);
    const std::uint32_t struct_size = limits->struct_size;
    if (struct_size == 0U) {
        return true;
    }
    if (struct_size != GLegacySize && struct_size < sizeof(uasset_parse_limits)) {
        return false;
    }
    if (limits->reserved0 != 0U) {
        return false;
    }
    const bool includes_value_limits = struct_size >= sizeof(uasset_parse_limits);
    const std::uint64_t max_value_nodes = includes_value_limits ? limits->max_value_nodes : 0U;
    const std::uint64_t max_value_depth = includes_value_limits ? limits->max_value_depth : 0U;
    return convert_public_limit(limits->max_string_characters, defaults.max_string_characters,
                                out.max_string_characters) &&
           convert_public_limit(limits->max_name_characters, defaults.max_name_characters,
                                out.max_name_characters) &&
           convert_public_limit(limits->max_type_tree_nodes, defaults.max_type_tree_nodes,
                                out.max_type_tree_nodes) &&
           convert_public_limit(limits->max_nesting_depth, defaults.max_nesting_depth,
                                out.max_nesting_depth) &&
           convert_public_limit(limits->max_container_elements, defaults.max_container_elements,
                                out.max_container_elements) &&
           convert_public_limit(limits->max_property_tags, defaults.max_property_tags,
                                out.max_property_tags) &&
           convert_public_limit(limits->max_section_entries, defaults.max_section_entries,
                                out.max_section_entries) &&
           convert_public_limit(limits->max_metadata_entries, defaults.max_metadata_entries,
                                out.max_metadata_entries) &&
           convert_public_limit(max_value_nodes, defaults.max_value_nodes, out.max_value_nodes) &&
           convert_public_limit(max_value_depth, defaults.max_value_depth, out.max_value_depth);
}

} // namespace libuasset::c_api_detail

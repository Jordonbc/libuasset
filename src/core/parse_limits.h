// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"

namespace libuasset {

/** Default maximum nodes materialized for one decoded property value tree. */
inline constexpr std::size_t GDefaultMaxValueNodes = 65536U;
/** Default maximum recursion depth for decoded property values. */
inline constexpr std::size_t GDefaultMaxValueDepth = 64U;
/** Default maximum recursive nesting depth for type trees/metadata. */
inline constexpr std::size_t GDefaultMaxNestingDepth = 64U;
/** Default maximum nodes allowed in a property type-name tree. */
inline constexpr std::size_t GDefaultMaxTypeTreeNodes = 4096U;
/** Non-overridable safety ceilings preserving prior bounded recursion behavior. */
inline constexpr std::size_t GAbsoluteMaxValueNodes = GDefaultMaxValueNodes;
inline constexpr std::size_t GAbsoluteMaxValueDepth = GDefaultMaxValueDepth;
inline constexpr std::size_t GAbsoluteMaxNestingDepth = GDefaultMaxNestingDepth;
inline constexpr std::size_t GAbsoluteMaxTypeTreeNodes = GDefaultMaxTypeTreeNodes;

/**
 * Bounded parsing limits for untrusted input.
 *
 * These are implementation safety limits derived from
 * Specifications/27-Validation.md section 3 rather than format constants.
 */
struct ParseLimits {
    /** Maximum characters allowed in a general FString. */
    std::size_t max_string_characters = 1U << 20;
    /** Maximum characters allowed in a name table FString. */
    std::size_t max_name_characters = 1024;
    /** Maximum nodes allowed in a property tag type-name tree. */
    std::size_t max_type_tree_nodes = GDefaultMaxTypeTreeNodes;
    /** Maximum recursive nesting depth for type trees/metadata. */
    std::size_t max_nesting_depth = GDefaultMaxNestingDepth;
    /** Maximum elements allowed in a container/array. */
    std::size_t max_container_elements = 1U << 24;
    /** Maximum non-terminating tags materialized for a single tagged stream. */
    std::size_t max_property_tags = 1U << 16;
    /** Maximum entries allowed in a package section/table. */
    std::size_t max_section_entries = 1U << 24;
    /** Maximum entries allowed in a metadata section. */
    std::uint64_t max_metadata_entries = 1U << 20;
    /** Maximum nodes materialized for one decoded property value tree. */
    std::size_t max_value_nodes = GDefaultMaxValueNodes;
    /** Maximum recursion depth for decoded property values. */
    std::size_t max_value_depth = GDefaultMaxValueDepth;
};

/** Clamps configured value-node budget to the absolute safety ceiling. */
inline std::size_t effective_max_value_nodes(const ParseLimits& limits) noexcept {
    return limits.max_value_nodes < GAbsoluteMaxValueNodes ? limits.max_value_nodes
                                                           : GAbsoluteMaxValueNodes;
}

/** Clamps configured value-depth budget to the absolute safety ceiling. */
inline std::size_t effective_max_value_depth(const ParseLimits& limits) noexcept {
    return limits.max_value_depth < GAbsoluteMaxValueDepth ? limits.max_value_depth
                                                           : GAbsoluteMaxValueDepth;
}

/** Clamps configured type/metadata nesting depth to the absolute safety ceiling. */
inline std::size_t effective_max_nesting_depth(const ParseLimits& limits) noexcept {
    return limits.max_nesting_depth < GAbsoluteMaxNestingDepth ? limits.max_nesting_depth
                                                               : GAbsoluteMaxNestingDepth;
}

/** Clamps configured type-tree node budget to the absolute safety ceiling. */
inline std::size_t effective_max_type_tree_nodes(const ParseLimits& limits) noexcept {
    return limits.max_type_tree_nodes < GAbsoluteMaxTypeTreeNodes ? limits.max_type_tree_nodes
                                                                  : GAbsoluteMaxTypeTreeNodes;
}

/** Returns the smaller of a configured budget and an absolute safety cap. */
inline std::size_t bounded_limit(std::size_t configured, std::size_t absolute) noexcept {
    return configured < absolute ? configured : absolute;
}

/** Clamps configured array/table entry budget to the container and section limits. */
inline std::size_t effective_max_entries(const ParseLimits& limits) noexcept {
    return limits.max_container_elements < limits.max_section_entries
               ? limits.max_container_elements
               : limits.max_section_entries;
}

/** Clamps configured array/table entry budget to a reader's safety cap. */
inline std::size_t effective_max_entries(const ParseLimits& limits, std::size_t absolute) noexcept {
    return bounded_limit(effective_max_entries(limits), absolute);
}

/** Clamps configured metadata entry budget to the container and section limits. */
inline std::size_t effective_max_metadata_entries(const ParseLimits& limits) noexcept {
    const std::size_t configured = effective_max_entries(limits);
    const std::uint64_t metadata = limits.max_metadata_entries;
    return metadata < static_cast<std::uint64_t>(configured) ? static_cast<std::size_t>(metadata)
                                                             : configured;
}

/** Clamps configured metadata entry budget to a reader's safety cap. */
inline std::size_t effective_max_metadata_entries(const ParseLimits& limits,
                                                  std::size_t absolute) noexcept {
    return bounded_limit(effective_max_metadata_entries(limits), absolute);
}

/** Builds a no-offset error carrying a configured maximum budget. */
inline Error bounded_limit_error(ErrorCategory category, std::string_view message,
                                 const char* section, const char* path, std::uint64_t maximum) {
    Error error = make_error(category, std::string(message), section);
    error.path = path;
    error.limit = "maximum=" + std::to_string(maximum);
    return error;
}

/** Builds a positioned error carrying a configured maximum budget. */
inline Error bounded_limit_error(ErrorCategory category, std::string_view message,
                                 const char* section, std::uint64_t offset, const char* path,
                                 std::uint64_t maximum) {
    Error error = bounded_limit_error(category, message, section, path, maximum);
    error.offset = offset;
    error.has_offset = true;
    return error;
}

} // namespace libuasset

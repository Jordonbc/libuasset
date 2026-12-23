#pragma once

#include <cstddef>
#include <cstdint>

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

} // namespace libuasset

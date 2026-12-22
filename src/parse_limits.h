#pragma once

#include <cstddef>
#include <cstdint>

namespace libuasset {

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
    std::size_t max_type_tree_nodes = 4096;
    /** Maximum recursive nesting depth for type trees/metadata. */
    std::size_t max_nesting_depth = 64;
    /** Maximum elements allowed in a container/array. */
    std::size_t max_container_elements = 1U << 24;
    /** Maximum non-terminating tags materialized for a single tagged stream. */
    std::size_t max_property_tags = 1U << 16;
    /** Maximum entries allowed in a package section/table. */
    std::size_t max_section_entries = 1U << 24;
    /** Maximum entries allowed in a metadata section. */
    std::uint64_t max_metadata_entries = 1U << 20;
};

} // namespace libuasset

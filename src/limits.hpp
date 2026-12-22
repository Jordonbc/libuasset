#pragma once

#include <cstddef>
#include <cstdint>

namespace libuasset {

// Bounded parsing limits. These are implementation safety limits derived from
// Specifications/27-Validation.md section 3 rather than format constants.
struct ParseLimits {
    std::size_t max_string_characters = 1U << 20;
    std::size_t max_name_characters = 1024;
    std::size_t max_type_tree_nodes = 4096;
    std::size_t max_nesting_depth = 64;
    std::size_t max_container_elements = 1U << 24;
    std::size_t max_section_entries = 1U << 24;
    std::uint64_t max_metadata_entries = 1U << 20;
};

} // namespace libuasset

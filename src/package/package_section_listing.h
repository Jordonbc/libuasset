// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace libuasset {

struct Package;

/** Named package section with its recorded half-open byte range. */
struct PackageSectionDescriptor {
    /** Stable section name used for presentation. */
    std::string_view name;
    /** True when the section is present in the package. */
    bool present = false;
    /** Start offset in bytes from the start of the package buffer. */
    std::uint64_t offset = 0;
    /** End offset in bytes (exclusive). */
    std::uint64_t end = 0;

    /** Returns the range length, or 0 when end precedes offset. */
    std::uint64_t size() const noexcept {
        return end >= offset ? end - offset : 0;
    }
};

/**
 * Builds the ordered list of named package sections and their ranges.
 *
 * @param package Parsed package to inspect.
 * @return Section descriptor list.
 */
std::vector<PackageSectionDescriptor> list_package_sections(const Package& package);

} // namespace libuasset

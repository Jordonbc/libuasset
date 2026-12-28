// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/error.h"

namespace libuasset {

/**
 * Prefixes an error message with a source name and appends a preservation note
 * for failure categories that guarantee no output or partial modification.
 *
 * @param error Error to annotate (returned by value).
 * @param source_name Source label; no message change when empty.
 * @return Annotated copy of the error.
 */
Error add_source_context(Error error, const std::string& source_name);
/**
 * Lists the symbolic names of all known unsupported package flag bits set.
 *
 * @param flags Stored PackageFlags value.
 * @return Comma-separated flag names in specification order, empty when none.
 */
std::string describe_unsupported_package_flags(std::uint32_t flags);
/**
 * Returns true when every byte in the span is zero (also true for empty spans).
 */
bool is_all_zero(std::span<const std::uint8_t> bytes) noexcept;
/**
 * Compares two canonical object or package paths case-insensitively.
 *
 * Specifications/08-Object-References.md section 3.1 requires path/name
 * identity comparison to be case-insensitive while preserving stored case on
 * rewrite. This helper compares ASCII path characters without locale
 * dependence.
 *
 * @param left First path.
 * @param right Second path.
 * @return True when the paths are equal ignoring ASCII case.
 */
bool object_paths_equal(std::string_view left, std::string_view right) noexcept;
/**
 * Reports whether a name list already contains candidate ignoring ASCII case.
 *
 * @param names Existing package names.
 * @param candidate Name to search for.
 * @return True when any entry equals candidate under ASCII case folding.
 */
bool package_contains_name_case_insensitive(std::span<const std::string> names,
                                            std::string_view candidate) noexcept;

} // namespace libuasset

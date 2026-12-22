#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "error.h"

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
 * Returns true when every byte in the span is zero (also true for empty spans).
 */
bool is_all_zero(std::span<const std::uint8_t> bytes) noexcept;

} // namespace libuasset

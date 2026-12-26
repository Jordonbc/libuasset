#pragma once

#include <libuasset/advanced/package/limits.h>

#include "core/parse_limits.h"

namespace libuasset {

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
bool parse_public_parse_limits(const uasset_parse_limits* limits, ParseLimits& out) noexcept;

} // namespace libuasset

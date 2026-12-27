// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"
#include "core/parse_limits.h"

namespace libuasset {

/**
 * Validates known custom-version bounds before summary flags are inspected.
 *
 * Specifications/22 §4.3 places newer/negative known custom versions in the
 * version-rejection class before package flags, while the summary reader
 * rejects forbidden flags while parsing the summary. This preflight reads only
 * the version and custom-version prefix and returns an error when a registered
 * custom version is negative or newer than supported; all structural parsing
 * failures and other rejections are left to the normal summary reader so the
 * existing diagnostic order and messages remain unchanged.
 *
 * @param bytes Complete package bytes.
 * @param limits Parsing limits for the custom-version container.
 * @return Empty Status when no early custom-version rejection applies, or the
 *         registered custom-version error.
 */
Status validate_early_custom_versions(std::span<const std::uint8_t> bytes,
                                      const ParseLimits& limits);

} // namespace libuasset

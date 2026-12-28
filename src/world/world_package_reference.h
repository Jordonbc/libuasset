// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Validates a world package index against the package import/export tables.
 *
 * On failure returns a malformed-structure error whose message is
 * `<label> package index is out of range` in the given section, with optional
 * path and limit fields populated when provided.
 *
 * @param package Package supplying the import and export tables.
 * @param reference Raw package index to validate.
 * @param label Diagnostic label prefixed to the out-of-range message.
 * @param section Error section for the diagnostic.
 * @param path Optional diagnostic path; left empty when null.
 * @param limit Optional diagnostic limit; left empty when null.
 * @return Empty status when in range, otherwise an out-of-range error.
 */
Status validate_world_package_reference(const Package& package, std::int32_t reference,
                                        const char* label, const char* section,
                                        const char* path = nullptr, const char* limit = nullptr);

} // namespace libuasset

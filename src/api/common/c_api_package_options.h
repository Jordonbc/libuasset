// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <filesystem>

#include "package/package.h"
#include "package/package_writer.h"
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/**
 * Validates and converts public open options into internal OpenOptions.
 *
 * A NULL options pointer or zero struct_size uses defaults; a nonzero
 * struct_size smaller than sizeof(uasset_open_options) fails. Target-engine
 * fields are validated only when require_compatible_engine is nonzero.
 *
 * @param options Optional public options.
 * @param out Receives parsed internal options.
 * @param out_error Optional error description for invalid options.
 * @return True when options are acceptable.
 */
bool parse_open_options(const uasset_open_options* options, OpenOptions& out,
                        const char** out_error = nullptr);

/**
 * Validates and converts public write options into internal WriteOptions.
 *
 * A NULL options pointer or zero struct_size uses defaults; a nonzero
 * struct_size smaller than sizeof(uasset_write_options) fails.
 *
 * @param options Optional public options.
 * @param out Receives parsed internal options.
 * @return True when options are acceptable, false when struct_size is too small.
 */
bool parse_write_options(const uasset_write_options* options, WriteOptions& out,
                         const char** out_error = nullptr);

/**
 * Converts a UTF-8 C path into a filesystem path, validating UTF-8 on Windows.
 *
 * @param path_utf8 Non-empty UTF-8 path string.
 * @return Filesystem path or invalid_argument Error for null/empty/invalid input.
 */
ValueResult<std::filesystem::path> path_from_utf8(const char* path_utf8);

} // namespace libuasset::c_api_detail

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/libuasset.h>

#include <iosfwd>

namespace cli {

/**
 * Prints a public C ABI error record to a stream in the CLI diagnostic format.
 *
 * @param error Error record to print.
 * @param out Destination stream, normally std::cerr.
 */
void print_uasset_error(const uasset_error& error, std::ostream& out);

} // namespace cli

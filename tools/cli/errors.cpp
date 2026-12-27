// SPDX-License-Identifier: MPL-2.0

#include "errors.h"

#include <ostream>

namespace cli {

void print_uasset_error(const uasset_error& error, std::ostream& out) {
    out << "error [" << uasset_status_name(error.code) << "]";
    if (error.category[0] != '\0') {
        out << " " << error.category;
    }
    if (error.section[0] != '\0') {
        out << " (" << error.section << ")";
    }
    if (error.has_offset != 0U) {
        out << " at offset " << error.offset;
    }
    out << ": " << error.message << "\n";
}

} // namespace cli

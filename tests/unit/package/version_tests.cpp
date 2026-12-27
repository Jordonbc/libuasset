// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string_view>

#include <libuasset/version.h>

namespace {

bool check_version_api() {
    bool passed = true;

    if (libuasset::project_name != std::string_view{"libuasset"}) {
        std::cerr << "unit.version: expected project name 'libuasset', got '"
                  << libuasset::project_name << "'\n";
        passed = false;
    }

    if (libuasset::version != std::string_view{LIBUASSET_EXPECTED_VERSION}) {
        std::cerr << "unit.version: expected version '" << LIBUASSET_EXPECTED_VERSION << "', got '"
                  << libuasset::version << "'\n";
        passed = false;
    }

    if (libuasset::version_string() != libuasset::version) {
        std::cerr << "unit.version: version_string() does not match version\n";
        passed = false;
    }

    if (libuasset::version.empty()) {
        std::cerr << "unit.version: version must not be empty\n";
        passed = false;
    }

    if (passed) {
        std::cout << "[PASS] unit.version\n";
    }
    return passed;
}

} // namespace

int main() {
    return check_version_api() ? 0 : 1;
}

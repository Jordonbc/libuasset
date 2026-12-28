// SPDX-License-Identifier: MPL-2.0

#include "world/world_package_reference.h"

#include <string>

#include "package/package_lookup.h"

namespace libuasset {

Status validate_world_package_reference(const Package& package, std::int32_t reference,
                                        const char* label, const char* section,
                                        const char* path, const char* limit) {
    const PackageIndexClassification classified = classify_package_index_for(package, reference);
    if (classified.valid) {
        return {};
    }
    Error error = make_error(ErrorCategory::malformed_structure,
                             std::string(label) + " package index is out of range", section);
    if (path != nullptr) {
        error.path = path;
    }
    if (limit != nullptr) {
        error.limit = limit;
    }
    return std::unexpected(error);
}

} // namespace libuasset

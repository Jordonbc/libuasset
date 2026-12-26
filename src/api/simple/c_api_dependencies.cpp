#include <libuasset/libuasset.h>

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_util.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

/** Owned dependency snapshot exposed as an opaque public handle. */
struct uasset_dependency_snapshot {
    std::vector<std::string> hard;
    std::vector<std::string> soft;
};

namespace {

/** Error section for simple package dependency inspection. */
constexpr const char* GSection = "package-dependencies";

/** Reports whether a category already contains name ignoring ASCII case. */
bool contains_name(const std::vector<std::string>& list, const std::string& name) {
    for (const std::string& existing : list) {
        if (libuasset::object_paths_equal(existing, name)) {
            return true;
        }
    }
    return false;
}

/** Adds source names to target, skipping duplicates across both category lists. */
void append_category(std::vector<std::string>& target, const std::vector<std::string>& source,
                     const uasset_dependency_snapshot& snapshot) {
    for (const std::string& name : source) {
        if (name.empty() || contains_name(snapshot.hard, name) ||
            contains_name(snapshot.soft, name)) {
            continue;
        }
        target.push_back(name);
    }
}

/** Selects the dependency name list for a validated category. */
const std::vector<std::string>*
select_names(const uasset_dependency_snapshot& snapshot,
             std::underlying_type_t<uasset_dependency_category> bits) {
    using CategoryBits = std::underlying_type_t<uasset_dependency_category>;
    switch (bits) {
    case static_cast<CategoryBits>(UASSET_DEPENDENCY_CATEGORY_HARD):
        return &snapshot.hard;
    case static_cast<CategoryBits>(UASSET_DEPENDENCY_CATEGORY_SOFT):
        return &snapshot.soft;
    }
    return nullptr;
}

uasset_status invalid_argument(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_read_dependencies(const uasset_package* package,
                                               uasset_dependency_snapshot** out_snapshot,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package dependency failure", [&]() -> uasset_status {
            if (package == nullptr || out_snapshot == nullptr || *out_snapshot != nullptr) {
                return invalid_argument(error, "Package and output snapshot must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::PackageDependencySet> set =
                libuasset::collect_package_dependencies(package->package);
            if (!set) {
                set_error(error, set.error());
                return status_from_category(set.error().category);
            }
            std::unique_ptr<uasset_dependency_snapshot> built =
                std::make_unique<uasset_dependency_snapshot>();
            append_category(built->hard, set->hard_packages, *built);
            append_category(built->hard, set->registry_used_import_packages, *built);
            append_category(built->soft, set->soft_package_declarations, *built);
            append_category(built->soft, set->soft_object_path_packages, *built);
            append_category(built->soft, set->registry_used_soft_packages, *built);
            append_category(built->soft, set->registry_extra_packages, *built);
            *out_snapshot = built.release();
            return UASSET_OK;
        });
}

void uasset_dependency_snapshot_release(uasset_dependency_snapshot* snapshot) {
    delete snapshot;
}

uint32_t uasset_dependency_snapshot_count(const uasset_dependency_snapshot* snapshot,
                                          uasset_dependency_category category) {
    if (snapshot == nullptr) {
        return 0U;
    }
    const std::vector<std::string>* names = select_names(*snapshot, enum_storage_bits(category));
    return names == nullptr ? 0U : static_cast<uint32_t>(names->size());
}

uasset_status uasset_dependency_snapshot_get(const uasset_dependency_snapshot* snapshot,
                                             uasset_dependency_category category, uint32_t index,
                                             uasset_string* out_package_name, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected dependency snapshot failure", [&]() -> uasset_status {
            if (snapshot == nullptr || out_package_name == nullptr) {
                return invalid_argument(error, "Snapshot and output package name must be non-NULL");
            }
            const std::vector<std::string>* names =
                select_names(*snapshot, enum_storage_bits(category));
            if (names == nullptr) {
                return invalid_argument(error, "Dependency category is invalid");
            }
            if (index >= names->size()) {
                return invalid_argument(error, "Dependency index is out of range");
            }
            return make_uasset_string((*names)[index], out_package_name, error);
        });
}

} // extern "C"

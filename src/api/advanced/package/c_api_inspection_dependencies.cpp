// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include "api/advanced/package/c_api_section_inspection_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_dependencies.h"
#include "core/versioning.h"
#include "package/package_dependencies.h"
#include "package/package_section_inspection.h"

namespace {

using libuasset::DependencyCollection;
using libuasset::DependencyRecordSource;
using libuasset::DependencyTableView;
using libuasset::ErrorCategory;
using libuasset::SectionInspectionSnapshot;
using libuasset::c_api_detail::copy_dependency_name_at;
using libuasset::c_api_detail::enum_storage_bits;
using libuasset::c_api_detail::set_bounded_error;
using namespace libuasset::inspection_api;

/** Error section for a dependency source whose section or prerequisite is unavailable. */
constexpr const char* GUnavailableSection = "inspection-section-unavailable";
/** Error section for dependency snapshot argument and index failures. */
constexpr const char* GDependencySection = "section-inspection";
/** Allowed dependency source_flags (six inspection section bits). */
constexpr std::uint32_t GAllowedSourceFlags =
    UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS | UASSET_INSPECTION_PRELOAD_DEPENDENCIES |
    UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES | UASSET_INSPECTION_SOFT_OBJECT_PATHS |
    UASSET_INSPECTION_ASSET_REGISTRY;

/** Returns true when historical version gates exclude a dependency source. */
bool version_excludes_source(const libuasset::PackageSummary& summary,
                             std::uint32_t flag) noexcept {
    switch (flag) {
    case UASSET_INSPECTION_PRELOAD_DEPENDENCIES:
        return !summary.versions.ue4_at_least(libuasset::ue4_version::kPreloadDependencies);
    case UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES:
        return !summary.versions.ue4_at_least(libuasset::ue4_version::kSoftPackageReferences);
    case UASSET_INSPECTION_SOFT_OBJECT_PATHS:
        return !summary.versions.ue5_at_least(libuasset::ue5_version::kAddSoftObjectPathList);
    case UASSET_INSPECTION_ASSET_REGISTRY:
        // A present main registry section omits dependency data entirely under
        // these historical gates; a fully absent main record is proven absent
        // rather than version-unsupported.
        return summary.asset_registry_data_offset != 0 &&
               (summary.is_filter_editor_only() ||
                !summary.versions.ue4_at_least(
                    libuasset::ue4_version::kAssetRegistryDependencyFlags));
    default:
        return false;
    }
}

/** Returns requested source bits excluded by historical version gates. */
std::uint32_t unsupported_source_mask(const libuasset::PackageSummary& summary,
                                      std::uint32_t requested) noexcept {
    std::uint32_t mask = 0U;
    for (std::uint32_t flag :
         {UASSET_INSPECTION_IMPORTS, UASSET_INSPECTION_DEPENDS,
          UASSET_INSPECTION_PRELOAD_DEPENDENCIES, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
          UASSET_INSPECTION_SOFT_OBJECT_PATHS, UASSET_INSPECTION_ASSET_REGISTRY}) {
        if ((requested & flag) != 0U && version_excludes_source(summary, flag)) {
            mask |= flag;
        }
    }
    return mask;
}

/** Reports one missing dependency section or prerequisite. */
uasset_status dependency_unavailable_error(uasset_error* error, const char* table_name) {
    char message[kInspectionMessageCapacity] = {};
    if (table_name != nullptr) {
        libuasset::c_api_detail::copy_c_string(message, sizeof(message), table_name);
    }
    const std::string_view copied(message);
    constexpr const char* kSuffix = " was not loaded by this inspection";
    libuasset::c_api_detail::copy_c_string(message + copied.size(), sizeof(message) - copied.size(),
                                           kSuffix);
    return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message,
                             GUnavailableSection);
}

/**
 * Returns requested source bits layout-supported and present.
 *
 * Present-but-empty sections with a nonzero summary descriptor count as
 * present. Registry presence additionally requires the dependency subrecord
 * once the section is loaded; an unloaded but layout-present registry section
 * counts as present so the prerequisite check requires loading it.
 */
std::uint32_t present_source_mask(const SectionInspectionSnapshot& snapshot,
                                  std::uint32_t requested, std::uint32_t unsupported) {
    const libuasset::PackageSummary& summary = snapshot.summary;
    std::uint32_t mask = 0U;
    for (std::uint32_t flag :
         {UASSET_INSPECTION_IMPORTS, UASSET_INSPECTION_DEPENDS,
          UASSET_INSPECTION_PRELOAD_DEPENDENCIES, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
          UASSET_INSPECTION_SOFT_OBJECT_PATHS, UASSET_INSPECTION_ASSET_REGISTRY}) {
        if ((requested & flag) == 0U || (unsupported & flag) != 0U) {
            continue;
        }
        bool present = false;
        switch (flag) {
        case UASSET_INSPECTION_IMPORTS:
            present = summary.import_count > 0 || summary.import_offset != 0;
            break;
        case UASSET_INSPECTION_DEPENDS:
            present = summary.depends_offset != 0;
            break;
        case UASSET_INSPECTION_PRELOAD_DEPENDENCIES:
            present = summary.preload_dependency_count > 0;
            break;
        case UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES:
            present = summary.soft_package_references_count > 0 ||
                      summary.soft_package_references_offset != 0;
            break;
        case UASSET_INSPECTION_SOFT_OBJECT_PATHS:
            present = summary.soft_object_paths_count > 0 || summary.soft_object_paths_offset != 0;
            break;
        case UASSET_INSPECTION_ASSET_REGISTRY:
            present = summary.asset_registry_data_offset != 0;
            if (present && loaded(snapshot, UASSET_INSPECTION_ASSET_REGISTRY)) {
                present =
                    snapshot.asset_registry.present && snapshot.asset_registry.dependency.present;
            }
            break;
        default:
            break;
        }
        if (present) {
            mask |= flag;
        }
    }
    return mask;
}

/** Maps selected public source_flags to internal provenance source bits. */
std::uint32_t dependency_source_mask(std::uint32_t source_flags) noexcept {
    std::uint32_t mask = 0U;
    if ((source_flags & UASSET_INSPECTION_IMPORTS) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::import_object) |
                libuasset::dependency_source_bit(DependencyRecordSource::import_class);
    }
    if ((source_flags & UASSET_INSPECTION_DEPENDS) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::depends);
    }
    if ((source_flags & UASSET_INSPECTION_PRELOAD_DEPENDENCIES) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::preload);
    }
    if ((source_flags & UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::soft_package);
    }
    if ((source_flags & UASSET_INSPECTION_SOFT_OBJECT_PATHS) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::soft_object_path);
    }
    if ((source_flags & UASSET_INSPECTION_ASSET_REGISTRY) != 0U) {
        mask |= libuasset::dependency_source_bit(DependencyRecordSource::registry_import) |
                libuasset::dependency_source_bit(DependencyRecordSource::registry_soft_package) |
                libuasset::dependency_source_bit(DependencyRecordSource::registry_extra);
    }
    return mask;
}

/** Returns true when any bit within logical_count is set in a bitset. */
bool bitset_has_set_bit(const libuasset::BitArray& bits, std::size_t logical_count) noexcept {
    for (std::int32_t bit = 0; bit < bits.num_bits && static_cast<std::size_t>(bit) < logical_count;
         ++bit) {
        if (bits.get(bit)) {
            return true;
        }
    }
    return false;
}

/** Validates prerequisites for the requested present dependency sources. */
uasset_status verify_dependency_prerequisites(const SectionInspectionSnapshot& snapshot,
                                              std::uint32_t present_flags, uasset_error* error) {
    const libuasset::PackageSummary& summary = snapshot.summary;
    if ((present_flags & UASSET_INSPECTION_IMPORTS) != 0U &&
        !loaded(snapshot, UASSET_INSPECTION_IMPORTS)) {
        return dependency_unavailable_error(error, "Import table");
    }
    if ((present_flags & UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES) != 0U &&
        !loaded(snapshot, UASSET_INSPECTION_NAMES)) {
        return dependency_unavailable_error(error, "Name table");
    }
    if ((present_flags & UASSET_INSPECTION_SOFT_OBJECT_PATHS) != 0U &&
        !loaded(snapshot, UASSET_INSPECTION_NAMES)) {
        return dependency_unavailable_error(error, "Name table");
    }
    if ((present_flags & UASSET_INSPECTION_DEPENDS) != 0U) {
        if (!loaded(snapshot, UASSET_INSPECTION_DEPENDS)) {
            return dependency_unavailable_error(error, "Depends map");
        }
        bool has_negative = false;
        for (const std::vector<std::int32_t>& dependencies : snapshot.depends_export_dependencies) {
            for (std::int32_t dependency : dependencies) {
                if (dependency < 0) {
                    has_negative = true;
                    break;
                }
            }
            if (has_negative) {
                break;
            }
        }
        if (has_negative) {
            if (!loaded(snapshot, UASSET_INSPECTION_IMPORTS)) {
                return dependency_unavailable_error(error, "Import table");
            }
            if (!loaded(snapshot, UASSET_INSPECTION_NAMES)) {
                return dependency_unavailable_error(error, "Name table");
            }
        }
    }
    if ((present_flags & UASSET_INSPECTION_PRELOAD_DEPENDENCIES) != 0U) {
        if (!loaded(snapshot, UASSET_INSPECTION_PRELOAD_DEPENDENCIES)) {
            return dependency_unavailable_error(error, "Preload dependency array");
        }
        if (!snapshot.preload_dependencies.empty()) {
            if (!loaded(snapshot, UASSET_INSPECTION_EXPORTS)) {
                return dependency_unavailable_error(error, "Export table");
            }
            if (!loaded(snapshot, UASSET_INSPECTION_NAMES)) {
                return dependency_unavailable_error(error, "Name table");
            }
            bool has_negative = false;
            for (std::int32_t target : snapshot.preload_dependencies) {
                if (target < 0) {
                    has_negative = true;
                    break;
                }
            }
            if (has_negative && !loaded(snapshot, UASSET_INSPECTION_IMPORTS)) {
                return dependency_unavailable_error(error, "Import table");
            }
        }
    }
    if ((present_flags & UASSET_INSPECTION_ASSET_REGISTRY) != 0U) {
        if (!loaded(snapshot, UASSET_INSPECTION_ASSET_REGISTRY)) {
            return dependency_unavailable_error(error, "Asset registry section");
        }
        if (!loaded(snapshot, UASSET_INSPECTION_NAMES)) {
            return dependency_unavailable_error(error, "Name table");
        }
        const libuasset::RegistryDependencyData& dependency = snapshot.asset_registry.dependency;
        if (bitset_has_set_bit(dependency.import_used_in_game,
                               static_cast<std::size_t>(summary.import_count)) &&
            !loaded(snapshot, UASSET_INSPECTION_IMPORTS)) {
            return dependency_unavailable_error(error, "Import table");
        }
        if (bitset_has_set_bit(dependency.soft_package_used_in_game,
                               static_cast<std::size_t>(summary.soft_package_references_count)) &&
            !loaded(snapshot, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES)) {
            return dependency_unavailable_error(error, "Soft package reference table");
        }
    }
    return UASSET_OK;
}

/** Builds the shared dependency table view over an inspection snapshot. */
DependencyTableView make_inspection_dependency_view(const SectionInspectionSnapshot& snapshot) {
    DependencyTableView view;
    view.summary = &snapshot.summary;
    view.names = &snapshot.names;
    view.import_count = snapshot.summary.import_count > 0
                            ? static_cast<std::size_t>(snapshot.summary.import_count)
                            : 0U;
    view.export_count = snapshot.summary.export_count > 0
                            ? static_cast<std::size_t>(snapshot.summary.export_count)
                            : 0U;
    view.imports_available = loaded(snapshot, UASSET_INSPECTION_IMPORTS);
    view.exports_available = loaded(snapshot, UASSET_INSPECTION_EXPORTS);
    view.depends_available = loaded(snapshot, UASSET_INSPECTION_DEPENDS);
    view.preload_available = loaded(snapshot, UASSET_INSPECTION_PRELOAD_DEPENDENCIES);
    view.soft_package_references_available =
        loaded(snapshot, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES);
    view.soft_object_paths_available = loaded(snapshot, UASSET_INSPECTION_SOFT_OBJECT_PATHS);
    view.registry_available = loaded(snapshot, UASSET_INSPECTION_ASSET_REGISTRY) &&
                              snapshot.asset_registry.present &&
                              snapshot.asset_registry.dependency.present;
    if (view.imports_available) {
        view.imports = snapshot.imports;
    }
    if (view.exports_available) {
        view.exports = snapshot.exports;
    }
    if (view.depends_available) {
        view.depends_export_dependencies = snapshot.depends_export_dependencies;
    }
    if (view.preload_available) {
        view.preload_dependencies = snapshot.preload_dependencies;
    }
    if (view.soft_package_references_available) {
        view.soft_package_references = snapshot.soft_package_references;
    }
    if (view.soft_object_paths_available) {
        view.soft_object_paths = snapshot.soft_object_paths;
    }
    if (view.registry_available) {
        view.registry_dependency = &snapshot.asset_registry.dependency;
    }
    return view;
}

/** Selects a dependency class list for validated raw enum bits. */
const std::vector<std::string>*
select_class_names(const uasset_dependency_snapshot& snapshot,
                   std::underlying_type_t<uasset_dependency_class> bits) {
    using ClassBits = std::underlying_type_t<uasset_dependency_class>;
    if (bits >= static_cast<ClassBits>(libuasset::GDependencyClassCount)) {
        return nullptr;
    }
    return &snapshot.dependency_classes[static_cast<std::size_t>(bits)];
}

uasset_status invalid_dependency_argument(uasset_error* error, const char* message) {
    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GDependencySection);
}

} // namespace

extern "C" {

uasset_status uasset_package_inspection_read_dependencies(
    const uasset_package_inspection* inspection, uint32_t source_flags,
    uasset_dependency_snapshot** out_snapshot, uasset_inspection_dependency_scope* out_scope,
    uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out_snapshot == nullptr || out_scope == nullptr) {
                return invalid_dependency_argument(
                    error, "Inspection, snapshot output, and scope output must be non-NULL");
            }
            if (*out_snapshot != nullptr) {
                return invalid_dependency_argument(error, "Output snapshot must be NULL on entry");
            }
            if (source_flags == 0U || (source_flags & ~GAllowedSourceFlags) != 0U) {
                return invalid_dependency_argument(
                    error, "source_flags must be a nonzero subset of dependency sources");
            }
            const SectionInspectionSnapshot& snapshot = inspection->snapshot;
            const std::uint32_t unsupported_flags =
                unsupported_source_mask(snapshot.summary, source_flags);
            const std::uint32_t present_flags =
                present_source_mask(snapshot, source_flags, unsupported_flags);
            const uasset_status prerequisite =
                verify_dependency_prerequisites(snapshot, present_flags, error);
            if (prerequisite != UASSET_OK) {
                return prerequisite;
            }
            const DependencyTableView view = make_inspection_dependency_view(snapshot);
            // Provenance rows are collected into a local vector first so all
            // failures leave outputs untouched.
            std::vector<libuasset::DependencyRecord> records;
            libuasset::ValueResult<DependencyCollection> collection =
                libuasset::collect_dependencies(view, dependency_source_mask(present_flags),
                                                &records);
            if (!collection) {
                libuasset::c_api_detail::set_error(error, collection.error());
                return libuasset::c_api_detail::status_from_category(collection.error().category);
            }
            std::unique_ptr<uasset_dependency_snapshot> built =
                std::make_unique<uasset_dependency_snapshot>();
            built->dependency_classes = std::move(collection->classes);
            built->records = std::move(records);
            libuasset::PackageDependencySet set;
            set.hard_packages = built->dependency_classes[0];
            set.soft_package_declarations = built->dependency_classes[1];
            set.soft_object_path_packages = built->dependency_classes[2];
            set.registry_used_import_packages = built->dependency_classes[3];
            set.registry_used_soft_packages = built->dependency_classes[4];
            set.registry_extra_packages = built->dependency_classes[5];
            libuasset::PackageDependencyNames names =
                libuasset::project_package_dependency_names(set);
            built->hard = std::move(names.hard);
            built->soft = std::move(names.soft);
            uasset_inspection_dependency_scope scope{};
            scope.struct_size = static_cast<std::uint32_t>(sizeof(scope));
            scope.requested_sources = source_flags;
            scope.present_sources = present_flags;
            scope.not_in_layout_sources = unsupported_flags;
            *out_snapshot = built.release();
            *out_scope = scope;
            return UASSET_OK;
        },
        "Unexpected inspection dependency read failure",
        "Failed to allocate inspection dependency snapshot", false);
}

uint32_t uasset_dependency_snapshot_class_count(const uasset_dependency_snapshot* snapshot,
                                                uasset_dependency_class dependency_class) {
    if (snapshot == nullptr) {
        return 0U;
    }
    const std::vector<std::string>* names =
        select_class_names(*snapshot, enum_storage_bits(dependency_class));
    return names == nullptr ? 0U : static_cast<std::uint32_t>(names->size());
}

uasset_status uasset_dependency_snapshot_get_class(const uasset_dependency_snapshot* snapshot,
                                                   uasset_dependency_class dependency_class,
                                                   uint32_t index, uasset_string* out_package_name,
                                                   uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (snapshot == nullptr || out_package_name == nullptr) {
                return invalid_dependency_argument(
                    error, "Snapshot and output package name must be non-NULL");
            }
            const std::vector<std::string>* names =
                select_class_names(*snapshot, enum_storage_bits(dependency_class));
            if (names == nullptr) {
                return invalid_dependency_argument(error, "Dependency class is invalid");
            }
            return copy_dependency_name_at(*names, index, out_package_name, GDependencySection,
                                           error);
        },
        "Unexpected dependency class read failure");
}

uint32_t uasset_dependency_snapshot_record_count(const uasset_dependency_snapshot* snapshot) {
    return snapshot == nullptr ? 0U : static_cast<uint32_t>(snapshot->records.size());
}

uasset_status uasset_dependency_snapshot_get_record(const uasset_dependency_snapshot* snapshot,
                                                    uint32_t index,
                                                    uasset_dependency_record_info* out_info,
                                                    uasset_string* out_target_package,
                                                    uasset_string* out_target_object_path,
                                                    uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (snapshot == nullptr || out_info == nullptr || out_target_package == nullptr ||
                out_target_object_path == nullptr) {
                return invalid_dependency_argument(
                    error, "Snapshot, output info, and output strings must be non-NULL");
            }
            if (index >= snapshot->records.size()) {
                return invalid_dependency_argument(error,
                                                   "Dependency record index is out of range");
            }
            const libuasset::DependencyRecord& record = snapshot->records[index];
            const uasset_status strings =
                inspection_strings({{&record.target_package, out_target_package},
                                    {&record.target_object_path, out_target_object_path}},
                                   error, "Failed to allocate dependency record strings");
            if (strings != UASSET_OK) {
                return strings;
            }
            uasset_dependency_record_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.source = record.source;
            info.source_index = record.source_index;
            info.target_package_index = record.target_package_index;
            info.preload_category = record.preload_category;
            info.registry_extra_flags = record.registry_extra_flags;
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected dependency record read failure");
}

} // extern "C"

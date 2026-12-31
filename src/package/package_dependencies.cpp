// SPDX-License-Identifier: MPL-2.0

#include "package/package_dependencies.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "package/package_object_view.h"
#include "package/package_paths_internal.h"
#include "package/package_soft_path.h"
#include "package/package_util.h"

namespace libuasset {

std::string format_soft_object_path(const PackageObjectView& view, const SoftObjectPath& path);

namespace {

/** Aggregated dependency class indices matching public enum values. */
constexpr std::size_t GHardClass = 0U;
constexpr std::size_t GSoftPackageClass = 1U;
constexpr std::size_t GSoftPathClass = 2U;
constexpr std::size_t GRegistryImportClass = 3U;
constexpr std::size_t GRegistrySoftClass = 4U;
constexpr std::size_t GRegistryExtraClass = 5U;

/** Appends name to list unless empty, self, or already present ignoring case. */
void add_dependency_name(std::vector<std::string>& list, const std::string& name,
                         const std::string& self_name) {
    if (name.empty() || name == "None") {
        return;
    }
    if (!self_name.empty() && object_paths_equal(name, self_name)) {
        return;
    }
    for (const std::string& existing : list) {
        if (object_paths_equal(existing, name)) {
            return;
        }
    }
    list.push_back(name);
}

/** Builds an object-table view over dependency table spans. */
PackageObjectView object_view_for(const DependencyTableView& view) {
    PackageObjectView object_view;
    object_view.summary = view.summary;
    object_view.names = view.names;
    object_view.imports = view.imports;
    object_view.exports = view.exports;
    object_view.import_count = view.import_count;
    object_view.export_count = view.export_count;
    object_view.imports_available = view.imports_available;
    object_view.exports_available = view.exports_available;
    return object_view;
}

/**
 * Resolves the containing package name for an import package index.
 *
 * Mirrors the established full-package traversal errors: out-of-range indexes
 * and malformed/cyclic outer chains produce malformed_structure errors.
 */
Status resolve_import_containing_package(const DependencyTableView& view, std::int32_t import_index,
                                         std::string& out_package) {
    out_package.clear();
    if (import_index < 0 || static_cast<std::size_t>(import_index) >= view.import_count) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import index is outside import table bounds",
                                          "object-reference"));
    }
    if (!view.imports_available || view.names == nullptr) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Import table was not loaded", "object-reference"));
    }
    std::set<std::int32_t> visited;
    std::int32_t current = -import_index - 1;
    while (current < 0) {
        const std::int64_t index = -static_cast<std::int64_t>(current) - 1;
        if (index < 0 || static_cast<std::size_t>(index) >= view.import_count ||
            static_cast<std::size_t>(index) >= view.imports.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain is out of range",
                                              "object-reference"));
        }
        if (!visited.insert(current).second) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain cycles", "object-reference"));
        }
        const ImportEntry& entry = view.imports[static_cast<std::size_t>(index)];
        if (entry.has_package_name && !view.names->is_none(entry.package_name)) {
            ValueResult<std::string> name = view.names->resolve_utf8(entry.package_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = std::move(*name);
            return {};
        }
        if (entry.outer_index == 0) {
            ValueResult<std::string> name = view.names->resolve_utf8(entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = std::move(*name);
            return {};
        }
        current = entry.outer_index;
    }
    // An import nested under a local export is part of this package's object
    // graph; report no external package dependency.
    return {};
}

/** Resolves an object path when its tables were loaded; empty when unavailable. */
ValueResult<std::string> resolve_optional_object_path(const DependencyTableView& view,
                                                      std::int32_t package_index) {
    if (package_index == 0) {
        return std::string();
    }
    if (package_index > 0 && static_cast<std::size_t>(package_index - 1) >= view.export_count) {
        return std::string();
    }
    if (package_index < 0) {
        const std::int64_t import_index = -static_cast<std::int64_t>(package_index) - 1;
        if (import_index < 0 || static_cast<std::size_t>(import_index) >= view.import_count) {
            return std::string();
        }
    }
    ValueResult<ObjectPathDerivation> derived =
        derive_object_path(object_view_for(view), package_index, {});
    if (!derived) {
        return std::unexpected(derived.error());
    }
    // Only fully qualified paths are provenance; a partial relative leaf with
    // no package segment is unresolved and must not be reported as resolved.
    if (!derived->available || derived->package_segment.empty()) {
        return std::string();
    }
    return derived->object_path;
}

/** Resolves import target package and object path for a negative index. */
Status resolve_import_target(const DependencyTableView& view, std::int32_t import_index,
                             std::string& out_package, std::string& out_path) {
    out_package.clear();
    out_path.clear();
    if (import_index < 0 || static_cast<std::size_t>(import_index) >= view.import_count) {
        return {};
    }
    const Status package_status =
        resolve_import_containing_package(view, import_index, out_package);
    if (!package_status) {
        return package_status;
    }
    const std::int32_t raw = -import_index - 1;
    ValueResult<std::string> path = resolve_optional_object_path(view, raw);
    if (!path) {
        return std::unexpected(path.error());
    }
    out_path = std::move(*path);
    return {};
}

/** Appends one record to the source-ordered bucket for its source kind. */
void append_record(std::array<std::vector<DependencyRecord>, GDependencyRecordSourceCount>& buckets,
                   DependencyRecord record) {
    const std::size_t bucket = static_cast<std::size_t>(record.source - 1U);
    if (bucket < buckets.size()) {
        buckets[bucket].push_back(std::move(record));
    }
}

/** Emits a detailed row for a negative import target. */
Status emit_import_record(
    const DependencyTableView& view, std::uint32_t source, std::uint32_t source_index,
    std::int32_t import_index,
    std::array<std::vector<DependencyRecord>, GDependencyRecordSourceCount>& buckets) {
    DependencyRecord record;
    record.source = source;
    record.source_index = source_index;
    record.target_package_index = -import_index - 1;
    const Status status =
        resolve_import_target(view, import_index, record.target_package, record.target_object_path);
    if (!status) {
        return status;
    }
    append_record(buckets, std::move(record));
    return {};
}

/** Emits a detailed row for a raw package index target. */
Status emit_raw_target_record(
    const DependencyTableView& view, std::uint32_t source, std::uint32_t source_index,
    std::int32_t raw, std::uint32_t preload_category,
    std::array<std::vector<DependencyRecord>, GDependencyRecordSourceCount>& buckets) {
    DependencyRecord record;
    record.source = source;
    record.source_index = source_index;
    record.target_package_index = raw;
    record.preload_category = preload_category;
    if (raw < 0) {
        const std::int64_t import_index = -static_cast<std::int64_t>(raw) - 1;
        if (import_index >= 0 && static_cast<std::size_t>(import_index) < view.import_count) {
            const Status status =
                resolve_import_target(view, static_cast<std::int32_t>(import_index),
                                      record.target_package, record.target_object_path);
            if (!status) {
                return status;
            }
        }
    } else if (raw > 0) {
        ValueResult<std::string> path = resolve_optional_object_path(view, raw);
        if (!path) {
            return std::unexpected(path.error());
        }
        record.target_object_path = std::move(*path);
    }
    append_record(buckets, std::move(record));
    return {};
}

} // namespace

DependencyTableView make_package_dependency_table_view(const Package& package) {
    DependencyTableView view;
    view.summary = &package.summary;
    view.names = &package.names;
    view.import_count = package.imports.size();
    view.export_count = package.exports.size();
    view.imports_available = true;
    view.exports_available = true;
    view.depends_available = true;
    view.preload_available = true;
    view.soft_package_references_available = true;
    view.soft_object_paths_available = true;
    view.registry_available = true;
    if (!package.imports.empty()) {
        view.imports = std::span<const ImportEntry>(std::addressof(package.imports[0]),
                                                    package.imports.size());
    }
    if (!package.exports.empty()) {
        view.exports = std::span<const ExportEntry>(std::addressof(package.exports[0]),
                                                    package.exports.size());
    }
    view.depends_export_dependencies = package.depends_map.export_dependencies;
    view.preload_dependencies = package.preload_dependencies;
    view.soft_package_references = package.soft_package_references.references;
    view.soft_object_paths = package.soft_object_paths.entries;
    view.registry_dependency = &package.asset_registry.dependency;
    return view;
}

ValueResult<DependencyCollection> collect_dependencies(const DependencyTableView& view,
                                                       std::uint32_t source_mask,
                                                       std::vector<DependencyRecord>* out_records) {
    DependencyCollection result;
    std::array<std::vector<DependencyRecord>, GDependencyRecordSourceCount> buckets;
    const bool want_records = out_records != nullptr;
    const std::string self_name =
        view.summary != nullptr ? view.summary->package_name.to_utf8() : std::string();
    const std::int32_t import_count =
        view.import_count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())
            ? std::numeric_limits<std::int32_t>::max()
            : static_cast<std::int32_t>(view.import_count);
    const bool want_import_object =
        (source_mask & dependency_source_bit(DependencyRecordSource::import_object)) != 0U;
    const bool want_import_class =
        (source_mask & dependency_source_bit(DependencyRecordSource::import_class)) != 0U;
    const bool want_depends =
        (source_mask & dependency_source_bit(DependencyRecordSource::depends)) != 0U;
    const bool want_preload =
        (source_mask & dependency_source_bit(DependencyRecordSource::preload)) != 0U;
    const bool want_soft_package =
        (source_mask & dependency_source_bit(DependencyRecordSource::soft_package)) != 0U;
    const bool want_soft_path =
        (source_mask & dependency_source_bit(DependencyRecordSource::soft_object_path)) != 0U;
    const bool want_reg_import =
        (source_mask & dependency_source_bit(DependencyRecordSource::registry_import)) != 0U;
    const bool want_reg_soft =
        (source_mask & dependency_source_bit(DependencyRecordSource::registry_soft_package)) != 0U;
    const bool want_reg_extra =
        (source_mask & dependency_source_bit(DependencyRecordSource::registry_extra)) != 0U;

    if (want_import_object || want_import_class) {
        if (!view.imports_available || view.names == nullptr) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Import table was not loaded", "object-reference"));
        }
        for (std::int32_t import_index = 0; import_index < import_count; ++import_index) {
            const std::size_t index = static_cast<std::size_t>(import_index);
            std::string containing;
            const Status status = resolve_import_containing_package(view, import_index, containing);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (want_import_object) {
                add_dependency_name(result.classes[GHardClass], containing, self_name);
                if (want_records) {
                    DependencyRecord record;
                    record.source =
                        static_cast<std::uint32_t>(DependencyRecordSource::import_object);
                    record.source_index = static_cast<std::uint32_t>(import_index);
                    record.target_package_index = -import_index - 1;
                    record.target_package = containing;
                    if (index < view.imports.size()) {
                        ValueResult<std::string> path =
                            resolve_optional_object_path(view, -import_index - 1);
                        if (!path) {
                            return std::unexpected(path.error());
                        }
                        record.target_object_path = std::move(*path);
                    }
                    append_record(buckets, std::move(record));
                }
            }
            const ImportEntry& entry = view.imports[index];
            const bool has_class_package = !view.names->is_none(entry.class_package);
            const bool has_class_name = !view.names->is_none(entry.class_name);
            if (!has_class_package && !has_class_name) {
                continue;
            }
            std::string class_package;
            if (has_class_package) {
                ValueResult<std::string> resolved_class =
                    view.names->resolve_utf8(entry.class_package);
                if (!resolved_class) {
                    return std::unexpected(resolved_class.error());
                }
                class_package = std::move(*resolved_class);
            }
            const bool qualified_class_package = has_class_package && !class_package.empty();
            if (want_import_class) {
                if (qualified_class_package) {
                    add_dependency_name(result.classes[GHardClass], class_package, self_name);
                }
                if (want_records) {
                    DependencyRecord record;
                    record.source =
                        static_cast<std::uint32_t>(DependencyRecordSource::import_class);
                    record.source_index = static_cast<std::uint32_t>(import_index);
                    if (qualified_class_package) {
                        record.target_package = class_package;
                        if (has_class_name) {
                            ValueResult<std::string> class_name =
                                view.names->resolve_utf8(entry.class_name);
                            if (!class_name) {
                                return std::unexpected(class_name.error());
                            }
                            if (!class_name->empty()) {
                                record.target_object_path = class_package;
                                record.target_object_path.push_back('.');
                                record.target_object_path += *class_name;
                            }
                        }
                    }
                    // A ClassName-only import keeps its raw short class name in
                    // the import table; provenance never fabricates a package or
                    // qualified path for it.
                    append_record(buckets, std::move(record));
                }
            }
        }
    }

    if (want_depends) {
        if (!view.depends_available) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Depends map was not loaded", "depends-map"));
        }
        for (std::size_t export_index = 0; export_index < view.depends_export_dependencies.size();
             ++export_index) {
            const std::vector<std::int32_t>& dependencies =
                view.depends_export_dependencies[export_index];
            for (std::int32_t dependency : dependencies) {
                if (dependency < 0) {
                    const std::int64_t import_index = -static_cast<std::int64_t>(dependency) - 1;
                    if (import_index >= 0 && import_index < import_count) {
                        std::string containing;
                        const Status status = resolve_import_containing_package(
                            view, static_cast<std::int32_t>(import_index), containing);
                        if (!status) {
                            return std::unexpected(status.error());
                        }
                        add_dependency_name(result.classes[GHardClass], containing, self_name);
                    }
                }
                if (want_records) {
                    const Status status = emit_raw_target_record(
                        view, static_cast<std::uint32_t>(DependencyRecordSource::depends),
                        static_cast<std::uint32_t>(export_index), dependency, 0U, buckets);
                    if (!status) {
                        return std::unexpected(status.error());
                    }
                }
            }
        }
    }

    if (want_soft_package) {
        if (!view.soft_package_references_available || view.names == nullptr) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Soft package reference table was not loaded",
                                              "soft-package-references"));
        }
        for (std::size_t index = 0; index < view.soft_package_references.size(); ++index) {
            const NameRef& reference = view.soft_package_references[index];
            if (view.names->is_none(reference)) {
                continue;
            }
            ValueResult<std::string> name = view.names->resolve_utf8(reference);
            if (!name) {
                return std::unexpected(name.error());
            }
            add_dependency_name(result.classes[GSoftPackageClass], *name, self_name);
            if (want_records) {
                DependencyRecord record;
                record.source = static_cast<std::uint32_t>(DependencyRecordSource::soft_package);
                record.source_index = static_cast<std::uint32_t>(index);
                record.target_package = *name;
                append_record(buckets, std::move(record));
            }
        }
    }

    if (want_soft_path) {
        if (!view.soft_object_paths_available || view.names == nullptr) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Soft object path table was not loaded",
                                              "soft-object-path-list"));
        }
        const PackageObjectView object_view = object_view_for(view);
        for (std::size_t index = 0; index < view.soft_object_paths.size(); ++index) {
            const SoftObjectPath& path = view.soft_object_paths[index];
            std::string package_part;
            const Status status =
                package_extract_soft_path_package(*view.names, path, false, package_part);
            if (!status) {
                return std::unexpected(status.error());
            }
            add_dependency_name(result.classes[GSoftPathClass], package_part, self_name);
            if (want_records) {
                DependencyRecord record;
                record.source =
                    static_cast<std::uint32_t>(DependencyRecordSource::soft_object_path);
                record.source_index = static_cast<std::uint32_t>(index);
                record.target_package = package_part;
                record.target_object_path = format_soft_object_path(object_view, path);
                append_record(buckets, std::move(record));
            }
        }
    }

    if (want_reg_import || want_reg_soft || want_reg_extra) {
        if (!view.registry_available || view.registry_dependency == nullptr ||
            view.names == nullptr) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Asset registry section was not loaded",
                                              "asset-registry"));
        }
        const RegistryDependencyData& registry = *view.registry_dependency;
        if (want_reg_import) {
            const BitArray& bits = registry.import_used_in_game;
            for (std::int32_t bit = 0; bit < bits.num_bits && bit < import_count; ++bit) {
                if (!bits.get(bit)) {
                    continue;
                }
                std::string containing;
                const Status status = resolve_import_containing_package(view, bit, containing);
                if (!status) {
                    return std::unexpected(status.error());
                }
                add_dependency_name(result.classes[GRegistryImportClass], containing, self_name);
                if (want_records) {
                    const Status record_status = emit_import_record(
                        view, static_cast<std::uint32_t>(DependencyRecordSource::registry_import),
                        static_cast<std::uint32_t>(bit), bit, buckets);
                    if (!record_status) {
                        return std::unexpected(record_status.error());
                    }
                }
            }
        }
        if (want_reg_soft) {
            const BitArray& bits = registry.soft_package_used_in_game;
            const std::size_t soft_count = view.soft_package_references.size();
            for (std::int32_t bit = 0;
                 bit < bits.num_bits && static_cast<std::size_t>(bit) < soft_count; ++bit) {
                if (!bits.get(bit)) {
                    continue;
                }
                const NameRef reference =
                    view.soft_package_references[static_cast<std::size_t>(bit)];
                std::string name;
                if (!view.names->is_none(reference)) {
                    ValueResult<std::string> resolved = view.names->resolve_utf8(reference);
                    if (!resolved) {
                        return std::unexpected(resolved.error());
                    }
                    name = std::move(*resolved);
                    add_dependency_name(result.classes[GRegistrySoftClass], name, self_name);
                }
                if (want_records) {
                    DependencyRecord record;
                    record.source =
                        static_cast<std::uint32_t>(DependencyRecordSource::registry_soft_package);
                    record.source_index = static_cast<std::uint32_t>(bit);
                    record.target_package = std::move(name);
                    append_record(buckets, std::move(record));
                }
            }
        }
        if (want_reg_extra) {
            for (std::size_t index = 0; index < registry.extra_package_dependencies.size();
                 ++index) {
                const ExtraPackageDependency& extra = registry.extra_package_dependencies[index];
                std::string name;
                if (!view.names->is_none(extra.name)) {
                    ValueResult<std::string> resolved = view.names->resolve_utf8(extra.name);
                    if (!resolved) {
                        return std::unexpected(resolved.error());
                    }
                    name = std::move(*resolved);
                    add_dependency_name(result.classes[GRegistryExtraClass], name, self_name);
                }
                if (want_records) {
                    DependencyRecord record;
                    record.source =
                        static_cast<std::uint32_t>(DependencyRecordSource::registry_extra);
                    record.source_index = static_cast<std::uint32_t>(index);
                    record.registry_extra_flags = extra.flags;
                    record.target_package = std::move(name);
                    append_record(buckets, std::move(record));
                }
            }
        }
    }

    if (want_preload) {
        if (!view.preload_available && !view.preload_dependencies.empty()) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Preload dependency array was not loaded",
                                              "preload-dependencies"));
        }
        const std::int64_t preload_size =
            static_cast<std::int64_t>(view.preload_dependencies.size());
        for (std::size_t export_index = 0; export_index < view.exports.size(); ++export_index) {
            const ExportEntry& entry = view.exports[export_index];
            if (entry.first_export_dependency < 0) {
                continue;
            }
            const std::int32_t counts[4] = {entry.serialization_before_serialization_dependencies,
                                            entry.create_before_serialization_dependencies,
                                            entry.serialization_before_create_dependencies,
                                            entry.create_before_create_dependencies};
            for (std::int32_t category_index = 0; category_index < 4; ++category_index) {
                if (counts[category_index] < 0) {
                    continue;
                }
                for (std::int32_t item = 0; item < counts[category_index]; ++item) {
                    std::int64_t cursor = entry.first_export_dependency;
                    for (std::int32_t skipped = 0; skipped <= category_index; ++skipped) {
                        if (skipped == category_index) {
                            cursor += item;
                        } else {
                            if (counts[skipped] < 0) {
                                cursor = -1;
                                break;
                            }
                            cursor += counts[skipped];
                        }
                    }
                    if (cursor < 0 || cursor >= preload_size) {
                        continue;
                    }
                    const std::int32_t target =
                        view.preload_dependencies[static_cast<std::size_t>(cursor)];
                    if (target == 0) {
                        continue;
                    }
                    PackagePreloadDependencyEdge edge;
                    edge.source_export_index = static_cast<std::int32_t>(export_index);
                    edge.category = category_index + 1;
                    edge.target_package_index = target;
                    if (target < 0) {
                        const std::int64_t import_index = -static_cast<std::int64_t>(target) - 1;
                        if (import_index >= 0 && import_index < import_count) {
                            const Status status = resolve_import_containing_package(
                                view, static_cast<std::int32_t>(import_index),
                                edge.target_package_name);
                            if (!status) {
                                return std::unexpected(status.error());
                            }
                        }
                    }
                    result.preload_edges.push_back(std::move(edge));
                    if (want_records) {
                        const Status status = emit_raw_target_record(
                            view, static_cast<std::uint32_t>(DependencyRecordSource::preload),
                            static_cast<std::uint32_t>(export_index), target,
                            static_cast<std::uint32_t>(category_index + 1), buckets);
                        if (!status) {
                            return std::unexpected(status.error());
                        }
                    }
                }
            }
        }
    }

    if (want_records) {
        for (std::vector<DependencyRecord>& bucket : buckets) {
            for (DependencyRecord& record : bucket) {
                out_records->push_back(std::move(record));
            }
        }
    }
    return result;
}

namespace {

/** Adds source names to target, skipping duplicates across both category lists. */
void append_category(std::vector<std::string>& target, const std::vector<std::string>& source,
                     const PackageDependencyNames& names) {
    for (const std::string& name : source) {
        if (name.empty() || package_contains_name_case_insensitive(names.hard, name) ||
            package_contains_name_case_insensitive(names.soft, name)) {
            continue;
        }
        target.push_back(name);
    }
}

} // namespace

PackageDependencyNames project_package_dependency_names(const PackageDependencySet& set) {
    PackageDependencyNames names;
    append_category(names.hard, set.hard_packages, names);
    append_category(names.hard, set.registry_used_import_packages, names);
    append_category(names.soft, set.soft_package_declarations, names);
    append_category(names.soft, set.soft_object_path_packages, names);
    append_category(names.soft, set.registry_used_soft_packages, names);
    append_category(names.soft, set.registry_extra_packages, names);
    return names;
}

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#include "package/package_paths_internal.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "package/package_util.h"

namespace libuasset {
namespace {

/// Clamps a table size to the signed package-index count range without narrowing.
std::int32_t bounded_index_count(std::size_t count) noexcept {
    constexpr std::size_t kMax = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    return count > kMax ? std::numeric_limits<std::int32_t>::max()
                        : static_cast<std::int32_t>(count);
}

/// Builds one object-reference section malformed error.
Error object_path_error(std::string message) {
    return make_error(ErrorCategory::malformed_structure, std::move(message), "object-reference");
}

} // namespace

ValueResult<std::string> resolve_name_ref(const PackageObjectView& view, const NameRef& reference) {
    return view.names->resolve_utf8(reference);
}

ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference) {
    return resolve_name_ref(make_package_object_view(package), reference);
}

ValueResult<ObjectPathDerivation> derive_object_path(const PackageObjectView& view,
                                                     std::int32_t package_index,
                                                     std::string_view package_path_hint) {
    const std::int32_t export_count = bounded_index_count(view.export_count);
    const std::int32_t import_count = bounded_index_count(view.import_count);
    const PackageIndexClassification classification =
        classify_package_index(package_index, export_count, import_count);
    if (!classification.valid) {
        return std::unexpected(object_path_error("Package index " + std::to_string(package_index) +
                                                 " is out of range"));
    }
    if (classification.kind == PackageIndexKind::null_reference) {
        return ObjectPathDerivation{};
    }

    std::vector<std::string> names; // leaf to root
    std::string package_segment;
    bool package_segment_from_import = false;
    bool placeholder_root_import = false;
    bool complete = true;
    std::set<std::pair<bool, std::uint32_t>> visited;

    std::int32_t current = package_index;
    while (current != 0) {
        if (visited.size() >= GPackageObjectPathMaxDepth) {
            return std::unexpected(object_path_error("Outer chain exceeds supported depth"));
        }
        if (current > 0) {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            const std::pair<bool, std::uint32_t> node{true, static_cast<std::uint32_t>(index)};
            if (index >= view.export_count || visited.count(node) != 0) {
                return std::unexpected(object_path_error("Invalid or cyclic export outer chain"));
            }
            if (!view.exports_available) {
                complete = false;
                break;
            }
            if (index >= view.exports.size()) {
                return std::unexpected(object_path_error("Invalid or cyclic export outer chain"));
            }
            visited.insert(node);
            const ExportEntry& entry = view.exports[index];
            ValueResult<std::string> name = resolve_name_ref(view, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            names.push_back(std::move(*name));
            current = entry.outer_index;
        } else {
            const std::size_t index =
                static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
            const std::pair<bool, std::uint32_t> node{false, static_cast<std::uint32_t>(index)};
            if (index >= view.import_count || visited.count(node) != 0) {
                return std::unexpected(object_path_error("Invalid or cyclic import outer chain"));
            }
            if (!view.imports_available) {
                complete = false;
                break;
            }
            if (index >= view.imports.size()) {
                return std::unexpected(object_path_error("Invalid or cyclic import outer chain"));
            }
            visited.insert(node);
            const ImportEntry& entry = view.imports[index];
            ValueResult<std::string> name = resolve_name_ref(view, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            const bool has_package_field =
                entry.has_package_name && !view.names->is_none(entry.package_name);
            std::string package_text;
            if (has_package_field) {
                ValueResult<std::string> package_name = resolve_name_ref(view, entry.package_name);
                if (!package_name) {
                    return std::unexpected(package_name.error());
                }
                package_text = std::move(*package_name);
            }
            const bool root_package_import = entry.outer_index == 0;
            const bool placeholder_none =
                view.names->is_none(entry.object_name) && entry.object_name.number == 0;
            if (root_package_import && placeholder_none) {
                placeholder_root_import = true;
                current = 0;
            } else if (has_package_field) {
                if (!package_segment_from_import && !package_text.empty()) {
                    package_segment = std::move(package_text);
                    package_segment_from_import = true;
                }
                // PackageName supplies the package segment; ObjectName remains
                // an object-path component while the outer chain continues.
                names.push_back(std::move(*name));
                current = entry.outer_index;
            } else if (root_package_import) {
                if (!package_segment_from_import && !name->empty()) {
                    // Top-level package import: ObjectName is the package segment.
                    package_segment = std::move(*name);
                    package_segment_from_import = true;
                }
                // An explicit PackageName takes precedence over this package
                // import's ObjectName; it is not an object-path component.
                current = 0;
            } else {
                names.push_back(std::move(*name));
                current = entry.outer_index;
            }
        }
    }

    if (!package_segment_from_import && !placeholder_root_import) {
        if (!package_path_hint.empty()) {
            package_segment.assign(package_path_hint.begin(), package_path_hint.end());
        } else if (!view.summary->package_name.is_semantically_empty()) {
            package_segment = view.summary->package_name.to_utf8();
        } else {
            package_segment.clear();
        }
    }

    std::reverse(names.begin(), names.end());
    ObjectPathDerivation derivation;
    derivation.package_segment = package_segment;
    derivation.components = std::move(names);
    std::string result;
    if (!derivation.package_segment.empty()) {
        result = derivation.package_segment;
        if (!derivation.components.empty()) {
            result.push_back('.');
        }
    }
    for (std::size_t index = 0; index < derivation.components.size(); ++index) {
        if (index > 0) {
            result.push_back(':');
        }
        result += derivation.components[index];
    }
    derivation.object_path = std::move(result);
    derivation.available = complete;
    return derivation;
}

ValueResult<ObjectPathDerivation> derive_object_path(const Package& package,
                                                     std::int32_t package_index,
                                                     std::string_view package_path_hint) {
    return derive_object_path(make_package_object_view(package), package_index, package_path_hint);
}

ValueResult<std::string> resolve_object_path(const PackageObjectView& view,
                                             std::int32_t package_index,
                                             std::string_view package_path_hint) {
    const ValueResult<ObjectPathDerivation> derived =
        derive_object_path(view, package_index, package_path_hint);
    if (!derived) {
        return std::unexpected(derived.error());
    }
    if (!derived->available) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Object path requires an unloaded package table",
                                          "object-reference"));
    }
    return derived->object_path;
}

ValueResult<std::string> resolve_object_path(const Package& package, std::int32_t package_index,
                                             std::string_view package_path_hint) {
    return resolve_object_path(make_package_object_view(package), package_index, package_path_hint);
}

/// Resolves one local export to its stored canonical object path.
ValueResult<std::string> resolve_export_object_path(const PackageObjectView& view,
                                                    std::uint32_t export_index) {
    if (static_cast<std::uint64_t>(export_index) >= view.export_count) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Export index is out of range", "object-reference"));
    }
    const std::uint64_t package_index = static_cast<std::uint64_t>(export_index) + 1U;
    if (package_index > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Export index exceeds package index range",
                                          "object-reference"));
    }
    return resolve_object_path(view, static_cast<std::int32_t>(package_index), {});
}

ValueResult<std::string> resolve_export_object_path(const Package& package,
                                                    std::uint32_t export_index) {
    return resolve_export_object_path(make_package_object_view(package), export_index);
}

/// Finds the first local export whose canonical path equals path under ASCII case folding.
ValueResult<std::optional<std::uint32_t>> find_export_index_by_path(const Package& package,
                                                                    std::string_view path) {
    const PackageObjectView view = make_package_object_view(package);
    for (std::size_t index = 0U; index < package.exports.size(); ++index) {
        ValueResult<std::string> candidate =
            resolve_export_object_path(view, static_cast<std::uint32_t>(index));
        if (!candidate) {
            return std::unexpected(candidate.error());
        }
        if (object_paths_equal(*candidate, path)) {
            return std::optional<std::uint32_t>(index);
        }
        if (index == std::numeric_limits<std::uint32_t>::max()) {
            break;
        }
    }
    return std::optional<std::uint32_t>();
}

std::string format_soft_object_path(const PackageObjectView& view, const SoftObjectPath& path) {
    if (path.variant == SoftObjectPath::Variant::legacy_fstring_only) {
        return path.legacy_full_path.to_utf8();
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        ValueResult<std::string> base = view.names->resolve_utf8(path.legacy_asset_path);
        std::string result = base ? *base : std::string();
        const std::string sub = path.legacy_sub_path.to_utf8();
        if (!sub.empty()) {
            result.push_back(':');
            result += sub;
        }
        return result;
    }
    const bool package_none = view.names->is_none(path.package_name);
    const bool asset_none = view.names->is_none(path.asset_name);
    if (package_none && asset_none && path.sub_path.bytes.empty()) {
        return {};
    }
    std::string result;
    if (!package_none) {
        ValueResult<std::string> package_part = view.names->resolve_utf8(path.package_name);
        if (package_part) {
            result = *package_part;
        }
    }
    if (!asset_none) {
        ValueResult<std::string> asset_part = view.names->resolve_utf8(path.asset_name);
        if (asset_part) {
            if (!result.empty()) {
                result.push_back('.');
            }
            result += *asset_part;
        }
    }
    if (!path.sub_path.bytes.empty()) {
        result.push_back(':');
        result += path.sub_path.bytes;
    }
    return result;
}

std::string format_soft_object_path(const Package& package, const SoftObjectPath& path) {
    return format_soft_object_path(make_package_object_view(package), path);
}
} // namespace libuasset

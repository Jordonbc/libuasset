#include "package.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package_tables.h"

namespace libuasset {
namespace {

constexpr std::size_t kMaxOuterChainDepth = 1024;

} // namespace

ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference) {
    return package.names.resolve_utf8(reference);
}

/// Resolves a package index to its canonical object path.
///
/// Export chains use the local package segment from `package_path_hint`, falling
/// back to the package summary name. Import chains derive the package segment
/// from an explicit non-`None` import `PackageName` or from a top-level package
/// import's `ObjectName`, while continuing to collect outer import and export
/// object names. A local export reached through an import outer chain contributes
/// its own object path components, and an explicit import `PackageName` supplies
/// the package segment without discarding those outer names.
ValueResult<std::string> resolve_object_path(const Package& package, std::int32_t package_index,
                                             std::string_view package_path_hint) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classification =
        classify_package_index(package_index, export_count, import_count);
    if (!classification.valid) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Package index " + std::to_string(package_index) + " is out of range",
                       "object-reference"));
    }
    if (classification.kind == PackageIndexKind::null_reference) {
        return std::string();
    }

    std::vector<std::string> names; // leaf to root
    std::string package_segment;
    bool package_segment_from_import = false;
    std::set<std::pair<bool, std::uint32_t>> visited;

    std::int32_t current = package_index;
    while (current != 0) {
        if (visited.size() >= kMaxOuterChainDepth) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Outer chain exceeds supported depth",
                                              "object-reference"));
        }
        if (current > 0) {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            const std::pair<bool, std::uint32_t> node{true, static_cast<std::uint32_t>(index)};
            if (index >= package.exports.entries().size() || visited.count(node) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic export outer chain",
                                                  "object-reference"));
            }
            visited.insert(node);
            const ExportEntry& entry = package.exports.entries()[index];
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            names.push_back(std::move(*name));
            current = entry.outer_index;
        } else {
            const std::size_t index =
                static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
            const std::pair<bool, std::uint32_t> node{false, static_cast<std::uint32_t>(index)};
            if (index >= package.imports.entries().size() || visited.count(node) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic import outer chain",
                                                  "object-reference"));
            }
            visited.insert(node);
            const ImportEntry& entry = package.imports.entries()[index];
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
                if (!package_segment_from_import) {
                    ValueResult<std::string> package_name =
                        resolve_name_ref(package, entry.package_name);
                    if (!package_name) {
                        return std::unexpected(package_name.error());
                    }
                    package_segment = std::move(*package_name);
                    package_segment_from_import = true;
                }
                // PackageName supplies the package segment; ObjectName remains
                // an object-path component while the outer chain continues.
                names.push_back(std::move(*name));
                current = entry.outer_index;
            } else if (entry.outer_index == 0) {
                if (!package_segment_from_import) {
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

    if (!package_segment_from_import) {
        if (!package_path_hint.empty()) {
            package_segment.assign(package_path_hint.begin(), package_path_hint.end());
        } else if (!package.summary.package_name.is_semantically_empty()) {
            package_segment = package.summary.package_name.to_utf8();
        } else {
            package_segment.clear();
        }
    }

    std::reverse(names.begin(), names.end());
    std::string result;
    if (!package_segment.empty()) {
        result = package_segment;
        if (!names.empty()) {
            result.push_back('.');
        }
    }
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (index > 0) {
            result.push_back(':');
        }
        result += names[index];
    }
    return result;
}
} // namespace libuasset

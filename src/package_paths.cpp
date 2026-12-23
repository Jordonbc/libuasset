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

/**
 * Validates package index ranges and cycle freedom along an outer chain.
 *
 * @param package Package containing the import/export tables.
 * @param start_index First package index to validate (0 terminates).
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_outer_chain_indices(const Package& package, std::int32_t start_index) {
    std::set<std::size_t> visited;
    std::int32_t current = start_index;
    while (current != 0) {
        if (current > 0) {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            if (index >= package.exports.entries().size() || visited.count(index) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic export outer chain",
                                                  "object-reference"));
            }
            visited.insert(index);
            if (visited.size() > kMaxOuterChainDepth) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Export outer chain exceeds supported depth",
                                                  "object-reference"));
            }
            current = package.exports.entries()[index].outer_index;
        } else {
            const std::int64_t index_signed = -static_cast<std::int64_t>(current) - 1;
            if (index_signed < 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid import outer chain",
                                                  "object-reference"));
            }
            const std::size_t index = static_cast<std::size_t>(index_signed);
            const std::size_t node_id = package.exports.entries().size() + index;
            if (index >= package.imports.entries().size() || visited.count(node_id) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic import outer chain",
                                                  "object-reference"));
            }
            visited.insert(node_id);
            if (visited.size() > kMaxOuterChainDepth) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Import outer chain exceeds supported depth",
                                                  "object-reference"));
            }
            current = package.imports.entries()[index].outer_index;
        }
    }
    return {};
}
} // namespace

ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference) {
    return package.names.resolve_utf8(reference);
}

/// Resolves a package index to its canonical object path.
///
/// Export chains use the local package segment from `package_path_hint`, falling
/// back to the package summary name. Import chains derive the package segment
/// from an explicit non-`None` import `PackageName` or from a top-level package
/// import's `ObjectName`; an explicit import `PackageName` terminates the outer
/// walk and contributes only its own `ObjectName` as a path leaf.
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
    std::set<std::size_t> visited;

    std::int32_t current = package_index;
    while (current != 0) {
        if (visited.size() >= kMaxOuterChainDepth) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Outer chain exceeds supported depth",
                                              "object-reference"));
        }
        if (current > 0) {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            if (index >= package.exports.entries().size() || visited.count(index) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic export outer chain",
                                                  "object-reference"));
            }
            visited.insert(index);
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
            const std::size_t node_id = package.exports.entries().size() + index;
            if (index >= package.imports.entries().size() || visited.count(node_id) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic import outer chain",
                                                  "object-reference"));
            }
            visited.insert(node_id);
            const ImportEntry& entry = package.imports.entries()[index];
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
                const Status chain_status =
                    validate_outer_chain_indices(package, entry.outer_index);
                if (!chain_status) {
                    return std::unexpected(chain_status.error());
                }
                ValueResult<std::string> package_name =
                    resolve_name_ref(package, entry.package_name);
                if (!package_name) {
                    return std::unexpected(package_name.error());
                }
                package_segment = std::move(*package_name);
                package_segment_from_import = true;
                names.push_back(std::move(*name));
                current = 0;
            } else if (entry.outer_index == 0) {
                // Top-level package import: ObjectName is the package segment.
                package_segment = std::move(*name);
                package_segment_from_import = true;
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

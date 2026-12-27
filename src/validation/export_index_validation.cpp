// SPDX-License-Identifier: MPL-2.0

#include "package/package_validation.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "package/package_util.h"

namespace libuasset {
namespace {

/** Canonical CoreUObject meta-class path for the class object class itself. */
constexpr std::string_view kUClassObjectPath = "/Script/CoreUObject.Class";
/** Unqualified meta-class leaf name used by packages without a package segment. */
constexpr std::string_view kUClassObjectName = "Class";

/** Outer-chain graph color for unvisited nodes. */
constexpr std::uint8_t kColorUnvisited = 0U;

/** Outer-chain graph color for nodes on the current chain. */
constexpr std::uint8_t kColorVisiting = 1U;

/** Outer-chain graph color for fully validated nodes. */
constexpr std::uint8_t kColorVisited = 2U;

/** Folds ASCII letters for case-insensitive object-name duplicate keys. */
std::string fold_object_name(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char value : text) {
        result.push_back((value >= 'A' && value <= 'Z') ? static_cast<char>(value + ('a' - 'A'))
                                                        : value);
    }
    return result;
}

/** Returns the OuterIndex diagnostic path for one export or import node. */
std::string outer_index_path(std::size_t node, std::size_t export_count) {
    if (node < export_count) {
        return "export[" + std::to_string(node) + "].OuterIndex";
    }
    return "import[" + std::to_string(node - export_count) + "].OuterIndex";
}

/** Builds a malformed object-graph error with structured path and limit fields. */
Error object_graph_error(std::string message, std::string path, std::string limit,
                         std::string section = "object-graph") {
    Error error =
        make_error(ErrorCategory::malformed_structure, std::move(message), std::move(section));
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/** Validates one export or import index field and enriches its error diagnostics. */
Status validate_graph_index(std::int32_t raw_index, std::int32_t export_count,
                            std::int32_t import_count, std::string_view section_field,
                            std::string path) {
    const Status status =
        validate_package_index(raw_index, export_count, import_count, section_field, 0);
    if (!status) {
        Error error = status.error();
        error.path = std::move(path);
        error.limit =
            "exports=" + std::to_string(export_count) + "|imports=" + std::to_string(import_count);
        return std::unexpected(std::move(error));
    }
    return {};
}

/** Resolves the class object's short name for one export's ClassIndex. */
ValueResult<std::string> resolve_class_object_name(const Package& package,
                                                   std::int32_t class_index) {
    if (class_index == 0) {
        return std::string("Class");
    }
    if (class_index > 0) {
        const std::int64_t index = static_cast<std::int64_t>(class_index) - 1;
        if (index < 0 || static_cast<std::size_t>(index) >= package.exports.entries().size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "ClassIndex is outside export table bounds",
                                              "export-table"));
        }
        return resolve_name_ref(
            package, package.exports.entries()[static_cast<std::size_t>(index)].object_name);
    }
    const std::int64_t index = -static_cast<std::int64_t>(class_index) - 1;
    if (index < 0 || static_cast<std::size_t>(index) >= package.imports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ClassIndex is outside import table bounds",
                                          "export-table"));
    }
    return resolve_name_ref(package,
                            package.imports.entries()[static_cast<std::size_t>(index)].object_name);
}

/**
 * Determines whether an export's object is the CoreUObject UClass meta-class.
 *
 * The object path is resolved through the package export/import outer chains
 * instead of comparing only the stored leaf name, so an unrelated asset named
 * "Class" does not qualify while an export whose outer chain resolves to
 * /Script/CoreUObject.Class does.
 */
bool export_is_uclass_object(const Package& package, std::size_t export_index) {
    const std::int32_t package_index = static_cast<std::int32_t>(export_index + 1U);
    const ValueResult<std::string> path = resolve_object_path(package, package_index, {});
    if (!path) {
        return false;
    }
    return package_ascii_name_equal(*path, kUClassObjectPath) ||
           package_ascii_name_equal(*path, kUClassObjectName);
}

/** Validates that every export/import outer chain is in range and acyclic. */
Status validate_outer_chains(const Package& package) {
    const std::size_t export_count = package.exports.entries().size();
    const std::size_t import_count = package.imports.entries().size();
    const std::size_t node_count = export_count + import_count;
    std::vector<std::uint8_t> colors(node_count, kColorUnvisited);

    for (std::size_t start = 0; start < node_count; ++start) {
        if (colors[start] == kColorVisited) {
            continue;
        }
        std::vector<std::size_t> path;
        std::size_t current = start;
        while (true) {
            if (current >= node_count) {
                return std::unexpected(
                    object_graph_error("Outer chain references an out-of-range package index",
                                       "outer-chain", "node-index<" + std::to_string(node_count)));
            }
            if (colors[current] == kColorVisiting) {
                return std::unexpected(object_graph_error("Circular outer chain detected",
                                                          outer_index_path(current, export_count),
                                                          "acyclic-required"));
            }
            if (colors[current] == kColorVisited) {
                break;
            }
            colors[current] = kColorVisiting;
            path.push_back(current);
            std::int32_t outer = 0;
            if (current < export_count) {
                outer = package.exports.entries()[current].outer_index;
            } else {
                outer = package.imports.entries()[current - export_count].outer_index;
            }
            if (outer == 0) {
                break;
            }
            if (outer > 0) {
                const std::int64_t index = static_cast<std::int64_t>(outer) - 1;
                if (index < 0 || static_cast<std::size_t>(index) >= export_count) {
                    return std::unexpected(object_graph_error(
                        "Outer index " + std::to_string(outer) + " is outside export table bounds",
                        outer_index_path(current, export_count),
                        "exports=" + std::to_string(export_count)));
                }
                current = static_cast<std::size_t>(index);
            } else {
                const std::int64_t index = -static_cast<std::int64_t>(outer) - 1;
                if (index < 0 || static_cast<std::size_t>(index) >= import_count) {
                    return std::unexpected(object_graph_error(
                        "Outer index " + std::to_string(outer) + " is outside import table bounds",
                        outer_index_path(current, export_count),
                        "imports=" + std::to_string(import_count)));
                }
                current = export_count + static_cast<std::size_t>(index);
            }
        }
        for (std::size_t node : path) {
            colors[node] = kColorVisited;
        }
    }
    return {};
}

/** Reports duplicate case-insensitive export full names reached through different outers. */
Status validate_duplicate_export_full_names(Package& package) {
    struct ExportLeafRecord {
        std::size_t index;
        std::int32_t outer_index;
    };
    std::map<std::string, std::vector<ExportLeafRecord>> by_leaf;
    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
        if (!name) {
            return std::unexpected(name.error());
        }
        by_leaf[fold_object_name(*name)].push_back(ExportLeafRecord{index, entry.outer_index});
    }
    struct FullNameRecord {
        std::size_t index;
        std::int32_t outer_index;
    };
    std::map<std::string, FullNameRecord> seen_full_names;
    for (const std::pair<const std::string, std::vector<ExportLeafRecord>>& group : by_leaf) {
        if (group.second.size() < 2U) {
            continue;
        }
        bool different_outers = false;
        for (std::size_t candidate = 1U; candidate < group.second.size(); ++candidate) {
            if (group.second[candidate].outer_index != group.second[0].outer_index) {
                different_outers = true;
                break;
            }
        }
        if (!different_outers) {
            continue;
        }
        for (const ExportLeafRecord& record : group.second) {
            const std::int32_t raw_index = static_cast<std::int32_t>(record.index + 1U);
            ValueResult<std::string> full_name = resolve_object_path(package, raw_index, {});
            if (!full_name) {
                return std::unexpected(full_name.error());
            }
            const std::string folded_full_name = fold_object_name(*full_name);
            const std::map<std::string, FullNameRecord>::const_iterator existing =
                seen_full_names.find(folded_full_name);
            if (existing == seen_full_names.end()) {
                seen_full_names.emplace(folded_full_name,
                                        FullNameRecord{record.index, record.outer_index});
                continue;
            }
            if (existing->second.index != record.index &&
                existing->second.outer_index != record.outer_index) {
                package.diagnostics.add(
                    Severity::warning, ErrorCategory::malformed_structure,
                    "Duplicate export full object name '" + *full_name + "' (also used by export " +
                        std::to_string(existing->second.index) + ")",
                    "export-table", false, 0U, "export[" + std::to_string(record.index) + "]",
                    "unique-full-name");
            }
        }
    }
    return {};
}

} // namespace

Status validate_object_graph(Package& package) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());

    std::map<std::pair<std::int32_t, std::string>, std::size_t> seen_names;
    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        const std::string export_prefix = "export[" + std::to_string(index) + "].";
        Status status = validate_graph_index(entry.class_index, export_count, import_count,
                                             "export ClassIndex", export_prefix + "ClassIndex");
        if (!status) {
            return status;
        }
        status = validate_graph_index(entry.super_index, export_count, import_count,
                                      "export SuperIndex", export_prefix + "SuperIndex");
        if (!status) {
            return status;
        }
        status = validate_graph_index(entry.template_index, export_count, import_count,
                                      "export TemplateIndex", export_prefix + "TemplateIndex");
        if (!status) {
            return status;
        }
        status = validate_graph_index(entry.outer_index, export_count, import_count,
                                      "export OuterIndex", export_prefix + "OuterIndex");
        if (!status) {
            return status;
        }
        std::string name;
        ValueResult<std::string> resolved = resolve_name_ref(package, entry.object_name);
        if (resolved) {
            name = *resolved;
        }
        if (entry.class_index == 0) {
            // Specifications/07-Export-Table.md section 5: ClassIndex 0 is
            // valid only for the class object class itself (UClass / "Class").
            if (!export_is_uclass_object(package, index)) {
                Error error = make_error(
                    ErrorCategory::malformed_structure,
                    "Export '" + name +
                        "' has ClassIndex 0 but does not resolve to the UClass object class "
                        "('/Script/CoreUObject.Class'); valid only for the class object class "
                        "itself",
                    "export-table");
                error.path = export_prefix + "ClassIndex";
                error.limit = "zero-only-for-UClass-object";
                return std::unexpected(std::move(error));
            }
            package.diagnostics.add(Severity::info, ErrorCategory::none,
                                    "Export has ClassIndex 0 for the UClass object class itself",
                                    "export-table", false, 0U, export_prefix + "ClassIndex",
                                    "zero-allowed-for-UClass-object");
        }
        if (entry.super_index != 0) {
            if (entry.super_index == static_cast<std::int32_t>(index + 1U)) {
                package.diagnostics.add(Severity::warning, ErrorCategory::malformed_structure,
                                        "Export '" + name + "' SuperIndex references itself",
                                        "export-table", false, 0U, export_prefix + "SuperIndex",
                                        "not-self-reference");
            }
            ValueResult<std::string> class_name =
                resolve_class_object_name(package, entry.class_index);
            if (class_name && (object_paths_equal(*class_name, "Object") ||
                               object_paths_equal(*class_name, "Package"))) {
                package.diagnostics.add(Severity::warning, ErrorCategory::malformed_structure,
                                        "Export '" + name + "' has SuperIndex " +
                                            std::to_string(entry.super_index) +
                                            " but its resolved class '" + *class_name +
                                            "' is not a struct/class export",
                                        "export-table", false, 0U, export_prefix + "SuperIndex",
                                        "zero-for-non-struct-class");
            }
        }
        const std::pair<std::int32_t, std::string> key(entry.outer_index, fold_object_name(name));
        if (seen_names.find(key) != seen_names.end()) {
            package.diagnostics.add(
                Severity::warning, ErrorCategory::malformed_structure,
                "Duplicate export object name '" + name + "' under the same outer index " +
                    std::to_string(entry.outer_index),
                "export-table", false, 0U, "export[" + std::to_string(index) + "]",
                "unique-name-under-outer");
        } else {
            seen_names.emplace(key, index);
        }
    }
    std::map<std::pair<std::int32_t, std::string>, std::size_t> seen_import_names;
    for (std::size_t index = 0; index < package.imports.entries().size(); ++index) {
        const ImportEntry& entry = package.imports.entries()[index];
        const std::string import_prefix = "import[" + std::to_string(index) + "].";
        Status status = validate_graph_index(entry.outer_index, export_count, import_count,
                                             "import OuterIndex", import_prefix + "OuterIndex");
        if (!status) {
            return status;
        }
        std::string name;
        ValueResult<std::string> resolved = resolve_name_ref(package, entry.object_name);
        if (resolved) {
            name = *resolved;
        }
        const std::pair<std::int32_t, std::string> key(entry.outer_index, fold_object_name(name));
        if (seen_import_names.find(key) != seen_import_names.end()) {
            package.diagnostics.add(
                Severity::warning, ErrorCategory::malformed_structure,
                "Duplicate import object name '" + name + "' under the same outer index " +
                    std::to_string(entry.outer_index),
                "import-table", false, 0U, "import[" + std::to_string(index) + "]",
                "unique-name-under-outer");
        } else {
            seen_import_names.emplace(key, index);
        }
    }
    Status chain_status = validate_outer_chains(package);
    if (!chain_status) {
        return chain_status;
    }
    return validate_duplicate_export_full_names(package);
}

} // namespace libuasset

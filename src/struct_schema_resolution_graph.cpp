#include "struct_schema_resolution_internal.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace libuasset::struct_schema_detail {
namespace {

/** One schema graph entry awaiting nested StructProperty binding resolution. */
struct GraphEntry {
    /** Package owning this schema export. */
    SchemaPackageRef package;
    /** Export index inside package. */
    std::uint32_t export_index = 0U;
    /** Per-node schema package provenance aligned with schema.nodes. */
    std::vector<SchemaPackageRef> node_sources;
    /** Fully merged schema property list. */
    ParsedSchemaList schema;
    /** Nested StructProperty bindings discovered for schema nodes. */
    std::vector<NestedStructBinding> bindings;
    /** Minimum nesting depth from the root schema entry. */
    std::size_t depth = 0U;
};

/** Builds a graph failure result preserving resolved root metadata. */
SchemaGraphResult graph_failure(const BaseResolution& root,
                                StructSchemaResolutionStatus status, Error error) {
    SchemaGraphResult result;
    result.ok = false;
    result.root_ok = root.ok;
    result.status = status;
    result.error = std::move(error);
    result.root_package = root.package;
    result.root_export_index = root.export_index;
    return result;
}

/** Builds the nested resolution failure for one StructProperty schema node. */
Error nested_target_error(const BaseResolution& target, std::uint32_t node_index,
                          std::uint32_t owner_export, const char* section) {
    const ErrorCategory category = is_unsupported_category(target.error.category)
                                       ? target.error.category
                                       : ErrorCategory::schema_unresolved;
    Error error = make_error(category,
                             "Nested StructProperty schema node " + std::to_string(node_index) +
                                 " in export " + std::to_string(owner_export) + " failed: " +
                                 (target.error.message.empty() ? "nested struct resolution failed"
                                                               : target.error.message),
                             section);
    if (!target.error.path.empty()) {
        error.path = target.error.path;
    }
    if (!target.error.limit.empty()) {
        error.limit = target.error.limit;
    }
    return error;
}

} // namespace

SchemaGraphResult resolve_schema_graph(const Package& package, std::int32_t object_reference,
                                       const SchemaPackageRef& root_package,
                                       const SchemaResolutionEnvironment* environment,
                                       const SchemaResolutionBudgets& budgets,
                                       SchemaExportKind root_kind, const char* section) {
    BaseResolution root = resolve_root_base_kind(package, root_package, object_reference,
                                                 environment, budgets, root_kind);
    if (!root.ok) {
        SchemaGraphResult failure;
        failure.ok = false;
        failure.root_ok = false;
        failure.status = root.status;
        failure.error = std::move(root.error);
        failure.root_package = root.package;
        failure.root_export_index = root.export_index;
        return failure;
    }

    GraphEntry root_entry;
    root_entry.package = root.package;
    root_entry.export_index = root.export_index;
    root_entry.node_sources = std::move(root.node_sources);
    root_entry.schema = std::move(root.schema);
    std::size_t total_nodes = root_entry.schema.nodes.size();
    if (total_nodes > budgets.max_schema_nodes) {
        Error error = make_error(ErrorCategory::schema_unresolved,
                                 "Resolved schema node count exceeds the configured budget",
                                 section);
        error.limit = std::to_string(budgets.max_schema_nodes);
        error.path = root_entry.package.path;
        return graph_failure(root,
                             StructSchemaResolutionStatus::schema_node_budget_exceeded,
                             std::move(error));
    }

    std::vector<GraphEntry> entries;
    entries.push_back(std::move(root_entry));
    std::map<StructSchemaKey, std::size_t> entry_by_key;
    entry_by_key.emplace(StructSchemaKey{root.package.id, root.export_index}, 0U);
    std::map<StructSchemaKey, BaseResolution> base_cache;
    std::map<StructSchemaKey, BaseResolution> resolved_targets;

    for (std::size_t entry_index = 0U; entry_index < entries.size(); ++entry_index) {
        const std::uint32_t node_count =
            static_cast<std::uint32_t>(entries[entry_index].schema.nodes.size());
        const std::uint32_t owner_export = entries[entry_index].export_index;
        for (std::uint32_t node_index = 0U; node_index < node_count; ++node_index) {
            const lu_schema_node_info info = entries[entry_index].schema.nodes[node_index].info;
            if (info.property_kind != static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT)) {
                continue;
            }
            const SchemaPackageRef owner_package = entries[entry_index].package;
            if (info.has_object_ref == 0U || info.object_ref == 0) {
                Error error = make_error(
                    ErrorCategory::schema_unresolved,
                    "Nested StructProperty schema node " + std::to_string(node_index) +
                        " in export " + std::to_string(owner_export) +
                        " has no UScriptStruct reference",
                    section);
                error.path = owner_package.path;
                return graph_failure(root, StructSchemaResolutionStatus::null_reference,
                                     std::move(error));
            }
            if (node_index >= entries[entry_index].node_sources.size()) {
                Error error = make_error(ErrorCategory::malformed_property,
                                         "Schema node package provenance is incomplete", section);
                return graph_failure(root, StructSchemaResolutionStatus::malformed,
                                     std::move(error));
            }
            const SchemaPackageRef node_package = entries[entry_index].node_sources[node_index];
            if (node_package.package == nullptr) {
                Error error = make_error(ErrorCategory::schema_unresolved,
                                         "Schema node package provenance has no package", section);
                return graph_failure(root, StructSchemaResolutionStatus::malformed,
                                     std::move(error));
            }
            const ResolvedReference target_ref =
                resolve_reference(*node_package.package, node_package, info.object_ref, environment);
            if (!target_ref.ok) {
                BaseResolution target;
                target.status = target_ref.status;
                target.error = target_ref.error;
                return graph_failure(root, target.status,
                                     nested_target_error(target, node_index, owner_export, section));
            }
            const StructSchemaKey target_key{target_ref.package.id, target_ref.export_index};
            const std::map<StructSchemaKey, std::size_t>::const_iterator existing =
                entry_by_key.find(target_key);
            if (existing == entry_by_key.end()) {
                BaseResolution target;
                const std::map<StructSchemaKey, BaseResolution>::const_iterator cached =
                    resolved_targets.find(target_key);
                if (cached != resolved_targets.end()) {
                    target = cached->second;
                } else {
                    std::vector<StructSchemaKey> active;
                    target = resolve_base_export_kind(environment, budgets, base_cache, active,
                                                      target_ref.package, target_ref.export_index,
                                                      SchemaExportKind::script_struct);
                    if (target.ok) {
                        resolved_targets.emplace(target_key, target);
                    }
                }
                if (!target.ok) {
                    return graph_failure(
                        root, target.status,
                        nested_target_error(target, node_index, owner_export, section));
                }
                const std::size_t target_depth = entries[entry_index].depth + 1U;
                if (target_depth > budgets.max_nesting_depth) {
                    Error error = make_error(
                        ErrorCategory::schema_unresolved,
                        "Nested schema nesting depth exceeds the configured budget", section);
                    error.limit = std::to_string(budgets.max_nesting_depth);
                    error.path = target.package.path;
                    return graph_failure(root,
                                         StructSchemaResolutionStatus::nesting_depth_exceeded,
                                         std::move(error));
                }
                if (target.schema.nodes.size() > budgets.max_schema_nodes ||
                    total_nodes > budgets.max_schema_nodes - target.schema.nodes.size()) {
                    Error error = make_error(
                        ErrorCategory::schema_unresolved,
                        "Resolved schema node count exceeds the configured budget", section);
                    error.limit = std::to_string(budgets.max_schema_nodes);
                    error.path = target.package.path;
                    return graph_failure(root,
                                         StructSchemaResolutionStatus::schema_node_budget_exceeded,
                                         std::move(error));
                }
                total_nodes += target.schema.nodes.size();
                GraphEntry entry;
                entry.package = target.package;
                entry.export_index = target.export_index;
                entry.node_sources = std::move(target.node_sources);
                entry.schema = std::move(target.schema);
                entry.depth = target_depth;
                const std::size_t new_index = entries.size();
                entries.push_back(std::move(entry));
                entry_by_key.emplace(target_key, new_index);
            }
            NestedStructBinding binding;
            binding.schema_node_index = node_index;
            binding.target_export_index = target_ref.export_index;
            binding.target_package_id = target_ref.package.id;
            binding.target_package_path = target_ref.package.path;
            entries[entry_index].bindings.push_back(std::move(binding));
        }
    }

    SchemaGraphResult result;
    result.ok = true;
    result.root_ok = true;
    result.status = StructSchemaResolutionStatus::resolved;
    result.root_package = root.package;
    result.root_export_index = root.export_index;
    result.budgets = budgets;
    result.root_schema = std::move(entries[0].schema);
    result.root_node_sources = std::move(entries[0].node_sources);
    result.root_bindings = std::move(entries[0].bindings);
    result.nested_structs.reserve(entries.size() - 1U);
    for (std::size_t index = 1U; index < entries.size(); ++index) {
        ResolvedSchemaGraphNested nested;
        nested.export_index = entries[index].export_index;
        nested.package_id = entries[index].package.id;
        nested.package_path = entries[index].package.path;
        nested.source_package = entries[index].package.package;
        nested.source_handle = entries[index].package.handle;
        nested.schema = std::move(entries[index].schema);
        nested.node_sources = std::move(entries[index].node_sources);
        nested.bindings = std::move(entries[index].bindings);
        result.nested_structs.push_back(std::move(nested));
    }
    result.error = Error{};
    result.error.category = ErrorCategory::none;
    return result;
}

} // namespace libuasset::struct_schema_detail

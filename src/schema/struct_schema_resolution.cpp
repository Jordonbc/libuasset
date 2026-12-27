// SPDX-License-Identifier: MPL-2.0

#include "schema/struct_schema_resolution.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "schema/struct_schema_resolution_internal.h"

namespace libuasset {
namespace {

using struct_schema_detail::GSection;
using struct_schema_detail::resolve_schema_graph;
using struct_schema_detail::SchemaExportKind;
using struct_schema_detail::SchemaGraphResult;
using struct_schema_detail::SchemaPackageRef;

/** Fills per-node package provenance vectors in one resolution result entry. */
void fill_node_provenance(const std::vector<SchemaPackageRef>& sources,
                          std::vector<const Package*>& out_packages,
                          std::vector<std::string>& out_paths, std::size_t node_count) {
    out_packages.clear();
    out_paths.clear();
    out_packages.reserve(node_count);
    out_paths.reserve(node_count);
    for (const SchemaPackageRef& source : sources) {
        out_packages.push_back(source.package);
        out_paths.push_back(source.path);
    }
}

/** Converts a shared schema graph result into the public struct resolution shape. */
StructSchemaResolution convert_graph_result(SchemaGraphResult graph,
                                            const SchemaResolutionBudgets& budgets) {
    if (!graph.ok) {
        StructSchemaResolution failure;
        failure.status = graph.status;
        failure.error = std::move(graph.error);
        failure.export_index = graph.root_export_index;
        failure.package_id = graph.root_package.id;
        failure.package_path = std::move(graph.root_package.path);
        failure.source_package = graph.root_package.package;
        return failure;
    }
    StructSchemaResolution result;
    result.status = StructSchemaResolutionStatus::resolved;
    result.export_index = graph.root_export_index;
    result.package_id = graph.root_package.id;
    result.package_path = std::move(graph.root_package.path);
    result.source_package = graph.root_package.package;
    result.nesting_depth_limit = budgets.max_nesting_depth;
    result.schema = std::move(graph.root_schema);
    fill_node_provenance(graph.root_node_sources, result.node_packages, result.node_package_paths,
                         result.schema.nodes.size());
    result.nested_bindings = std::move(graph.root_bindings);
    result.nested_structs.reserve(graph.nested_structs.size());
    for (struct_schema_detail::ResolvedSchemaGraphNested& source : graph.nested_structs) {
        ResolvedNestedStructSchema nested;
        nested.export_index = source.export_index;
        nested.package_id = source.package_id;
        nested.package_path = std::move(source.package_path);
        nested.source_package = source.source_package;
        nested.schema = std::move(source.schema);
        fill_node_provenance(source.node_sources, nested.node_packages, nested.node_package_paths,
                             nested.schema.nodes.size());
        nested.nested_bindings = std::move(source.bindings);
        result.nested_structs.push_back(std::move(nested));
    }
    result.error = Error{};
    result.error.category = ErrorCategory::none;
    return result;
}

/** Resolves one root reference and builds its nested StructProperty graph. */
StructSchemaResolution resolve_script_struct_graph(const Package& package,
                                                   std::int32_t object_reference,
                                                   const SchemaResolutionEnvironment* environment) {
    SchemaResolutionBudgets budgets;
    if (environment != nullptr) {
        budgets = environment->schema_resolution_budgets();
    }
    SchemaPackageRef root_package;
    root_package.id = 0U;
    root_package.package = &package;
    if (!package.summary.package_name.is_semantically_empty()) {
        root_package.path = package.summary.package_name.to_utf8();
    }
    SchemaGraphResult graph =
        resolve_schema_graph(package, object_reference, root_package, environment, budgets,
                             SchemaExportKind::script_struct, GSection);
    return convert_graph_result(std::move(graph), budgets);
}

} // namespace

StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference) {
    return resolve_script_struct_schema(package, object_reference, nullptr);
}

StructSchemaResolution
resolve_script_struct_schema(const Package& package, std::int32_t object_reference,
                             const SchemaResolutionEnvironment* environment) {
    return resolve_script_struct_graph(package, object_reference, environment);
}

} // namespace libuasset

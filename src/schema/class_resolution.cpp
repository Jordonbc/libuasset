#include "schema/class_resolution_internal.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "objects/native_object.h"
#include "package/package_tables.h"
#include "schema/external_schema_context.h"
#include "schema/struct_schema_resolution_internal.h"

namespace libuasset::class_resolution_detail {
namespace {

using struct_schema_detail::resolve_schema_graph;
using struct_schema_detail::SchemaExportKind;
using struct_schema_detail::SchemaGraphResult;
using struct_schema_detail::SchemaPackageRef;

constexpr const char* GSection = "class-resolution";

using struct_schema_detail::is_unsupported_category;

/** Copies an error while enforcing this API's diagnostic section. */
Error with_class_section(Error error) {
    error.section = GSection;
    return error;
}

/** Decodes root native object kind and canonical object path, failing closed. */
bool decode_root_metadata(const SchemaPackageRef& root_package, std::uint32_t export_index,
                          std::uint32_t& out_kind, std::string& out_object_path, Error& out_error) {
    if (root_package.package == nullptr) {
        out_error = make_error(ErrorCategory::schema_unresolved,
                               "Resolved root schema package is unavailable", GSection);
        return false;
    }
    ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(*root_package.package, export_index, nullptr, false);
    if (!decoded) {
        out_error = decoded.error();
        if (out_error.message.empty()) {
            out_error.message = "Root class schema native object decode failed";
        }
        return false;
    }
    if (decoded->info.kind != static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_CLASS) &&
        decoded->info.kind != static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_STRUCT)) {
        out_error = make_error(ErrorCategory::schema_unresolved,
                               "Resolved root export is not a UClass or UScriptStruct", GSection);
        return false;
    }
    out_kind = decoded->info.kind;
    ValueResult<std::string> path = resolve_object_path(
        *root_package.package, static_cast<std::int32_t>(export_index + 1U), root_package.path);
    if (!path) {
        out_error = path.error();
        if (out_error.message.empty()) {
            out_error.message = "Root class schema object path derivation failed";
        }
        return false;
    }
    if (path->empty()) {
        out_error = make_error(ErrorCategory::malformed_structure,
                               "Resolved root class schema object path is empty", GSection);
        return false;
    }
    out_object_path = std::move(*path);
    return true;
}

/** Builds a structured class resolution failure from shared graph metadata. */
ClassResolutionResult class_failure(const SchemaGraphResult& graph,
                                    StructSchemaResolutionStatus status, Error error,
                                    std::uint32_t root_kind, std::string root_object_path) {
    ClassResolutionResult result;
    result.ok = false;
    result.status = status;
    result.error = with_class_section(std::move(error));
    result.export_index = graph.root_export_index;
    result.package_id = graph.root_package.id;
    result.package_path = graph.root_package.path;
    result.source_package = graph.root_package.package;
    result.source_handle = graph.root_package.handle;
    result.object_kind = root_kind;
    result.object_path = std::move(root_object_path);
    return result;
}

/** Resolves one root class schema and builds its nested StructProperty graph. */
ClassResolutionResult resolve_class_graph(const Package& package, std::int32_t object_reference,
                                          const uasset_external_schema_context* context,
                                          const void* local_handle) {
    SchemaResolutionBudgets budgets;
    std::optional<external_schema_detail::ContextSchemaEnvironment> environment_storage;
    if (context != nullptr) {
        environment_storage.emplace(*context);
        budgets = environment_storage->schema_resolution_budgets();
    }
    const SchemaResolutionEnvironment* environment =
        environment_storage.has_value() ? &*environment_storage : nullptr;
    SchemaPackageRef root_package;
    root_package.id = 0U;
    root_package.package = &package;
    root_package.handle = local_handle;
    if (!package.summary.package_name.is_semantically_empty()) {
        root_package.path = package.summary.package_name.to_utf8();
    }
    SchemaGraphResult graph =
        resolve_schema_graph(package, object_reference, root_package, environment, budgets,
                             SchemaExportKind::class_or_struct, GSection);
    if (!graph.ok) {
        return class_failure(graph, graph.status, std::move(graph.error), 0U, {});
    }

    std::uint32_t root_kind = 0U;
    std::string root_object_path;
    Error metadata_error;
    if (!decode_root_metadata(graph.root_package, graph.root_export_index, root_kind,
                              root_object_path, metadata_error)) {
        const StructSchemaResolutionStatus status =
            is_unsupported_category(metadata_error.category)
                ? StructSchemaResolutionStatus::unsupported_layout
                : StructSchemaResolutionStatus::malformed;
        return class_failure(graph, status, std::move(metadata_error), root_kind,
                             std::move(root_object_path));
    }

    ClassResolutionResult result;
    result.ok = true;
    result.status = StructSchemaResolutionStatus::resolved;
    result.export_index = graph.root_export_index;
    result.package_id = graph.root_package.id;
    result.package_path = graph.root_package.path;
    result.source_package = graph.root_package.package;
    result.source_handle = graph.root_package.handle;
    result.object_kind = root_kind;
    result.object_path = std::move(root_object_path);
    result.schema = std::move(graph.root_schema);
    result.node_sources = std::move(graph.root_node_sources);
    result.bindings = std::move(graph.root_bindings);
    result.nested_structs = std::move(graph.nested_structs);
    for (const SchemaPackageRef& source : result.node_sources) {
        if (source.inheritance_depth > result.max_inheritance_depth) {
            result.max_inheritance_depth = source.inheritance_depth;
        }
    }
    result.error = Error{};
    result.error.category = ErrorCategory::none;
    return result;
}

} // namespace

ClassResolutionResult resolve_class_schema(const Package& package, std::int32_t object_reference,
                                           const uasset_external_schema_context* context,
                                           const void* local_handle) {
    return resolve_class_graph(package, object_reference, context, local_handle);
}

} // namespace libuasset::class_resolution_detail

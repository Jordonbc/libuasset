#include "assets/data_table_nested_validation.h"

#include "schema/schema_node_view.h"

using libuasset::schema_detail::SchemaNodeView;

namespace libuasset::data_table_nested_detail {
namespace {

constexpr const char* GSection = "data-table-rows";

/** Finds one resolved nested struct schema entry by package identity and export index. */
const ResolvedNestedStructSchema*
find_nested_struct_schema(const StructSchemaResolution& resolution, std::uint64_t package_id,
                          std::uint32_t export_index) {
    for (const ResolvedNestedStructSchema& entry : resolution.nested_structs) {
        if (entry.package_id == package_id && entry.export_index == export_index) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

const NestedStructBinding* find_nested_binding(const std::vector<NestedStructBinding>& bindings,
                                               std::uint32_t schema_node_index) {
    for (const NestedStructBinding& binding : bindings) {
        if (binding.schema_node_index == schema_node_index) {
            return &binding;
        }
    }
    return nullptr;
}

Status prepare_nested_target(const NestedValidationContext& context,
                                std::uint64_t target_package_id, std::uint32_t target_export,
                                std::vector<SchemaNodeRecord>& owned_nodes, SchemaNodeView& out_schema,
                                const std::vector<const Package*>*& out_node_packages,
                                const std::vector<NestedStructBinding>*& out_bindings) {
    if (context.resolution == nullptr) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                            "Resolved schema context is required for nested struct validation",
                            GSection));
    }
    if (target_package_id == context.root_package_id &&
        target_export == context.root_export_index) {
        if (context.root_schema == nullptr) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                "Resolved root schema is required for nested struct validation",
                                GSection));
        }
        out_schema = *context.root_schema;
        out_node_packages = context.root_node_packages;
        out_bindings = &context.resolution->nested_bindings;
        return {};
    }
    const ResolvedNestedStructSchema* found =
        find_nested_struct_schema(*context.resolution, target_package_id, target_export);
    if (found == nullptr) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                            "Resolved RowStruct schema is missing a nested struct schema target",
                            GSection));
    }
    owned_nodes = found->schema.nodes;
    out_schema = SchemaNodeView{owned_nodes};
    out_node_packages = &found->node_packages;
    out_bindings = &found->nested_bindings;
    return {};
}

} // namespace libuasset::data_table_nested_detail

#include "assets/data_table_nested_validation.h"

#include "api/common/c_api_tagged_internal.h"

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

lu_status prepare_nested_target(const NestedValidationContext& context,
                                std::uint64_t target_package_id, std::uint32_t target_export,
                                lu_schema_list& owned_wrapper, const lu_schema_list*& out_schema,
                                const std::vector<const Package*>*& out_node_packages,
                                const std::vector<NestedStructBinding>*& out_bindings,
                                lu_error* error) {
    if (context.resolution == nullptr) {
        return c_api_detail::tagged_error(
            error, LU_ERROR_SCHEMA_UNRESOLVED,
            "Resolved schema context is required for nested struct validation", GSection);
    }
    if (target_package_id == context.root_package_id &&
        target_export == context.root_export_index) {
        if (context.root_schema == nullptr) {
            return c_api_detail::tagged_error(
                error, LU_ERROR_SCHEMA_UNRESOLVED,
                "Resolved root schema is required for nested struct validation", GSection);
        }
        out_schema = context.root_schema;
        out_node_packages = context.root_node_packages;
        out_bindings = &context.resolution->nested_bindings;
        return LU_OK;
    }
    const ResolvedNestedStructSchema* found =
        find_nested_struct_schema(*context.resolution, target_package_id, target_export);
    if (found == nullptr) {
        return c_api_detail::tagged_error(
            error, LU_ERROR_SCHEMA_UNRESOLVED,
            "Resolved RowStruct schema is missing a nested struct schema target", GSection);
    }
    owned_wrapper.nodes = found->schema.nodes;
    out_schema = &owned_wrapper;
    out_node_packages = &found->node_packages;
    out_bindings = &found->nested_bindings;
    return LU_OK;
}

} // namespace libuasset::data_table_nested_detail

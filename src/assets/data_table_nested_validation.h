#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "api/common/c_api_internal.h"
#include "schema/schema_c_internal.h"
#include "schema/struct_schema_resolution.h"

namespace libuasset::data_table_nested_detail {

/** Context for recursively validating nested tagged struct streams against resolved schemas. */
struct NestedValidationContext {
    /** Package handle supplying payload bytes, names and versions. */
    const lu_package* package = nullptr;
    /** Root RowStruct schema list. */
    const lu_schema_list* root_schema = nullptr;
    /** Per-node schema package pointers for the root schema list. */
    const std::vector<const Package*>* root_node_packages = nullptr;
    /** Resolution graph owning nested schemas and bindings. */
    const StructSchemaResolution* resolution = nullptr;
    /** Local export index of the root RowStruct schema. */
    std::uint32_t root_export_index = 0U;
    /** Package identity of the root RowStruct schema. */
    std::uint64_t root_package_id = 0U;
    /** Configured maximum nested validation depth. */
    std::size_t max_nested_depth = GDefaultSchemaDepthBudget;
};

/** Finds the nested struct binding for one schema node index. */
const NestedStructBinding* find_nested_binding(const std::vector<NestedStructBinding>& bindings,
                                               std::uint32_t schema_node_index);

/** Selects the schema view and bindings for one resolved nested target export. */
lu_status prepare_nested_target(const NestedValidationContext& context,
                                std::uint64_t target_package_id, std::uint32_t target_export,
                                lu_schema_list& owned_wrapper, const lu_schema_list*& out_schema,
                                const std::vector<const Package*>*& out_node_packages,
                                const std::vector<NestedStructBinding>*& out_bindings,
                                lu_error* error);

} // namespace libuasset::data_table_nested_detail

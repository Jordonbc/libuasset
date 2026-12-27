// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/container_write.h>

#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

#include "api/advanced/property/c_api_container_write_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/container_value_encode.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "container-authoring";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

} // namespace

uasset_status uasset_encode_container_value(const uasset_container_write_schema_step* schema,
                                            std::size_t schema_count,
                                            const uasset_container_write_node* nodes,
                                            std::size_t node_count, std::uint8_t swapped,
                                            const uasset_package* name_package,
                                            std::uint8_t** out_data, std::size_t* out_size,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (schema == nullptr || schema_count < 2U || nodes == nullptr || node_count == 0U ||
                swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing container schema, nodes or output, or invalid byte order");
            }
            const Package* names = name_package != nullptr ? &name_package->package : nullptr;
            const std::vector<container_detail::UnaryContainerSchemaStep> steps =
                translate_unary_schema({schema, schema_count});
            const ValueResult<std::vector<container_detail::UnaryContainerValueNode>> value_nodes =
                translate_unary_nodes({nodes, node_count}, swapped != 0U);
            if (!value_nodes)
                return set_error(error, value_nodes.error());
            const ValueResult<std::vector<std::uint8_t>> encoded =
                container_detail::encode_unary_container(steps, *value_nodes, swapped != 0U, names);
            if (!encoded)
                return set_error(error, encoded.error());
            std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(encoded->size()));
            if (buffer == nullptr)
                return report(error, UASSET_ERROR_INTERNAL, "Container output allocation failed");
            std::memcpy(buffer, encoded->data(), encoded->size());
            *out_data = buffer;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection);
}

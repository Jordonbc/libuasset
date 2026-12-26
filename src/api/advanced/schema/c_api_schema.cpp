#include <libuasset/advanced/schema/schema.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

#include "api/common/c_api_tagged_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"

using libuasset::ParsedSchemaList;
using libuasset::SchemaNodeRecord;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

namespace {

constexpr const char* GSection = "schema-list";

} // namespace

extern "C" {

uasset_status uasset_package_decode_schema_list(const uasset_package* package, const uint8_t* data, size_t size,
                                        uint8_t editor_metadata, uasset_schema_list** out_list,
                                        size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_list == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input bytes and output pointers are required",
                                    GSection);
            }
            if (editor_metadata == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema decoding requires editor metadata presence", GSection);
            }
            if (editor_metadata != 1U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Editor metadata flag must be 0 or 1", GSection);
            }
            std::span<const std::uint8_t> bytes;
            if (size != 0U) {
                bytes = std::span<const std::uint8_t>(data, size);
            }
            ValueResult<ParsedSchemaList> parsed =
                libuasset::decode_schema_list(package->package, bytes, true);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::unique_ptr<uasset_schema_list> result = std::make_unique<uasset_schema_list>();
            result->nodes = std::move(parsed->nodes);
            const std::size_t consumed = parsed->consumed;
            uasset_schema_list* raw = result.release();
            *out_list = raw;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_encode_schema_list(const uasset_package* package, const uasset_schema_list* list,
                                        uint8_t editor_metadata, uint8_t** out_data,
                                        size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || list == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, schema list and output pointers are required",
                                    GSection);
            }
            if (editor_metadata == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema encoding requires editor metadata presence", GSection);
            }
            if (editor_metadata != 1U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Editor metadata flag must be 0 or 1", GSection);
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_schema_list(package->package, list->nodes, true);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->empty()) {
                uint8_t* output = static_cast<uint8_t*>(std::malloc(1U));
                if (output == nullptr) {
                    return tagged_error(error, UASSET_ERROR_INTERNAL,
                                        "Failed to allocate schema list bytes", GSection);
                }
                *out_data = output;
                *out_size = 0U;
                return UASSET_OK;
            }
            uint8_t* output = static_cast<uint8_t*>(std::malloc(encoded->size()));
            if (output == nullptr) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Failed to allocate schema list bytes", GSection);
            }
            std::memcpy(output, encoded->data(), encoded->size());
            *out_data = output;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected schema list encoding failure");
}

uint32_t uasset_schema_list_node_count(const uasset_schema_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->nodes.size());
}

uasset_status uasset_schema_list_get_node(const uasset_schema_list* list, uint32_t index,
                                  uasset_schema_node_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr || index >= list->nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid schema node index or output", GSection);
            }
            uasset_schema_node_info result = list->nodes[static_cast<std::size_t>(index)].info;
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected schema node read failure");
}

uasset_status uasset_schema_list_get_metadata_value(const uasset_schema_list* list, uint32_t index,
                                            uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr || index >= list->nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid schema metadata node index or output", GSection);
            }
            const SchemaNodeRecord& node = list->nodes[static_cast<std::size_t>(index)];
            if (node.info.kind != static_cast<std::uint32_t>(UASSET_SCHEMA_METADATA)) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema node does not carry a metadata value", GSection);
            }
            return make_uasset_string(node.metadata_value, out, error);
        },
        GSection);
}

void uasset_schema_list_release(uasset_schema_list* list) {
    delete list;
}

} // extern "C"

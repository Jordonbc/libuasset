#include <libuasset/libuasset_schema.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "schema_list.h"

using libuasset::ParsedSchemaList;
using libuasset::SchemaNodeRecord;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/**
 * Opaque C handle owning decoded schema nodes and metadata strings.
 */
struct lu_schema_list {
    /** Node records in depth-first order, starting with the root. */
    std::vector<SchemaNodeRecord> nodes;
};

namespace {

constexpr const char* GSection = "schema-list";

} // namespace

extern "C" {

lu_status lu_package_decode_schema_list(const lu_package* package, const uint8_t* data,
                                        size_t size, uint8_t editor_metadata,
                                        lu_schema_list** out_list, size_t* out_consumed,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_list == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input bytes and output pointers are required",
                                    GSection);
            }
            if (editor_metadata == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema decoding requires editor metadata presence", GSection);
            }
            if (editor_metadata != 1U) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
            std::unique_ptr<lu_schema_list> result = std::make_unique<lu_schema_list>();
            result->nodes = std::move(parsed->nodes);
            const std::size_t consumed = parsed->consumed;
            lu_schema_list* raw = result.release();
            *out_list = raw;
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection);
}

uint32_t lu_schema_list_node_count(const lu_schema_list* list) {
    if (list == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(list->nodes.size());
}

lu_status lu_schema_list_get_node(const lu_schema_list* list, uint32_t index,
                                  lu_schema_node_info* out, lu_error* error) {
    if (list == nullptr || out == nullptr || index >= list->nodes.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid schema node index or output", GSection);
    }
    lu_schema_node_info result = list->nodes[static_cast<std::size_t>(index)].info;
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    *out = result;
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_schema_list_get_metadata_value(const lu_schema_list* list, uint32_t index,
                                            lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (list == nullptr || out == nullptr || index >= list->nodes.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid schema metadata node index or output", GSection);
            }
            const SchemaNodeRecord& node = list->nodes[static_cast<std::size_t>(index)];
            if (node.info.kind != static_cast<std::uint32_t>(LU_SCHEMA_METADATA)) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema node does not carry a metadata value", GSection);
            }
            return make_lu_string(node.metadata_value, out, error);
        },
        GSection);
}

void lu_schema_list_release(lu_schema_list* list) { delete list; }

} // extern "C"

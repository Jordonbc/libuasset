#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/container_write.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "property/container_value_encode.h"
#include "property/name_property_codec.h"
#include "property/property_container_layout.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::container_detail;

constexpr const char* GSection = "container-authoring";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

bool is_unary_container(std::uint32_t kind) noexcept {
    return kind == UASSET_FIXED_CONTAINER_ARRAY || kind == UASSET_FIXED_CONTAINER_OPTIONAL;
}

/** Validate the complete legacy unary schema, including empty values. */
uasset_status validate_schema(std::span<const uasset_container_write_schema_step> schema, bool swapped,
                          const Package* name_package, uasset_error* error) {
    for (std::size_t index = 0U; index < schema.size() - 1U; ++index) {
        if (!is_unary_container(schema[index].kind) || schema[index].numeric_kind != 0U) {
            return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                          "Only Array and Optional may have an inner type");
        }
    }
    const uasset_container_write_schema_step& leaf = schema.back();
    if (leaf.kind == UASSET_FIXED_CONTAINER_NUMERIC) {
        if (numeric_type(leaf.numeric_kind) == nullptr)
            return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Unknown numeric leaf kind");
        return UASSET_OK;
    }
    if (leaf.numeric_kind != 0U)
        return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Non-numeric step has a numeric kind");
    switch (leaf.kind) {
    case UASSET_FIXED_CONTAINER_BOOL:
    case UASSET_STRING_CONTAINER_FSTRING:
        return UASSET_OK;
    case UASSET_FIXED_CONTAINER_NAME:
        if (name_package == nullptr || name_package->byte_swapped != swapped) {
            return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                          "FName schema needs a package with matching byte order");
        }
        return UASSET_OK;
    default:
        return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Schema needs a supported terminal leaf");
    }
}

/** Converts the legacy unary schema into the shared recursive type model. */
Status build_old_type(std::span<const uasset_container_write_schema_step> schema, std::size_t& cursor,
                      TypeSpec& out) {
    if (cursor >= schema.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container schema is truncated"));
    }
    const uasset_container_write_schema_step step = schema[cursor++];
    out.kind = step.kind;
    out.numeric_kind = step.numeric_kind;
    if (is_unary_container(step.kind)) {
        TypeSpec child;
        const Status status = build_old_type(schema, cursor, child);
        if (!status)
            return status;
        out.children.push_back(std::move(child));
    }
    return {};
}

/** Converts legacy flat pre-order nodes into the shared value tree. */
Status build_old_value(const TypeSpec& type, std::span<const uasset_container_write_node> nodes,
                       std::size_t& cursor, Value& out) {
    if (cursor >= nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container is missing a value node"));
    }
    const uasset_container_write_node node = nodes[cursor++];
    if (node.kind != type.kind) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Value node kind does not match the schema"));
    }
    out.kind = node.kind;
    if (is_unary_container(node.kind)) {
        if (node.child_count > nodes.size() - cursor) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Container count exceeds its remaining nodes"));
        }
        if (node.kind == UASSET_FIXED_CONTAINER_OPTIONAL && node.child_count > 1U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Optional requires exactly zero or one child"));
        }
        for (std::uint32_t index = 0U; index < node.child_count; ++index) {
            Value child;
            const Status status = build_old_value(type.children[0], nodes, cursor, child);
            if (!status)
                return status;
            out.children.push_back(std::move(child));
        }
        return {};
    }
    if (node.child_count != 0U) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Leaf node cannot contain children"));
    }
    switch (type.kind) {
    case UASSET_FIXED_CONTAINER_NUMERIC:
        if (node.value.numeric.kind != type.numeric_kind) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Numeric value kind does not exactly match"));
        }
        out.numeric = node.value.numeric;
        return {};
    case UASSET_FIXED_CONTAINER_BOOL:
        if (node.value.boolean > 1U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Nested BoolProperty must be zero or one"));
        }
        out.boolean = node.value.boolean;
        return {};
    case UASSET_FIXED_CONTAINER_NAME:
        out.name = {node.value.name.index, node.value.name.number};
        return {};
    case UASSET_STRING_CONTAINER_FSTRING:
        if (node.value.fstring == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Missing FString value"));
        }
        out.fstring = node.value.fstring;
        return {};
    default:
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unhandled container leaf kind"));
    }
}

} // namespace

uasset_status uasset_encode_container_value(const uasset_container_write_schema_step* schema,
                                    std::size_t schema_count, const uasset_container_write_node* nodes,
                                    std::size_t node_count, std::uint8_t swapped,
                                    const uasset_package* name_package, std::uint8_t** out_data,
                                    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (schema == nullptr || schema_count < 2U || nodes == nullptr || node_count == 0U ||
                swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing container schema, nodes or output, or invalid byte order");
            }
            const Package* names = name_package != nullptr ? &name_package->package : nullptr;
            const ParseLimits limits = names != nullptr ? names->limits : ParseLimits{};
            const std::size_t configured_depth = effective_max_nesting_depth(limits);
            const std::size_t max_depth = configured_depth < GDefaultMaxContainerDepth
                                              ? configured_depth
                                              : GDefaultMaxContainerDepth;
            const std::size_t configured_nodes = effective_max_value_nodes(limits);
            const std::size_t max_nodes = configured_nodes < GDefaultMaxContainerNodes
                                              ? configured_nodes
                                              : GDefaultMaxContainerNodes;
            if (schema_count > max_depth + 1U || node_count > max_nodes) {
                return report(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                              "Container exceeds the schema depth or value node budget");
            }
            const uasset_status validated =
                validate_schema({schema, schema_count}, swapped != 0U, names, error);
            if (validated != UASSET_OK)
                return validated;

            TypeSpec type;
            std::size_t schema_cursor = 0U;
            const Status type_status = build_old_type({schema, schema_count}, schema_cursor, type);
            if (!type_status)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              type_status.error().message.c_str());
            if (schema_cursor != schema_count)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Extra container schema steps");
            Value value;
            std::size_t node_cursor = 0U;
            const Status value_status =
                build_old_value(type, {nodes, node_count}, node_cursor, value);
            if (!value_status)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              value_status.error().message.c_str());
            if (node_cursor != node_count)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Extra nodes follow the container value");

            Context context = make_context(names, swapped != 0U);
            context.handle = name_package;
            context.limits.max_nodes = GDefaultMaxContainerNodes;
            context.limits.max_depth = GDefaultMaxContainerDepth;
            context.limits.max_value_bytes = GMaxNumericContainerValueBytes;
            context.limits.max_strings = GContainerMaxStrings;
            context.limits.max_string_wire = GContainerMaxStringWire;
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_value(type, value, context);
            if (!encoded) {
                const bool limit = encoded.error().category == ErrorCategory::unsupported_operation;
                return report(error,
                              limit ? UASSET_ERROR_UNSUPPORTED_OPERATION : UASSET_ERROR_INVALID_ARGUMENT,
                              encoded.error().message.c_str());
            }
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

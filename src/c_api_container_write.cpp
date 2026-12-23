#include <libuasset/libuasset_bool.h>
#include <libuasset/libuasset_container_write.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>

#include "c_api_tagged_internal.h"
#include "name_property_codec.h"
#include "numeric_types.h"
#include "property_container_layout.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "container-authoring";
constexpr std::size_t GArchiveWordBytes = sizeof(std::int32_t);

lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

bool is_unary_container(std::uint32_t kind) noexcept {
    return kind == LU_FIXED_CONTAINER_ARRAY || kind == LU_FIXED_CONTAINER_OPTIONAL;
}

/** Validate the complete schema, including the inner type of empty values. */
lu_status validate_schema(std::span<const lu_container_write_schema_step> schema, bool swapped,
                          const Package* name_package, lu_error* error) {
    for (const auto& step : schema.first(schema.size() - 1U)) {
        if (!is_unary_container(step.kind) || step.numeric_kind != 0U) {
            return report(error, LU_ERROR_INVALID_ARGUMENT,
                          "Only Array and Optional may have an inner type");
        }
    }
    const auto& leaf = schema.back();
    if (leaf.kind == LU_FIXED_CONTAINER_NUMERIC) {
        if (numeric_type(leaf.numeric_kind) == nullptr)
            return report(error, LU_ERROR_INVALID_ARGUMENT, "Unknown numeric leaf kind");
        return LU_OK;
    }
    if (leaf.numeric_kind != 0U)
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Non-numeric step has a numeric kind");
    switch (leaf.kind) {
    case LU_FIXED_CONTAINER_BOOL:
    case LU_STRING_CONTAINER_FSTRING:
        return LU_OK;
    case LU_FIXED_CONTAINER_NAME:
        if (name_package == nullptr || name_package->byte_swapped != swapped) {
            return report(error, LU_ERROR_INVALID_ARGUMENT,
                          "FName schema needs a package with matching byte order");
        }
        return LU_OK;
    default:
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Schema needs a supported terminal leaf");
    }
}

class ContainerValueWriter {
  public:
    ContainerValueWriter(std::span<const lu_container_write_schema_step> schema,
                         std::span<const lu_container_write_node> nodes, std::uint8_t swapped,
                         const Package* name_package, lu_error* error)
        : writer_(swapped != 0U), schema_(schema), nodes_(nodes), swapped_(swapped),
          name_package_(name_package), error_(error) {}

    /** Finish before the caller receives anything; require exact node consumption. */
    lu_status encode(std::uint8_t** out_data, std::size_t* out_size) {
        const auto status = write_node(0U);
        if (status != LU_OK)
            return status;
        if (next_node_ != nodes_.size())
            return invalid("Extra nodes follow the container value");

        const auto& bytes = writer_.bytes();
        auto* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
        if (buffer == nullptr)
            return report(error_, LU_ERROR_INTERNAL, "Container output allocation failed");
        std::memcpy(buffer, bytes.data(), bytes.size());
        *out_data = buffer;
        *out_size = bytes.size();
        return LU_OK;
    }

  private:
    lu_status invalid(const char* message) const noexcept {
        return report(error_, LU_ERROR_INVALID_ARGUMENT, message);
    }

    lu_status budget(const char* message) const noexcept {
        return report(error_, LU_ERROR_UNSUPPORTED_OPERATION, message);
    }

    bool fits(std::size_t size) const noexcept {
        return size <= GMaxNumericContainerValueBytes - writer_.size();
    }

    lu_status append(std::span<const std::uint8_t> bytes) {
        if (!fits(bytes.size()))
            return budget("Encoded container exceeds the byte budget");
        writer_.write_bytes(bytes);
        return LU_OK;
    }

    lu_status write_node(std::size_t depth) {
        if (next_node_ == nodes_.size())
            return invalid("Container is missing a value node");
        const auto& node = nodes_[next_node_++];
        const auto& step = schema_[depth];
        if (node.kind != step.kind)
            return invalid("Value node kind does not match the schema");

        if (!is_unary_container(node.kind)) {
            if (node.child_count != 0U)
                return invalid("Leaf node cannot contain children");
            return write_leaf(step, node);
        }
        if (node.child_count > nodes_.size() - next_node_)
            return invalid("Container count exceeds its remaining nodes");
        if (!fits(GArchiveWordBytes))
            return budget("Encoded container exceeds the byte budget");

        if (node.kind == LU_FIXED_CONTAINER_ARRAY) {
            // node_count is already bounded well below INT32_MAX.
            writer_.write_i32(static_cast<std::int32_t>(node.child_count));
        } else {
            if (node.child_count > 1U)
                return invalid("Optional requires exactly zero or one child");
            writer_.write_bool32(node.child_count == 1U);
        }

        for (std::uint32_t i = 0U; i < node.child_count; ++i) {
            const auto status = write_node(depth + 1U);
            if (status != LU_OK)
                return status;
        }
        return LU_OK;
    }

    lu_status write_leaf(const lu_container_write_schema_step& step,
                         const lu_container_write_node& node) {
        switch (step.kind) {
        case LU_FIXED_CONTAINER_NUMERIC: {
            if (node.value.numeric.kind != step.numeric_kind)
                return invalid("Numeric value kind does not exactly match the schema");
            const auto* type = numeric_type(step.numeric_kind);
            std::array<std::uint8_t, sizeof(std::uint64_t)> bytes{};
            if (lu_numeric_encode(&node.value.numeric, swapped_, bytes.data(), type->width,
                                  nullptr) != LU_OK) {
                return invalid("Invalid numeric value");
            }
            return append({bytes.data(), type->width});
        }
        case LU_FIXED_CONTAINER_BOOL: {
            std::uint8_t byte = 0U;
            if (lu_bool_value_encode(node.value.boolean, &byte, 1U, nullptr) != LU_OK)
                return invalid("Nested BoolProperty must be exactly zero or one");
            return append({&byte, 1U});
        }
        case LU_FIXED_CONTAINER_NAME: {
            const auto& name = node.value.name;
            if (!name_property_index_exists(*name_package_, name.index))
                return invalid("FName index is outside the package name table");
            std::array<std::uint8_t, GNamePropertyWireBytes> bytes{};
            write_validated_bare_name_property(*name_package_, {name.index, name.number}, bytes);
            return append(bytes);
        }
        case LU_STRING_CONTAINER_FSTRING:
            return write_string(node.value.fstring);
        default:
            return invalid("Unhandled container leaf kind");
        }
    }

    lu_status write_string(const lu_fstring_value* value) {
        if (value == nullptr)
            return invalid("Missing FString value");
        if (strings_ >= GContainerMaxStrings)
            return budget("Container FString count exceeds the entry budget");

        // A single opaque FString handle is independently bounded by its
        // creator/decoder. Reuse its exact encoder rather than reconstructing
        // counts or terminators here. Check the total before copying it.
        std::uint8_t* encoded = nullptr;
        std::size_t size = 0U;
        const auto status = lu_fstring_encode(value, swapped_, &encoded, &size, error_);
        std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)> bytes(encoded,
                                                                          lu_buffer_release);
        if (status != LU_OK)
            return status;
        if (size > GContainerMaxStringWire - string_wire_bytes_)
            return budget("Aggregate encoded FString bytes exceed the budget");
        ++strings_;
        string_wire_bytes_ += size;
        return append({bytes.get(), size});
    }

    BinaryWriter writer_;
    std::span<const lu_container_write_schema_step> schema_;
    std::span<const lu_container_write_node> nodes_;
    std::uint8_t swapped_;
    const Package* name_package_;
    lu_error* error_;
    std::size_t next_node_ = 0U;
    std::size_t strings_ = 0U;
    std::uint64_t string_wire_bytes_ = 0U;
};

} // namespace

lu_status lu_encode_container_value(const lu_container_write_schema_step* schema,
                                    std::size_t schema_count, const lu_container_write_node* nodes,
                                    std::size_t node_count, std::uint8_t swapped,
                                    const lu_package* name_package, std::uint8_t** out_data,
                                    std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&] {
            if (schema == nullptr || schema_count < 2U || nodes == nullptr || node_count == 0U ||
                swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Missing container schema, nodes or output, or invalid byte order");
            }
            const Package* names = name_package != nullptr ? &name_package->package : nullptr;
            const ParseLimits limits = names != nullptr ? names->limits : ParseLimits{};
            const std::size_t configured_depth = effective_max_nesting_depth(limits);
            const std::size_t max_depth =
                configured_depth < GContainerMaxDepth ? configured_depth : GContainerMaxDepth;
            const std::size_t configured_nodes = effective_max_value_nodes(limits);
            const std::size_t max_nodes =
                configured_nodes < GContainerMaxNodes ? configured_nodes : GContainerMaxNodes;
            if (schema_count > max_depth + 1U || node_count > max_nodes) {
                return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                              "Container exceeds the schema depth or value node budget");
            }

            const auto status =
                validate_schema({schema, schema_count}, swapped != 0U, names, error);
            if (status != LU_OK)
                return status;
            return ContainerValueWriter({schema, schema_count}, {nodes, node_count}, swapped, names,
                                        error)
                .encode(out_data, out_size);
        },
        GSection);
}

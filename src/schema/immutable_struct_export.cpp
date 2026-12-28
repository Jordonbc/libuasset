// SPDX-License-Identifier: MPL-2.0

#include "schema/immutable_struct_export.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "property/property_values_detail.h"

namespace libuasset {
namespace {

using namespace immutable_struct;

constexpr const char* GSection = "struct-encode";
constexpr std::size_t GBoolWireBytes = 1U;
constexpr std::size_t GNameWireBytes = 8U;

/** Builds an invalid-argument error with struct-encode section context. */
Error invalid(const std::string& message) {
    return make_error(ErrorCategory::invalid_argument, message, GSection);
}

/** Writes a standard FString from raw caller ANSI/UTF-8 bytes. */
Status write_fstring(BinaryWriter& writer, const std::span<const std::uint8_t> bytes,
                     std::size_t max_characters) {
    if (bytes.size() > max_characters) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "String exceeds the configured character limit",
                                          GSection));
    }
    FString value;
    value.encoding = FString::Encoding::ansi;
    value.ansi.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    value.encoded_as_zero_length = bytes.empty();
    const Status status = writer.write_fstring(value);
    if (!status) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation, status.error().message, GSection));
    }
    return {};
}

/** Encodes one bare leaf field value into the untagged struct stream. */
Status encode_leaf(BinaryWriter& writer, const Package& package,
                   const immutable_struct::FieldSchema& field,
                   std::span<const std::uint8_t> bytes) {
    const std::string_view name = field.type.name;
    if (name == "BoolProperty") {
        if (bytes.size() != GBoolWireBytes || bytes[0] > 1U) {
            return std::unexpected(invalid("BoolProperty field bytes must be one byte 0 or 1"));
        }
        writer.write_bool8(bytes[0] != 0U);
        return {};
    }
    if (name == "NameProperty") {
        if (bytes.size() != GNameWireBytes) {
            return std::unexpected(invalid("NameProperty field bytes must be eight bytes"));
        }
        BinaryReader reader(bytes, package.byte_swapped);
        NameRef reference{};
        const Status read = reader.read_name_ref(reference);
        if (!read) {
            return std::unexpected(invalid("NameProperty field bytes are malformed"));
        }
        if (!package.names.is_valid_index(reference.index)) {
            return std::unexpected(invalid("NameProperty FName index is out of range"));
        }
        writer.write_bytes(bytes);
        return {};
    }
    if (name == "StrProperty") {
        return write_fstring(writer, bytes, package.limits.max_string_characters);
    }
    if (name == "Utf8StrProperty" || name == "AnsiStrProperty") {
        if (bytes.size() > package.limits.max_string_characters) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Compact string exceeds the configured limit",
                                              GSection));
        }
        const Status status = writer.write_compact_bytes(
            std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        if (!status) {
            return std::unexpected(invalid("Compact string exceeds the int32 length limit"));
        }
        return {};
    }
    return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                      "Immutable struct field type has no direct value encoder",
                                      GSection));
}

/** Returns the wire width for a numeric leaf type, or zero for non-numeric. */
std::size_t numeric_field_width(std::string_view name) noexcept {
    struct Entry {
        std::string_view name;
        std::size_t width;
    };
    static constexpr Entry GEntries[] = {
        {"Int8Property", sizeof(std::int8_t)},     {"Int16Property", sizeof(std::int16_t)},
        {"IntProperty", sizeof(std::int32_t)},     {"Int64Property", sizeof(std::int64_t)},
        {"UInt16Property", sizeof(std::uint16_t)}, {"UInt32Property", sizeof(std::uint32_t)},
        {"UInt64Property", sizeof(std::uint64_t)}, {"FloatProperty", sizeof(float)},
        {"DoubleProperty", sizeof(double)}};
    for (const Entry& entry : GEntries) {
        if (entry.name == name) {
            return entry.width;
        }
    }
    return 0U;
}

/** Returns the expanded leaf value count for one field list without enumerating elements. */
Status count_list_values(const std::vector<immutable_struct::FieldSchema>& fields,
                         std::uint64_t& total) {
    total = 0U;
    for (const immutable_struct::FieldSchema& field : fields) {
        if (field.array_dim == 0U) {
            return std::unexpected(invalid("Immutable struct field array_dim is zero"));
        }
        std::uint64_t per_element = 1U;
        if (!field.nested.empty()) {
            const Status nested = count_list_values(field.nested, per_element);
            if (!nested) {
                return nested;
            }
        }
        const std::uint64_t dimension = field.array_dim;
        if (per_element > GValueNodeBudget / dimension) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::invalid_argument,
                                    "Immutable struct schema expands beyond the node budget",
                                    GSection, "schema.nodes", GValueNodeBudget));
        }
        const std::uint64_t add = per_element * dimension;
        if (add > GValueNodeBudget - total) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::invalid_argument,
                                    "Immutable struct schema expands beyond the node budget",
                                    GSection, "schema.nodes", GValueNodeBudget));
        }
        total += add;
    }
    return {};
}

/** Flattens a field tree into one leaf descriptor per expanded value in wire order. */
Status flatten_value_leaves(const std::vector<FieldSchema>& fields, const ParseLimits& limits,
                            std::size_t depth, std::uint64_t max_nodes,
                            std::vector<const FieldSchema*>& out) {
    const std::size_t max_depth = effective_max_value_depth(limits);
    if (depth > max_depth) {
        return std::unexpected(
            bounded_limit_error(ErrorCategory::unsupported_operation,
                                "Immutable struct field nesting exceeds the depth limit", GSection,
                                "schema.depth", max_depth));
    }
    for (const FieldSchema& field : fields) {
        if (field.array_dim == 0U) {
            return std::unexpected(invalid("Immutable struct field array_dim is zero"));
        }
        std::vector<const FieldSchema*> element;
        if (field.nested.empty()) {
            element.push_back(&field);
        } else {
            if (field.type.name != "StructProperty") {
                return std::unexpected(
                    invalid("Nested immutable fields require a StructProperty type"));
            }
            std::string struct_name;
            if (!value_detail::struct_type_name(field.type, struct_name)) {
                return std::unexpected(make_error(
                    ErrorCategory::schema_unresolved,
                    "Nested immutable struct field lacks a struct type identity", GSection));
            }
            const Status nested =
                flatten_value_leaves(field.nested, limits, depth + 1U, max_nodes, element);
            if (!nested) {
                return nested;
            }
        }
        const std::uint64_t dimension = field.array_dim;
        if (element.size() > max_nodes / dimension ||
            dimension * static_cast<std::uint64_t>(element.size()) >
                max_nodes - static_cast<std::uint64_t>(out.size())) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::invalid_argument,
                                    "Immutable struct schema expands beyond the node budget",
                                    GSection, "schema.nodes", max_nodes));
        }
        for (std::uint32_t repeat = 0U; repeat < field.array_dim; ++repeat) {
            out.insert(out.end(), element.begin(), element.end());
        }
    }
    return {};
}

/** Encodes one flattened leaf value from raw package-order bytes. */
Status encode_leaf_value(BinaryWriter& writer, const Package& package, const FieldSchema& field,
                         std::span<const std::uint8_t> bytes) {
    const std::size_t width = numeric_field_width(field.type.name);
    if (width != 0U) {
        if (bytes.size() != width) {
            return std::unexpected(
                invalid("Numeric field value byte length disagrees with its type"));
        }
        writer.write_bytes(bytes);
        return {};
    }
    return encode_leaf(writer, package, field, bytes);
}

} // namespace

namespace immutable_struct {

Status validate_immutable_field_value_count(const std::vector<FieldSchema>& fields,
                                            std::size_t value_count) {
    std::uint64_t expected = 0U;
    const Status counted = count_list_values(fields, expected);
    if (!counted) {
        return counted;
    }
    if (expected != value_count) {
        return std::unexpected(invalid("Immutable struct field value count disagrees with schema"));
    }
    return {};
}

Status encode_immutable_fields(const Package& package, const std::vector<FieldSchema>& fields,
                               const std::vector<FieldValue>& values,
                               std::vector<std::uint8_t>& out) {
    const Status validated = validate_immutable_field_value_count(fields, values.size());
    if (!validated) {
        return validated;
    }
    const std::uint64_t configured_nodes =
        static_cast<std::uint64_t>(effective_max_value_nodes(package.limits));
    const std::uint64_t max_nodes =
        configured_nodes < GValueNodeBudget ? configured_nodes : GValueNodeBudget;
    std::vector<const FieldSchema*> leaves;
    leaves.reserve(values.size());
    const Status flattened = flatten_value_leaves(fields, package.limits, 0U, max_nodes, leaves);
    if (!flattened) {
        return flattened;
    }
    if (leaves.size() != values.size()) {
        return std::unexpected(invalid("Immutable struct field value count disagrees with schema"));
    }
    BinaryWriter writer(package.byte_swapped);
    for (std::size_t index = 0U; index < leaves.size(); ++index) {
        const Status encoded =
            encode_leaf_value(writer, package, *leaves[index], values[index].bytes);
        if (!encoded) {
            return encoded;
        }
    }
    out = writer.take_bytes();
    return {};
}

} // namespace immutable_struct
} // namespace libuasset

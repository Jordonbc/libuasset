#include "schema/immutable_struct_schema.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "property/property_values_detail.h"
#include <libuasset/advanced/property/struct_decode.h>

namespace libuasset {
namespace {

using namespace immutable_struct;

constexpr const char* GSection = "struct-encode";
constexpr std::size_t GBoolWireBytes = 1U;
constexpr std::size_t GNameWireBytes = 8U;
constexpr std::size_t GMaxFieldNameBytes = 256U;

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
        if (package.names.get(reference.index) == nullptr) {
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

Status parse_field_descriptors(const Package& package, const uasset_struct_field_desc* fields,
                               std::uint32_t field_count, std::vector<FieldSchema>& out) {
    const ParseLimits& limits = package.limits;
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GMaxSchemaDepth ? configured_depth : GMaxSchemaDepth;
    const std::uint64_t configured_nodes =
        static_cast<std::uint64_t>(effective_max_value_nodes(limits));
    const std::uint64_t max_nodes =
        configured_nodes < GValueNodeBudget ? configured_nodes : GValueNodeBudget;
    const std::size_t configured_fields =
        bounded_limit(effective_max_entries(limits), GMaxSchemaFields);
    const std::size_t max_fields =
        bounded_limit(effective_max_type_tree_nodes(limits), configured_fields);
    const std::size_t max_array_dim =
        bounded_limit(effective_max_entries(limits), GMaxFieldArrayDim);
    std::uint64_t root_values = 0U;
    const auto parse = [&](auto&& self, const uasset_struct_field_desc* list, std::uint32_t count,
                           std::size_t depth, std::vector<FieldSchema>& dest,
                           std::uint64_t& list_values) -> Status {
        list_values = 0U;
        if (depth > max_depth) {
            return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                       "Immutable struct schema is too deep",
                                                       GSection, "schema.depth", max_depth));
        }
        if (count > max_fields) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Immutable struct schema has too many fields",
                GSection, "schema.fields", max_fields));
        }
        if (count != 0U && list == nullptr) {
            return std::unexpected(invalid("Immutable struct schema fields are NULL"));
        }
        dest.resize(count);
        for (std::uint32_t index = 0U; index < count; ++index) {
            const uasset_struct_field_desc& descriptor = list[index];
            if (descriptor.struct_size != 0U &&
                descriptor.struct_size < sizeof(uasset_struct_field_desc)) {
                return std::unexpected(invalid("uasset_struct_field_desc.struct_size is too small"));
            }
            if (descriptor.array_dim == 0U || descriptor.array_dim > max_array_dim) {
                return std::unexpected(
                    bounded_limit_error(ErrorCategory::invalid_argument,
                                        "Immutable struct field array_dim is out of range",
                                        GSection, "schema.field.array_dim", max_array_dim));
            }
            const char* text = descriptor.field_name;
            if (text == nullptr || text[0] == '\0') {
                return std::unexpected(invalid("Immutable struct field name is invalid"));
            }
            dest[index].name.clear();
            bool terminated = false;
            for (std::size_t i = 0U; i <= GMaxFieldNameBytes; ++i) {
                const char value = text[i];
                if (value == '\0') {
                    terminated = true;
                    break;
                }
                dest[index].name.push_back(value);
            }
            if (!terminated || dest[index].name.empty()) {
                return std::unexpected(invalid("Immutable struct field name is invalid"));
            }
            if (descriptor.type == nullptr) {
                return std::unexpected(invalid("Immutable struct field type is NULL"));
            }
            const ValueResult<PropertyTypeSpec> type =
                value_detail::parse_value_type_descriptor(descriptor.type, limits);
            if (!type) {
                return std::unexpected(type.error());
            }
            dest[index].type = *type;
            dest[index].array_dim = descriptor.array_dim;
            std::uint64_t per_element = 1U;
            if (descriptor.nested_field_count != 0U) {
                if (descriptor.nested_fields == nullptr) {
                    return std::unexpected(invalid("Immutable struct nested_fields is NULL"));
                }
                if (dest[index].type.name != "StructProperty") {
                    return std::unexpected(
                        invalid("Nested immutable fields require a StructProperty type"));
                }
                std::uint64_t nested_values = 0U;
                const Status nested =
                    self(self, descriptor.nested_fields, descriptor.nested_field_count, depth + 1U,
                         dest[index].nested, nested_values);
                if (!nested) {
                    return nested;
                }
                per_element = nested_values;
            } else if (descriptor.nested_fields != nullptr) {
                return std::unexpected(
                    invalid("Immutable struct nested_fields is set with zero count"));
            }
            dest[index].nested_values = per_element;
            const std::uint64_t dimension = descriptor.array_dim;
            if (per_element > max_nodes / dimension ||
                per_element * dimension > max_nodes - list_values) {
                return std::unexpected(
                    bounded_limit_error(ErrorCategory::invalid_argument,
                                        "Immutable struct schema expands beyond the node budget",
                                        GSection, "schema.nodes", max_nodes));
            }
            list_values += per_element * dimension;
        }
        return {};
    };
    return parse(parse, fields, field_count, 0U, out, root_values);
}

Status encode_immutable_fields(const Package& package, const std::vector<FieldSchema>& fields,
                               const uasset_struct_field_value* values, std::uint32_t value_count,
                               std::vector<std::uint8_t>& out) {
    if (value_count != 0U && values == nullptr) {
        return std::unexpected(invalid("Immutable struct field values are NULL"));
    }
    std::uint64_t expected = 0U;
    const Status counted = count_list_values(fields, expected);
    if (!counted) {
        return counted;
    }
    if (expected != value_count) {
        return std::unexpected(invalid("Immutable struct field value count disagrees with schema"));
    }
    std::vector<std::span<const std::uint8_t>> spans;
    spans.reserve(values == nullptr ? 0U : value_count);
    for (std::uint32_t index = 0U; index < value_count; ++index) {
        const uasset_struct_field_value& value = values[index];
        if (value.struct_size != 0U && value.struct_size < sizeof(uasset_struct_field_value)) {
            return std::unexpected(invalid("uasset_struct_field_value.struct_size is too small"));
        }
        if (value.data == nullptr && value.size != 0U) {
            return std::unexpected(invalid("Immutable struct field value data is NULL"));
        }
        spans.emplace_back(value.data, value.size);
    }
    const std::uint64_t configured_nodes =
        static_cast<std::uint64_t>(effective_max_value_nodes(package.limits));
    const std::uint64_t max_nodes =
        configured_nodes < GValueNodeBudget ? configured_nodes : GValueNodeBudget;
    std::vector<const FieldSchema*> leaves;
    leaves.reserve(value_count);
    const Status flattened = flatten_value_leaves(fields, package.limits, 0U, max_nodes, leaves);
    if (!flattened) {
        return flattened;
    }
    if (leaves.size() != value_count) {
        return std::unexpected(invalid("Immutable struct field value count disagrees with schema"));
    }
    BinaryWriter writer(package.byte_swapped);
    for (std::size_t index = 0U; index < leaves.size(); ++index) {
        const Status encoded = encode_leaf_value(writer, package, *leaves[index], spans[index]);
        if (!encoded) {
            return encoded;
        }
    }
    out = writer.take_bytes();
    return {};
}

} // namespace immutable_struct
} // namespace libuasset

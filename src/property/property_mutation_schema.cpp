// SPDX-License-Identifier: MPL-2.0

#include "property/property_mutation_internal.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/numeric_types.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "property/numeric_scalar_codec.h"
#include "property/property_values_detail.h"
#include "schema/immutable_struct_export.h"
#include "schema/immutable_struct_schema.h"

namespace libuasset::property_mutation_detail {

namespace {

struct LeafEntry {
    std::vector<PropertyPathSegment> path;
    const immutable_struct::FieldSchema* field = nullptr;
    std::vector<std::uint8_t> semantic;
};

Status parse_field_list(const Package& package,
                        const std::vector<immutable_struct::FieldSchema>& fields,
                        std::span<const std::uint8_t> body, std::size_t& cursor,
                        std::vector<PropertyPathSegment> prefix, std::vector<LeafEntry>& out,
                        std::size_t depth) {
    if (depth > immutable_struct::GMaxSchemaDepth) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Immutable schema depth exceeds limit"));
    }
    for (const immutable_struct::FieldSchema& field : fields) {
        if (field.array_dim == 0U || field.array_dim > immutable_struct::GMaxFieldArrayDim) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Immutable array dimension invalid"));
        }
        for (std::uint32_t element = 0U; element < field.array_dim; ++element) {
            PropertyPathSegment segment;
            segment.kind = PropertyPathSegment::Kind::field;
            segment.name = field.name;
            segment.array_index = static_cast<std::int32_t>(element);
            std::vector<PropertyPathSegment> next = prefix;
            next.push_back(segment);
            if (!field.nested.empty()) {
                if (field.type.name != "StructProperty") {
                    return std::unexpected(
                        mutation_error(ErrorCategory::unsupported_operation,
                                       "Nested immutable fields require StructProperty type"));
                }
                const Status nested = parse_field_list(package, field.nested, body, cursor,
                                                       std::move(next), out, depth + 1U);
                if (!nested) {
                    return nested;
                }
                continue;
            }
            std::size_t width = 0U;
            if (field.type.name == "BoolProperty") {
                width = 1U;
            } else if (field.type.name == "NameProperty") {
                width = 8U;
            } else if (const NumericType* numeric = numeric_type(field.type.name);
                       numeric != nullptr) {
                width = numeric->width;
            }
            LeafEntry leaf;
            leaf.path = std::move(next);
            leaf.field = &field;
            if (width != 0U) {
                if (cursor > body.size() || width > body.size() - cursor) {
                    return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                                          "Immutable field exceeds body"));
                }
                leaf.semantic.assign(body.data() + cursor, body.data() + cursor + width);
                cursor += width;
            } else if (field.type.name == "StrProperty") {
                BinaryReader reader(body.subspan(cursor), package.byte_swapped);
                const ValueResult<FString> text = reader.read_fstring(package.limits);
                if (!text) {
                    return std::unexpected(text.error());
                }
                const std::string utf8 = text->to_utf8();
                leaf.semantic.assign(utf8.begin(), utf8.end());
                cursor += static_cast<std::size_t>(reader.position());
            } else if (field.type.name == "Utf8StrProperty" ||
                       field.type.name == "AnsiStrProperty") {
                BinaryReader reader(body.subspan(cursor), package.byte_swapped);
                std::int32_t length = 0;
                if (!reader.read_i32(length) || length < 0) {
                    return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                                          "Compact field length invalid"));
                }
                const ValueResult<std::span<const std::uint8_t>> bytes =
                    reader.read_span(static_cast<std::uint64_t>(length));
                if (!bytes) {
                    return std::unexpected(bytes.error());
                }
                leaf.semantic.assign(bytes->begin(), bytes->end());
                cursor += static_cast<std::size_t>(reader.position());
            } else {
                return std::unexpected(
                    mutation_error(ErrorCategory::unsupported_operation,
                                   "Immutable schema field type is unsupported for mutation"));
            }
            out.push_back(std::move(leaf));
        }
    }
    return {};
}

Status encode_semantic_member(const Package& package, const immutable_struct::FieldSchema& field,
                              const PropertyMutationValue& value, std::vector<std::uint8_t>& out) {
    if (field.type.name == "StrProperty" || field.type.name == "Utf8StrProperty" ||
        field.type.name == "AnsiStrProperty") {
        if (value.kind != PropertyMutationValueKind::string &&
            value.kind != PropertyMutationValueKind::utf8_string &&
            value.kind != PropertyMutationValueKind::ansi_string) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "String field requires text"));
        }
        out.assign(value.text.begin(), value.text.end());
        return {};
    }
    if (field.type.name == "BoolProperty") {
        if (value.kind != PropertyMutationValueKind::boolean) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Bool field requires Boolean"));
        }
        out = {static_cast<std::uint8_t>(value.boolean ? 1U : 0U)};
        return {};
    }
    if (field.type.name == "NameProperty") {
        const ValueResult<NameRef> name = existing_name(package, value.text);
        if (!name) {
            return std::unexpected(name.error());
        }
        BinaryWriter writer(package.byte_swapped);
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        const SerializationContext archive_context(versions, package.limits);
        SaveArchive archive(writer, archive_context);
        const Status written = archive.name_ref(*name);
        if (!written) {
            return std::unexpected(written.error());
        }
        out = writer.take_bytes();
        return {};
    }
    const NumericType* numeric = numeric_type(field.type.name);
    if (numeric == nullptr) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Immutable leaf type is unsupported"));
    }
    const ValueResult<NumericValue> converted = numeric_from_mutation(value, *numeric);
    if (!converted) {
        return std::unexpected(converted.error());
    }
    out.assign(numeric->width, 0U);
    const Status encoded = encode_numeric_scalar(*numeric, package.byte_swapped, *converted, out);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
edit_immutable_schema_body(const Package& package,
                           const std::vector<immutable_struct::FieldSchema>& fields,
                           std::span<const std::uint8_t> body, const PropertyPath& path,
                           std::size_t pos, const PropertyMutation& mutation) {
    if (mutation.operation != PropertyEditOperation::replace ||
        path[pos].kind != PropertyPathSegment::Kind::field) {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Immutable schema edit supports path leaf replacement only"));
    }
    std::vector<LeafEntry> leaves;
    std::size_t cursor = 0U;
    const Status parsed = parse_field_list(package, fields, body, cursor, {}, leaves, 0U);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (cursor != body.size()) {
        return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                              "Immutable schema does not match body length"));
    }
    std::size_t selected = leaves.size();
    for (std::size_t index = 0U; index < leaves.size(); ++index) {
        if (leaves[index].path.size() != path.size() - pos) {
            continue;
        }
        bool equal = true;
        for (std::size_t step = 0U; step < leaves[index].path.size(); ++step) {
            const PropertyPathSegment& a = leaves[index].path[step];
            const PropertyPathSegment& b = path[pos + step];
            if (a.name != b.name || a.array_index != b.array_index || b.name_number != 0 ||
                b.property_guid.has_value()) {
                equal = false;
                break;
            }
        }
        if (equal) {
            if (selected != leaves.size()) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "Immutable schema target is ambiguous"));
            }
            selected = index;
        }
    }
    if (selected == leaves.size()) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Immutable schema target field is absent"));
    }
    const Status encoded_member = encode_semantic_member(package, *leaves[selected].field,
                                                         mutation.value, leaves[selected].semantic);
    if (!encoded_member) {
        return std::unexpected(encoded_member.error());
    }
    std::vector<immutable_struct::FieldValue> values;
    values.reserve(leaves.size());
    for (const LeafEntry& leaf : leaves) {
        values.push_back(immutable_struct::FieldValue{leaf.semantic});
    }
    std::vector<std::uint8_t> out;
    const Status encoded = immutable_struct::encode_immutable_fields(package, fields, values, out);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return out;
}

} // namespace libuasset::property_mutation_detail

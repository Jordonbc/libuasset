// SPDX-License-Identifier: MPL-2.0

#include "schema/immutable_struct_decode.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/parse_limits.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "struct-decode";

/** Decodes one untagged field list into parent_node. */
Status decode_field_list(value_detail::DecodeState& state, BinaryReader& reader,
                         std::uint64_t base_offset,
                         const std::vector<immutable_struct::FieldSchema>& fields,
                         std::uint32_t parent_node, std::uint32_t role, std::size_t depth) {
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(
            bounded_limit_error(ErrorCategory::malformed_property,
                                "Immutable struct schema nesting exceeds the depth limit", GSection,
                                "schema.value_depth", effective_max_value_depth(state.limits)));
    }
    for (const immutable_struct::FieldSchema& field : fields) {
        for (std::uint32_t element = 0; element < field.array_dim; ++element) {
            std::uint32_t child_index = GValueNoIndex;
            if (!field.nested.empty()) {
                const std::uint64_t start = base_offset + reader.position();
                std::string struct_name;
                if (!value_detail::struct_type_name(field.type, struct_name)) {
                    return std::unexpected(
                        make_error(ErrorCategory::schema_unresolved,
                                   "Nested immutable struct field lacks a struct type identity",
                                   GSection, start));
                }
                const ValueResult<std::uint32_t> node = state.create_node(
                    parent_node, GValueKindStruct, role, GValueFlagBinaryOrNative);
                if (!node) {
                    return std::unexpected(node.error());
                }
                child_index = *node;
                DecodedValueNode& child = state.doc.nodes[child_index];
                Status status = state.set_text(child.property_name_text, field.name);
                if (!status) {
                    return status;
                }
                status = state.set_text(child.name_text, struct_name);
                if (!status) {
                    return status;
                }
                status = state.set_type_text(child_index,
                                             value_detail::render_property_type(field.type));
                if (!status) {
                    return status;
                }
                status = value_detail::apply_struct_type_identity(state, child_index, field.type);
                if (!status) {
                    return status;
                }
                const Status nested = decode_field_list(state, reader, base_offset, field.nested,
                                                        child_index, GValueRoleField, depth + 1U);
                if (!nested) {
                    return nested;
                }
                state.finish_value(child_index, start, base_offset + reader.position() - start);
            } else {
                const ValueResult<std::uint32_t> child =
                    value_detail::decode_typed_value(state, reader, base_offset, field.type,
                                                     parent_node, role, depth, true, nullptr);
                if (!child) {
                    return std::unexpected(child.error());
                }
                child_index = *child;
                const Status named =
                    state.set_text(state.doc.nodes[child_index].property_name_text, field.name);
                if (!named) {
                    return named;
                }
            }
            if (field.array_dim > 1U) {
                state.doc.nodes[child_index].has_array_index = true;
                state.doc.nodes[child_index].array_index = static_cast<std::int32_t>(element);
            }
            state.attach_child(parent_node, child_index);
        }
    }
    return {};
}

} // namespace

namespace immutable_struct {

Status decode_immutable_fields(value_detail::DecodeState& state, BinaryReader& reader,
                               std::uint64_t base_offset, const std::vector<FieldSchema>& fields,
                               std::uint32_t parent_node, std::uint32_t role, std::size_t depth) {
    return decode_field_list(state, reader, base_offset, fields, parent_node, role, depth);
}

} // namespace immutable_struct
} // namespace libuasset

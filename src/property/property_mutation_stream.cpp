// SPDX-License-Identifier: MPL-2.0

#include "property/property_mutation_internal.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "property/field_path_codec.h"
#include "property/numeric_scalar_codec.h"
#include "property/property_values.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_writer.h"

namespace libuasset::property_mutation_detail {

namespace {

constexpr std::size_t GMaxTagCount = GMaximumTaggedStreamEntries;

ValueResult<FieldPathOwnerContext>
field_path_owner_context(const Package& package, const TaggedPropertyTag& tag,
                         std::span<const std::uint8_t> value_bytes) {
    FieldPathOwnerContext context;
    if (tag.root_type_name != "FieldPathProperty") {
        return context;
    }
    const ValueResult<field_path_detail::DecodedFieldPath> decoded =
        field_path_detail::decode_field_path_value(package, value_bytes);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (decoded->owner_serialized) {
        context.has_stored_owner = true;
        context.stored_owner = decoded->owner_package_index;
        context.stored_owner_valid = decoded->owner_kind != PackageIndexKind::null_reference;
    }
    return context;
}

Status validate_raw_leaf_replacement(const Package& package, const TaggedPropertyTag& tag,
                                     std::span<const std::uint8_t> bytes) {
    if (tag.root_type_name == "ArrayProperty" || tag.root_type_name == "SetProperty" ||
        tag.root_type_name == "MapProperty" || tag.root_type_name == "OptionalProperty") {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Raw container replacement cannot prove reference retarget semantics"));
    }
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, bytes, package.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    for (const DecodedValueNode& node : decoded->nodes) {
        if (node.kind == GValueKindUnknown) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Raw replacement contains unproved opaque bytes"));
        }
        if (node.kind == GValueKindLazyObjectRef) {
            const Status proven = reject_unproved_reference_retarget(node.package_index);
            if (!proven) {
                return proven;
            }
        }
    }
    return {};
}

Status patch_bool_tag(const TaggedPropertyTag& tag, bool value, std::vector<std::uint8_t>& bytes) {
    if (tag.has_value_bytes || tag.bool_wire_mask == 0U || tag.bool_wire_offset >= bytes.size()) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "BoolProperty tag is not inline-editable"));
    }
    std::uint8_t& byte = bytes[static_cast<std::size_t>(tag.bool_wire_offset)];
    byte = value ? static_cast<std::uint8_t>(byte | tag.bool_wire_mask)
                 : static_cast<std::uint8_t>(byte & ~tag.bool_wire_mask);
    return {};
}

bool matches_segment(const TaggedPropertyTag& tag, const PropertyPathSegment& segment) {
    return !tag.terminator && tag.name_text == segment.name &&
           tag.name.number == segment.name_number &&
           effective_array_index(tag) == segment.array_index &&
           (!segment.property_guid.has_value() ||
            (tag.has_property_guid && tag.property_guid == *segment.property_guid));
}

bool same_decoded_layout(const DecodedPropertyValue& left, const DecodedPropertyValue& right) {
    if (left.nodes.size() != right.nodes.size() ||
        left.value_bytes.size() != right.value_bytes.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < left.nodes.size(); ++index) {
        const DecodedValueNode& a = left.nodes[index];
        const DecodedValueNode& b = right.nodes[index];
        if (a.kind != b.kind || a.role != b.role || a.flags != b.flags ||
            a.parent_index != b.parent_index || a.first_child != b.first_child ||
            a.next_sibling != b.next_sibling || a.child_count != b.child_count ||
            a.value_offset != b.value_offset || a.value_size != b.value_size ||
            a.property_name != b.property_name || a.name_ref != b.name_ref ||
            a.array_index != b.array_index || a.has_property_name != b.has_property_name ||
            a.has_array_index != b.has_array_index) {
            return false;
        }
    }
    return true;
}

Status encode_native_field(const Package& package, const DecodedValueNode& node,
                           const PropertyMutationValue& value, std::size_t wire_size,
                           std::vector<std::uint8_t>& out) {
    out = std::vector<std::uint8_t>(wire_size, 0U);
    NumericType type{};
    bool numeric = true;
    switch (node.kind) {
    case GValueKindInt8:
        type = *numeric_type("Int8Property");
        break;
    case GValueKindInt16:
        type = *numeric_type("Int16Property");
        break;
    case GValueKindInt32:
        type = *numeric_type("Int32Property");
        break;
    case GValueKindInt64:
        type = *numeric_type("Int64Property");
        break;
    case GValueKindUint16:
        type = *numeric_type("UInt16Property");
        break;
    case GValueKindUint32:
        type = *numeric_type("UInt32Property");
        break;
    case GValueKindUint64:
        type = *numeric_type("UInt64Property");
        break;
    case GValueKindFloat:
        type = *numeric_type("FloatProperty");
        break;
    case GValueKindDouble:
        type = *numeric_type("DoubleProperty");
        break;
    default:
        numeric = false;
        break;
    }
    if (numeric) {
        if (type.width != wire_size) {
            return std::unexpected(
                mutation_error(ErrorCategory::malformed_property, "Native numeric width mismatch"));
        }
        const ValueResult<NumericValue> replacement = numeric_from_mutation(value, type);
        if (!replacement) {
            return std::unexpected(replacement.error());
        }
        return encode_numeric_scalar(type, package.byte_swapped, *replacement, out);
    }
    if (node.kind == GValueKindBool) {
        if (value.kind != PropertyMutationValueKind::boolean || wire_size != 1U) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Native boolean requires one byte"));
        }
        out[0] = value.boolean ? 1U : 0U;
        return {};
    }
    if (node.kind == GValueKindName) {
        if (value.kind != PropertyMutationValueKind::name || wire_size != 8U) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Native name requires eight bytes"));
        }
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
    if (node.kind == GValueKindObjectRef || node.kind == GValueKindClassRef ||
        node.kind == GValueKindInterfaceRef || node.kind == GValueKindWeakObjectRef ||
        node.kind == GValueKindLazyObjectRef) {
        if (value.kind != PropertyMutationValueKind::reference || wire_size != 4U) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Native reference requires four bytes"));
        }
        const ValueResult<std::int32_t> index =
            reference_index_for(package, value.reference_is_null, value.text);
        if (!index) {
            return std::unexpected(index.error());
        }
        if (node.kind == GValueKindLazyObjectRef) {
            const Status proven = reject_unproved_reference_retarget(*index);
            if (!proven) {
                return proven;
            }
        }
        BinaryWriter writer(package.byte_swapped);
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        const SerializationContext archive_context(versions, package.limits);
        SaveArchive archive(writer, archive_context);
        const Status written = archive.i32(*index);
        if (!written) {
            return std::unexpected(written.error());
        }
        out = writer.take_bytes();
        return {};
    }
    return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                          "Native struct field kind is not editable"));
}

ValueResult<std::vector<std::uint8_t>>
edit_native_struct_body(const Package& package, const TaggedPropertyTag& tag,
                        std::span<const std::uint8_t> body, const PropertyPath& path,
                        std::size_t pos, const PropertyMutation& mutation) {
    if (mutation.operation != PropertyEditOperation::replace) {
        return std::unexpected(mutation_error(
            ErrorCategory::unsupported_operation,
            "Native struct layout is immutable; only leaf replacement is supported"));
    }
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, body, package.limits);
    if (!decoded) {
        if (decoded.error().category == ErrorCategory::schema_unresolved) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Unknown or undocumented native struct layout cannot be mutated"));
        }
        return std::unexpected(decoded.error());
    }
    if (decoded->nodes.empty() || decoded->nodes[0].kind != GValueKindStruct ||
        decoded->value_bytes.size() != body.size()) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Native struct body is not decodable"));
    }
    if (path[pos].kind != PropertyPathSegment::Kind::field) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Native struct path requires a field step"));
    }
    if (path[pos].name_number != 0 || path[pos].property_guid.has_value()) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument,
                           "Native struct fields have no stored FName number/GUID selector proof"));
    }
    std::uint32_t matched = GValueNoIndex;
    std::uint32_t count = 0U;
    for (std::uint32_t child = decoded->nodes[0].first_child; child != GValueNoIndex;
         child = decoded->nodes[child].next_sibling) {
        const DecodedValueNode& field = decoded->nodes[child];
        if (field.property_name_text.offset > decoded->text_pool.size() ||
            field.property_name_text.length >
                decoded->text_pool.size() - field.property_name_text.offset) {
            continue;
        }
        const std::string_view name(decoded->text_pool.data() + field.property_name_text.offset,
                                    field.property_name_text.length);
        const std::int32_t array_index = field.has_array_index ? field.array_index : 0;
        if (name == path[pos].name && array_index == path[pos].array_index) {
            matched = child;
            ++count;
        }
    }
    if (count != 1U) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              count == 0U
                                                  ? "Native struct field is absent"
                                                  : "Native struct field identity is ambiguous"));
    }
    const DecodedValueNode& field = decoded->nodes[matched];
    if (pos + 1U < path.size()) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Nested native struct edit is unsupported"));
    }
    if (field.value_offset > body.size() || field.value_size > body.size() - field.value_offset) {
        return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                              "Native field lies outside its body"));
    }
    std::vector<std::uint8_t> encoded;
    const Status status = encode_native_field(package, field, mutation.value,
                                              static_cast<std::size_t>(field.value_size), encoded);
    if (!status) {
        return std::unexpected(status.error());
    }
    std::vector<std::uint8_t> result(body.begin(), body.end());
    std::copy(encoded.begin(), encoded.end(),
              result.begin() + static_cast<std::ptrdiff_t>(field.value_offset));
    return result;
}

struct DescriptorType {
    std::string root_type;
    bool byte_enum = false;
};

std::string enum_type_path(const Package& package, const TaggedPropertyTag& tag) {
    return enum_type_path_for(package, tag);
}

std::string descriptor_enum_path(const Package& package, const PropertyTagDescriptor& descriptor) {
    if (!descriptor.type_tree.children.empty()) {
        return render_type_node_path(package, descriptor.type_tree.children.front());
    }
    if (descriptor.legacy_enum_name.index != 0 || descriptor.legacy_enum_name.number != 0) {
        const ValueResult<std::string> text =
            package.names.resolve_utf8(descriptor.legacy_enum_name);
        if (text) {
            return *text;
        }
    }
    return {};
}

ValueResult<DescriptorType> descriptor_type(const Package& package,
                                            const PropertyTagDescriptor& descriptor) {
    DescriptorType out;
    if (descriptor.type_tree.name.index != 0 || descriptor.type_tree.name.number != 0) {
        const ValueResult<std::string> resolved =
            package.names.resolve_utf8(descriptor.type_tree.name);
        if (!resolved) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Insert descriptor type FName does not resolve"));
        }
        out.root_type = *resolved;
    }
    if (out.root_type.empty() && descriptor.legacy_type.index != 0) {
        const ValueResult<std::string> resolved =
            package.names.resolve_utf8(descriptor.legacy_type);
        if (resolved) {
            out.root_type = *resolved;
        }
    }
    if (out.root_type.empty()) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Insert descriptor has no root type"));
    }
    out.byte_enum =
        !descriptor.type_tree.children.empty() || descriptor.legacy_enum_name.index != 0;
    return out;
}

} // namespace

ValueResult<std::vector<std::uint8_t>> edit_stream_impl(const Package& package,
                                                        const MutationContext& context,
                                                        std::span<const std::uint8_t> bytes,
                                                        const PropertyPath& path, std::size_t pos,
                                                        const PropertyMutation& mutation) {
    if (pos >= path.size() || path.size() > GMaxMutationPathDepth) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Path is empty or exceeds the mutation depth"));
    }
    const PropertyPathSegment& segment = path[pos];
    if (segment.kind != PropertyPathSegment::Kind::field) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Tagged stream requires a field path step"));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(bytes, false, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, true);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != bytes.size() || parsed->properties.empty() ||
        !parsed->properties.back().terminator) {
        return std::unexpected(
            mutation_error(ErrorCategory::malformed_property, "Tagged stream is not exact"));
    }
    if (parsed->root_control_mask != 0U || parsed->root_has_overridden_operation) {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Overridden tagged stream reconstruction is unsupported"));
    }
    const std::size_t count = parsed->properties.size() - 1U;
    const std::size_t tag_limit =
        package.limits.max_property_tags == 0U ? GMaxTagCount : package.limits.max_property_tags;
    if (count > tag_limit) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Tagged stream exceeds the tag limit"));
    }
    std::vector<std::size_t> matches;
    for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
        if (matches_segment(parsed->properties[ordinal], segment)) {
            matches.push_back(ordinal);
        }
    }
    const bool has_more = pos + 1U < path.size();
    if (matches.empty()) {
        if (mutation.operation != PropertyEditOperation::insert || has_more) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Addressed field is absent"));
        }
        if (!mutation.field_descriptor.has_value()) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Insert requires a tag descriptor"));
        }
        if (count >= tag_limit) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Insertion would exceed the tagged stream limit"));
        }
        const PropertyTagDescriptor& descriptor = *mutation.field_descriptor;
        const ValueResult<DescriptorType> type = descriptor_type(package, descriptor);
        if (!type) {
            return std::unexpected(type.error());
        }
        {
            const Status enum_valid = validate_descriptor_enum_value(
                package, context, type->root_type, descriptor_enum_path(package, descriptor),
                mutation.value);
            if (!enum_valid) {
                return std::unexpected(enum_valid.error());
            }
        }
        const ValueResult<std::string> field_name =
            package.names.resolve_utf8(NameRef{descriptor.name.index, descriptor.name.number});
        if (!field_name || *field_name != segment.name ||
            descriptor.name.number != segment.name_number) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Insert field name does not match the path"));
        }
        const std::int32_t descriptor_index =
            descriptor.has_array_index ? descriptor.array_index : 0;
        if (descriptor_index != segment.array_index) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Insert descriptor array index does not match the path"));
        }
        if (descriptor.has_property_guid && !segment.property_guid.has_value()) {
            return std::unexpected(mutation_error(
                ErrorCategory::invalid_argument,
                "Insert descriptor carries a property GUID not selected by the path"));
        }
        if (segment.property_guid.has_value() &&
            (!descriptor.has_property_guid || descriptor.property_guid != *segment.property_guid)) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Insert descriptor property GUID does not match the path"));
        }
        if (descriptor.binary_or_native_serialize || descriptor.skipped_serialize ||
            (descriptor.has_extensions && (descriptor.extension_mask & 0x02U) != 0U &&
             descriptor.experimental_overridable_logic)) {
            return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                  "Insert descriptor framing is not editable"));
        }
        if (type->root_type == "BoolProperty") {
            if (mutation.value.kind != PropertyMutationValueKind::boolean ||
                !descriptor.type_tree.children.empty()) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "BoolProperty requires a Boolean"));
            }
            PropertyTagDescriptor bool_descriptor = descriptor;
            bool_descriptor.bool_true = mutation.value.boolean;
            PropertyTagEncodingContext context{&package, nullptr};
            return insert_tagged_property_entry(*parsed, count, bool_descriptor, {}, context);
        }
        FieldPathOwnerContext owner_context;
        SemanticLeaf leaf;
        const Status encoded = encode_semantic_leaf(
            package, context, type->root_type, type->byte_enum,
            descriptor_enum_path(package, descriptor), mutation.value, owner_context, leaf);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        PropertyTagEncodingContext context{&package, nullptr};
        const Status valid = validate_tagged_entry_value(package, descriptor, leaf.bytes);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        if (mutation.value.kind == PropertyMutationValueKind::raw_bytes &&
            (type->root_type == "StructProperty" || type->root_type == "ArrayProperty" ||
             type->root_type == "SetProperty" || type->root_type == "MapProperty" ||
             type->root_type == "OptionalProperty")) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Raw structured insertion requires a proved descriptor schema"));
        }
        if (type->root_type == "LazyObjectProperty" &&
            mutation.value.kind == PropertyMutationValueKind::reference) {
            const ValueResult<std::int32_t> index =
                reference_index_for(package, mutation.value.reference_is_null, mutation.value.text);
            if (!index) {
                return std::unexpected(index.error());
            }
            const Status proven = reject_unproved_reference_retarget(*index);
            if (!proven) {
                return std::unexpected(proven.error());
            }
        }
        return insert_tagged_property_entry(*parsed, count, descriptor, leaf.bytes, context);
    }
    if (matches.size() > 1U) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Property target is ambiguous"));
    }
    const std::size_t ordinal = matches.front();
    const TaggedPropertyTag& tag = parsed->properties[ordinal];
    const bool native_struct_navigation = has_more && tag.root_type_name == "StructProperty" &&
                                          path[pos + 1U].kind == PropertyPathSegment::Kind::field;
    const Status mutable_tag = validate_mutable_tag(tag, native_struct_navigation);
    if (!mutable_tag) {
        return std::unexpected(mutable_tag.error());
    }
    if (!has_more) {
        switch (mutation.operation) {
        case PropertyEditOperation::replace: {
            if (tag.root_type_name == "BoolProperty") {
                if (mutation.value.kind != PropertyMutationValueKind::boolean) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "BoolProperty requires a Boolean"));
                }
                std::vector<std::uint8_t> result(parsed->raw.begin(), parsed->raw.end());
                const Status patched = patch_bool_tag(tag, mutation.value.boolean, result);
                if (!patched) {
                    return std::unexpected(patched.error());
                }
                return result;
            }
            if (!tag.has_value_bytes) {
                return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                      "Property has no editable value bytes"));
            }
            const std::span<const std::uint8_t> old_value(parsed->raw.data() + tag.value_offset,
                                                          static_cast<std::size_t>(tag.value_size));
            ValueResult<FieldPathOwnerContext> owner_context =
                field_path_owner_context(package, tag, old_value);
            if (!owner_context) {
                return std::unexpected(owner_context.error());
            }
            SemanticLeaf leaf;
            const Status encoded = encode_semantic_leaf(
                package, context, tag.root_type_name, tag_byte_enum(package, tag),
                enum_type_path(package, tag), mutation.value, *owner_context, leaf);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            if (mutation.value.kind == PropertyMutationValueKind::raw_bytes) {
                const Status raw_valid = validate_raw_leaf_replacement(package, tag, leaf.bytes);
                if (!raw_valid) {
                    return std::unexpected(raw_valid.error());
                }
                const Status policy =
                    validate_proposed_value_policy(package, context, tag, leaf.bytes);
                if (!policy) {
                    return std::unexpected(policy.error());
                }
            }
            const Status proven = prove_reconstructable_tagged_value(package, tag, leaf.bytes);
            if (!proven) {
                return std::unexpected(proven.error());
            }
            const ValueResult<std::vector<std::uint8_t>> replaced =
                replace_tagged_property_value(*parsed, ordinal, leaf.bytes);
            if (!replaced) {
                return std::unexpected(replaced.error());
            }
            return *replaced;
        }
        case PropertyEditOperation::remove: {
            if (!tag.has_value_bytes && tag.root_type_name != "BoolProperty" &&
                !tag.skipped_serialize) {
                return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                      "Property is not removable"));
            }
            const ValueResult<std::vector<std::uint8_t>> removed =
                remove_tagged_property_entry(*parsed, ordinal);
            if (!removed) {
                return std::unexpected(removed.error());
            }
            return *removed;
        }
        case PropertyEditOperation::insert:
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Addressed field already exists"));
        case PropertyEditOperation::optional_set:
        case PropertyEditOperation::optional_unset: {
            if (tag.root_type_name != "OptionalProperty" || !tag.has_value_bytes) {
                return std::unexpected(
                    mutation_error(ErrorCategory::invalid_argument,
                                   "Optional operation requires an OptionalProperty"));
            }
            const std::span<const std::uint8_t> old_value(parsed->raw.data() + tag.value_offset,
                                                          static_cast<std::size_t>(tag.value_size));
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_optional_root(package, context, tag, old_value, mutation);
            if (!edited) {
                return std::unexpected(edited.error());
            }
            const Status proven = prove_reconstructable_tagged_value(package, tag, *edited);
            if (!proven) {
                return std::unexpected(proven.error());
            }
            const ValueResult<std::vector<std::uint8_t>> replaced =
                replace_tagged_property_value(*parsed, ordinal, *edited);
            if (!replaced) {
                return std::unexpected(replaced.error());
            }
            return *replaced;
        }
        default:
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Unknown mutation operation"));
        }
    }
    if (mutation.operation == PropertyEditOperation::optional_set ||
        mutation.operation == PropertyEditOperation::optional_unset) {
        return std::unexpected(mutation_error(
            ErrorCategory::invalid_argument, "Optional operation cannot have trailing path steps"));
    }
    const PropertyPathSegment& next = path[pos + 1U];
    if (next.kind == PropertyPathSegment::Kind::field) {
        if (tag.root_type_name != "StructProperty" || !tag.has_value_bytes) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Field path step requires a struct property"));
        }
        const std::span<const std::uint8_t> body(parsed->raw.data() + tag.value_offset,
                                                 static_cast<std::size_t>(tag.value_size));
        const bool schema_backed = context.immutable_fields != nullptr;
        const ValueResult<std::vector<std::uint8_t>> edited =
            edit_struct_body(package, context, tag, body, path, pos + 1U, mutation);
        if (!edited) {
            return std::unexpected(edited.error());
        }
        if (std::ranges::equal(*edited, body)) {
            return parsed->raw;
        }
        if (schema_backed) {
            // Caller schema proved the replacement; canonical decoding has no schema input.
        } else if (tag.has_binary_or_native_serialize) {
            const ValueResult<DecodedPropertyValue> before_decoded =
                decode_tagged_property_value(package, tag, body, package.limits);
            const ValueResult<DecodedPropertyValue> after_decoded =
                decode_tagged_property_value(package, tag, *edited, package.limits);
            if (!before_decoded || !after_decoded ||
                !same_decoded_layout(*before_decoded, *after_decoded) ||
                edited->size() != body.size()) {
                return std::unexpected(
                    mutation_error(ErrorCategory::preservation,
                                   "Native struct replacement changed the fixed decoded layout"));
            }
        } else {
            const Status proven = prove_reconstructable_tagged_value(package, tag, *edited);
            if (!proven) {
                return std::unexpected(proven.error());
            }
        }
        const ValueResult<std::vector<std::uint8_t>> replaced =
            replace_tagged_property_value(*parsed, ordinal, *edited);
        if (!replaced) {
            return std::unexpected(replaced.error());
        }
        return *replaced;
    }
    if (tag.root_type_name != "ArrayProperty" && tag.root_type_name != "SetProperty" &&
        tag.root_type_name != "MapProperty" && tag.root_type_name != "OptionalProperty") {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Container path step requires a container property"));
    }
    if (!tag.has_value_bytes) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Container property has no value bytes"));
    }
    const std::span<const std::uint8_t> old_value(parsed->raw.data() + tag.value_offset,
                                                  static_cast<std::size_t>(tag.value_size));
    ValueResult<std::vector<std::uint8_t>> edited =
        edit_container_path(package, context, tag, old_value, path, pos + 1U, mutation);
    if (!edited) {
        return std::unexpected(edited.error());
    }
    const Status proven = prove_reconstructable_tagged_value(package, tag, *edited);
    if (!proven) {
        return std::unexpected(proven.error());
    }
    const ValueResult<std::vector<std::uint8_t>> replaced =
        replace_tagged_property_value(*parsed, ordinal, *edited);
    if (!replaced) {
        return std::unexpected(replaced.error());
    }
    return *replaced;
}

ValueResult<std::vector<std::uint8_t>>
edit_struct_body(const Package& package, const MutationContext& context,
                 const TaggedPropertyTag& tag, std::span<const std::uint8_t> body,
                 const PropertyPath& path, std::size_t pos, const PropertyMutation& mutation) {
    if (pos >= path.size() || path.size() > GMaxMutationPathDepth) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Path is empty or exceeds the mutation depth"));
    }
    if (path[pos].kind != PropertyPathSegment::Kind::field) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Struct body requires a field path step"));
    }
    if (tag.root_type_name.empty()) {
        return edit_stream_impl(package, context, body, path, pos, mutation);
    }
    if (context.immutable_fields != nullptr) {
        if (context.immutable_struct_name.empty() || tag.type_tree.size() != 1U ||
            tag.type_tree.front().children.empty()) {
            return std::unexpected(
                mutation_error(ErrorCategory::schema_unresolved,
                               "Immutable schema requires an explicit matching struct identity"));
        }
        const ValueResult<std::string> identity =
            package.names.resolve_utf8(tag.type_tree.front().children.front().name);
        if (!identity || *identity != context.immutable_struct_name) {
            return std::unexpected(
                mutation_error(ErrorCategory::schema_unresolved,
                               "Immutable schema does not describe this struct identity"));
        }
        return edit_immutable_schema_body(package, *context.immutable_fields, body, path, pos,
                                          mutation);
    }
    if (tag.has_binary_or_native_serialize) {
        return edit_native_struct_body(package, tag, body, path, pos, mutation);
    }
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, body, package.limits);
    if (!decoded) {
        if (decoded.error().category == ErrorCategory::schema_unresolved) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Unknown or undocumented struct layout cannot be mutated"));
        }
        return std::unexpected(decoded.error());
    }
    if (decoded->nodes.empty() || decoded->nodes[0].kind != GValueKindStruct) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Struct body is not structurally proved"));
    }
    if ((decoded->nodes[0].flags & GValueFlagBinaryOrNative) != 0U) {
        return edit_native_struct_body(package, tag, body, path, pos, mutation);
    }
    return edit_stream_impl(package, context, body, path, pos, mutation);
}

} // namespace libuasset::property_mutation_detail

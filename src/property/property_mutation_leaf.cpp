// SPDX-License-Identifier: MPL-2.0

#include "property/property_mutation_internal.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/numeric_types.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "property/container_value_encode.h"
#include "property/container_value_wire.h"
#include "property/delegate_codec.h"
#include "property/field_path_codec.h"
#include "property/ftext_encode_internal.h"
#include "property/numeric_scalar_codec.h"
#include "property/properties.h"
#include "property/property_edit_helpers.h"
#include "property/property_fnv1a.h"
#include "property/property_tag_predicates.h"
#include "property/soft_path_decoded_internal.h"

namespace libuasset::property_mutation_detail {

namespace {

constexpr std::uint8_t GMaxPlainByte = 255U;
constexpr std::size_t GEnumWireBytes = 8U;

} // namespace

Error mutation_error(ErrorCategory category, const char* message) {
    return make_error(category, message, "property-mutation");
}

std::int32_t effective_array_index(const TaggedPropertyTag& tag) noexcept {
    return tag.has_array_index ? tag.array_index : 0;
}

ValueResult<NameRef> existing_name(const Package& package, std::string_view text) {
    const std::optional<std::size_t> index = find_name_index(package, text);
    if (!index.has_value() ||
        *index >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument,
                           "Replacement name text is not in the package name table"));
    }
    return NameRef{static_cast<std::int32_t>(*index), 0};
}

ValueResult<std::int32_t> reference_index_for(const Package& package, bool is_null,
                                              const std::string& path) {
    return property_edit_detail::resolve_reference_index(package, is_null, path,
                                                         "property-mutation");
}

Status reject_unproved_reference_retarget(std::int32_t index) {
    if (index != GNullObjectIndex) {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Configured reference retarget requires caller-validated target proof"));
    }
    return {};
}

namespace {

using property_digest_detail::fnv1a_mix_text;
using property_digest_detail::fnv1a_mix_word;
using property_digest_detail::kFnv1aOffsetBasis;

void context_mix_fields(std::uint64_t& digest,
                        const std::vector<immutable_struct::FieldSchema>& fields,
                        std::size_t depth) {
    if (depth > immutable_struct::GMaxSchemaDepth) {
        return;
    }
    fnv1a_mix_word(digest, fields.size());
    for (const immutable_struct::FieldSchema& field : fields) {
        fnv1a_mix_text(digest, field.name);
        fnv1a_mix_text(digest, field.type.name);
        fnv1a_mix_text(digest, field.type.legacy ? "legacy" : "modern");
        fnv1a_mix_word(digest, field.array_dim);
        fnv1a_mix_word(digest, field.nested_values);
        fnv1a_mix_word(digest, field.type.children.size());
        for (const PropertyTypeSpec& child : field.type.children) {
            fnv1a_mix_text(digest, child.name);
        }
        context_mix_fields(digest, field.nested, depth + 1U);
    }
}

} // namespace

std::uint64_t mutation_context_digest(const PropertyMutation& mutation) {
    const bool has_resolver = mutation.enum_resolver.present();
    const bool has_schema = mutation.immutable_fields != nullptr;
    if (!has_resolver && !has_schema) {
        return 0U;
    }
    std::uint64_t digest = kFnv1aOffsetBasis;
    fnv1a_mix_word(digest, has_resolver ? 1U : 0U);
    if (has_resolver) {
        fnv1a_mix_word(digest, reinterpret_cast<std::uintptr_t>(mutation.enum_resolver.callback));
        fnv1a_mix_word(digest, reinterpret_cast<std::uintptr_t>(mutation.enum_resolver.user_data));
    }
    fnv1a_mix_word(digest, has_schema ? 1U : 0U);
    if (has_schema) {
        fnv1a_mix_word(digest, reinterpret_cast<std::uintptr_t>(mutation.immutable_fields.get()));
        fnv1a_mix_text(digest, mutation.immutable_struct_name);
        context_mix_fields(digest, *mutation.immutable_fields, 0U);
    }
    return digest;
}

std::string render_type_node_path(const Package& package, const TypeNameNode& node) {
    std::string result = node.name_text;
    if (result.empty()) {
        const ValueResult<std::string> resolved = package.names.resolve_utf8(node.name);
        if (resolved) {
            result = *resolved;
        }
    }
    if (node.children.empty()) {
        return result;
    }
    result.push_back('(');
    for (std::size_t index = 0U; index < node.children.size(); ++index) {
        if (index != 0U) {
            result.push_back(',');
        }
        result += render_type_node_path(package, node.children[index]);
    }
    result.push_back(')');
    return result;
}

std::string enum_type_path_for(const Package& package, const TaggedPropertyTag& tag) {
    if (tag.modern) {
        if (!tag.type_tree.empty() && !tag.type_tree.front().children.empty()) {
            return render_type_node_path(package, tag.type_tree.front().children.front());
        }
        return {};
    }
    if (tag.has_legacy_enum_name && !package.names.is_none(tag.legacy_enum_name)) {
        const ValueResult<std::string> text = package.names.resolve_utf8(tag.legacy_enum_name);
        if (text) {
            return *text;
        }
    }
    return {};
}

Status require_enum_membership(const Package& package, const MutationContext& context,
                               std::string_view enum_type, std::string_view entry_name) {
    if (enum_type.empty() || entry_name.empty()) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument,
                           "Enum mutation requires resolved type path and entry name"));
    }
    const EnumSchemaResolver& resolver = context.enum_resolver;
    if (!resolver.present()) {
        return std::unexpected(
            mutation_error(ErrorCategory::schema_unresolved,
                           "Enum mutation requires a caller enum-schema resolver"));
    }
    const ValueResult<std::optional<EnumSchemaIndex>> resolved =
        resolve_enum_schema(resolver, enum_type, 0U, package.limits, "property-mutation");
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    if (!resolved->has_value()) {
        return std::unexpected(
            mutation_error(ErrorCategory::schema_unresolved,
                           "Enum schema resolver supplied no membership schema"));
    }
    const ValueResult<NameRef> name = existing_name(package, entry_name);
    if (!name) {
        return std::unexpected(name.error());
    }
    const bool is_none = package.names.is_none(*name);
    EnumResolvedValue value{};
    resolve_enum_text(entry_name, is_none, **resolved, value);
    if (value.resolution == EnumResolution::none) {
        // Implicit flags None is only accepted when the resolver supplied an
        // exhaustive non-zero-value schema. Resolvers that enumerate approved
        // entries with zero placeholders must explicitly approve None.
        const EnumSchemaIndex& schema = **resolved;
        const bool explicit_none = schema.members.find("None") != schema.members.end();
        const bool implicit_flags_none = schema.is_flags && schema.allowed_mask != 0U;
        if (!explicit_none && !implicit_flags_none) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Enum entry name is not a schema member"));
        }
        return {};
    }
    if (value.resolution != EnumResolution::member &&
        value.resolution != EnumResolution::bitfield) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Enum entry name is not a schema member"));
    }
    return {};
}

ValueResult<NumericValue> numeric_from_mutation(const PropertyMutationValue& value,
                                                const NumericType& type) {
    property_edit_detail::NumericEditInput input{};
    input.signed_integer = value.signed_integer;
    input.unsigned_integer = value.unsigned_integer;
    input.float_bits =
        value.float_bits != 0.0F ? value.float_bits : static_cast<float>(value.floating_point);
    input.floating_point = value.floating_point;
    switch (value.kind) {
    case PropertyMutationValueKind::signed_integer:
        input.kind = property_edit_detail::NumericEditInputKind::signed_integer;
        break;
    case PropertyMutationValueKind::unsigned_integer:
        input.kind = property_edit_detail::NumericEditInputKind::unsigned_integer;
        break;
    case PropertyMutationValueKind::floating_point:
        input.kind = property_edit_detail::NumericEditInputKind::floating_point;
        break;
    default:
        input.kind = property_edit_detail::NumericEditInputKind::unrelated;
        break;
    }
    return property_edit_detail::convert_numeric_edit(input, type, "property-mutation");
}

Status validate_proposed_value_policy(const Package& package, const MutationContext& context,
                                      const TaggedPropertyTag& tag,
                                      std::span<const std::uint8_t> bytes) {
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, bytes, package.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    for (const DecodedValueNode& node : decoded->nodes) {
        if (node.kind == GValueKindUnknown) {
            return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                  "Proposed value contains unproved opaque bytes"));
        }
        if (node.kind == GValueKindLazyObjectRef && node.package_index != GNullObjectIndex) {
            const Status proven = reject_unproved_reference_retarget(node.package_index);
            if (!proven) {
                return proven;
            }
        }
        if (node.kind == GValueKindEnum) {
            const std::string enum_path = enum_type_path_for(package, tag);
            const std::string_view entry =
                node.has_name_ref
                    ? (node.name_text.offset <= decoded->text_pool.size() &&
                               node.name_text.length <=
                                   decoded->text_pool.size() - node.name_text.offset
                           ? std::string_view(decoded->text_pool.data() + node.name_text.offset,
                                              node.name_text.length)
                           : std::string_view())
                    : std::string_view();
            const Status membership = require_enum_membership(package, context, enum_path, entry);
            if (!membership) {
                return membership;
            }
        }
        if (node.kind == GValueKindUtf8String) {
            if (node.string_text.offset > decoded->text_pool.size() ||
                node.string_text.length > decoded->text_pool.size() - node.string_text.offset) {
                return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                                      "Malformed string text span"));
            }
            const std::string_view text(decoded->text_pool.data() + node.string_text.offset,
                                        node.string_text.length);
            const ValueResult<std::u16string> validated = utf8_to_utf16(text);
            if (!validated) {
                return std::unexpected(validated.error());
            }
        }
    }
    return {};
}

bool tag_byte_enum(const Package& package, const TaggedPropertyTag& tag) noexcept {
    if (tag.modern) {
        return !tag.type_tree.empty() && !tag.type_tree.front().children.empty();
    }
    return tag.has_legacy_enum_name && !package.names.is_none(tag.legacy_enum_name);
}

Status validate_descriptor_enum_value(const Package& package, const MutationContext& context,
                                      std::string_view root_type, std::string_view enum_type_path,
                                      const PropertyMutationValue& value) {
    const auto raw_enum_entry =
        [&](std::span<const std::uint8_t> bytes) -> ValueResult<std::string> {
        if (bytes.size() != GEnumWireBytes) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Raw enum value must be one FName reference"));
        }
        BinaryReader reader(bytes, package.byte_swapped);
        NameRef reference{};
        if (!reader.read_name_ref(reference)) {
            return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                                  "Raw enum FName reference is truncated"));
        }
        const Status valid = package.names.validate_reference(reference, package.limits);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        const ValueResult<std::string> text = package.names.resolve_utf8(reference);
        if (!text) {
            return std::unexpected(text.error());
        }
        return *text;
    };
    if (root_type == "ByteProperty") {
        if (enum_type_path.empty()) {
            return {};
        }
        if (value.kind == PropertyMutationValueKind::raw_bytes) {
            const ValueResult<std::string> entry = raw_enum_entry(value.bytes);
            if (!entry) {
                return std::unexpected(entry.error());
            }
            return require_enum_membership(package, context, enum_type_path, *entry);
        }
        if (value.kind != PropertyMutationValueKind::enum_name) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Enum-backed byte requires an enum name"));
        }
        return require_enum_membership(package, context, enum_type_path, value.text);
    }
    if (root_type == "EnumProperty") {
        if (value.kind == PropertyMutationValueKind::raw_bytes) {
            const ValueResult<std::string> entry = raw_enum_entry(value.bytes);
            if (!entry) {
                return std::unexpected(entry.error());
            }
            return require_enum_membership(package, context, enum_type_path, *entry);
        }
        if (value.kind != PropertyMutationValueKind::enum_name) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "EnumProperty requires an enum entry name"));
        }
        return require_enum_membership(package, context, enum_type_path, value.text);
    }
    return {};
}

Status validate_mutable_tag(const TaggedPropertyTag& tag, bool allow_native_struct_navigation) {
    if (tag.terminator || tag.has_unknown_flags || tag.has_external_objects ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        tag.skipped_serialize ||
        (tag.has_binary_or_native_serialize && !allow_native_struct_navigation)) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Property tag framing is not editable"));
    }
    if (tag.root_type_name == "BoolProperty" && tag.modern &&
        (tag.type_tree.size() != 1U || !tag.type_tree.front().children.empty())) {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "BoolProperty type tree has children"));
    }
    return {};
}

Status encode_semantic_leaf(const Package& package, const MutationContext& context,
                            std::string_view root_type, bool byte_enum_backed,
                            std::string_view enum_type_path, const PropertyMutationValue& value,
                            const FieldPathOwnerContext& field_path_owner, SemanticLeaf& out) {
    const bool swapped = package.byte_swapped;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const SerializationContext archive_context(versions, package.limits);
    if (value.kind == PropertyMutationValueKind::raw_bytes) {
        if (root_type == "BoolProperty") {
            return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                  "BoolProperty cannot use raw bytes"));
        }
        out.bytes = value.bytes;
        return {};
    }
    if (const NumericType* type = numeric_type(root_type); type != nullptr) {
        const ValueResult<NumericValue> numeric = numeric_from_mutation(value, *type);
        if (!numeric) {
            return std::unexpected(numeric.error());
        }
        std::vector<std::uint8_t> wire(type->width, 0U);
        const Status encoded = encode_numeric_scalar(*type, swapped, *numeric, wire);
        if (!encoded) {
            return encoded;
        }
        out.bytes = std::move(wire);
        return {};
    }
    if (root_type == "BoolProperty") {
        if (value.kind != PropertyMutationValueKind::boolean) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Replacement value is not a Boolean"));
        }
        out.bool_value = value.boolean;
        return {};
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, archive_context);
    if (root_type == "ByteProperty") {
        if (byte_enum_backed) {
            if (value.kind != PropertyMutationValueKind::enum_name) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "Enum-backed byte requires an enum name"));
            }
            const Status membership =
                require_enum_membership(package, context, enum_type_path, value.text);
            if (!membership) {
                return membership;
            }
            const ValueResult<NameRef> name = existing_name(package, value.text);
            if (!name) {
                return std::unexpected(name.error());
            }
            const Status written = archive.name_ref(*name);
            if (!written) {
                return written;
            }
            out.bytes = writer.take_bytes();
            return {};
        }
        if (value.kind != PropertyMutationValueKind::unsigned_integer ||
            value.unsigned_integer > GMaxPlainByte) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Plain byte requires an unsigned byte"));
        }
        out.bytes.push_back(static_cast<std::uint8_t>(value.unsigned_integer));
        return {};
    }
    if (root_type.empty()) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Property type is empty"));
    }
    if (root_type == "EnumProperty") {
        if (value.kind != PropertyMutationValueKind::enum_name) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "EnumProperty requires an enum entry name"));
        }
        const Status membership =
            require_enum_membership(package, context, enum_type_path, value.text);
        if (!membership) {
            return membership;
        }
        const ValueResult<NameRef> name = existing_name(package, value.text);
        if (!name) {
            return std::unexpected(name.error());
        }
        const Status written = archive.name_ref(*name);
        if (!written) {
            return written;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (root_type == "NameProperty") {
        if (value.kind != PropertyMutationValueKind::name) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "NameProperty requires a name"));
        }
        const ValueResult<NameRef> name = existing_name(package, value.text);
        if (!name) {
            return std::unexpected(name.error());
        }
        const Status written = archive.name_ref(*name);
        if (!written) {
            return written;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (root_type == "StrProperty") {
        if (value.kind != PropertyMutationValueKind::string) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "StrProperty requires a string"));
        }
        const ValueResult<FString> string = FString::from_utf8(value.text);
        if (!string) {
            return std::unexpected(string.error());
        }
        const Status written = archive.fstring(*string);
        if (!written) {
            return written;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (root_type == "Utf8StrProperty" || root_type == "AnsiStrProperty") {
        const PropertyMutationValueKind expected = root_type == "Utf8StrProperty"
                                                       ? PropertyMutationValueKind::utf8_string
                                                       : PropertyMutationValueKind::ansi_string;
        if (value.kind != expected) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Compact string value kind does not match the tag"));
        }
        if (value.text.size() > package.limits.max_string_characters) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Compact string exceeds the limit"));
        }
        if (root_type == "Utf8StrProperty") {
            const ValueResult<std::u16string> validated = utf8_to_utf16(value.text);
            if (!validated) {
                return std::unexpected(validated.error());
            }
        }
        const Status written = archive.compact_bytes(value.text);
        if (!written) {
            return written;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (property_edit_detail::is_reference_property_type(root_type)) {
        if (value.kind != PropertyMutationValueKind::reference) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Reference property requires a reference"));
        }
        const ValueResult<std::int32_t> index =
            reference_index_for(package, value.reference_is_null, value.text);
        if (!index) {
            return std::unexpected(index.error());
        }
        if (root_type == "LazyObjectProperty") {
            const Status proven = reject_unproved_reference_retarget(*index);
            if (!proven) {
                return proven;
            }
        }
        const Status written = archive.i32(*index);
        if (!written) {
            return written;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (root_type == "SoftObjectProperty" || root_type == "SoftClassProperty") {
        if (value.kind != PropertyMutationValueKind::soft_reference) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Soft reference property requires a soft reference"));
        }
        const std::size_t entries = package.soft_object_paths.entries.size();
        if (entries > 0U) {
            const SoftObjectPath* selected = nullptr;
            std::int32_t selected_index = -1;
            if (value.reference_is_null) {
                for (std::size_t index = 0U; index < entries; ++index) {
                    const SoftObjectPath& entry = package.soft_object_paths.entries[index];
                    if (entry.variant == SoftObjectPath::Variant::modern_direct &&
                        package.names.is_none(entry.package_name) &&
                        package.names.is_none(entry.asset_name) && entry.sub_path.bytes.empty()) {
                        selected = &entry;
                        selected_index = static_cast<std::int32_t>(index);
                        break;
                    }
                }
                if (selected == nullptr) {
                    return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                          "No null soft path table entry exists"));
                }
            } else {
                for (std::size_t index = 0U; index < entries; ++index) {
                    const SoftObjectPath& entry = package.soft_object_paths.entries[index];
                    const ValueResult<DecodedSoftPath> decoded =
                        soft_path_detail::decode_soft_path_decoded(
                            package, entry, static_cast<std::int32_t>(index),
                            VersionView(package.summary.versions, package.summary.custom_versions));
                    if (!decoded) {
                        return std::unexpected(decoded.error());
                    }
                    if (entry.variant != SoftObjectPath::Variant::modern_direct) {
                        continue;
                    }
                    if (decoded->rendered_path == value.text) {
                        if (selected != nullptr) {
                            return std::unexpected(mutation_error(
                                ErrorCategory::invalid_argument,
                                "Soft path rendering is ambiguous across distinct stored entries"));
                        }
                        selected = &entry;
                        selected_index = static_cast<std::int32_t>(index);
                    }
                }
                if (selected == nullptr) {
                    return std::unexpected(
                        mutation_error(ErrorCategory::invalid_argument,
                                       "Soft path does not match an existing package entry"));
                }
            }
            const Status written = archive.i32(selected_index);
            if (!written) {
                return written;
            }
            out.bytes = writer.take_bytes();
            return {};
        }
        if (!value.reference_is_null) {
            return std::unexpected(mutation_error(
                ErrorCategory::unsupported_operation,
                "Inline soft path mutation requires package-wide table storage resolution"));
        }
        soft_path_detail::SoftPathErrorContext error;
        error.section = "property-mutation";
        soft_path_detail::SoftPathValue path{};
        path.table_index = soft_path_detail::GSoftPathInlineIndex;
        const ValueResult<NameRef> none_name = existing_name(package, "None");
        if (!none_name) {
            return std::unexpected(none_name.error());
        }
        path.package_name = *none_name;
        path.asset_name = *none_name;
        const Status encoded =
            soft_path_detail::encode_soft_path_value(package, path, writer, error);
        if (!encoded) {
            return encoded;
        }
        out.bytes = writer.take_bytes();
        return {};
    }
    if (root_type == "TextProperty") {
        if (value.kind != PropertyMutationValueKind::text &&
            value.kind != PropertyMutationValueKind::text_none &&
            value.kind != PropertyMutationValueKind::text_string_table) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "TextProperty requires text"));
        }
        ftext_encode_detail::EncodeDesc desc{};
        const ftext_encode_detail::Gate gates{};
        if (value.kind == PropertyMutationValueKind::text_string_table) {
            const ValueResult<NameRef> table = existing_name(package, value.text_table_name);
            if (!table) {
                return std::unexpected(table.error());
            }
            desc.history = ftext_encode_detail::GHistoryStringTableEntry;
            desc.has_table = true;
            desc.table_id = *table;
            const ValueResult<FString> table_key = FString::from_utf8(value.text_table_key);
            if (!table_key) {
                return std::unexpected(table_key.error());
            }
            desc.table_key = *table_key;
        } else if (value.kind == PropertyMutationValueKind::text_none ||
                   (value.kind == PropertyMutationValueKind::text && value.text.empty())) {
            desc.history = ftext_encode_detail::GHistoryNone;
        } else {
            desc.history = ftext_encode_detail::GHistoryBase;
            desc.has_base = true;
            desc.base_name_space = FString::empty();
            desc.base_key = FString::empty();
            const ValueResult<FString> source = FString::from_utf8(value.text);
            if (!source) {
                return std::unexpected(source.error());
            }
            desc.base_source = *source;
        }
        BinaryWriter text_writer(swapped);
        const Status written =
            ftext_encode_detail::write_text_record(package, desc, gates, text_writer, 0U);
        if (!written) {
            return written;
        }
        out.bytes = text_writer.take_bytes();
        return {};
    }
    if (root_type == "DelegateProperty" || root_type == "MulticastInlineDelegateProperty" ||
        root_type == "MulticastSparseDelegateProperty") {
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        delegate_detail::DelegateErrorContext error;
        error.section = "property-mutation";
        if (value.kind == PropertyMutationValueKind::delegate_unbound) {
            if (root_type == "DelegateProperty") {
                const ValueResult<NameRef> none = existing_name(package, "None");
                if (!none) {
                    return std::unexpected(none.error());
                }
                delegate_detail::DelegateEncodeSpec spec{};
                spec.package_index = 0;
                spec.function = *none;
                spec.has_function_name = false;
                spec.payload_present = false;
                BinaryWriter delegate_writer(swapped);
                const Status written = delegate_detail::encode_delegate_record(
                    package, spec, versions, delegate_writer, error);
                if (!written) {
                    return written;
                }
                out.bytes = delegate_writer.take_bytes();
                return {};
            }
            BinaryWriter delegate_writer(swapped);
            const Status written = delegate_detail::encode_multicast_delegate(
                package, {}, versions, delegate_writer, error);
            if (!written) {
                return written;
            }
            out.bytes = delegate_writer.take_bytes();
            return {};
        }
        if (value.kind != PropertyMutationValueKind::delegate_function) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Delegate requires a function or unbound"));
        }
        const std::size_t colon = value.text.rfind(':');
        if (colon == std::string::npos || colon == 0U || colon + 1U >= value.text.size()) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Delegate function requires object:function text"));
        }
        const ValueResult<std::int32_t> object =
            reference_index_for(package, false, value.text.substr(0U, colon));
        if (!object) {
            return std::unexpected(object.error());
        }
        const ValueResult<NameRef> function = existing_name(package, value.text.substr(colon + 1U));
        if (!function) {
            return std::unexpected(function.error());
        }
        delegate_detail::DelegateEncodeSpec spec{};
        spec.package_index = *object;
        spec.function = *function;
        spec.has_function_name = true;
        spec.payload_present = false;
        BinaryWriter delegate_writer(swapped);
        if (root_type == "DelegateProperty") {
            const Status written = delegate_detail::encode_delegate_record(package, spec, versions,
                                                                           delegate_writer, error);
            if (!written) {
                return std::unexpected(written.error());
            }
            out.bytes = delegate_writer.take_bytes();
            return {};
        }
        const std::array<delegate_detail::DelegateEncodeSpec, 1> entries{spec};
        const Status written = delegate_detail::encode_multicast_delegate(
            package, entries, versions, delegate_writer, error);
        if (!written) {
            return std::unexpected(written.error());
        }
        out.bytes = delegate_writer.take_bytes();
        return {};
    }
    if (root_type == "FieldPathProperty") {
        if (value.kind != PropertyMutationValueKind::field_path) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "FieldPathProperty requires a field path"));
        }
        std::vector<NameRef> segments;
        std::string_view remaining = value.text;
        if (!remaining.empty() && remaining.back() == '.') {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Field path has a trailing empty segment"));
        }
        while (!remaining.empty()) {
            const std::size_t dot = remaining.find('.');
            const std::string_view part =
                dot == std::string_view::npos ? remaining : remaining.substr(0U, dot);
            if (part.empty()) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "Field path has an empty segment"));
            }
            const ValueResult<NameRef> segment = existing_name(package, part);
            if (!segment) {
                return std::unexpected(segment.error());
            }
            segments.push_back(*segment);
            if (dot == std::string_view::npos) {
                break;
            }
            remaining.remove_prefix(dot + 1U);
        }
        std::int32_t owner = 0;
        if (value.field_path_has_owner) {
            owner = value.field_path_owner;
            if (owner != 0) {
                const PackageIndexClassification classified =
                    classify_package_index_for(package, owner);
                if (!classified.valid) {
                    return std::unexpected(
                        mutation_error(ErrorCategory::invalid_argument,
                                       "FieldPath owner is outside package tables"));
                }
                const ValueResult<std::string> owner_path = resolve_object_path(package, owner, {});
                if (!owner_path || owner_path->find('.') == std::string::npos) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "FieldPath owner does not resolve to an "
                                                          "object-path struct/class identity"));
                }
            }
        } else if (!segments.empty()) {
            if (!field_path_owner.has_stored_owner || !field_path_owner.stored_owner_valid ||
                field_path_owner.stored_owner == 0) {
                return std::unexpected(mutation_error(
                    ErrorCategory::invalid_argument,
                    "FieldPath segment edit requires a validated stored owner or explicit owner"));
            }
            owner = field_path_owner.stored_owner;
        }
        if (owner == 0 && !segments.empty()) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "FieldPath segments require a nonzero owner"));
        }
        field_path_detail::FieldPathSpec spec{};
        spec.owner_package_index = owner;
        spec.segments = segments;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            field_path_detail::encode_field_path_value(package, spec);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        out.bytes = *encoded;
        return {};
    }
    if (root_type == "StructProperty" || root_type == "ArrayProperty" ||
        root_type == "SetProperty" || root_type == "MapProperty" ||
        root_type == "OptionalProperty") {
        return std::unexpected(mutation_error(
            ErrorCategory::unsupported_operation,
            "Structured/container value requires nested path addressing or raw bytes"));
    }
    return std::unexpected(
        mutation_error(ErrorCategory::unsupported_operation, "Property type is not supported"));
}

} // namespace libuasset::property_mutation_detail

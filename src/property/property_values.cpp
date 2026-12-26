#include "property/property_values_detail.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string_view>

#include "core/numeric_types.h"
#include "format/binary_io.h"
#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GValueSection = "property-value";
constexpr std::uint32_t GTextPoolLimit = 4U << 20;
constexpr std::string_view GObjectProperty = "ObjectProperty";
constexpr std::string_view GClassProperty = "ClassProperty";
constexpr std::string_view GInterfaceProperty = "InterfaceProperty";
constexpr std::string_view GWeakObjectProperty = "WeakObjectProperty";
constexpr std::string_view GLazyObjectProperty = "LazyObjectProperty";
constexpr std::string_view GSoftObjectProperty = "SoftObjectProperty";
constexpr std::string_view GSoftClassProperty = "SoftClassProperty";
constexpr std::string_view GAssetObjectProperty = "AssetObjectProperty";

/** Maps a known scalar type name to its wire codec information. */
struct ScalarInfo {
    NumericKind numeric_kind;
    std::uint32_t node_kind;
    std::size_t width;
};

/** Looks up a scalar type name; returns nullptr for non-scalar types. */
const ScalarInfo* scalar_info(std::string_view name) noexcept {
    struct NameKind {
        std::string_view name;
        std::uint32_t node_kind;
    };
    static constexpr NameKind GKinds[] = {
        {"Int8Property", GValueKindInt8},     {"Int16Property", GValueKindInt16},
        {"IntProperty", GValueKindInt32},     {"Int64Property", GValueKindInt64},
        {"UInt16Property", GValueKindUint16}, {"UInt32Property", GValueKindUint32},
        {"UInt64Property", GValueKindUint64}, {"FloatProperty", GValueKindFloat},
        {"DoubleProperty", GValueKindDouble}};
    static constexpr ScalarInfo GTable[] = {
        {NumericKind::int8, GValueKindInt8, sizeof(std::int8_t)},
        {NumericKind::int16, GValueKindInt16, sizeof(std::int16_t)},
        {NumericKind::int32, GValueKindInt32, sizeof(std::int32_t)},
        {NumericKind::int64, GValueKindInt64, sizeof(std::int64_t)},
        {NumericKind::uint16, GValueKindUint16, sizeof(std::uint16_t)},
        {NumericKind::uint32, GValueKindUint32, sizeof(std::uint32_t)},
        {NumericKind::uint64, GValueKindUint64, sizeof(std::uint64_t)},
        {NumericKind::float32, GValueKindFloat, sizeof(float)},
        {NumericKind::float64, GValueKindDouble, sizeof(double)}};
    for (std::size_t index = 0; index < std::size(GKinds); ++index) {
        if (GKinds[index].name == name) {
            return &GTable[index];
        }
    }
    return nullptr;
}
} // namespace
/** Normalizes a structural read into a property-value diagnostic. */
Error value_error(Error error) {
    if (error.category == ErrorCategory::malformed_structure) {
        error.category = ErrorCategory::malformed_property;
    }
    return error;
}

/** Builds a precise schema-unresolved diagnostic. */
Error unresolved_error(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved, message, GValueSection, offset);
}

/** Reads and validates one bare FName reference from the reader. */
ValueResult<NameRef> read_name_ref_checked(DecodeState& state, BinaryReader& reader) {
    NameRef reference{};
    const Status read = reader.read_name_ref(reference);
    if (!read) {
        return std::unexpected(value_error(read.error()));
    }
    const Status valid = state.package.names.validate_reference(reference, state.limits);
    if (!valid) {
        return std::unexpected(value_error(valid.error()));
    }
    return reference;
}

/** Resolves and stores the spelling of a validated FName reference. */
Status assign_name_text(DecodeState& state, ValueTextSpan& slot, const NameRef& reference) {
    const ValueResult<std::string> text = state.package.names.resolve_utf8(reference);
    if (!text) {
        return std::unexpected(value_error(text.error()));
    }
    return state.set_text(slot, *text);
}

/** Reads a validated package index and stores its canonical path text. */
Status decode_package_reference(DecodeState& state, std::int32_t index, std::uint64_t offset,
                                DecodedValueNode& node, std::string& path_out) {
    const std::int32_t export_count =
        static_cast<std::int32_t>(state.package.exports.entries().size());
    const std::int32_t import_count =
        static_cast<std::int32_t>(state.package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(index, export_count, import_count);
    if (!classified.valid) {
        return std::unexpected(
            state.malformed("Property package index is outside the package tables", offset));
    }
    const ValueResult<std::string> path = resolve_object_path(state.package, index, {});
    if (!path) {
        return std::unexpected(value_error(path.error()));
    }
    node.has_package_index = true;
    node.package_index = index;
    path_out = *path;
    return {};
}

namespace {

/** Creates a scalar node and decodes its exact fixed-width value. */
ValueResult<std::uint32_t> decode_scalar_value(DecodeState& state, BinaryReader& reader,
                                               std::uint64_t base_offset, const ScalarInfo& info,
                                               std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(info.width);
    if (!bytes) {
        return std::unexpected(value_error(bytes.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, info.node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const NumericType* numeric = numeric_type(info.numeric_kind);
    if (numeric == nullptr) {
        return std::unexpected(state.malformed("Invalid scalar property bits", start));
    }
    const ValueResult<NumericValue> decoded =
        decode_numeric_scalar(*numeric, state.byte_swapped, *bytes);
    if (!decoded) {
        return std::unexpected(state.malformed("Invalid scalar property bits", start));
    }
    state.doc.nodes[*created].numeric = *decoded;
    return *created;
}

/** Decodes a four-byte package index reference kind. */
ValueResult<std::uint32_t> decode_object_reference_value(DecodeState& state, BinaryReader& reader,
                                                         std::uint64_t base_offset,
                                                         std::uint32_t node_kind,
                                                         std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t index = 0;
    const Status read = reader.read_i32(index);
    if (!read) {
        return std::unexpected(value_error(read.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    std::string path;
    const Status resolved =
        decode_package_reference(state, index, start, state.doc.nodes[*created], path);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    const Status text = state.set_text(state.doc.nodes[*created].reference_path, path);
    if (!text) {
        return std::unexpected(text.error());
    }
    return *created;
}

/** Validates a leaf type has no parameter children. */
Status require_no_children(const PropertyTypeSpec& type, std::uint64_t offset) {
    if (!type.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type tree has unexpected child types",
                                          GValueSection, offset));
    }
    return {};
}

} // namespace

bool is_unsupported_error(const Error& error) noexcept {
    return error.category == ErrorCategory::schema_unresolved;
}

Error normalize_value_error(Error error) {
    return value_error(std::move(error));
}

DecodeState::DecodeState(const Package& source, const ParseLimits& parse_limits)
    : package(source), versions(source.summary.versions, source.summary.custom_versions),
      limits(parse_limits), byte_swapped(source.byte_swapped) {}

ValueResult<ValueTextSpan> DecodeState::add_text(std::string_view text) {
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) ||
        doc.text_pool.size() + text.size() > GTextPoolLimit) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Decoded value text budget exceeded", GValueSection));
    }
    const ValueTextSpan span{static_cast<std::uint32_t>(doc.text_pool.size()),
                             static_cast<std::uint32_t>(text.size())};
    doc.text_pool.insert(doc.text_pool.end(), text.begin(), text.end());
    return span;
}

Status DecodeState::set_text(ValueTextSpan& slot, std::string_view text) {
    const ValueResult<ValueTextSpan> added = add_text(text);
    if (!added) {
        return std::unexpected(added.error());
    }
    slot = *added;
    return {};
}

ValueResult<std::uint32_t> DecodeState::create_node(std::uint32_t parent, std::uint32_t kind,
                                                    std::uint32_t role, std::uint32_t flags) {
    if (doc.nodes.size() >= effective_max_value_nodes(limits)) {
        return std::unexpected(
            value_node_limit_error("Decoded value node budget exceeded", GValueSection));
    }
    if (doc.nodes.size() >= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::unexpected(
            value_node_limit_error("Decoded value node index overflow", GValueSection));
    }
    DecodedValueNode node;
    node.kind = kind;
    node.role = role;
    node.flags = flags;
    node.parent_index = parent;
    const std::uint32_t index = static_cast<std::uint32_t>(doc.nodes.size());
    doc.nodes.push_back(node);
    return index;
}

void DecodeState::attach_child(std::uint32_t parent_index, std::uint32_t child_index) {
    DecodedValueNode& parent = doc.nodes[parent_index];
    DecodedValueNode& child = doc.nodes[child_index];
    child.parent_index = parent_index;
    child.next_sibling = GValueNoIndex;
    if (parent.last_child == GValueNoIndex) {
        parent.first_child = child_index;
    } else {
        doc.nodes[parent.last_child].next_sibling = child_index;
    }
    parent.last_child = child_index;
    ++parent.child_count;
}

void DecodeState::rollback(std::size_t node_mark, std::size_t text_mark) noexcept {
    if (doc.nodes.size() > node_mark) {
        doc.nodes.resize(node_mark);
    }
    if (doc.text_pool.size() > text_mark) {
        doc.text_pool.resize(text_mark);
    }
}

Status DecodeState::set_type_text(std::uint32_t node_index, std::string_view text) {
    return set_text(doc.nodes[node_index].type_text, text);
}

Status DecodeState::apply_tag_metadata(std::uint32_t node_index, const TaggedPropertyTag& tag,
                                       const PropertyTypeSpec& type, bool is_root) {
    (void)is_root;
    DecodedValueNode& node = doc.nodes[node_index];
    if (tag.has_unknown_flags) {
        diagnostics.warning(ErrorCategory::malformed_property, "Property tag has unknown flag bits",
                            GValueSection, true, tag.tag_offset);
    }
    node.has_property_name = true;
    node.property_name = tag.name;
    if (!tag.name_text.empty()) {
        const Status text = set_text(node.property_name_text, tag.name_text);
        if (!text) {
            return text;
        }
    } else {
        const ValueResult<std::string> name_text = package.names.resolve_utf8(tag.name);
        if (name_text) {
            const Status text = set_text(node.property_name_text, *name_text);
            if (!text) {
                return text;
            }
        } else {
            const Status text = set_text(node.property_name_text, tag.name_text);
            if (!text) {
                return text;
            }
        }
    }
    if (tag.has_array_index) {
        if (tag.array_index < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property array index is negative", GValueSection,
                                              tag.tag_offset));
        }
        node.has_array_index = true;
        node.array_index = tag.array_index;
    }
    if (tag.has_property_guid) {
        node.has_property_guid = true;
        const std::uint32_t words[4] = {tag.property_guid.a, tag.property_guid.b,
                                        tag.property_guid.c, tag.property_guid.d};
        for (std::size_t word = 0; word < 4U; ++word) {
            for (std::size_t byte = 0; byte < 4U; ++byte) {
                node.property_guid[word * 4U + byte] =
                    static_cast<std::uint8_t>(words[word] >> (8U * byte));
            }
        }
    }
    node.modern_tag = tag.modern ? 1U : 0U;
    node.raw_tag_flags = tag.flags;
    node.has_tag_extensions = tag.has_extensions ? 1U : 0U;
    node.extension_mask = tag.extension_mask;
    node.has_overridable_information = tag.has_overridable_information ? 1U : 0U;
    node.overridden_property_operation = tag.overridden_property_operation;
    node.experimental_overridable_logic = tag.experimental_overridable_logic ? 1U : 0U;
    node.has_external_objects = tag.has_external_objects ? 1U : 0U;
    node.experimental_external_objects = tag.experimental_external_objects ? 1U : 0U;
    if (!tag.modern) {
        node.flags |= GValueFlagLegacyTag;
    }
    if (tag.has_unknown_flags) {
        node.flags |= GValueFlagUnknownFlags;
    }
    if (tag.has_binary_or_native_serialize) {
        node.flags |= GValueFlagBinaryOrNative;
    }
    if (tag.skipped_serialize) {
        node.flags |= GValueFlagSkipped;
    }
    return set_text(node.type_text, render_property_type(type));
}

void DecodeState::finish_value(std::uint32_t node_index, std::uint64_t offset,
                               std::uint64_t size) noexcept {
    doc.nodes[node_index].value_offset = offset;
    doc.nodes[node_index].value_size = size;
}

Error DecodeState::malformed(const char* message, std::uint64_t offset) const {
    return make_error(ErrorCategory::malformed_property, message, GValueSection, offset);
}

Error DecodeState::unsupported(const char* message, std::uint64_t offset) const {
    return unresolved_error(message, offset);
}

ValueResult<PropertyTypeSpec> build_property_type_spec(const Package& package,
                                                       const TaggedPropertyTag& tag) {
    PropertyTypeSpec root;
    root.name = tag.root_type_name;
    root.legacy = !tag.modern;
    if (tag.modern) {
        std::vector<const TypeNameNode*> stack;
        std::vector<PropertyTypeSpec*> targets;
        if (tag.type_tree.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Modern property tag has no type tree",
                                              GValueSection));
        }
        stack.push_back(&tag.type_tree.front());
        targets.push_back(&root);
        while (!stack.empty()) {
            const TypeNameNode* source = stack.back();
            PropertyTypeSpec* target = targets.back();
            stack.pop_back();
            targets.pop_back();
            target->name = source->name_text;
            target->children.resize(source->children.size());
            for (std::size_t index = 0; index < source->children.size(); ++index) {
                stack.push_back(&source->children[index]);
                targets.push_back(&target->children[index]);
            }
        }
        return root;
    }
    auto resolve_into = [&](const NameRef& reference, std::string& out) -> Status {
        const ValueResult<std::string> text = package.names.resolve_utf8(reference);
        if (!text) {
            return std::unexpected(value_error(text.error()));
        }
        out = *text;
        return {};
    };
    if (tag.root_type_name == "StructProperty") {
        if (tag.has_legacy_struct_name) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_struct_name, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        root.has_legacy_struct_guid = tag.has_legacy_struct_guid;
        root.legacy_struct_guid = tag.legacy_struct_guid;
        return root;
    }
    if (tag.root_type_name == "ByteProperty") {
        if (tag.has_legacy_enum_name && !package.names.is_none(tag.legacy_enum_name)) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_enum_name, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        return root;
    }
    if (tag.root_type_name == "EnumProperty") {
        if (tag.has_legacy_enum_name) {
            PropertyTypeSpec enum_child;
            enum_child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_enum_name, enum_child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(enum_child));
        }
        PropertyTypeSpec underlying;
        underlying.name = "ByteProperty";
        underlying.legacy = true;
        root.children.push_back(std::move(underlying));
        return root;
    }
    if (tag.root_type_name == "ArrayProperty" || tag.root_type_name == "SetProperty" ||
        tag.root_type_name == "OptionalProperty") {
        if (tag.has_legacy_inner_type) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_inner_type, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        return root;
    }
    if (tag.root_type_name == "MapProperty") {
        if (tag.has_legacy_inner_type && tag.has_legacy_value_type) {
            PropertyTypeSpec key;
            key.legacy = true;
            PropertyTypeSpec value;
            value.legacy = true;
            Status resolved = resolve_into(tag.legacy_inner_type, key.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            resolved = resolve_into(tag.legacy_value_type, value.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(key));
            root.children.push_back(std::move(value));
        }
        return root;
    }
    return root;
}

std::string render_property_type(const PropertyTypeSpec& type) {
    std::string rendered = type.name;
    if (!type.children.empty()) {
        rendered.push_back('(');
        for (std::size_t index = 0; index < type.children.size(); ++index) {
            if (index != 0U) {
                rendered.push_back(',');
            }
            rendered += render_property_type(type.children[index]);
        }
        rendered.push_back(')');
    }
    return rendered;
}

ValueResult<std::uint32_t> decode_typed_value(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset,
                                              const PropertyTypeSpec& type, std::uint32_t parent,
                                              std::uint32_t role, std::size_t depth, bool bare,
                                              const TaggedPropertyTag* source_tag) {
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(state.malformed("Property value nesting exceeds the depth limit",
                                               base_offset + reader.position()));
    }
    const std::uint64_t start = base_offset + reader.position();
    ValueResult<std::uint32_t> result = std::unexpected(state.malformed("Unsupported type", start));
    const ScalarInfo* scalar = scalar_info(type.name);
    if (scalar != nullptr) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_scalar_value(state, reader, base_offset, *scalar, parent, role);
    } else if (type.name == "BoolProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        if (!bare) {
            return std::unexpected(unresolved_error(
                "Tagged BoolProperty is stored in the tag, not a bare value", start));
        }
        bool boolean = false;
        const Status read = reader.read_bool8(boolean);
        if (!read) {
            return std::unexpected(value_error(read.error()));
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, GValueKindBool, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].boolean = boolean ? 1U : 0U;
        result = *created;
    } else if (type.name == "ByteProperty") {
        result = decode_byte_value(state, reader, base_offset, type, parent, role);
    } else if (type.name == "EnumProperty") {
        result = decode_enum_value(state, reader, base_offset, type, parent, role);
    } else if (type.name == "NameProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_name_value(state, reader, base_offset, parent, role);
    } else if (type.name == "StrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_fstring_value(state, reader, base_offset, parent, role);
    } else if (type.name == "Utf8StrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_compact_string_value(state, reader, base_offset, GValueKindUtf8String,
                                             parent, role);
    } else if (type.name == "AnsiStrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_compact_string_value(state, reader, base_offset, GValueKindAnsiString,
                                             parent, role);
    } else if (type.name == "TextProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_text_value(state, reader, base_offset, type, parent, role, depth);
    } else if (type.name == GObjectProperty || type.name == GClassProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(
            state, reader, base_offset,
            type.name == GClassProperty ? GValueKindClassRef : GValueKindObjectRef, parent, role);
    } else if (type.name == GInterfaceProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset, GValueKindInterfaceRef,
                                               parent, role);
    } else if (type.name == GWeakObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset, GValueKindWeakObjectRef,
                                               parent, role);
    } else if (type.name == GLazyObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset, GValueKindLazyObjectRef,
                                               parent, role);
    } else if (type.name == GSoftObjectProperty || type.name == GSoftClassProperty ||
               type.name == GAssetObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        const std::uint32_t kind =
            type.name == GSoftClassProperty ? GValueKindSoftClassRef : GValueKindSoftObjectRef;
        result = decode_soft_path_value(state, reader, base_offset, kind, parent, role);
    } else if (type.name == "DelegateProperty" || type.name == "MulticastInlineDelegateProperty" ||
               type.name == "MulticastSparseDelegateProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_delegate_value(state, reader, base_offset, type, parent, role, depth);
    } else if (type.name == "FieldPathProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_field_path_value(state, reader, base_offset, parent, role);
    } else if (type.name == "StructProperty") {
        result = decode_struct_value(state, reader, base_offset, type, parent, role, depth, bare,
                                     source_tag);
    } else if (type.name == "ArrayProperty" || type.name == "SetProperty" ||
               type.name == "MapProperty" || type.name == "OptionalProperty") {
        result = decode_container_value(state, reader, base_offset, type, parent, role, depth,
                                        source_tag);
    } else {
        return std::unexpected(unresolved_error("Property type is not supported", start));
    }
    if (!result) {
        return std::unexpected(result.error());
    }
    const std::uint64_t end = base_offset + reader.position();
    DecodedValueNode& node = state.doc.nodes[*result];
    node.value_offset = start;
    node.value_size = end - start;
    const Status type_text = state.set_type_text(*result, render_property_type(type));
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    return *result;
}

ValueResult<std::uint32_t> decode_tagged_field(DecodeState& state, const TaggedPropertyTag& tag,
                                               const PropertyTypeSpec& type,
                                               std::uint64_t field_offset, std::uint64_t field_size,
                                               std::uint32_t parent, std::uint32_t role,
                                               bool is_root, std::size_t depth) {
    if (field_offset > state.doc.value_bytes.size() ||
        field_size > state.doc.value_bytes.size() - field_offset) {
        return std::unexpected(
            state.malformed("Property value range exceeds the export payload", field_offset));
    }
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(
            state.malformed("Property value nesting exceeds the depth limit", field_offset));
    }
    const std::size_t node_mark = state.doc.nodes.size();
    const std::size_t text_mark = state.doc.text_pool.size();
    if (tag.skipped_serialize) {
        if (tag.size != 0) {
            state.diagnostics.warning(
                ErrorCategory::malformed_property,
                "SkippedSerialize tag has nonzero Size; no value bytes are present", GValueSection,
                true, field_offset);
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, GValueKindNone, role, GValueFlagSkipped);
        if (!created) {
            return std::unexpected(created.error());
        }
        const Status metadata = state.apply_tag_metadata(*created, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*created, field_offset, 0);
        if (parent != GValueNoIndex) {
            state.attach_child(parent, *created);
        }
        return *created;
    }
    if (tag.root_type_name == "BoolProperty") {
        const Status bool_type = require_no_children(type, field_offset);
        if (!bool_type) {
            return std::unexpected(bool_type.error());
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, GValueKindBool, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].boolean = tag.bool_true ? 1U : 0U;
        const Status metadata = state.apply_tag_metadata(*created, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*created, field_offset, 0);
        if (parent != GValueNoIndex) {
            state.attach_child(parent, *created);
        }
        return *created;
    }
    if (!tag.has_value_bytes) {
        return std::unexpected(state.malformed("Property tag has no value bytes", field_offset));
    }
    const std::span<const std::uint8_t> slice =
        std::span<const std::uint8_t>(state.doc.value_bytes)
            .subspan(static_cast<std::size_t>(field_offset), static_cast<std::size_t>(field_size));
    BinaryReader reader(slice, state.byte_swapped);
    ValueResult<std::uint32_t> decoded =
        decode_typed_value(state, reader, field_offset, type, parent, role, depth, false, &tag);
    if (!decoded) {
        if (state.strict_struct_proof || !is_unsupported_error(decoded.error()) ||
            state.enum_resolution_failed) {
            return std::unexpected(decoded.error());
        }
        state.rollback(node_mark, text_mark);
        state.diagnostics.warning(ErrorCategory::schema_unresolved,
                                  "Property value preserved as opaque bytes because type " +
                                      tag.root_type_name + " is not supported",
                                  GValueSection, true, field_offset, "property-value",
                                  "unknown-type=" + tag.root_type_name);
        const ValueResult<std::uint32_t> fallback =
            state.create_node(parent, GValueKindUnknown, role, 0);
        if (!fallback) {
            return std::unexpected(fallback.error());
        }
        const Status metadata = state.apply_tag_metadata(*fallback, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*fallback, field_offset, field_size);
        if (parent != GValueNoIndex) {
            state.attach_child(parent, *fallback);
        }
        return *fallback;
    }
    if (!reader.at_end()) {
        return std::unexpected(
            state.malformed("Known property value did not consume its exact serialized Size",
                            field_offset + reader.position()));
    }
    const Status metadata = state.apply_tag_metadata(*decoded, tag, type, is_root);
    if (!metadata) {
        return std::unexpected(metadata.error());
    }
    if (parent != GValueNoIndex) {
        state.attach_child(parent, *decoded);
    }
    return *decoded;
}

} // namespace libuasset::value_detail

namespace libuasset {
namespace {

/** Decode once, with optional strict write provenance attached to this decode. */
ValueResult<DecodedPropertyValue> decode_value_impl(const Package& package,
                                                    const TaggedPropertyTag& tag,
                                                    std::span<const std::uint8_t> value_bytes,
                                                    const ParseLimits& limits,
                                                    property_detail::StrictTaggedStructProof* observer,
                                                    const EnumSchemaResolver& resolver) {
    if (tag.terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Cannot decode the None terminator as a property",
                                          "property-value"));
    }
    if (value_bytes.size() > GValueMaxBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Property value exceeds the decoded byte budget",
                                          "property-value"));
    }
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    value_detail::DecodeState state(package, limits);
    state.strict_struct_proof = observer;
    state.enum_resolver = resolver;
    state.doc.byte_swapped = package.byte_swapped;
    state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
    const ValueResult<std::uint32_t> root =
        value_detail::decode_tagged_field(state, tag, *type, 0U, state.doc.value_bytes.size(),
                                          GValueNoIndex, GValueRoleRoot, true, 0U);
    if (!root) {
        return std::unexpected(root.error());
    }
    value_detail::validate_decoded_value(state, *root);
    state.doc.diagnostics = state.diagnostics.items();
    return std::move(state.doc);
}
} // namespace
ValueResult<DecodedPropertyValue>
decode_tagged_property_value(const Package& package, const TaggedPropertyTag& tag,
                             std::span<const std::uint8_t> value_bytes, const ParseLimits& limits) {
    return decode_value_impl(package, tag, value_bytes, limits, nullptr, EnumSchemaResolver{});
}
ValueResult<DecodedPropertyValue> decode_tagged_property_value_with_resolver(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, const EnumSchemaResolver& resolver) {
    return decode_value_impl(package, tag, value_bytes, limits, nullptr, resolver);
}
ValueResult<DecodedPropertyValue> value_detail::decode_tagged_property_value_with_proof(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, property_detail::StrictTaggedStructProof& observer) {
    return decode_value_impl(package, tag, value_bytes, limits, &observer, EnumSchemaResolver{});
}
} // namespace libuasset

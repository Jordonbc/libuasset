// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_detail.h"

#include <optional>
#include <string_view>

#include "format/binary_io.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GEnumSection = "property-enum";
constexpr std::string_view GNoneName = "None";
constexpr std::string_view GByteType = "ByteProperty";

/** True when the package's FCoreObjectVersion permits strong EnumProperty values. */
bool enum_property_gate_open(const DecodeState& state) noexcept {
    const std::optional<std::int32_t> core_version =
        state.versions.custom_version(kCoreObjectVersionKey);
    return !core_version.has_value() || *core_version >= custom_version::kCoreEnumProperties;
}

/** Normalizes a structural read into a property-value diagnostic. */
Error enum_value_error(Error error) {
    if (error.category == ErrorCategory::malformed_structure) {
        error.category = ErrorCategory::malformed_property;
    }
    return error;
}

/** Reads and validates one bare FName reference from the reader. */
ValueResult<NameRef> read_enum_name_ref(DecodeState& state, BinaryReader& reader) {
    NameRef reference{};
    const Status read = reader.read_name_ref(reference);
    if (!read) {
        return std::unexpected(enum_value_error(read.error()));
    }
    const Status valid = state.package.names.validate_reference(reference, state.limits);
    if (!valid) {
        return std::unexpected(enum_value_error(valid.error()));
    }
    return reference;
}

/** Stores the stored entry FName reference and its resolved text on a node. */
Status fill_enum_name(DecodeState& state, std::uint32_t node_index, const NameRef& reference) {
    DecodedValueNode& node = state.doc.nodes[node_index];
    node.has_name_ref = true;
    node.name_ref = reference;
    const ValueResult<std::string> text = state.package.names.resolve_utf8(reference);
    if (!text) {
        return std::unexpected(enum_value_error(text.error()));
    }
    return state.set_text(node.name_text, *text);
}

/** Reads one node's owned name text from the snapshot text pool. */
std::string node_name_text(const DecodeState& state, const DecodedValueNode& node) {
    const ValueTextSpan& span = node.name_text;
    if (span.offset > state.doc.text_pool.size() ||
        span.length > state.doc.text_pool.size() - span.offset) {
        return {};
    }
    return std::string(state.doc.text_pool.data() + span.offset, span.length);
}

/** Validates that a resolved schema matches the declared underlying storage. */
Error enum_storage_mismatch(std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved,
                      "Enum schema underlying width or signedness does not match the property "
                      "descriptor",
                      GEnumSection, offset);
}

/** Resolves an enum node against the optional schema and records diagnostics. */
Status attach_enum_resolution(DecodeState& state, std::uint32_t node_index,
                              const NameRef& reference, const PropertyTypeSpec& type,
                              bool byte_backed, std::uint64_t offset) {
    if (type.children.empty()) {
        state.enum_resolution_failed = true;
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Enum property has no enum type path", GEnumSection,
                                          offset));
    }
    const std::string enum_path = render_property_type(type.children.front());
    const ValueResult<std::optional<EnumUnderlyingStorage>> storage = enum_underlying_storage(type);
    if (!storage) {
        state.enum_resolution_failed = true;
        return std::unexpected(storage.error());
    }
    if (byte_backed &&
        (!storage->has_value() || (*storage)->width != 1U || !(*storage)->is_unsigned)) {
        state.enum_resolution_failed = true;
        return std::unexpected(enum_storage_mismatch(offset));
    }
    if (!state.enum_resolver.present()) {
        if (!storage->has_value()) {
            state.enum_resolution_failed = true;
            return std::unexpected(
                make_error(ErrorCategory::schema_unresolved,
                           "Legacy EnumProperty underlying storage requires a caller enum schema",
                           GEnumSection, offset));
        }
        state.diagnostics.warning(
            ErrorCategory::schema_unresolved,
            "Enum value name is not numerically resolved without an enum schema", GEnumSection,
            true, offset);
        return {};
    }
    const ValueResult<std::optional<EnumSchemaIndex>> resolved_schema =
        resolve_enum_schema(state.enum_resolver, enum_path, offset, state.limits, GEnumSection);
    if (!resolved_schema) {
        state.enum_resolution_failed = true;
        return std::unexpected(resolved_schema.error());
    }
    if (!resolved_schema->has_value()) {
        if (!storage->has_value()) {
            state.enum_resolution_failed = true;
            return std::unexpected(
                make_error(ErrorCategory::schema_unresolved,
                           "Legacy EnumProperty requires a matching caller enum schema",
                           GEnumSection, offset));
        }
        state.diagnostics.warning(
            ErrorCategory::schema_unresolved,
            "Enum value is not numerically resolved because no schema matched its enum path",
            GEnumSection, true, offset);
        return {};
    }
    const EnumSchemaIndex& index = **resolved_schema;
    if (storage->has_value() && (index.storage_width != (*storage)->width ||
                                 index.storage_unsigned != (*storage)->is_unsigned)) {
        state.enum_resolution_failed = true;
        return std::unexpected(enum_storage_mismatch(offset));
    }
    const Status schema_valid = validate_conversion_schema(index, GEnumSection);
    if (!schema_valid) {
        state.enum_resolution_failed = true;
        return std::unexpected(schema_valid.error());
    }
    DecodedValueNode& node = state.doc.nodes[node_index];
    const std::string text = node_name_text(state, node);
    const bool is_none = state.package.names.is_none(reference);
    EnumResolvedValue resolved{};
    resolve_enum_text(text, is_none, index, resolved);
    node.numeric.kind = NumericKind::int64;
    node.numeric.value.i64 = resolved.value;
    node.flags |= GValueFlagEnumResolved;
    if (resolved.resolution == EnumResolution::fallback) {
        state.diagnostics.warning(
            ErrorCategory::schema_unresolved,
            "Stored enum name is unknown; resolved to the schema fallback value", GEnumSection,
            true, offset);
    }
    return {};
}

} // namespace

/** Validates an enum path child (non-empty, not the None sentinel). */
Status validate_enum_type_path(const PropertyTypeSpec& path, std::uint64_t offset) {
    if (path.name.empty() || path.name == GNoneName) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Enum type path is empty or None", GEnumSection, offset));
    }
    return {};
}

/** True for the integer leaf descriptors allowed as an enum underlying type. */
bool is_enum_underlying_type(const PropertyTypeSpec& type) noexcept {
    if (!type.children.empty()) {
        return false;
    }
    if (type.name == GByteType) {
        return true;
    }
    static constexpr std::string_view GIntegralTypes[] = {
        "Int8Property",   "Int16Property",  "IntProperty",   "Int64Property",
        "UInt16Property", "UInt32Property", "UInt64Property"};
    for (const std::string_view name : GIntegralTypes) {
        if (type.name == name) {
            return true;
        }
    }
    return false;
}

/** Maps an integral underlying type name to its declared storage width/signedness. */
ValueResult<std::optional<EnumUnderlyingStorage>>
enum_underlying_storage(const PropertyTypeSpec& type) {
    if (type.name == GByteType) {
        if (type.children.empty()) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "ByteProperty has no enum type path", GEnumSection));
        }
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{1U, true});
    }
    if (type.name != "EnumProperty") {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Property is not an enum or enum-backed byte",
                                          GEnumSection));
    }
    if (type.legacy) {
        return std::optional<EnumUnderlyingStorage>{};
    }
    if (type.children.size() != 2U) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "Modern EnumProperty requires enum path and underlying type children", GEnumSection));
    }
    const std::string_view name = type.children[1].name;
    if (name == GByteType) {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{1U, true});
    }
    if (name == "Int8Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{1U, false});
    }
    if (name == "Int16Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{2U, false});
    }
    if (name == "IntProperty") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{4U, false});
    }
    if (name == "Int64Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{8U, false});
    }
    if (name == "UInt16Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{2U, true});
    }
    if (name == "UInt32Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{4U, true});
    }
    if (name == "UInt64Property") {
        return std::optional<EnumUnderlyingStorage>(EnumUnderlyingStorage{8U, true});
    }
    return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                      "EnumProperty has no supported underlying numeric type",
                                      GEnumSection));
}

ValueResult<std::uint32_t> decode_byte_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role) {
    const std::uint64_t offset = base_offset + reader.position();
    if (type.children.size() > 1U) {
        return std::unexpected(
            state.malformed("ByteProperty type tree has too many children", offset));
    }
    if (type.children.empty()) {
        std::uint8_t byte = 0U;
        const Status read = reader.read_u8(byte);
        if (!read) {
            return std::unexpected(enum_value_error(read.error()));
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, GValueKindUint8, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].byte_value = byte;
        return *created;
    }
    const Status path = validate_enum_type_path(type.children.front(), offset);
    if (!path) {
        return std::unexpected(path.error());
    }
    const ValueResult<NameRef> reference = read_enum_name_ref(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindEnum, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status text = fill_enum_name(state, *created, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    const Status resolved = attach_enum_resolution(state, *created, *reference, type, true, offset);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    return *created;
}

ValueResult<std::uint32_t> decode_enum_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role) {
    const std::uint64_t offset = base_offset + reader.position();
    if (!enum_property_gate_open(state)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "EnumProperty requires FCoreObjectVersion EnumProperties >= 2", GEnumSection, offset));
    }
    if (!type.legacy) {
        if (type.children.size() != 2U) {
            return std::unexpected(
                state.malformed("EnumProperty type tree does not have two children", offset));
        }
        const Status path = validate_enum_type_path(type.children[0], offset);
        if (!path) {
            return std::unexpected(path.error());
        }
        if (!is_enum_underlying_type(type.children[1])) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "EnumProperty underlying type tree child is not an integral type",
                           GEnumSection, offset));
        }
    } else {
        if (type.children.size() > 2U) {
            return std::unexpected(
                state.malformed("Legacy EnumProperty has too many type children", offset));
        }
        if (type.children.empty()) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Legacy EnumProperty has no enum type path",
                                              GEnumSection, offset));
        }
        const Status path = validate_enum_type_path(type.children[0], offset);
        if (!path) {
            return std::unexpected(path.error());
        }
    }
    const ValueResult<NameRef> reference = read_enum_name_ref(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindEnum, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status text = fill_enum_name(state, *created, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    const Status resolved =
        attach_enum_resolution(state, *created, *reference, type, false, offset);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    return *created;
}

} // namespace libuasset::value_detail

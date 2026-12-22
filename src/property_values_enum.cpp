#include "property_values_detail.h"

#include <optional>
#include <string_view>

#include "binary_io.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GEnumSection = "property-enum";
constexpr std::string_view GNoneName = "None";
constexpr std::string_view GByteType = "ByteProperty";

/** True when the package's FCoreObjectVersion permits strong EnumProperty values. */
bool enum_property_gate_open(const DecodeState& state) noexcept {
    const std::optional<std::int32_t> core_version =
        state.versions.custom_version(kCoreObjectVersionKey);
    return !core_version.has_value() ||
           *core_version >= custom_version::kCoreEnumProperties;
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

} // namespace

/** Validates an enum path child (non-empty, not the None sentinel). */
Status validate_enum_type_path(const PropertyTypeSpec& path, std::uint64_t offset) {
    if (path.name.empty() || path.name == GNoneName) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Enum type path is empty or None", GEnumSection,
                                          offset));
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
        "Int8Property", "Int16Property", "IntProperty", "Int64Property",
        "UInt16Property", "UInt32Property", "UInt64Property"};
    for (const std::string_view name : GIntegralTypes) {
        if (type.name == name) {
            return true;
        }
    }
    return false;
}

ValueResult<std::uint32_t> decode_byte_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t offset = base_offset + reader.position();
    if (type.children.size() > 1U) {
        return std::unexpected(state.malformed("ByteProperty type tree has too many children",
                                                offset));
    }
    if (type.children.empty()) {
        std::uint8_t byte = 0U;
        const Status read = reader.read_u8(byte);
        if (!read) {
            return std::unexpected(enum_value_error(read.error()));
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, LU_VALUE_UINT8, role, 0);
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
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_ENUM, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status text = fill_enum_name(state, *created, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    return *created;
}

ValueResult<std::uint32_t> decode_enum_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t offset = base_offset + reader.position();
    if (!enum_property_gate_open(state)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "EnumProperty requires FCoreObjectVersion EnumProperties >= 2", GEnumSection, offset));
    }
    if (!type.legacy) {
        if (type.children.size() != 2U) {
            return std::unexpected(state.malformed(
                "EnumProperty type tree does not have two children", offset));
        }
        const Status path = validate_enum_type_path(type.children[0], offset);
        if (!path) {
            return std::unexpected(path.error());
        }
        if (!is_enum_underlying_type(type.children[1])) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "EnumProperty underlying type tree child is not an integral type", GEnumSection,
                offset));
        }
    } else if (type.children.size() > 2U) {
        return std::unexpected(state.malformed("Legacy EnumProperty has too many type children",
                                                offset));
    }
    const ValueResult<NameRef> reference = read_enum_name_ref(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, LU_VALUE_ENUM, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status text = fill_enum_name(state, *created, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    return *created;
}

} // namespace libuasset::value_detail

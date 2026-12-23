#include "property_values_convert_internal.h"

#include <cstring>
#include <string>
#include <string_view>

namespace libuasset::value_detail {
namespace {

constexpr const char* GEnumConvertSection = "property-convert";

/** Builds a schema-unresolved conversion error at the node offset. */
Error enum_unresolved(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved, message, GEnumConvertSection, offset);
}

/** Resolves and validates the schema for one enum/byte descriptor. */
Status resolve_conversion_schema(const ConvertContext& context,
                                 const PropertyTypeSpec& descriptor, std::uint64_t offset,
                                 EnumSchemaIndex& index, bool require_schema = true) {
    if (!context.enum_resolver.present()) {
        if (!require_schema) {
            return {};
        }
        return std::unexpected(
            enum_unresolved("Enum/byte conversion requires a resolved enum schema", offset));
    }
    if (descriptor.children.empty()) {
        return std::unexpected(
            enum_unresolved("Enum/byte descriptor has no enum type path", offset));
    }
    const ValueResult<std::optional<EnumUnderlyingStorage>> storage =
        enum_underlying_storage(descriptor);
    if (!storage) {
        return std::unexpected(storage.error());
    }
    const std::string enum_path = render_property_type(descriptor.children.front());
    const ValueResult<std::optional<EnumSchemaIndex>> schema = resolve_enum_schema(
        context.enum_resolver, enum_path, offset, context.limits, GEnumConvertSection);
    if (!schema) {
        return std::unexpected(schema.error());
    }
    if (!schema->has_value()) {
        if (!require_schema) {
            return {};
        }
        return std::unexpected(
            enum_unresolved("Enum schema resolver did not return a schema for the enum path",
                            offset));
    }
    index = **schema;
    if (storage->has_value() &&
        (index.storage_width != (*storage)->width ||
         index.storage_unsigned != (*storage)->is_unsigned)) {
        return std::unexpected(enum_unresolved(
            "Enum schema underlying width or signedness does not match the property descriptor",
            offset));
    }
    const Status valid = validate_conversion_schema(index, GEnumConvertSection);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    return {};
}

/** Compares type-tree names and nested path children structurally. */
bool type_tree_equal(const PropertyTypeSpec& left, const PropertyTypeSpec& right) {
    if (left.name != right.name || left.children.size() != right.children.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < left.children.size(); ++index) {
        if (!type_tree_equal(left.children[index], right.children[index])) {
            return false;
        }
    }
    return true;
}

/** Builds the descriptor-mismatch conversion error. */
Error descriptor_mismatch(std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved,
                      "Byte/enum descriptor change requires a resolved enum schema",
                      GEnumConvertSection, offset);
}

/** Reads one node's owned name text from the converted document text pool. */
Status read_node_text(const ConvertContext& context, const DecodedValueNode& node,
                      std::string& out) {
    const ValueTextSpan& span = node.name_text;
    if (span.offset > context.document.text_pool.size() ||
        span.length > context.document.text_pool.size() - span.offset) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Enum node text span is invalid",
                                          GEnumConvertSection));
    }
    out.assign(context.document.text_pool.data() + span.offset, span.length);
    return {};
}

/** Extracts stored integer bits and signed interpretation from a numeric node. */
Status extract_integer_bits(const DecodedValueNode& node, std::uint64_t& raw_bits,
                            std::int64_t& stored_value, bool& stored_unsigned,
                            bool& stored_negative) {
    stored_unsigned = false;
    stored_negative = false;
    if (node.kind == LU_VALUE_UINT8) {
        raw_bits = node.byte_value;
        stored_value = static_cast<std::int64_t>(node.byte_value);
        stored_unsigned = true;
        return {};
    }
    switch (node.numeric.kind) {
    case LU_NUMERIC_INT8:
        stored_value = node.numeric.value.i8;
        raw_bits = static_cast<std::uint8_t>(node.numeric.value.i8);
        stored_negative = node.numeric.value.i8 < 0;
        return {};
    case LU_NUMERIC_INT16:
        stored_value = node.numeric.value.i16;
        raw_bits = static_cast<std::uint16_t>(node.numeric.value.i16);
        stored_negative = node.numeric.value.i16 < 0;
        return {};
    case LU_NUMERIC_INT32:
        stored_value = node.numeric.value.i32;
        raw_bits = static_cast<std::uint32_t>(node.numeric.value.i32);
        stored_negative = node.numeric.value.i32 < 0;
        return {};
    case LU_NUMERIC_INT64:
        stored_value = node.numeric.value.i64;
        raw_bits = static_cast<std::uint64_t>(node.numeric.value.i64);
        stored_negative = node.numeric.value.i64 < 0;
        return {};
    case LU_NUMERIC_UINT16:
        raw_bits = node.numeric.value.u16;
        stored_value = static_cast<std::int64_t>(raw_bits);
        stored_unsigned = true;
        return {};
    case LU_NUMERIC_UINT32:
        raw_bits = node.numeric.value.u32;
        stored_value = static_cast<std::int64_t>(raw_bits);
        stored_unsigned = true;
        return {};
    case LU_NUMERIC_UINT64:
        raw_bits = node.numeric.value.u64;
        std::memcpy(&stored_value, &raw_bits, sizeof(stored_value));
        stored_unsigned = true;
        return {};
    default:
        return std::unexpected(enum_unresolved(
            "Stored value is not an integer numeric value for enum conversion",
            node.value_offset));
    }
}

} // namespace

bool is_enum_descriptor(const PropertyTypeSpec& type) noexcept {
    return type.name == "EnumProperty" ||
           (type.name == "ByteProperty" && !type.children.empty());
}

Status validate_enum_noop_conversion(const ConvertContext& context,
                                     const PropertyTypeSpec& stored,
                                     const PropertyTypeSpec& destination,
                                     std::uint64_t offset) {
    if (stored.name == "ByteProperty") {
        if (stored.children.size() != 1U || destination.children.size() != 1U ||
            !type_tree_equal(stored.children[0], destination.children[0])) {
            return std::unexpected(descriptor_mismatch(offset));
        }
        EnumSchemaIndex index;
        return resolve_conversion_schema(context, destination, offset, index, false);
    }
    if (stored.children.empty() || destination.children.empty() ||
        !type_tree_equal(stored.children[0], destination.children[0])) {
        return std::unexpected(descriptor_mismatch(offset));
    }
    if (stored.legacy != destination.legacy) {
        return std::unexpected(descriptor_mismatch(offset));
    }
    if (stored.legacy) {
        if (stored.children.size() > 2U || destination.children.size() > 2U) {
            return std::unexpected(descriptor_mismatch(offset));
        }
        EnumSchemaIndex index;
        return resolve_conversion_schema(context, destination, offset, index, true);
    }
    if (stored.children.size() != 2U || destination.children.size() != 2U ||
        !type_tree_equal(stored.children[1], destination.children[1])) {
        return std::unexpected(descriptor_mismatch(offset));
    }
    EnumSchemaIndex index;
    return resolve_conversion_schema(context, destination, offset, index, false);
}

Status convert_enum_to_numeric(ConvertContext const& context, DecodedValueNode& node,
                               const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                               bool& changed) {
    changed = false;
    if (node.kind != LU_VALUE_ENUM) {
        return std::unexpected(
            enum_unresolved("Stored node is not an enum name value", node.value_offset));
    }
    EnumSchemaIndex index;
    const Status schema = resolve_conversion_schema(context, stored, node.value_offset, index);
    if (!schema) {
        return schema;
    }
    std::string text;
    const Status text_status = read_node_text(context, node, text);
    if (!text_status) {
        return text_status;
    }
    const bool is_none = node.has_name_ref && context.package.names.is_none(node.name_ref);
    lu_enum_resolved_value resolved{};
    resolve_enum_text(text, is_none, index, resolved);
    if (resolved.resolution == LU_ENUM_RESOLUTION_FALLBACK) {
        context.warn_lossy("Enum name conversion resolved to the schema fallback value",
                           node.value_offset);
    }
    node.numeric.kind = LU_NUMERIC_INT64;
    node.numeric.value.i64 = resolved.value;
    node.kind = LU_VALUE_INT64;
    bool target_changed = false;
    NumericSpec target;
    if (numeric_spec_for_name(destination.name, target)) {
        const Status numeric = convert_numeric(context, node, target, target_changed);
        if (!numeric) {
            return numeric;
        }
    } else if (destination.name == "ByteProperty" && destination.children.empty()) {
        const Status byte = convert_to_plain_byte(context, node, target_changed);
        if (!byte) {
            return byte;
        }
    } else {
        return std::unexpected(
            enum_unresolved("Enum conversion destination is not numeric or plain byte",
                            node.value_offset));
    }
    node.has_name_ref = false;
    node.name_ref = {};
    node.flags |= LU_VALUE_FLAG_CONVERTED;
    node.flags &= ~static_cast<std::uint32_t>(LU_VALUE_FLAG_ENUM_RESOLVED);
    changed = true;
    return {};
}

Status convert_numeric_to_enum(ConvertContext const& context, DecodedValueNode& node,
                               const PropertyTypeSpec& destination, bool& changed) {
    changed = false;
    EnumSchemaIndex index;
    const Status schema = resolve_conversion_schema(context, destination, node.value_offset, index);
    if (!schema) {
        return schema;
    }
    std::uint64_t raw_bits = 0U;
    std::int64_t stored_value = 0;
    bool stored_unsigned = false;
    bool stored_negative = false;
    const Status extracted = extract_integer_bits(node, raw_bits, stored_value, stored_unsigned,
                                                  stored_negative);
    if (!extracted) {
        return extracted;
    }
    const lu_enum_numeric_conversion_result result =
        convert_numeric_value(index, raw_bits, stored_value, stored_unsigned, stored_negative);
    if (result.resolution == LU_ENUM_RESOLUTION_FALLBACK) {
        if (result.warning == LU_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO) {
            context.warn_lossy("Flag enum conversion used the zero fallback for an invalid value",
                               node.value_offset);
        } else {
            context.warn_lossy(
                "Enum conversion used the schema maximum fallback for an invalid value",
                node.value_offset);
        }
    }
    node.kind = LU_VALUE_ENUM;
    node.numeric.kind = LU_NUMERIC_INT64;
    node.numeric.value.i64 = result.value;
    node.has_name_ref = false;
    node.name_ref = {};
    node.name_text = {};
    node.flags |= LU_VALUE_FLAG_ENUM_RESOLVED;
    node.flags |= LU_VALUE_FLAG_CONVERTED;
    changed = true;
    return {};
}

} // namespace libuasset::value_detail

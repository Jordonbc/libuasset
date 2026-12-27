// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_convert_internal.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "format/binary_types.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GConvertSection = "property-convert";
constexpr int GFloatPrecisionBits = 24;
constexpr int GDoublePrecisionBits = 53;
constexpr std::size_t GBitsPerByte = 8U;
constexpr std::size_t GWideBytes = 8U;
constexpr std::size_t GByteBytes = 1U;
constexpr std::size_t GShortBytes = 2U;
constexpr std::size_t GWordBytes = 4U;
} // namespace

/** Maps a property type name to its numeric target descriptor. */
bool numeric_spec_for_name(std::string_view name, NumericSpec& out) noexcept {
    struct Entry {
        std::string_view name;
        NumericSpec spec;
    };
    static constexpr Entry GEntries[] = {
        {"Int8Property", {NumericKind::int8, GValueKindInt8, GByteBytes, true, false}},
        {"Int16Property", {NumericKind::int16, GValueKindInt16, GShortBytes, true, false}},
        {"IntProperty", {NumericKind::int32, GValueKindInt32, GWordBytes, true, false}},
        {"Int64Property", {NumericKind::int64, GValueKindInt64, GWideBytes, true, false}},
        {"UInt16Property", {NumericKind::uint16, GValueKindUint16, GShortBytes, false, false}},
        {"UInt32Property", {NumericKind::uint32, GValueKindUint32, GWordBytes, false, false}},
        {"UInt64Property", {NumericKind::uint64, GValueKindUint64, GWideBytes, false, false}},
        {"FloatProperty", {NumericKind::float32, GValueKindFloat, GWordBytes, true, true}},
        {"DoubleProperty", {NumericKind::float64, GValueKindDouble, GWideBytes, true, true}}};
    for (const Entry& entry : GEntries) {
        if (entry.name == name) {
            out = entry.spec;
            return true;
        }
    }
    return false;
}

namespace {

/** True for any numeric property type name. */
bool is_numeric_type(std::string_view name) noexcept {
    NumericSpec spec;
    return numeric_spec_for_name(name, spec);
}

/** True for the string/text property types accepted by load conversion. */
bool is_string_source_type(std::string_view name) noexcept {
    return name == "StrProperty" || name == "Utf8StrProperty" || name == "AnsiStrProperty" ||
           name == "TextProperty" || name == "NameProperty";
}

/** True for destination string-like property type names. */
bool is_string_destination_type(std::string_view name) noexcept {
    return name == "StrProperty" || name == "Utf8StrProperty" || name == "AnsiStrProperty" ||
           name == "NameProperty" || name == "TextProperty";
}

/** True for container property type names supported recursively. */
bool is_container_type(std::string_view name) noexcept {
    return name == "ArrayProperty" || name == "SetProperty" || name == "MapProperty" ||
           name == "OptionalProperty";
}

/** Reads a text span from the document text pool. */
bool read_span(const DecodedPropertyValue& document, const ValueTextSpan& span, std::string& out) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return false;
    }
    out.assign(document.text_pool.data() + span.offset, span.length);
    return true;
}

/** True when a stored span equals an expected literal. */
bool span_equals(const DecodedPropertyValue& document, const ValueTextSpan& span,
                 std::string_view expected) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset || span.length != expected.size()) {
        return false;
    }
    return std::equal(expected.begin(), expected.end(), document.text_pool.begin() + span.offset);
}

/** Computes the unsigned magnitude of a signed value without overflow. */
std::uint64_t signed_magnitude(std::int64_t value) noexcept {
    if (value >= 0) {
        return static_cast<std::uint64_t>(value);
    }
    return static_cast<std::uint64_t>(-(value + 1)) + 1U;
}

/** Returns the bit mask for an integer destination width. */
std::uint64_t width_mask(std::size_t width) noexcept {
    if (width >= GWideBytes) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return (static_cast<std::uint64_t>(1U) << (width * GBitsPerByte)) - 1U;
}

/** Returns the number of significant odd bits in a magnitude (at least one). */
int odd_significant_bits(std::uint64_t magnitude) noexcept {
    if (magnitude == 0U) {
        return 1;
    }
    while ((magnitude & 1U) == 0U) {
        magnitude >>= 1U;
    }
    int bits = 0;
    while (magnitude != 0U) {
        ++bits;
        magnitude >>= 1U;
    }
    return bits;
}

/** Assigns an integer result to a numeric union member. */
void assign_signed(NumericSpec const& spec, std::uint64_t magnitude, bool negative,
                   NumericValue& out) noexcept {
    const std::uint64_t mask = width_mask(spec.width);
    const std::uint64_t bits = negative ? ((~magnitude + 1U) & mask) : (magnitude & mask);
    out.kind = spec.kind;
    switch (spec.kind) {
    case NumericKind::int8:
        out.value.i8 = static_cast<std::int8_t>(bits);
        break;
    case NumericKind::int16:
        out.value.i16 = static_cast<std::int16_t>(bits);
        break;
    case NumericKind::int32:
        out.value.i32 = static_cast<std::int32_t>(bits);
        break;
    case NumericKind::int64:
        out.value.i64 = static_cast<std::int64_t>(bits);
        break;
    default:
        break;
    }
}

/** Assigns an unsigned integer result to a numeric union member. */
void assign_unsigned(ConvertContext const& context, NumericSpec const& spec,
                     std::uint64_t magnitude, bool negative, NumericValue& out) noexcept {
    const std::uint64_t mask = width_mask(spec.width);
    const std::uint64_t bits = negative ? ((~magnitude + 1U) & mask) : (magnitude & mask);
    out.kind = spec.kind;
    switch (spec.kind) {
    case NumericKind::uint16:
        out.value.u16 = static_cast<std::uint16_t>(bits);
        break;
    case NumericKind::uint32:
        out.value.u32 = static_cast<std::uint32_t>(bits);
        break;
    case NumericKind::uint64:
        out.value.u64 = bits;
        break;
    default:
        (void)context;
        break;
    }
}

/** Source value extracted from a scalar node for conversion. */
struct NumberSource {
    bool signed_integer = false;
    bool unsigned_integer = false;
    bool floating = false;
    std::int64_t signed_value = 0;
    std::uint64_t unsigned_value = 0;
    double floating_value = 0.0;
};

/** Extracts a scalar source value from a numeric or plain-byte node. */
bool extract_number(const DecodedValueNode& node, NumberSource& out) noexcept {
    out = {};
    if (node.kind == GValueKindUint8) {
        out.unsigned_integer = true;
        out.unsigned_value = node.byte_value;
        return true;
    }
    switch (node.numeric.kind) {
    case NumericKind::int8:
        out.signed_integer = true;
        out.signed_value = node.numeric.value.i8;
        return true;
    case NumericKind::int16:
        out.signed_integer = true;
        out.signed_value = node.numeric.value.i16;
        return true;
    case NumericKind::int32:
        out.signed_integer = true;
        out.signed_value = node.numeric.value.i32;
        return true;
    case NumericKind::int64:
        out.signed_integer = true;
        out.signed_value = node.numeric.value.i64;
        return true;
    case NumericKind::uint16:
        out.unsigned_integer = true;
        out.unsigned_value = node.numeric.value.u16;
        return true;
    case NumericKind::uint32:
        out.unsigned_integer = true;
        out.unsigned_value = node.numeric.value.u32;
        return true;
    case NumericKind::uint64:
        out.unsigned_integer = true;
        out.unsigned_value = node.numeric.value.u64;
        return true;
    case NumericKind::float32:
        out.floating = true;
        out.floating_value = static_cast<double>(node.numeric.value.f32);
        return true;
    case NumericKind::float64:
        out.floating = true;
        out.floating_value = node.numeric.value.f64;
        return true;
    default:
        return false;
    }
}

} // namespace

/** Converts the current numeric node to a numeric destination type. */
Status convert_numeric(ConvertContext const& context, DecodedValueNode& node,
                       const NumericSpec& destination, bool& changed) {
    NumberSource source;
    if (!extract_number(node, source)) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Stored node is not a numeric value", GConvertSection,
                                          node.value_offset));
    }
    changed = true;
    if (destination.is_floating) {
        if (source.floating) {
            const double value = source.floating_value;
            if (destination.kind == NumericKind::float32) {
                const float narrowed = static_cast<float>(value);
                if (std::isnan(value)) {
                    context.warn_lossy("NaN payload mapping during floating conversion",
                                       node.value_offset);
                } else if (std::isfinite(value) && static_cast<double>(narrowed) != value) {
                    context.warn_lossy("Floating conversion loses precision", node.value_offset);
                }
                node.numeric.kind = NumericKind::float32;
                node.numeric.value.f32 = narrowed;
            } else {
                if (std::isnan(value)) {
                    context.warn_lossy("NaN payload mapping during floating conversion",
                                       node.value_offset);
                }
                node.numeric.kind = NumericKind::float64;
                node.numeric.value.f64 = value;
            }
            node.kind = destination.node_kind;
            return {};
        }
        const bool negative = source.signed_integer && source.signed_value < 0;
        const std::uint64_t magnitude =
            source.signed_integer ? signed_magnitude(source.signed_value) : source.unsigned_value;
        const int precision =
            destination.kind == NumericKind::float32 ? GFloatPrecisionBits : GDoublePrecisionBits;
        if (odd_significant_bits(magnitude) > precision) {
            context.warn_lossy("Integer conversion to floating type loses precision",
                               node.value_offset);
        }
        const double converted = source.signed_integer ? static_cast<double>(source.signed_value)
                                                       : static_cast<double>(source.unsigned_value);
        (void)negative;
        if (destination.kind == NumericKind::float32) {
            node.numeric.kind = NumericKind::float32;
            node.numeric.value.f32 = static_cast<float>(converted);
        } else {
            node.numeric.kind = NumericKind::float64;
            node.numeric.value.f64 = converted;
        }
        node.kind = destination.node_kind;
        return {};
    }

    if (source.floating) {
        const double value = source.floating_value;
        if (!std::isfinite(value)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Non-finite floating value cannot be converted to an integer",
                           GConvertSection, node.value_offset));
        }
        const double truncated = std::trunc(value);
        if (truncated != value) {
            context.warn_lossy("Floating conversion to integer truncates a fractional value",
                               node.value_offset);
        }
        const int bits = static_cast<int>(destination.width * GBitsPerByte);
        const long double wide = static_cast<long double>(truncated);
        long double minimum = 0.0L;
        long double maximum = 0.0L;
        if (destination.is_signed) {
            maximum = std::ldexp(1.0L, bits - 1) - 1.0L;
            minimum = -std::ldexp(1.0L, bits - 1);
        } else {
            maximum = std::ldexp(1.0L, bits) - 1.0L;
            minimum = 0.0L;
        }
        long double clamped = wide;
        if (clamped < minimum) {
            clamped = minimum;
            context.warn_lossy("Floating conversion clamped to the integer minimum",
                               node.value_offset);
        } else if (clamped > maximum) {
            clamped = maximum;
            context.warn_lossy("Floating conversion clamped to the integer maximum",
                               node.value_offset);
        }
        if (destination.is_signed) {
            const bool negative = clamped < 0.0L;
            const std::uint64_t magnitude = negative ? static_cast<std::uint64_t>(-clamped)
                                                     : static_cast<std::uint64_t>(clamped);
            assign_signed(destination, magnitude, negative, node.numeric);
        } else {
            assign_unsigned(context, destination, static_cast<std::uint64_t>(clamped), false,
                            node.numeric);
        }
        node.kind = destination.node_kind;
        return {};
    }

    const bool negative = source.signed_integer && source.signed_value < 0;
    const std::uint64_t magnitude =
        source.signed_integer ? signed_magnitude(source.signed_value) : source.unsigned_value;
    if (negative && !destination.is_signed) {
        context.warn_lossy("Negative signed value converted to an unsigned type",
                           node.value_offset);
    }
    const std::size_t width_bits = destination.width * GBitsPerByte;
    bool fits = true;
    if (destination.is_signed) {
        const std::uint64_t max_positive =
            (static_cast<std::uint64_t>(1U) << (width_bits - 1U)) - 1U;
        const std::uint64_t max_negative = static_cast<std::uint64_t>(1U) << (width_bits - 1U);
        fits = negative ? magnitude <= max_negative : magnitude <= max_positive;
    } else {
        fits = magnitude <= width_mask(destination.width);
    }
    if (!fits) {
        context.warn_lossy("Integer conversion loses data at the destination width",
                           node.value_offset);
    }
    if (destination.is_signed) {
        assign_signed(destination, magnitude, negative, node.numeric);
    } else {
        assign_unsigned(context, destination, magnitude, negative, node.numeric);
    }
    node.kind = destination.node_kind;
    return {};
}

/** Converts a numeric or plain-byte node to plain ByteProperty (uint8). */
Status convert_to_plain_byte(ConvertContext const& context, DecodedValueNode& node, bool& changed) {
    NumberSource source;
    if (!extract_number(node, source)) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Stored value cannot convert to a plain byte",
                                          GConvertSection, node.value_offset));
    }
    changed = true;
    if (source.floating) {
        if (!std::isfinite(source.floating_value)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Non-finite floating value cannot be converted to a byte",
                           GConvertSection, node.value_offset));
        }
        const double truncated = std::trunc(source.floating_value);
        if (truncated != source.floating_value || truncated < 0.0 || truncated > 255.0) {
            context.warn_lossy("Floating conversion to byte truncates or clamps",
                               node.value_offset);
        }
        const double clamped = truncated < 0.0 ? 0.0 : (truncated > 255.0 ? 255.0 : truncated);
        node.byte_value = static_cast<std::uint8_t>(clamped);
    } else {
        const bool negative = source.signed_integer && source.signed_value < 0;
        const std::uint64_t magnitude =
            source.signed_integer ? signed_magnitude(source.signed_value) : source.unsigned_value;
        if (negative || magnitude > 255U) {
            context.warn_lossy("Integer conversion to byte loses data", node.value_offset);
        }
        const std::uint64_t bits = negative ? ((~magnitude + 1U) & 0xFFU) : (magnitude & 0xFFU);
        node.byte_value = static_cast<std::uint8_t>(bits);
    }
    node.kind = GValueKindUint8;
    node.flags |= GValueFlagConverted;
    return {};
}

namespace {

/** Extracts the source text of a string/name/text node. */
Status extract_node_text(ConvertContext const& context, const DecodedValueNode& node,
                         std::string& out) {
    if (node.kind == GValueKindFstring || node.kind == GValueKindUtf8String ||
        node.kind == GValueKindAnsiString) {
        if (!read_span(context.document, node.string_text, out)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "String node text span is invalid", GConvertSection));
        }
        return {};
    }
    if (node.kind == GValueKindName || node.kind == GValueKindEnum) {
        if (!read_span(context.document, node.name_text, out)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Name node text span is invalid", GConvertSection));
        }
        return {};
    }
    if (node.kind == GValueKindText) {
        std::uint32_t child = node.first_child;
        while (child != GValueNoIndex) {
            const DecodedValueNode& field = context.document.nodes[child];
            if (span_equals(context.document, field.property_name_text, "SourceString") ||
                span_equals(context.document, field.property_name_text, "CultureInvariantString")) {
                if (!read_span(context.document, field.string_text, out)) {
                    return std::unexpected(make_error(ErrorCategory::internal_error,
                                                      "FText source text span is invalid",
                                                      GConvertSection));
                }
                return {};
            }
            child = field.next_sibling;
        }
        if (node.text_history == -1) {
            out.clear();
            return {};
        }
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "FText conversion requires a Base or None source string",
                                          GConvertSection, node.value_offset));
    }
    return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                      "Stored node does not carry a convertible string",
                                      GConvertSection, node.value_offset));
}

/** True when every byte is printable ASCII (<= 0x7F). */
bool is_ascii_text(std::string_view text) noexcept {
    for (const char value : text) {
        if (static_cast<unsigned char>(value) > 0x7FU) {
            return false;
        }
    }
    return true;
}

/** Converts a string/name/text source node to a destination string type. */
Status convert_string(ConvertContext const& context, DecodedValueNode& node,
                      const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                      bool& changed) {
    if (!destination.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "String destination type has unexpected children",
                                          GConvertSection));
    }
    std::string text;
    const Status extracted = extract_node_text(context, node, text);
    if (!extracted) {
        return extracted;
    }
    changed = true;
    node.flags |= GValueFlagConverted;
    if (destination.name == "StrProperty") {
        const bool raw_ansi_source =
            stored.name == "AnsiStrProperty" ||
            (node.kind == GValueKindFstring && node.string_form == GValueStringFormAnsi);
        node.kind = GValueKindFstring;
        node.string_form = raw_ansi_source       ? GValueStringFormAnsi
                           : is_ascii_text(text) ? GValueStringFormAnsi
                                                 : GValueStringFormUtf16;
        node.string_units = text.size();
        node.string_swapped = 0U;
        return context.set_text(node.string_text, text);
    }
    if (destination.name == "Utf8StrProperty") {
        const ValueResult<std::u16string> validated = utf8_to_utf16(text);
        if (!validated) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "String bytes are not valid UTF-8 for Utf8StrProperty conversion",
                           GConvertSection, node.value_offset));
        }
        node.kind = GValueKindUtf8String;
        node.string_form = GValueStringFormUtf8;
        node.string_units = text.size();
        node.string_swapped = 0U;
        return context.set_text(node.string_text, text);
    }
    if (destination.name == "AnsiStrProperty") {
        const bool raw_ansi_source =
            stored.name == "AnsiStrProperty" ||
            (node.kind == GValueKindFstring && node.string_form == GValueStringFormAnsi);
        if (!raw_ansi_source && !is_ascii_text(text)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "ANSI conversion of non-ASCII text requires a codepage", GConvertSection,
                           node.value_offset));
        }
        node.kind = GValueKindAnsiString;
        node.string_form = GValueStringFormAnsiCompact;
        node.string_units = text.size();
        node.string_swapped = 0U;
        return context.set_text(node.string_text, text);
    }
    if (destination.name == "NameProperty") {
        node.kind = GValueKindName;
        node.has_name_ref = false;
        node.name_ref = {};
        return context.set_text(node.name_text, text);
    }
    if (destination.name == "TextProperty") {
        node.kind = GValueKindText;
        node.has_text_history = 1U;
        node.text_history = -1;
        node.text_flags = 0U;
        node.first_child = GValueNoIndex;
        return context.set_text(node.string_text, text);
    }
    return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                      "Destination string type conversion is not supported",
                                      GConvertSection, node.value_offset));
}

} // namespace

Status convert_node(ConvertContext const& context, std::uint32_t node_index,
                    const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                    std::size_t depth, bool& changed) {
    changed = false;
    if (depth > effective_max_value_depth(context.limits)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Conversion nesting exceeds the depth limit",
                                          GConvertSection));
    }
    if (node_index >= context.document.nodes.size()) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Conversion node index is invalid", GConvertSection));
    }
    DecodedValueNode& node = context.document.nodes[node_index];
    const bool byte_descriptor_change = stored.name == "ByteProperty" &&
                                        destination.name == "ByteProperty" &&
                                        (stored.children.empty() != destination.children.empty());
    if (stored.name == destination.name && !is_container_type(stored.name) &&
        stored.name != "StructProperty" && !byte_descriptor_change) {
        if (stored.name == "ByteProperty" || stored.name == "EnumProperty") {
            const Status valid =
                validate_enum_noop_conversion(context, stored, destination, node.value_offset);
            if (!valid) {
                return valid;
            }
        }
        return {};
    }
    if (is_enum_descriptor(stored) &&
        (is_numeric_type(destination.name) ||
         (destination.name == "ByteProperty" && destination.children.empty()))) {
        bool enum_changed = false;
        const Status status =
            convert_enum_to_numeric(context, node, stored, destination, enum_changed);
        if (!status) {
            return status;
        }
        const Status type_status = context.set_type_text(node, destination);
        if (!type_status) {
            return type_status;
        }
        changed = enum_changed;
        return {};
    }
    if ((is_numeric_type(stored.name) ||
         (stored.name == "ByteProperty" && stored.children.empty())) &&
        is_enum_descriptor(destination)) {
        bool enum_changed = false;
        const Status status = convert_numeric_to_enum(context, node, destination, enum_changed);
        if (!status) {
            return status;
        }
        const Status type_status = context.set_type_text(node, destination);
        if (!type_status) {
            return type_status;
        }
        changed = enum_changed;
        return {};
    }
    if (is_container_type(stored.name)) {
        if (stored.name != destination.name) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Container kind conversion requires a schema",
                                              GConvertSection, node.value_offset));
        }
        bool children_changed = false;
        const Status status = convert_container_node(context, node_index, stored, destination,
                                                     depth, children_changed);
        if (!status) {
            return status;
        }
        const Status type_status = context.set_type_text(node, destination);
        if (!type_status) {
            return type_status;
        }
        if (children_changed) {
            node.flags |= GValueFlagConverted;
        }
        changed = children_changed;
        return {};
    }
    if (stored.name == "StructProperty") {
        if (destination.name == "StructProperty") {
            bool struct_changed = false;
            const Status status =
                convert_struct(context, node_index, stored, destination, struct_changed);
            if (!status) {
                return status;
            }
            const Status type_status = context.set_type_text(node, destination);
            if (!type_status) {
                return type_status;
            }
            changed = struct_changed;
            return {};
        }
        std::string struct_name;
        if (struct_type_name(stored, struct_name) &&
            (struct_name == "Text" || struct_name == "FText") && node.kind == GValueKindText &&
            is_string_destination_type(destination.name)) {
            const Status status = convert_string(context, node, stored, destination, changed);
            if (!status) {
                return status;
            }
            return context.set_type_text(node, destination);
        }
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct conversion requires a matching schema",
                                          GConvertSection, node.value_offset));
    }
    if (is_string_source_type(stored.name) && is_string_destination_type(destination.name)) {
        const Status status = convert_string(context, node, stored, destination, changed);
        if (!status) {
            return status;
        }
        return context.set_type_text(node, destination);
    }
    if (is_numeric_type(stored.name) || stored.name == "ByteProperty") {
        if (is_numeric_type(destination.name)) {
            NumericSpec target;
            (void)numeric_spec_for_name(destination.name, target);
            bool numeric_changed = false;
            const Status status = convert_numeric(context, node, target, numeric_changed);
            if (!status) {
                return status;
            }
            if (numeric_changed) {
                node.flags |= GValueFlagConverted;
            }
            const Status type_status = context.set_type_text(node, destination);
            if (!type_status) {
                return type_status;
            }
            changed = numeric_changed;
            return {};
        }
        if (destination.name == "ByteProperty" && destination.children.empty()) {
            bool byte_changed = false;
            const Status status = convert_to_plain_byte(context, node, byte_changed);
            if (!status) {
                return status;
            }
            const Status type_status = context.set_type_text(node, destination);
            if (!type_status) {
                return type_status;
            }
            changed = byte_changed;
            return {};
        }
    }
    if (destination.name == "NameProperty" && is_string_destination_type(stored.name)) {
        const Status status = convert_string(context, node, stored, destination, changed);
        if (!status) {
            return status;
        }
        return context.set_type_text(node, destination);
    }
    return std::unexpected(
        make_error(ErrorCategory::schema_unresolved,
                   "No supported load-time conversion exists for these property types",
                   GConvertSection, node.value_offset));
}

Status convert_decoded_value(const Package& package, DecodedPropertyValue& document,
                             const PropertyTypeSpec& stored_type,
                             const PropertyTypeSpec& destination_type,
                             const EnumSchemaResolver& enum_resolver, Diagnostics& diagnostics) {
    if (document.nodes.empty()) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Decoded value tree is empty", GConvertSection));
    }
    ConvertContext context{package, document, diagnostics, enum_resolver, package.limits};
    bool changed = false;
    const Status status = convert_node(context, 0U, stored_type, destination_type, 0U, changed);
    if (!status) {
        return status;
    }
    if (changed) {
        document.nodes[0].flags |= GValueFlagConverted;
    }
    return {};
}

} // namespace libuasset::value_detail

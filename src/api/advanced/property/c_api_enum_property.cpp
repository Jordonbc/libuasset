// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/enum_property.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "property/numeric_scalar_codec.h"
#include "schema/enum_schema.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* GSection = "stored-enum";
constexpr size_t GEnumNameWidth = sizeof(int32_t) * 2;
constexpr uint32_t GPlainByte = 0;

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

uasset_name_ref public_name(const NameRef& name) noexcept {
    return uasset_name_ref{name.index, name.number};
}

uint32_t public_enum_resolution(EnumResolution resolution) noexcept {
    switch (resolution) {
    case EnumResolution::member:
        return UASSET_ENUM_RESOLUTION_MEMBER;
    case EnumResolution::bitfield:
        return UASSET_ENUM_RESOLUTION_BITFIELD;
    case EnumResolution::none:
        return UASSET_ENUM_RESOLUTION_NONE;
    case EnumResolution::fallback:
        return UASSET_ENUM_RESOLUTION_FALLBACK;
    }
    return UASSET_ENUM_RESOLUTION_FALLBACK;
}

uint32_t public_enum_warning(EnumConversionWarning warning) noexcept {
    switch (warning) {
    case EnumConversionWarning::none:
        return UASSET_ENUM_CONVERSION_WARNING_NONE;
    case EnumConversionWarning::invalid_non_flag_maximum:
        return UASSET_ENUM_CONVERSION_WARNING_INVALID_NON_FLAG_MAXIMUM;
    case EnumConversionWarning::invalid_flag_zero:
        return UASSET_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO;
    }
    return UASSET_ENUM_CONVERSION_WARNING_NONE;
}

bool integral_leaf(const TypeNameNode& type) {
    if (type.name.number != 0 || !type.children.empty())
        return false;
    if (type.name_text == "ByteProperty")
        return true;
    const NumericType* numeric = numeric_type(type.name_text);
    return numeric && numeric->kind != NumericKind::float32 &&
           numeric->kind != NumericKind::float64;
}

/** Stored enum descriptor identity and serialized type-tree names. */
struct Descriptor {
    uint32_t kind = GPlainByte;
    uasset_name_ref enum_path{};
    uasset_name_ref underlying_type{};
    uint8_t has_enum_path = 0U;
    uint8_t has_underlying_type = 0U;
};

ValueResult<Descriptor> classify(const Package& package, const TaggedPropertyTag& tag) {
    const auto unsupported = [] {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag does not identify an unambiguous byte or enum value",
                                          GSection));
    };
    const bool is_byte = tag.root_type_name == "ByteProperty";
    if ((!is_byte && tag.root_type_name != "EnumProperty") || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || tag.has_unknown_flags ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return unsupported();
    }
    if (!is_byte) {
        const std::optional<std::int32_t> core_version =
            package.summary.custom_versions.version(kCoreObjectVersionKey);
        if (core_version.has_value() && *core_version < custom_version::kCoreEnumProperties)
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "EnumProperty requires FCoreObjectVersion EnumProperties >= 2", GSection));
    }
    Descriptor descriptor{};
    if (tag.modern) {
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0)
            return unsupported();
        if (is_byte && root.children.empty())
            return descriptor;
        const size_t expected = is_byte ? 1 : 2;
        if (root.children.size() != expected || package.names.is_none(root.children.front().name))
            return unsupported();
        if (!is_byte && !integral_leaf(root.children[1]))
            return unsupported();
        descriptor.enum_path = public_name(root.children.front().name);
        descriptor.has_enum_path = 1U;
        if (!is_byte) {
            descriptor.underlying_type = public_name(root.children[1].name);
            descriptor.has_underlying_type = 1U;
        }
    } else {
        if (tag.legacy_type.number != 0 || !tag.has_legacy_enum_name)
            return unsupported();
        if (package.names.is_none(tag.legacy_enum_name)) {
            if (is_byte)
                return descriptor;
            return unsupported();
        }
        descriptor.enum_path = public_name(tag.legacy_enum_name);
        descriptor.has_enum_path = 1U;
    }
    descriptor.kind = is_byte ? UASSET_ENUM_BYTE_BACKED : UASSET_ENUM_STRONG;
    return descriptor;
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    Descriptor descriptor;
    std::span<const uint8_t> raw() const {
        return payload.subspan(offset, size);
    }
};

ValueResult<Field> locate(const Package& package, const uasset_tagged_stream_range& range,
                          uint32_t ordinal, bool enum_only) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property index is outside the tagged stream", GSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    const ValueResult<Descriptor> descriptor = classify(package, tag);
    if (!descriptor)
        return std::unexpected(descriptor.error());
    const bool is_enum = descriptor->kind != GPlainByte;
    if (is_enum != enum_only) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Use the accessor for this stored byte or enum form",
                                          GSection));
    }
    const size_t width = descriptor->kind == GPlainByte ? 1 : GEnumNameWidth;
    if (tag.value_size != width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored byte or enum width does not match its descriptor",
                                          GSection, tag.value_offset));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset), width,
                 *descriptor};
}

uasset_status patch(Package& package, uint32_t export_index, const Field& field,
                    std::span<const uint8_t> bytes, uasset_error* error) {
    if (std::equal(bytes.begin(), bytes.end(), field.raw().begin()))
        return UASSET_OK;
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy(bytes.begin(), bytes.end(),
              replacement.begin() + static_cast<ptrdiff_t>(field.offset));
    const ExportEntry& e = package.exports[export_index];
    const Status status =
        package.set_export_payload(export_index, replacement, e.script_serialization_start_offset,
                                   e.script_serialization_end_offset);
    return status ? UASSET_OK : set_error(error, status.error());
}
} // namespace

uasset_status uasset_byte_value_decode(const uint8_t* data, size_t size, uint8_t* out,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing byte input or output");
            }
            if (size != 1U) {
                return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                              "A plain ByteProperty value must be exactly one byte");
            }
            *out = *data;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_byte_value_encode(uint8_t value, uint8_t* out, size_t size,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || size != 1U) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "A plain ByteProperty output must be exactly one byte");
            }
            *out = value;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_enum_value_decode(uasset_package* package, const uint8_t* data, size_t size,
                                       uasset_name_ref* out, uasset_error* error) {
    return uasset_package_decode_name_value(package, data, size, out, error);
}

uasset_status uasset_enum_value_encode(uasset_package* package, uasset_name_ref value, uint8_t* out,
                                       size_t size, uasset_error* error) {
    return uasset_package_encode_name_value(package, value, out, size, error);
}

uasset_status uasset_package_get_byte_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uint8_t* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<Field> field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            *out = field->raw().front();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_byte_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uint8_t value,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const ValueResult<Field> field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            return patch(package->package, range->export_index, *field, {&value, 1}, error);
        },
        GSection);
}

uasset_status uasset_package_get_enum_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uasset_stored_enum_value* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<Field> field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            uasset_name_ref name{};
            const uasset_status status = uasset_package_decode_name_value(
                package, field->raw().data(), field->size, &name, error);
            if (status != UASSET_OK)
                return status;
            uasset_stored_enum_value result{};
            result.kind = field->descriptor.kind;
            result.entry = name;
            result.enum_path = field->descriptor.enum_path;
            result.underlying_type = field->descriptor.underlying_type;
            result.has_enum_path = field->descriptor.has_enum_path;
            result.has_underlying_type = field->descriptor.has_underlying_type;
            *out = result;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_enum_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uasset_stored_enum_value value,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const ValueResult<Field> field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            if (field->descriptor.kind != value.kind)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Replacement enum descriptor does not match");
            uasset_name_ref stored{};
            const uasset_status decoded = uasset_package_decode_name_value(
                package, field->raw().data(), field->size, &stored, error);
            if (decoded != UASSET_OK)
                return decoded;
            std::array<uint8_t, GEnumNameWidth> bytes{};
            const uasset_status encoded = uasset_package_encode_name_value(
                package, value.entry, bytes.data(), bytes.size(), error);
            if (encoded != UASSET_OK)
                return encoded;
            return patch(package->package, range->export_index, *field, bytes, error);
        },
        GSection);
}

namespace {
/** Maps an invalid caller argument to the public error status. */
uasset_status invalid_argument(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

/** Returns the serialized root type FName reference for a parsed tag. */
NameRef tag_root_type_ref(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

/** Locates and classifies one older integer numeric tag for enum conversion. */
struct NumericEnumField {
    std::span<const uint8_t> payload;
    std::size_t value_offset = 0U;
    uint32_t width = 0U;
    uint32_t numeric_kind = 0U;
    bool stored_unsigned = false;
    NameRef stored_type;
};

ValueResult<NumericEnumField> locate_numeric_enum_field(const Package& package,
                                                        const uasset_tagged_stream_range& range,
                                                        uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property index is outside the tagged stream", GSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.has_value_bytes || tag.has_binary_or_native_serialize || tag.has_unknown_flags ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Tag is not a supported plain numeric enum conversion source", GSection));
    }
    if (tag.modern ? (tag.type_tree.empty() || tag.type_tree.front().name.number != 0 ||
                      !tag.type_tree.front().children.empty())
                   : tag.legacy_type.number != 0) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag numeric type tree is not a supported plain scalar",
                                          GSection));
    }
    NumericEnumField field{};
    field.stored_type = tag_root_type_ref(tag);
    if (tag.root_type_name == "ByteProperty") {
        const bool enum_attached =
            tag.modern ? !tag.type_tree.front().children.empty()
                       : (tag.has_legacy_enum_name && !package.names.is_none(tag.legacy_enum_name));
        if (enum_attached) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Stored ByteProperty already carries an enum descriptor", GSection));
        }
        field.width = 1U;
        field.numeric_kind = 0U;
        field.stored_unsigned = true;
    } else {
        const NumericType* numeric = numeric_type(tag.root_type_name);
        if (numeric == nullptr || numeric->kind == NumericKind::float32 ||
            numeric->kind == NumericKind::float64) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Stored tag is not an integer numeric property",
                                              GSection));
        }
        field.width = static_cast<uint32_t>(numeric->width);
        field.numeric_kind = numeric_kind_id(numeric->kind);
        field.stored_unsigned = numeric->kind == NumericKind::uint16 ||
                                numeric->kind == NumericKind::uint32 ||
                                numeric->kind == NumericKind::uint64;
    }
    if (tag.value_size != field.width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored numeric width does not match its numeric type",
                                          GSection, tag.value_offset));
    }
    field.payload = parsed->payload;
    field.value_offset = static_cast<std::size_t>(range.offset + tag.value_offset);
    if (field.value_offset > parsed->payload.size() ||
        field.width > parsed->payload.size() - field.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored numeric value region exceeds the export payload",
                                          GSection, tag.value_offset));
    }
    return field;
}

/** Decodes preserved stored numeric bytes into raw bits and signed interpretation. */
uasset_status decode_stored_numeric(const Package& package, const NumericEnumField& field,
                                    uint64_t& out_bits, int64_t& out_value, uasset_error* error) {
    const uint8_t* raw = field.payload.data() + field.value_offset;
    if (field.numeric_kind == 0U) {
        out_bits = raw[0];
        out_value = static_cast<int64_t>(raw[0]);
        return UASSET_OK;
    }
    const NumericType* type = numeric_type_from_public(field.numeric_kind);
    const ValueResult<NumericValue> value =
        type == nullptr ? std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                     "Unsupported stored numeric kind", GSection))
                        : decode_numeric_scalar(*type, package.byte_swapped, {raw, field.width});
    if (!value) {
        return set_error(error, value.error());
    }
    switch (value->kind) {
    case NumericKind::int8:
        out_value = value->value.i8;
        out_bits = static_cast<uint8_t>(value->value.i8);
        break;
    case NumericKind::int16:
        out_value = value->value.i16;
        out_bits = static_cast<uint16_t>(value->value.i16);
        break;
    case NumericKind::int32:
        out_value = value->value.i32;
        out_bits = static_cast<uint32_t>(value->value.i32);
        break;
    case NumericKind::int64:
        out_value = value->value.i64;
        out_bits = static_cast<uint64_t>(value->value.i64);
        break;
    case NumericKind::uint16:
        out_bits = value->value.u16;
        out_value = static_cast<int64_t>(out_bits);
        break;
    case NumericKind::uint32:
        out_bits = value->value.u32;
        out_value = static_cast<int64_t>(out_bits);
        break;
    case NumericKind::uint64:
        out_bits = value->value.u64;
        std::memcpy(&out_value, &out_bits, sizeof(out_value));
        break;
    default:
        return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Unsupported stored numeric kind");
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_enum_resolve_name(const char* entry_name, const uasset_enum_schema* schema,
                                       uasset_enum_resolved_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (entry_name == nullptr || schema == nullptr || out == nullptr)
                return invalid_argument(error, "Enum entry name, schema and output are required");
            const ParseLimits limits{};
            const ValueResult<EnumSchemaDefinition> definition =
                adapt_enum_schema(*schema, limits, GSection);
            if (!definition)
                return set_error(error, definition.error());
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(*definition, limits, index, GSection);
            if (!validated)
                return set_error(error, validated.error());
            std::size_t length = 0U;
            if (!bounded_enum_length(entry_name, limits.max_name_characters, length))
                return invalid_argument(error, "Enum entry name exceeds supported length");
            if (length == 0U)
                return invalid_argument(error, "Enum entry name must not be empty");
            const std::string_view text(entry_name, length);
            EnumResolvedValue resolved;
            resolve_enum_text(text, text == GEnumNoneEntryName, index, resolved);
            uasset_enum_resolved_value result{};
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.resolution = public_enum_resolution(resolved.resolution);
            result.value = resolved.value;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected enum name resolution error");
}

uasset_status uasset_package_get_enum_property_resolved(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_enum_schema* schema, uasset_stored_enum_value* out_raw,
    uasset_enum_resolved_value* out_resolved, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || schema == nullptr || out_raw == nullptr ||
                out_resolved == nullptr)
                return invalid_argument(
                    error, "Package, range, schema and resolution outputs are required");
            const ParseLimits limits = package->package.limits;
            const ValueResult<EnumSchemaDefinition> definition =
                adapt_enum_schema(*schema, limits, GSection);
            if (!definition)
                return set_error(error, definition.error());
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(*definition, limits, index, GSection);
            if (!validated)
                return set_error(error, validated.error());
            uasset_stored_enum_value raw{};
            const uasset_status read =
                uasset_package_get_enum_property(package, range, ordinal, &raw, error);
            if (read != UASSET_OK)
                return read;
            const NameRef reference{raw.entry.index, raw.entry.number};
            const bool is_none = package->package.names.is_none(reference);
            std::string text;
            if (!is_none) {
                const ValueResult<std::string> resolved =
                    package->package.names.resolve_utf8(reference);
                if (!resolved)
                    return set_error(error, resolved.error());
                text = *resolved;
                if (text.size() > limits.max_name_characters)
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Stored enum entry name exceeds supported length",
                                        GSection);
            }
            EnumResolvedValue resolved_value;
            resolve_enum_text(text, is_none, index, resolved_value);
            uasset_enum_resolved_value public_resolved{};
            public_resolved.struct_size = static_cast<uint32_t>(sizeof(public_resolved));
            public_resolved.resolution = public_enum_resolution(resolved_value.resolution);
            public_resolved.value = resolved_value.value;
            *out_raw = raw;
            *out_resolved = public_resolved;
            return UASSET_OK;
        },
        GSection, "Unexpected enum property resolution error");
}

uasset_status uasset_package_get_numeric_enum_property_converted(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_enum_schema* schema, uasset_numeric_enum_raw_value* out_raw,
    uasset_enum_numeric_conversion_result* out_result, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || schema == nullptr || out_raw == nullptr ||
                out_result == nullptr) {
                return invalid_argument(
                    error, "Package, range, schema and conversion outputs are required");
            }
            const ParseLimits limits = package->package.limits;
            const ValueResult<EnumSchemaDefinition> definition =
                adapt_enum_schema(*schema, limits, GSection);
            if (!definition) {
                return set_error(error, definition.error());
            }
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(*definition, limits, index, GSection);
            if (!validated) {
                return set_error(error, validated.error());
            }
            const Status schema_valid = validate_conversion_schema(index, GSection);
            if (!schema_valid) {
                return set_error(error, schema_valid.error());
            }
            const ValueResult<NumericEnumField> field =
                locate_numeric_enum_field(package->package, *range, ordinal);
            if (!field) {
                return set_error(error, field.error());
            }
            uint64_t raw_bits = 0U;
            int64_t stored_value = 0;
            const uasset_status decoded =
                decode_stored_numeric(package->package, *field, raw_bits, stored_value, error);
            if (decoded != UASSET_OK) {
                return decoded;
            }
            const bool stored_negative = !field->stored_unsigned && stored_value < 0;
            const EnumNumericConversionResult result = convert_numeric_value(
                index, raw_bits, stored_value, field->stored_unsigned, stored_negative);
            uasset_numeric_enum_raw_value raw{};
            raw.struct_size = static_cast<uint32_t>(sizeof(raw));
            raw.stored_type = public_name(field->stored_type);
            raw.stored_numeric_kind = field->numeric_kind;
            raw.stored_width = field->width;
            raw.raw_bits = raw_bits;
            raw.stored_value = stored_value;
            std::memcpy(raw.raw_bytes, field->payload.data() + field->value_offset, field->width);
            uasset_enum_numeric_conversion_result public_result{};
            public_result.struct_size = static_cast<uint32_t>(sizeof(public_result));
            public_result.resolution = public_enum_resolution(result.resolution);
            public_result.warning = public_enum_warning(result.warning);
            public_result.destination_width = result.destination_width;
            public_result.value = result.value;
            *out_raw = raw;
            *out_result = public_result;
            return UASSET_OK;
        },
        GSection, "Unexpected numeric enum conversion error");
}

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

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "schema/enum_schema.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* kSection = "stored-enum";
constexpr size_t kEnumNameWidth = sizeof(int32_t) * 2;
constexpr uint32_t kPlainByte = 0;

lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, kSection);
}

lu_name_ref public_name(const NameRef& name) noexcept {
    return lu_name_ref{name.index, name.number};
}

bool integral_leaf(const TypeNameNode& type) {
    if (type.name.number != 0 || !type.children.empty())
        return false;
    if (type.name_text == "ByteProperty")
        return true;
    const NumericType* numeric = numeric_type(type.name_text);
    return numeric && numeric->kind != LU_NUMERIC_FLOAT && numeric->kind != LU_NUMERIC_DOUBLE;
}

/** Stored enum descriptor identity and serialized type-tree names. */
struct Descriptor {
    uint32_t kind = kPlainByte;
    lu_name_ref enum_path{};
    lu_name_ref underlying_type{};
    uint8_t has_enum_path = 0U;
    uint8_t has_underlying_type = 0U;
};

ValueResult<Descriptor> classify(const Package& package, const TaggedPropertyTag& tag) {
    const auto unsupported = [] {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag does not identify an unambiguous byte or enum value",
                                          kSection));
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
                "EnumProperty requires FCoreObjectVersion EnumProperties >= 2", kSection));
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
    descriptor.kind = is_byte ? LU_ENUM_BYTE_BACKED : LU_ENUM_STRONG;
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

ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal, bool enum_only) {
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property index is outside the tagged stream", kSection));
    }
    const auto& tag = tags[ordinal];
    const ValueResult<Descriptor> descriptor = classify(package, tag);
    if (!descriptor)
        return std::unexpected(descriptor.error());
    const bool is_enum = descriptor->kind != kPlainByte;
    if (is_enum != enum_only) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Use the accessor for this stored byte or enum form",
                                          kSection));
    }
    const size_t width = descriptor->kind == kPlainByte ? 1 : kEnumNameWidth;
    if (tag.value_size != width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored byte or enum width does not match its descriptor",
                                          kSection, tag.value_offset));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset), width,
                 *descriptor};
}

lu_status patch(Package& package, uint32_t export_index, const Field& field,
                std::span<const uint8_t> bytes, lu_error* error) {
    if (std::equal(bytes.begin(), bytes.end(), field.raw().begin()))
        return LU_OK;
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy(bytes.begin(), bytes.end(),
              replacement.begin() + static_cast<ptrdiff_t>(field.offset));
    const auto& e = package.exports.entries()[export_index];
    const auto status =
        package.set_export_payload(export_index, replacement, e.script_serialization_start_offset,
                                   e.script_serialization_end_offset);
    return status ? LU_OK : set_error(error, status.error());
}
} // namespace

lu_status lu_byte_value_decode(const uint8_t* data, size_t size, uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (data == nullptr || out == nullptr) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing byte input or output");
            }
            if (size != 1U) {
                return report(error, LU_ERROR_MALFORMED_PROPERTY,
                              "A plain ByteProperty value must be exactly one byte");
            }
            *out = *data;
            return LU_OK;
        },
        kSection);
}

lu_status lu_byte_value_encode(uint8_t value, uint8_t* out, size_t size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out == nullptr || size != 1U) {
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "A plain ByteProperty output must be exactly one byte");
            }
            *out = value;
            return LU_OK;
        },
        kSection);
}

lu_status lu_enum_value_decode(lu_package* package, const uint8_t* data, size_t size,
                               lu_name_ref* out, lu_error* error) {
    return lu_package_decode_name_value(package, data, size, out, error);
}

lu_status lu_enum_value_encode(lu_package* package, lu_name_ref value, uint8_t* out, size_t size,
                               lu_error* error) {
    return lu_package_encode_name_value(package, value, out, size, error);
}

lu_status lu_package_get_byte_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            *out = field->raw().front();
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_byte_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const auto field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            return patch(package->package, range->export_index, *field, {&value, 1}, error);
        },
        kSection);
}

lu_status lu_package_get_enum_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, lu_stored_enum_value* out,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            lu_name_ref name{};
            const auto status = lu_package_decode_name_value(package, field->raw().data(),
                                                             field->size, &name, error);
            if (status != LU_OK)
                return status;
            lu_stored_enum_value result{};
            result.kind = field->descriptor.kind;
            result.entry = name;
            result.enum_path = field->descriptor.enum_path;
            result.underlying_type = field->descriptor.underlying_type;
            result.has_enum_path = field->descriptor.has_enum_path;
            result.has_underlying_type = field->descriptor.has_underlying_type;
            *out = result;
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_enum_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, lu_stored_enum_value value,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const auto field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            if (field->descriptor.kind != value.kind)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Replacement enum descriptor does not match");
            lu_name_ref stored{};
            const auto decoded = lu_package_decode_name_value(package, field->raw().data(),
                                                              field->size, &stored, error);
            if (decoded != LU_OK)
                return decoded;
            std::array<uint8_t, kEnumNameWidth> bytes{};
            const auto encoded = lu_package_encode_name_value(package, value.entry, bytes.data(),
                                                              bytes.size(), error);
            if (encoded != LU_OK)
                return encoded;
            return patch(package->package, range->export_index, *field, bytes, error);
        },
        kSection);
}

namespace {
/** Maps an invalid caller argument to the public error status. */
lu_status invalid_argument(lu_error* error, const char* message) noexcept {
    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, message, kSection);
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
                                                        const lu_tagged_stream_range& range,
                                                        uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property index is outside the tagged stream", kSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.has_value_bytes || tag.has_binary_or_native_serialize || tag.has_unknown_flags ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Tag is not a supported plain numeric enum conversion source", kSection));
    }
    if (tag.modern ? (tag.type_tree.empty() || tag.type_tree.front().name.number != 0 ||
                      !tag.type_tree.front().children.empty())
                   : tag.legacy_type.number != 0) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag numeric type tree is not a supported plain scalar",
                                          kSection));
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
                           "Stored ByteProperty already carries an enum descriptor", kSection));
        }
        field.width = 1U;
        field.numeric_kind = 0U;
        field.stored_unsigned = true;
    } else {
        const NumericType* numeric = numeric_type(tag.root_type_name);
        if (numeric == nullptr || numeric->kind == LU_NUMERIC_FLOAT ||
            numeric->kind == LU_NUMERIC_DOUBLE) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Stored tag is not an integer numeric property",
                                              kSection));
        }
        field.width = static_cast<uint32_t>(numeric->width);
        field.numeric_kind = numeric->kind;
        field.stored_unsigned = numeric->kind == LU_NUMERIC_UINT16 ||
                                numeric->kind == LU_NUMERIC_UINT32 ||
                                numeric->kind == LU_NUMERIC_UINT64;
    }
    if (tag.value_size != field.width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored numeric width does not match its numeric type",
                                          kSection, tag.value_offset));
    }
    field.payload = parsed->payload;
    field.value_offset = static_cast<std::size_t>(range.offset + tag.value_offset);
    if (field.value_offset > parsed->payload.size() ||
        field.width > parsed->payload.size() - field.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored numeric value region exceeds the export payload",
                                          kSection, tag.value_offset));
    }
    return field;
}

/** Decodes preserved stored numeric bytes into raw bits and signed interpretation. */
lu_status decode_stored_numeric(const Package& package, const NumericEnumField& field,
                                uint64_t& out_bits, int64_t& out_value, lu_error* error) {
    const uint8_t* raw = field.payload.data() + field.value_offset;
    if (field.numeric_kind == 0U) {
        out_bits = raw[0];
        out_value = static_cast<int64_t>(raw[0]);
        return LU_OK;
    }
    lu_numeric_value value{};
    const lu_status decoded = lu_numeric_decode(field.numeric_kind, package.byte_swapped ? 1U : 0U,
                                                raw, field.width, &value, error);
    if (decoded != LU_OK) {
        return decoded;
    }
    switch (field.numeric_kind) {
    case LU_NUMERIC_INT8:
        out_value = value.value.i8;
        out_bits = static_cast<uint8_t>(value.value.i8);
        break;
    case LU_NUMERIC_INT16:
        out_value = value.value.i16;
        out_bits = static_cast<uint16_t>(value.value.i16);
        break;
    case LU_NUMERIC_INT32:
        out_value = value.value.i32;
        out_bits = static_cast<uint32_t>(value.value.i32);
        break;
    case LU_NUMERIC_INT64:
        out_value = value.value.i64;
        out_bits = static_cast<uint64_t>(value.value.i64);
        break;
    case LU_NUMERIC_UINT16:
        out_bits = value.value.u16;
        out_value = static_cast<int64_t>(out_bits);
        break;
    case LU_NUMERIC_UINT32:
        out_bits = value.value.u32;
        out_value = static_cast<int64_t>(out_bits);
        break;
    case LU_NUMERIC_UINT64:
        out_bits = value.value.u64;
        std::memcpy(&out_value, &out_bits, sizeof(out_value));
        break;
    default:
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Unsupported stored numeric kind");
    }
    return LU_OK;
}

} // namespace

lu_status lu_enum_resolve_name(const char* entry_name, const lu_enum_schema* schema,
                               lu_enum_resolved_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (entry_name == nullptr || schema == nullptr || out == nullptr)
                return invalid_argument(error, "Enum entry name, schema and output are required");
            const ParseLimits limits{};
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(schema, limits, index, kSection);
            if (!validated)
                return set_error(error, validated.error());
            std::size_t length = 0U;
            if (!bounded_enum_length(entry_name, limits.max_name_characters, length))
                return invalid_argument(error, "Enum entry name exceeds supported length");
            if (length == 0U)
                return invalid_argument(error, "Enum entry name must not be empty");
            const std::string_view text(entry_name, length);
            lu_enum_resolved_value result{};
            resolve_enum_text(text, text == GEnumNoneEntryName, index, result);
            *out = result;
            return LU_OK;
        },
        kSection, "Unexpected enum name resolution error");
}

lu_status lu_package_get_enum_property_resolved(lu_package* package,
                                                const lu_tagged_stream_range* range,
                                                uint32_t ordinal, const lu_enum_schema* schema,
                                                lu_stored_enum_value* out_raw,
                                                lu_enum_resolved_value* out_resolved,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || schema == nullptr || out_raw == nullptr ||
                out_resolved == nullptr)
                return invalid_argument(
                    error, "Package, range, schema and resolution outputs are required");
            const ParseLimits limits = package->package.limits;
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(schema, limits, index, kSection);
            if (!validated)
                return set_error(error, validated.error());
            lu_stored_enum_value raw{};
            const lu_status read =
                lu_package_get_enum_property(package, range, ordinal, &raw, error);
            if (read != LU_OK)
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
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Stored enum entry name exceeds supported length",
                                        kSection);
            }
            lu_enum_resolved_value resolved_value{};
            resolve_enum_text(text, is_none, index, resolved_value);
            *out_raw = raw;
            *out_resolved = resolved_value;
            return LU_OK;
        },
        kSection, "Unexpected enum property resolution error");
}

lu_status lu_package_get_numeric_enum_property_converted(
    lu_package* package, const lu_tagged_stream_range* range, uint32_t ordinal,
    const lu_enum_schema* schema, lu_numeric_enum_raw_value* out_raw,
    lu_enum_numeric_conversion_result* out_result, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || schema == nullptr || out_raw == nullptr ||
                out_result == nullptr) {
                return invalid_argument(
                    error, "Package, range, schema and conversion outputs are required");
            }
            const ParseLimits limits = package->package.limits;
            EnumSchemaIndex index;
            const Status validated = build_enum_schema_index(schema, limits, index, kSection);
            if (!validated) {
                return set_error(error, validated.error());
            }
            const Status schema_valid = validate_conversion_schema(index, kSection);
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
            const lu_status decoded =
                decode_stored_numeric(package->package, *field, raw_bits, stored_value, error);
            if (decoded != LU_OK) {
                return decoded;
            }
            const bool stored_negative = !field->stored_unsigned && stored_value < 0;
            const lu_enum_numeric_conversion_result result = convert_numeric_value(
                index, raw_bits, stored_value, field->stored_unsigned, stored_negative);
            lu_numeric_enum_raw_value raw{};
            raw.struct_size = static_cast<uint32_t>(sizeof(raw));
            raw.stored_type = public_name(field->stored_type);
            raw.stored_numeric_kind = field->numeric_kind;
            raw.stored_width = field->width;
            raw.raw_bits = raw_bits;
            raw.stored_value = stored_value;
            std::memcpy(raw.raw_bytes, field->payload.data() + field->value_offset, field->width);
            *out_raw = raw;
            *out_result = result;
            return LU_OK;
        },
        kSection, "Unexpected numeric enum conversion error");
}

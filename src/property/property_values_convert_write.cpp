// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_convert_internal.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/numeric_types.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "property/ftext_encode_internal.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GWriteSection = "property-convert-write";
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GBytesPerGuidWord = 4U;
constexpr std::size_t GGuidByteCount = 16U;
constexpr std::size_t GMaxNumericByteCount = 8U;

/** Reads one text span from the document text pool. */
bool read_pool_text(const DecodedPropertyValue& document, const ValueTextSpan& span,
                    std::string& out) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return false;
    }
    out.assign(document.text_pool.data() + span.offset, span.length);
    return true;
}

/** Finds an existing package FName by text without mutating the name table. */
ValueResult<NameRef> find_existing_package_name(const Package& package, std::string_view text) {
    const std::optional<std::size_t> index = find_name_index(package, text);
    if (index.has_value()) {
        return NameRef{static_cast<std::int32_t>(*index), 0};
    }
    return std::unexpected(make_error(
        ErrorCategory::schema_unresolved,
        "Destination property requires an existing FName not present in the package name table",
        GWriteSection));
}

/** Appends modern destination type-tree nodes recursively. */
Status collect_type_nodes(const Package& package, const PropertyTypeSpec& spec,
                          std::vector<PropertyTypeNode>& nodes) {
    const ValueResult<NameRef> name = find_existing_package_name(package, spec.name);
    if (!name) {
        return std::unexpected(name.error());
    }
    if (spec.children.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Destination type tree child count exceeds int32",
                                          GWriteSection));
    }
    nodes.push_back(PropertyTypeNode{*name, static_cast<std::int32_t>(spec.children.size())});
    for (const PropertyTypeSpec& child : spec.children) {
        const Status nested = collect_type_nodes(package, child, nodes);
        if (!nested)
            return nested;
    }
    return {};
}

/** Copies stored GUID words into little-endian wire byte order. */
void guid_bytes(const Guid& guid, std::uint8_t out[GGuidByteCount]) {
    const std::uint32_t words[GGuidWordCount] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
        for (std::size_t byte = 0U; byte < GBytesPerGuidWord; ++byte) {
            out[word * GBytesPerGuidWord + byte] =
                static_cast<std::uint8_t>(words[word] >> static_cast<unsigned>(8U * byte));
        }
    }
}

/** Encodes a converted source string as a Base-history FText value. */
Status encode_converted_text(const DecodedPropertyValue& document, const DecodedValueNode& node,
                             const Package& package, std::vector<std::uint8_t>& value_out) {
    if (node.kind != GValueKindText) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Converted TextProperty node has an unexpected kind",
                                          GWriteSection));
    }
    std::string text;
    bool found = false;
    for (std::uint32_t child = node.first_child; child != GValueNoIndex;
         child = document.nodes[child].next_sibling) {
        const DecodedValueNode& field = document.nodes[child];
        if (field.property_name_text.offset > document.text_pool.size() ||
            field.property_name_text.length >
                document.text_pool.size() - field.property_name_text.offset) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted FText field name is invalid",
                                              GWriteSection));
        }
        const std::string_view field_name(document.text_pool.data() +
                                              field.property_name_text.offset,
                                          field.property_name_text.length);
        if (field_name != "SourceString" && field_name != "CultureInvariantString")
            continue;
        if (!read_pool_text(document, field.string_text, text)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted FText source text is invalid",
                                              GWriteSection));
        }
        found = true;
        break;
    }
    if (!found && node.has_text_history && node.text_history == -1) {
        if (!read_pool_text(document, node.string_text, text)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted FText source text is invalid",
                                              GWriteSection));
        }
        found = true;
    }
    ftext_encode_detail::EncodeDesc desc{};
    const ftext_encode_detail::Gate gates{};
    BinaryWriter writer(package.byte_swapped);
    if (found && text.empty()) {
        desc.history = ftext_encode_detail::GHistoryNone;
        const Status written =
            ftext_encode_detail::write_text_record(package, desc, gates, writer, 0U);
        if (!written)
            return written;
        value_out = writer.take_bytes();
        return {};
    }
    if (!found) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "Converted FText source string is not a Base or None history", GWriteSection));
    }
    desc.history = ftext_encode_detail::GHistoryBase;
    desc.has_base = true;
    desc.base_name_space = FString::empty();
    desc.base_key = FString::empty();
    desc.base_source = FString::empty();
    if (text.empty()) {
        desc.base_source = FString::empty();
    } else {
        const bool ascii = std::all_of(text.begin(), text.end(), [](char value) {
            return static_cast<unsigned char>(value) <= 0x7FU;
        });
        if (ascii) {
            desc.base_source.encoding = FString::Encoding::ansi;
            desc.base_source.encoded_as_zero_length = false;
            desc.base_source.ansi = text;
        } else {
            const ValueResult<std::u16string> wide = utf8_to_utf16(text);
            if (!wide)
                return std::unexpected(wide.error());
            if (wide->empty()) {
                desc.base_source = FString::empty();
            } else {
                desc.base_source.encoding = FString::Encoding::utf16;
                desc.base_source.encoded_as_zero_length = false;
                desc.base_source.utf16 = *wide;
            }
        }
    }
    const Status written = ftext_encode_detail::write_text_record(package, desc, gates, writer, 0U);
    if (!written)
        return written;
    value_out = writer.take_bytes();
    return {};
}

} // namespace

Status resolve_enum_conversion_schema(const Package& package, const EnumSchemaResolver& resolver,
                                      const PropertyTypeSpec& destination,
                                      EnumSchemaDefinition& schema_out, EnumSchemaIndex& index) {
    if (!resolver.present()) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "Enum writer conversion requires a caller enum schema resolver", GWriteSection));
    }
    if (destination.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Enum destination descriptor has no enum type path",
                                          GWriteSection));
    }
    const std::string path = render_property_type(destination.children.front());
    const ValueResult<std::optional<EnumSchemaDefinition>> schema =
        resolver.callback(resolver.user_data, path, 0U, GWriteSection, package.limits);
    if (!schema)
        return std::unexpected(schema.error());
    if (!schema->has_value()) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "Enum writer conversion resolver supplied no schema for the destination path",
            GWriteSection));
    }
    const Status built = build_enum_schema_index(**schema, package.limits, index, GWriteSection);
    if (!built)
        return built;
    const Status valid = validate_conversion_schema(index, GWriteSection);
    if (!valid)
        return std::unexpected(valid.error());
    schema_out = **schema;
    return {};
}

Status canonical_enum_entry_name(const EnumSchemaIndex& index, const EnumSchemaDefinition& schema,
                                 std::int64_t value, std::string& out) {
    if (index.is_flags) {
        if (value == 0) {
            out = "None";
            return {};
        }
        if (value < 0) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Flag enum value cannot be negative", GWriteSection));
        }
        std::uint64_t remaining = static_cast<std::uint64_t>(value);
        bool first = true;
        for (const EnumSchemaMember& member : schema.members) {
            if (member.value == 0)
                continue;
            const std::uint64_t bits = static_cast<std::uint64_t>(member.value);
            if ((remaining & bits) != bits)
                continue;
            remaining &= ~bits;
            if (!first)
                out.push_back('|');
            out.append(member.name);
            first = false;
        }
        if (remaining != 0U || out.empty()) {
            return std::unexpected(make_error(
                ErrorCategory::schema_unresolved,
                "Flag enum numeric value has no canonical entry-name combination", GWriteSection));
        }
        return {};
    }
    for (const EnumSchemaMember& member : schema.members) {
        if (member.value == value) {
            out = member.name;
            return {};
        }
    }
    out = "None";
    return {};
}

Status encode_converted_property_value(const Package& package, const PropertyTypeSpec& destination,
                                       const DecodedPropertyValue& document,
                                       const EnumSchemaResolver& resolver,
                                       std::vector<std::uint8_t>& value_out) {
    if (document.nodes.empty()) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Converted snapshot has no root node", GWriteSection));
    }
    const DecodedValueNode& node = document.nodes.front();
    if (node.kind == GValueKindUnknown) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Converted value remains unsupported for writing",
                                          GWriteSection));
    }
    const bool swapped = package.byte_swapped;
    NumericSpec numeric;
    if (numeric_spec_for_name(destination.name, numeric)) {
        if (!destination.children.empty()) {
            return std::unexpected(
                make_error(ErrorCategory::schema_unresolved,
                           "Numeric destination type has unexpected type children", GWriteSection));
        }
        if (node.numeric.kind != numeric.kind || node.kind != numeric.node_kind) {
            return std::unexpected(make_error(
                ErrorCategory::internal_error,
                "Converted numeric node does not match destination type", GWriteSection));
        }
        std::uint8_t bytes[GMaxNumericByteCount]{};
        const NumericType* type = numeric_type(numeric.kind);
        const Status encoded = encode_numeric_scalar(
            *type, swapped, node.numeric, std::span<std::uint8_t>(bytes).first(numeric.width));
        if (!encoded)
            return std::unexpected(encoded.error());
        value_out.assign(bytes, bytes + numeric.width);
        return {};
    }
    if (destination.name == "ByteProperty") {
        if (destination.children.empty()) {
            if (node.kind != GValueKindUint8) {
                return std::unexpected(
                    make_error(ErrorCategory::internal_error,
                               "Converted plain byte node has an unexpected kind", GWriteSection));
            }
            value_out.assign(1U, node.byte_value);
            return {};
        }
        if (destination.children.size() != 1U) {
            return std::unexpected(
                make_error(ErrorCategory::schema_unresolved,
                           "Enum-backed ByteProperty requires one enum type child", GWriteSection));
        }
    } else if (destination.name == "EnumProperty") {
        if (destination.children.empty() || destination.children.size() > 2U) {
            return std::unexpected(make_error(
                ErrorCategory::schema_unresolved,
                "EnumProperty destination requires enum path and optional underlying type",
                GWriteSection));
        }
    } else if (destination.name == "StrProperty" || destination.name == "Utf8StrProperty" ||
               destination.name == "AnsiStrProperty" || destination.name == "NameProperty" ||
               destination.name == "TextProperty") {
        if (!destination.children.empty()) {
            return std::unexpected(make_error(
                ErrorCategory::schema_unresolved,
                "String or name destination type has unexpected type children", GWriteSection));
        }
        if (destination.name == "TextProperty")
            return encode_converted_text(document, node, package, value_out);
    } else {
        return std::unexpected(
            make_error(ErrorCategory::schema_unresolved,
                       "Destination type is not a supported converted scalar, byte, enum or string",
                       GWriteSection));
    }

    if (destination.name == "StrProperty") {
        if (node.kind != GValueKindFstring) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted StrProperty node has an unexpected kind",
                                              GWriteSection));
        }
        std::string text;
        if (!read_pool_text(document, node.string_text, text)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted string text span is invalid",
                                              GWriteSection));
        }
        FString converted;
        if (node.string_form == GValueStringFormAnsi) {
            if (text.empty()) {
                converted = FString::empty();
            } else {
                converted.encoding = FString::Encoding::ansi;
                converted.encoded_as_zero_length = false;
                converted.ansi = text;
            }
        } else if (node.string_form == GValueStringFormUtf16) {
            const ValueResult<std::u16string> wide = utf8_to_utf16(text);
            if (!wide)
                return std::unexpected(wide.error());
            if (wide->empty()) {
                converted = FString::empty();
            } else {
                converted.encoding = FString::Encoding::utf16;
                converted.encoded_as_zero_length = false;
                converted.utf16 = *wide;
            }
        } else {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted FString has an unsupported string form",
                                              GWriteSection));
        }
        BinaryWriter writer(swapped);
        const Status written = writer.write_fstring(converted);
        if (!written)
            return written;
        value_out = writer.take_bytes();
        return {};
    }
    if (destination.name == "Utf8StrProperty" || destination.name == "AnsiStrProperty") {
        if (node.kind != GValueKindUtf8String && node.kind != GValueKindAnsiString) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error,
                           "Converted compact string node has an unexpected kind", GWriteSection));
        }
        std::string text;
        if (!read_pool_text(document, node.string_text, text)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted compact string span is invalid",
                                              GWriteSection));
        }
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Converted compact string exceeds int32 length",
                                              GWriteSection));
        }
        BinaryWriter writer(swapped);
        const Status written = writer.write_compact_bytes(text);
        if (!written)
            return written;
        value_out = writer.take_bytes();
        return {};
    }
    if (destination.name == "NameProperty") {
        if (node.kind != GValueKindName) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted NameProperty node has an unexpected kind",
                                              GWriteSection));
        }
        std::string text;
        if (!read_pool_text(document, node.name_text, text)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Converted name text span is invalid",
                                              GWriteSection));
        }
        const ValueResult<NameRef> reference = find_existing_package_name(package, text);
        if (!reference) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Converted NameProperty value is not present in the target name table",
                           GWriteSection));
        }
        BinaryWriter writer(swapped);
        writer.write_name_ref(*reference);
        value_out = writer.take_bytes();
        return {};
    }

    // EnumProperty or enum-backed ByteProperty.
    if (node.kind != GValueKindEnum || node.numeric.kind != NumericKind::int64) {
        return std::unexpected(make_error(
            ErrorCategory::internal_error,
            "Converted enum node does not carry a resolved numeric value", GWriteSection));
    }
    EnumSchemaDefinition schema;
    EnumSchemaIndex index;
    const Status resolved =
        resolve_enum_conversion_schema(package, resolver, destination, schema, index);
    if (!resolved)
        return resolved;
    std::string entry_name;
    const Status canonical =
        canonical_enum_entry_name(index, schema, node.numeric.value.i64, entry_name);
    if (!canonical)
        return canonical;
    const ValueResult<NameRef> reference = find_existing_package_name(package, entry_name);
    if (!reference) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Canonical enum entry name is not present in the target name table", GWriteSection));
    }
    BinaryWriter writer(swapped);
    writer.write_name_ref(*reference);
    value_out = writer.take_bytes();
    return {};
}

Status build_converted_property_tag(const Package& package, const PropertyTypeSpec& destination,
                                    const TaggedPropertyTag& source, ConvertedPropertyTag& out) {
    out = ConvertedPropertyTag{};
    out.property_name = source.name;
    if (source.has_unknown_flags || source.has_extensions ||
        source.has_binary_or_native_serialize || source.skipped_serialize || source.bool_true ||
        source.has_overridable_information || source.experimental_overridable_logic ||
        source.has_external_objects || source.experimental_external_objects ||
        source.has_legacy_bool_value || source.has_legacy_inner_type ||
        source.has_legacy_value_type || source.has_legacy_struct_name ||
        source.has_legacy_struct_guid) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Source tag framing cannot be safely converted",
                                          GWriteSection));
    }
    out.has_array_index = source.has_array_index;
    out.array_index = source.array_index;
    if (source.has_property_guid) {
        out.has_property_guid = true;
        guid_bytes(source.property_guid, out.property_guid);
    }
    const bool modern =
        package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
    if (modern) {
        if (destination.name == "EnumProperty" && destination.children.size() != 2U) {
            return std::unexpected(
                make_error(ErrorCategory::schema_unresolved,
                           "Modern EnumProperty destination requires enum path and underlying type",
                           GWriteSection));
        }
        if (destination.name == "ByteProperty" && destination.children.size() > 1U) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "ByteProperty destination has too many type children",
                                              GWriteSection));
        }
        return collect_type_nodes(package, destination, out.type_nodes);
    }
    const ValueResult<NameRef> legacy_type = find_existing_package_name(package, destination.name);
    if (!legacy_type)
        return std::unexpected(legacy_type.error());
    out.legacy_type = *legacy_type;
    if (destination.name == "ByteProperty" && destination.children.size() == 1U) {
        const ValueResult<NameRef> enum_name =
            find_existing_package_name(package, destination.children.front().name);
        if (!enum_name)
            return std::unexpected(enum_name.error());
        out.has_legacy_enum_name = true;
        out.legacy_enum_name = *enum_name;
    } else if (destination.name == "EnumProperty") {
        if (destination.children.empty()) {
            return std::unexpected(make_error(
                ErrorCategory::schema_unresolved,
                "Legacy EnumProperty destination requires an enum type path", GWriteSection));
        }
        const ValueResult<NameRef> enum_name =
            find_existing_package_name(package, destination.children.front().name);
        if (!enum_name)
            return std::unexpected(enum_name.error());
        out.has_legacy_enum_name = true;
        out.legacy_enum_name = *enum_name;
    }
    return {};
}

} // namespace libuasset::value_detail

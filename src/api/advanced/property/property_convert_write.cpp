#include <libuasset/advanced/property/property_convert_write.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/numeric_scalar_codec.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "property/property_values_convert_internal.h"
#include "property/property_values_detail.h"
#include "schema/enum_schema.h"
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/values.h>

namespace {

constexpr const char* GSection = "property-convert-write";
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GBytesPerGuidWord = 4U;
constexpr std::size_t GGuidByteCount = 16U;
constexpr std::size_t GMaxNumericByteCount = 8U;

using libuasset::DecodedPropertyValue;
using libuasset::DecodedValueNode;
using libuasset::EnumSchemaDefinition;
using libuasset::EnumSchemaIndex;
using libuasset::EnumSchemaMember;
using libuasset::EnumSchemaResolver;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::FString;
using libuasset::Guid;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::PropertyTypeSpec;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::ValueTextSpan;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

uasset_status fail(uasset_error* error, uasset_status status, const char* message) {
    return tagged_error(error, status, message, GSection);
}

bool read_text(const DecodedPropertyValue& document, const ValueTextSpan& span, std::string& out) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return false;
    }
    out.assign(document.text_pool.data() + span.offset, span.length);
    return true;
}

ValueResult<NameRef> find_existing_name(const Package& package, std::string_view text) {
    const std::vector<libuasset::NameEntry>& entries = package.names.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].name.to_utf8() == text) {
            return NameRef{static_cast<std::int32_t>(index), 0};
        }
    }
    return std::unexpected(libuasset::make_error(
        ErrorCategory::schema_unresolved,
        "Destination property requires an existing FName not present in the package name table",
        GSection));
}

Status collect_type_nodes(const Package& package, const PropertyTypeSpec& spec,
                          std::vector<uasset_property_type_node>& nodes) {
    const ValueResult<NameRef> name = find_existing_name(package, spec.name);
    if (!name) {
        return std::unexpected(name.error());
    }
    if (spec.children.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument,
                                  "Destination type tree child count exceeds int32", GSection));
    }
    nodes.push_back(uasset_property_type_node{{name->index, name->number},
                                              static_cast<std::int32_t>(spec.children.size())});
    for (const PropertyTypeSpec& child : spec.children) {
        const Status nested = collect_type_nodes(package, child, nodes);
        if (!nested)
            return nested;
    }
    return {};
}

/** Extracts the schema referenced by an enum destination. */
uasset_status resolve_enum_writer_schema(const Package& package, const EnumSchemaResolver& resolver,
                                         const PropertyTypeSpec& destination,
                                         EnumSchemaDefinition& schema_out, EnumSchemaIndex& index,
                                         uasset_error* error) {
    if (!resolver.present()) {
        return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                    "Enum writer conversion requires a caller enum schema resolver");
    }
    if (destination.children.empty()) {
        return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                    "Enum destination descriptor has no enum type path");
    }
    const std::string path =
        libuasset::value_detail::render_property_type(destination.children.front());
    const ValueResult<std::optional<EnumSchemaDefinition>> schema =
        resolver.callback(resolver.user_data, path, 0U, GSection, package.limits);
    if (!schema) {
        return set_error(error, schema.error());
    }

    if (!schema->has_value()) {
        return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                    "Enum writer conversion resolver supplied no schema for the destination path");
    }
    const Status built =
        libuasset::build_enum_schema_index(**schema, package.limits, index, GSection);
    if (!built)
        return set_error(error, built.error());
    const Status valid = libuasset::validate_conversion_schema(index, GSection);
    if (!valid)
        return set_error(error, valid.error());
    schema_out = **schema;
    return UASSET_OK;
}

/** Builds canonical stored enum entry text for a converted numeric value. */
Status canonical_enum_name(const EnumSchemaIndex& index, const EnumSchemaDefinition& schema,
                           std::int64_t value, std::string& out) {
    if (index.is_flags) {
        if (value == 0) {
            out = "None";
            return {};
        }
        if (value < 0) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Flag enum value cannot be negative", GSection));
        }
        std::uint64_t remaining = static_cast<std::uint64_t>(value);
        bool first = true;
        for (std::size_t member_index = 0U; member_index < schema.members.size(); ++member_index) {
            const EnumSchemaMember& member = schema.members[member_index];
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
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved,
                "Flag enum numeric value has no canonical entry-name combination", GSection));
        }
        return {};
    }
    for (std::size_t member_index = 0U; member_index < schema.members.size(); ++member_index) {
        const EnumSchemaMember& member = schema.members[member_index];
        if (member.value == value) {
            out = member.name;
            return {};
        }
    }
    out = "None";
    return {};
}

/** Encodes a converted source string as a Base-history FText value. */
uasset_status encode_text_conversion_value(uasset_package* handle,
                                           const DecodedPropertyValue& document,
                                           const DecodedValueNode& node,
                                           std::vector<std::uint8_t>& value_out,
                                           uasset_error* error) {
    if (node.kind != libuasset::GValueKindText) {
        return fail(error, UASSET_ERROR_INTERNAL,
                    "Converted TextProperty node has an unexpected kind");
    }
    std::string text;
    bool found = false;
    for (std::uint32_t child = node.first_child; child != libuasset::GValueNoIndex;
         child = document.nodes[child].next_sibling) {
        const DecodedValueNode& field = document.nodes[child];
        if (field.property_name_text.offset > document.text_pool.size() ||
            field.property_name_text.length >
                document.text_pool.size() - field.property_name_text.offset) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted FText field name is invalid");
        }
        const std::string_view field_name(document.text_pool.data() +
                                              field.property_name_text.offset,
                                          field.property_name_text.length);
        if (field_name != "SourceString" && field_name != "CultureInvariantString")
            continue;
        if (!read_text(document, field.string_text, text)) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted FText source text is invalid");
        }
        found = true;
        break;
    }
    if (!found && node.has_text_history != 0U && node.text_history == -1) {
        if (!read_text(document, node.string_text, text)) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted FText source text is invalid");
        }
        found = true;
    }
    if (found && text.empty()) {
        // An empty source is written using the None-history invariant branch.
        uasset_ftext_encode_desc* none_desc = nullptr;
        uasset_status none_status = uasset_ftext_encode_desc_create(0U, &none_desc, error);
        if (none_status == UASSET_OK) {
            none_status = uasset_ftext_encode_desc_set_history(
                none_desc, UASSET_FTEXT_ENCODE_HISTORY_NONE, error);
        }
        std::uint8_t* none_bytes = nullptr;
        std::size_t none_size = 0U;
        if (none_status == UASSET_OK) {
            none_status = uasset_package_encode_ftext(handle, none_desc, nullptr, &none_bytes,
                                                      &none_size, error);
        }
        uasset_ftext_encode_desc_release(none_desc);
        if (none_status != UASSET_OK)
            return none_status;
        value_out.assign(none_bytes, none_bytes + none_size);
        uasset_buffer_release(none_bytes);
        return UASSET_OK;
    }
    if (!found) {
        return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                    "Converted FText source string is not a Base or None history");
    }
    uasset_fstring_view empty_view{};
    empty_view.form = UASSET_FSTRING_EMPTY;
    uasset_fstring_value* name_space = nullptr;
    uasset_fstring_value* key = nullptr;
    uasset_fstring_value* source = nullptr;
    uasset_status status = uasset_fstring_create(&empty_view, &name_space, error);
    if (status == UASSET_OK)
        status = uasset_fstring_create(&empty_view, &key, error);
    if (status == UASSET_OK) {
        uasset_fstring_view source_view{};
        if (text.empty()) {
            source_view.form = UASSET_FSTRING_EMPTY;
            status = uasset_fstring_create(&source_view, &source, error);
        } else {
            const bool ascii = std::all_of(text.begin(), text.end(), [](char value) {
                return static_cast<unsigned char>(value) <= 0x7FU;
            });
            std::u16string wide;
            if (ascii) {
                source_view.form = UASSET_FSTRING_ANSI;
                source_view.units = text.size();
                source_view.ansi = reinterpret_cast<const std::uint8_t*>(text.data());
            } else {
                const ValueResult<std::u16string> converted = libuasset::utf8_to_utf16(text);
                if (!converted) {
                    uasset_fstring_release(name_space);
                    uasset_fstring_release(key);
                    return set_error(error, converted.error());
                }
                wide = *converted;
                source_view.form = UASSET_FSTRING_UTF16;
                source_view.units = wide.size();
                source_view.utf16 = reinterpret_cast<const std::uint16_t*>(wide.data());
            }
            status = uasset_fstring_create(&source_view, &source, error);
        }
    }
    uasset_ftext_encode_desc* desc = nullptr;
    if (status == UASSET_OK)
        status = uasset_ftext_encode_desc_create(0U, &desc, error);
    if (status == UASSET_OK)
        status =
            uasset_ftext_encode_desc_set_history(desc, UASSET_FTEXT_ENCODE_HISTORY_BASE, error);
    if (status == UASSET_OK)
        status = uasset_ftext_encode_desc_set_base(desc, name_space, key, source, nullptr, error);
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    if (status == UASSET_OK)
        status = uasset_package_encode_ftext(handle, desc, nullptr, &encoded, &encoded_size, error);
    uasset_ftext_encode_desc_release(desc);
    uasset_fstring_release(source);
    uasset_fstring_release(key);
    uasset_fstring_release(name_space);
    if (status != UASSET_OK)
        return status;
    value_out.assign(encoded, encoded + encoded_size);
    uasset_buffer_release(encoded);
    return UASSET_OK;
}

/** Encodes the converted leaf value and its destination tag descriptor. */
uasset_status encode_converted_value(uasset_package* handle, const Package& package,
                                     const PropertyTypeSpec& destination,
                                     const DecodedPropertyValue& document,
                                     const EnumSchemaResolver& resolver,
                                     std::vector<std::uint8_t>& value_out, uasset_error* error) {
    if (document.nodes.empty()) {
        return fail(error, UASSET_ERROR_INTERNAL, "Converted snapshot has no root node");
    }
    const DecodedValueNode& node = document.nodes.front();
    if (node.kind == libuasset::GValueKindUnknown) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Converted value remains unsupported for writing");
    }
    const bool swapped = package.byte_swapped;
    libuasset::value_detail::NumericSpec numeric;
    if (libuasset::value_detail::numeric_spec_for_name(destination.name, numeric)) {
        if (!destination.children.empty()) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "Numeric destination type has unexpected type children");
        }
        if (node.numeric.kind != numeric.kind || node.kind != numeric.node_kind) {
            return fail(error, UASSET_ERROR_INTERNAL,
                        "Converted numeric node does not match destination type");
        }
        std::uint8_t bytes[GMaxNumericByteCount]{};
        const libuasset::NumericType* type = libuasset::numeric_type(numeric.kind);
        const Status encoded = encode_numeric_scalar(
            *type, swapped, node.numeric, std::span<std::uint8_t>(bytes).first(numeric.width));
        if (!encoded)
            return set_error(error, encoded.error());
        value_out.assign(bytes, bytes + numeric.width);
        return UASSET_OK;
    }
    if (destination.name == "ByteProperty") {
        if (destination.children.empty()) {
            if (node.kind != libuasset::GValueKindUint8) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Converted plain byte node has an unexpected kind");
            }
            value_out.assign(1U, node.byte_value);
            return UASSET_OK;
        }
        if (destination.children.size() != 1U) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "Enum-backed ByteProperty requires one enum type child");
        }
    } else if (destination.name == "EnumProperty") {
        if (destination.children.empty() || destination.children.size() > 2U) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "EnumProperty destination requires enum path and optional underlying type");
        }
    } else if (destination.name == "StrProperty" || destination.name == "Utf8StrProperty" ||
               destination.name == "AnsiStrProperty" || destination.name == "NameProperty" ||
               destination.name == "TextProperty") {
        if (!destination.children.empty()) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "String or name destination type has unexpected type children");
        }
        if (destination.name == "TextProperty") {
            return encode_text_conversion_value(handle, document, node, value_out, error);
        }
    } else {
        return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                    "Destination type is not a supported converted scalar, byte, enum or string");
    }

    if (destination.name == "StrProperty") {
        if (node.kind != libuasset::GValueKindFstring) {
            return fail(error, UASSET_ERROR_INTERNAL,
                        "Converted StrProperty node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.string_text, text)) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted string text span is invalid");
        }
        FString converted;
        if (node.string_form == libuasset::GValueStringFormAnsi) {
            if (text.empty()) {
                converted = FString::empty();
            } else {
                converted.encoding = FString::Encoding::ansi;
                converted.encoded_as_zero_length = false;
                converted.ansi = text;
            }
        } else if (node.string_form == libuasset::GValueStringFormUtf16) {
            const ValueResult<std::u16string> wide = libuasset::utf8_to_utf16(text);
            if (!wide) {
                return set_error(error, wide.error());
            }
            if (wide->empty()) {
                converted = FString::empty();
            } else {
                converted.encoding = FString::Encoding::utf16;
                converted.encoded_as_zero_length = false;
                converted.utf16 = *wide;
            }
        } else {
            return fail(error, UASSET_ERROR_INTERNAL,
                        "Converted FString has an unsupported string form");
        }
        libuasset::BinaryWriter writer(swapped);
        const Status written = writer.write_fstring(converted);
        if (!written)
            return set_error(error, written.error());
        value_out = writer.take_bytes();
        return UASSET_OK;
    }
    if (destination.name == "Utf8StrProperty" || destination.name == "AnsiStrProperty") {
        if (node.kind != libuasset::GValueKindUtf8String &&
            node.kind != libuasset::GValueKindAnsiString) {
            return fail(error, UASSET_ERROR_INTERNAL,
                        "Converted compact string node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.string_text, text)) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted compact string span is invalid");
        }
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Converted compact string exceeds int32 length");
        }
        libuasset::BinaryWriter writer(swapped);
        writer.write_i32(static_cast<std::int32_t>(text.size()));
        writer.write_bytes(text);
        value_out = writer.take_bytes();
        return UASSET_OK;
    }
    if (destination.name == "NameProperty") {
        if (node.kind != libuasset::GValueKindName) {
            return fail(error, UASSET_ERROR_INTERNAL,
                        "Converted NameProperty node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.name_text, text)) {
            return fail(error, UASSET_ERROR_INTERNAL, "Converted name text span is invalid");
        }
        const ValueResult<NameRef> reference = find_existing_name(package, text);
        if (!reference) {
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Converted NameProperty value is not present in the target name table");
        }
        libuasset::BinaryWriter writer(swapped);
        writer.write_name_ref(*reference);
        value_out = writer.take_bytes();
        return UASSET_OK;
    }
    // EnumProperty or enum-backed ByteProperty.
    if (node.kind != libuasset::GValueKindEnum ||
        node.numeric.kind != libuasset::NumericKind::int64) {
        return fail(error, UASSET_ERROR_INTERNAL,
                    "Converted enum node does not carry a resolved numeric value");
    }
    EnumSchemaDefinition schema;
    EnumSchemaIndex index;
    const uasset_status resolved =
        resolve_enum_writer_schema(package, resolver, destination, schema, index, error);
    if (resolved != UASSET_OK)
        return resolved;
    std::string name;
    const Status canonical = canonical_enum_name(index, schema, node.numeric.value.i64, name);
    if (!canonical)
        return set_error(error, canonical.error());
    const ValueResult<NameRef> reference = find_existing_name(package, name);
    if (!reference) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Canonical enum entry name is not present in the target name table");
    }
    libuasset::BinaryWriter writer(swapped);
    writer.write_name_ref(*reference);
    value_out = writer.take_bytes();
    return UASSET_OK;
}

void guid_bytes(const Guid& guid, std::uint8_t out[GGuidByteCount]) {
    const std::uint32_t words[GGuidWordCount] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
        for (std::size_t byte = 0U; byte < GBytesPerGuidWord; ++byte) {
            out[word * GBytesPerGuidWord + byte] =
                static_cast<std::uint8_t>(words[word] >> static_cast<unsigned>(8U * byte));
        }
    }
}

/** Builds the destination tag descriptor while preserving slot identity fields. */
uasset_status build_destination_tag(const Package& package, const PropertyTypeSpec& destination,
                                    const TaggedPropertyTag& source, uasset_property_tag_desc& out,
                                    std::vector<uasset_property_type_node>& nodes,
                                    uasset_error* error) {
    out = {};
    out.struct_size = sizeof(out);
    out.name = {source.name.index, source.name.number};
    if (source.has_unknown_flags || source.has_extensions ||
        source.has_binary_or_native_serialize || source.skipped_serialize || source.bool_true ||
        source.has_overridable_information || source.experimental_overridable_logic ||
        source.has_external_objects || source.experimental_external_objects ||
        source.has_legacy_bool_value || source.has_legacy_inner_type ||
        source.has_legacy_value_type || source.has_legacy_struct_name ||
        source.has_legacy_struct_guid) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Source tag framing cannot be safely converted");
    }
    out.has_array_index = source.has_array_index ? 1U : 0U;
    out.array_index = source.array_index;
    if (source.has_property_guid) {
        out.has_property_guid = 1U;
        guid_bytes(source.property_guid, out.property_guid);
    }
    const bool modern =
        package.summary.versions.ue5_at_least(libuasset::ue5_version::kPropertyTagCompleteTypeName);
    if (modern) {
        if (destination.name == "EnumProperty" && destination.children.size() != 2U) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "Modern EnumProperty destination requires enum path and underlying type");
        }
        if (destination.name == "ByteProperty" && destination.children.size() > 1U) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "ByteProperty destination has too many type children");
        }
        const Status collected = collect_type_nodes(package, destination, nodes);
        if (!collected)
            return set_error(error, collected.error());
        out.type_nodes = nodes.data();
        out.type_node_count = nodes.size();
        return UASSET_OK;
    }
    const ValueResult<NameRef> legacy_type = find_existing_name(package, destination.name);
    if (!legacy_type)
        return set_error(error, legacy_type.error());
    out.legacy_type = {legacy_type->index, legacy_type->number};
    if (destination.name == "ByteProperty" && destination.children.size() == 1U) {
        const ValueResult<NameRef> enum_name =
            find_existing_name(package, destination.children.front().name);
        if (!enum_name)
            return set_error(error, enum_name.error());
        out.has_legacy_enum_name = 1U;
        out.legacy_enum_name = {enum_name->index, enum_name->number};
    } else if (destination.name == "EnumProperty") {
        if (destination.children.empty()) {
            return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                        "Legacy EnumProperty destination requires an enum type path");
        }
        const ValueResult<NameRef> enum_name =
            find_existing_name(package, destination.children.front().name);
        if (!enum_name)
            return set_error(error, enum_name.error());
        out.has_legacy_enum_name = 1U;
        out.legacy_enum_name = {enum_name->index, enum_name->number};
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_convert_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, std::uint32_t ordinal,
    const uasset_value_type_desc* destination_type, const uasset_value_decode_options* options,
    uasset_property_value** out_converted, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || destination_type == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and destination type are required");
            }
            const Package& source = package->package;
            if (range->export_index >= source.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Tagged range export index is outside the export table");
            }
            const ValueResult<PropertyTypeSpec> destination =
                libuasset::c_api_detail::parse_public_value_type_descriptor(destination_type,
                                                                            source.limits);
            if (!destination)
                return set_error(error, destination.error());
            libuasset::c_api_detail::PublicEnumSchemaResolver resolver_state;
            EnumSchemaResolver resolver;
            const uasset_status option_status =
                parse_value_decode_options(options, resolver_state, resolver, error);
            if (option_status != UASSET_OK)
                return option_status;
            uasset_property_value* snapshot = nullptr;
            const uasset_status converted = uasset_package_decode_property_value_as_with_options(
                package, range, ordinal, destination_type, options, &snapshot, error);
            if (converted != UASSET_OK)
                return converted;
            std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)> owner(
                snapshot, uasset_property_value_release);
            if (snapshot == nullptr || snapshot->document.nodes.empty()) {
                return fail(error, UASSET_ERROR_INTERNAL, "Converted snapshot is empty");
            }
            const DecodedValueNode& root = snapshot->document.nodes.front();
            if ((root.flags & libuasset::GValueFlagConverted) == 0U) {
                if (out_converted != nullptr)
                    *out_converted = owner.release();
                return UASSET_OK;
            }
            const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, *range);
            if (!parsed)
                return set_error(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream");
            }
            const TaggedPropertyTag& tagged = tags[ordinal];
            std::vector<std::uint8_t> encoded_value;
            const uasset_status value_status = encode_converted_value(
                package, source, *destination, snapshot->document, resolver, encoded_value, error);
            if (value_status != UASSET_OK)
                return value_status;
            uasset_property_tag_desc descriptor{};
            std::vector<uasset_property_type_node> nodes;
            const uasset_status descriptor_status =
                build_destination_tag(source, *destination, tagged, descriptor, nodes, error);
            if (descriptor_status != UASSET_OK)
                return descriptor_status;
            const uasset_status replaced = uasset_package_replace_tagged_property(
                package, range->export_index, ordinal, &descriptor,
                encoded_value.empty() ? nullptr : encoded_value.data(), encoded_value.size(),
                error);
            if (replaced != UASSET_OK)
                return replaced;
            if (out_converted != nullptr)
                *out_converted = owner.release();
            return UASSET_OK;
        },
        GSection, "Unexpected property conversion write failure");
}

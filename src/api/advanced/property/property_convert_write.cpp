#include <libuasset/advanced/property/property_convert_write.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "property/property_values_convert_internal.h"
#include "property/property_values_detail.h"
#include "property/values_internal.h"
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
using libuasset::EnumSchemaIndex;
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

lu_status fail(lu_error* error, lu_status status, const char* message) {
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
                          std::vector<lu_property_type_node>& nodes) {
    const ValueResult<NameRef> name = find_existing_name(package, spec.name);
    if (!name) {
        return std::unexpected(name.error());
    }
    if (spec.children.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument,
                                  "Destination type tree child count exceeds int32", GSection));
    }
    nodes.push_back(lu_property_type_node{{name->index, name->number},
                                          static_cast<std::int32_t>(spec.children.size())});
    for (const PropertyTypeSpec& child : spec.children) {
        const Status nested = collect_type_nodes(package, child, nodes);
        if (!nested)
            return nested;
    }
    return {};
}

/** Extracts the schema referenced by an enum destination. */
lu_status resolve_enum_writer_schema(const Package& package, const EnumSchemaResolver& resolver,
                                     const PropertyTypeSpec& destination,
                                     const lu_enum_schema*& schema_out, EnumSchemaIndex& index,
                                     lu_error* error) {
    if (!resolver.present()) {
        return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Enum writer conversion requires a caller enum schema resolver");
    }
    if (destination.children.empty()) {
        return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Enum destination descriptor has no enum type path");
    }
    const std::string path =
        libuasset::value_detail::render_property_type(destination.children.front());
    const lu_enum_schema* schema = nullptr;
    lu_error callback_error{};
    const lu_status callback =
        resolver.callback(resolver.user_data, path.c_str(), &schema, &callback_error);
    if (callback != LU_OK) {
        return set_error(error, libuasset::c_api_detail::hook_error_from_status(
                                    callback, callback_error, GSection, 0U));
    }
    if (schema == nullptr) {
        return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Enum writer conversion resolver supplied no schema for the destination path");
    }
    const Status built =
        libuasset::build_enum_schema_index(schema, package.limits, index, GSection);
    if (!built)
        return set_error(error, built.error());
    const Status valid = libuasset::validate_conversion_schema(index, GSection);
    if (!valid)
        return set_error(error, valid.error());
    schema_out = schema;
    return LU_OK;
}

/** Builds canonical stored enum entry text for a converted numeric value. */
Status canonical_enum_name(const EnumSchemaIndex& index, const lu_enum_schema& schema,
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
        for (std::uint32_t member_index = 0U; member_index < schema.member_count; ++member_index) {
            const ::lu_enum_member& member = schema.members[member_index];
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
    for (std::uint32_t member_index = 0U; member_index < schema.member_count; ++member_index) {
        const ::lu_enum_member& member = schema.members[member_index];
        if (member.value == value) {
            out = member.name;
            return {};
        }
    }
    out = "None";
    return {};
}

/** Encodes a converted source string as a Base-history FText value. */
lu_status encode_text_conversion_value(lu_package* handle, const DecodedPropertyValue& document,
                                       const DecodedValueNode& node,
                                       std::vector<std::uint8_t>& value_out, lu_error* error) {
    if (node.kind != LU_VALUE_TEXT) {
        return fail(error, LU_ERROR_INTERNAL, "Converted TextProperty node has an unexpected kind");
    }
    std::string text;
    bool found = false;
    for (std::uint32_t child = node.first_child; child != LU_VALUE_NO_INDEX;
         child = document.nodes[child].next_sibling) {
        const DecodedValueNode& field = document.nodes[child];
        if (field.property_name_text.offset > document.text_pool.size() ||
            field.property_name_text.length >
                document.text_pool.size() - field.property_name_text.offset) {
            return fail(error, LU_ERROR_INTERNAL, "Converted FText field name is invalid");
        }
        const std::string_view field_name(document.text_pool.data() +
                                              field.property_name_text.offset,
                                          field.property_name_text.length);
        if (field_name != "SourceString" && field_name != "CultureInvariantString")
            continue;
        if (!read_text(document, field.string_text, text)) {
            return fail(error, LU_ERROR_INTERNAL, "Converted FText source text is invalid");
        }
        found = true;
        break;
    }
    if (!found && node.has_text_history != 0U && node.text_history == -1) {
        if (!read_text(document, node.string_text, text)) {
            return fail(error, LU_ERROR_INTERNAL, "Converted FText source text is invalid");
        }
        found = true;
    }
    if (found && text.empty()) {
        // An empty source is written using the None-history invariant branch.
        lu_ftext_encode_desc* none_desc = nullptr;
        lu_status none_status = lu_ftext_encode_desc_create(0U, &none_desc, error);
        if (none_status == LU_OK) {
            none_status =
                lu_ftext_encode_desc_set_history(none_desc, LU_FTEXT_ENCODE_HISTORY_NONE, error);
        }
        std::uint8_t* none_bytes = nullptr;
        std::size_t none_size = 0U;
        if (none_status == LU_OK) {
            none_status =
                lu_package_encode_ftext(handle, none_desc, nullptr, &none_bytes, &none_size, error);
        }
        lu_ftext_encode_desc_release(none_desc);
        if (none_status != LU_OK)
            return none_status;
        value_out.assign(none_bytes, none_bytes + none_size);
        lu_buffer_release(none_bytes);
        return LU_OK;
    }
    if (!found) {
        return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Converted FText source string is not a Base or None history");
    }
    lu_fstring_view empty_view{};
    empty_view.form = LU_FSTRING_EMPTY;
    lu_fstring_value* name_space = nullptr;
    lu_fstring_value* key = nullptr;
    lu_fstring_value* source = nullptr;
    lu_status status = lu_fstring_create(&empty_view, &name_space, error);
    if (status == LU_OK)
        status = lu_fstring_create(&empty_view, &key, error);
    if (status == LU_OK) {
        lu_fstring_view source_view{};
        if (text.empty()) {
            source_view.form = LU_FSTRING_EMPTY;
            status = lu_fstring_create(&source_view, &source, error);
        } else {
            const bool ascii = std::all_of(text.begin(), text.end(), [](char value) {
                return static_cast<unsigned char>(value) <= 0x7FU;
            });
            std::u16string wide;
            if (ascii) {
                source_view.form = LU_FSTRING_ANSI;
                source_view.units = text.size();
                source_view.ansi = reinterpret_cast<const std::uint8_t*>(text.data());
            } else {
                const ValueResult<std::u16string> converted = libuasset::utf8_to_utf16(text);
                if (!converted) {
                    lu_fstring_release(name_space);
                    lu_fstring_release(key);
                    return set_error(error, converted.error());
                }
                wide = *converted;
                source_view.form = LU_FSTRING_UTF16;
                source_view.units = wide.size();
                source_view.utf16 = reinterpret_cast<const std::uint16_t*>(wide.data());
            }
            status = lu_fstring_create(&source_view, &source, error);
        }
    }
    lu_ftext_encode_desc* desc = nullptr;
    if (status == LU_OK)
        status = lu_ftext_encode_desc_create(0U, &desc, error);
    if (status == LU_OK)
        status = lu_ftext_encode_desc_set_history(desc, LU_FTEXT_ENCODE_HISTORY_BASE, error);
    if (status == LU_OK)
        status = lu_ftext_encode_desc_set_base(desc, name_space, key, source, nullptr, error);
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    if (status == LU_OK)
        status = lu_package_encode_ftext(handle, desc, nullptr, &encoded, &encoded_size, error);
    lu_ftext_encode_desc_release(desc);
    lu_fstring_release(source);
    lu_fstring_release(key);
    lu_fstring_release(name_space);
    if (status != LU_OK)
        return status;
    value_out.assign(encoded, encoded + encoded_size);
    lu_buffer_release(encoded);
    return LU_OK;
}

/** Encodes the converted leaf value and its destination tag descriptor. */
lu_status encode_converted_value(lu_package* handle, const Package& package,
                                 const PropertyTypeSpec& destination,
                                 const DecodedPropertyValue& document,
                                 const EnumSchemaResolver& resolver,
                                 std::vector<std::uint8_t>& value_out, lu_error* error) {
    if (document.nodes.empty()) {
        return fail(error, LU_ERROR_INTERNAL, "Converted snapshot has no root node");
    }
    const DecodedValueNode& node = document.nodes.front();
    if (node.kind == LU_VALUE_UNKNOWN) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Converted value remains unsupported for writing");
    }
    const bool swapped = package.byte_swapped;
    libuasset::value_detail::NumericSpec numeric;
    if (libuasset::value_detail::numeric_spec_for_name(destination.name, numeric)) {
        if (!destination.children.empty()) {
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "Numeric destination type has unexpected type children");
        }
        if (node.numeric.kind != numeric.kind || node.kind != numeric.node_kind) {
            return fail(error, LU_ERROR_INTERNAL,
                        "Converted numeric node does not match destination type");
        }
        std::uint8_t bytes[GMaxNumericByteCount]{};
        const lu_status encoded =
            lu_numeric_encode(&node.numeric, swapped ? 1U : 0U, bytes, numeric.width, error);
        if (encoded != LU_OK)
            return encoded;
        value_out.assign(bytes, bytes + numeric.width);
        return LU_OK;
    }
    if (destination.name == "ByteProperty") {
        if (destination.children.empty()) {
            if (node.kind != LU_VALUE_UINT8) {
                return fail(error, LU_ERROR_INTERNAL,
                            "Converted plain byte node has an unexpected kind");
            }
            value_out.assign(1U, node.byte_value);
            return LU_OK;
        }
        if (destination.children.size() != 1U) {
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "Enum-backed ByteProperty requires one enum type child");
        }
    } else if (destination.name == "EnumProperty") {
        if (destination.children.empty() || destination.children.size() > 2U) {
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "EnumProperty destination requires enum path and optional underlying type");
        }
    } else if (destination.name == "StrProperty" || destination.name == "Utf8StrProperty" ||
               destination.name == "AnsiStrProperty" || destination.name == "NameProperty" ||
               destination.name == "TextProperty") {
        if (!destination.children.empty()) {
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "String or name destination type has unexpected type children");
        }
        if (destination.name == "TextProperty") {
            return encode_text_conversion_value(handle, document, node, value_out, error);
        }
    } else {
        return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Destination type is not a supported converted scalar, byte, enum or string");
    }

    if (destination.name == "StrProperty") {
        if (node.kind != LU_VALUE_FSTRING) {
            return fail(error, LU_ERROR_INTERNAL,
                        "Converted StrProperty node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.string_text, text)) {
            return fail(error, LU_ERROR_INTERNAL, "Converted string text span is invalid");
        }
        FString converted;
        if (node.string_form == LU_VALUE_STRING_FORM_ANSI) {
            if (text.empty()) {
                converted = FString::empty();
            } else {
                converted.encoding = FString::Encoding::ansi;
                converted.encoded_as_zero_length = false;
                converted.ansi = text;
            }
        } else if (node.string_form == LU_VALUE_STRING_FORM_UTF16) {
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
            return fail(error, LU_ERROR_INTERNAL,
                        "Converted FString has an unsupported string form");
        }
        libuasset::BinaryWriter writer(swapped);
        const Status written = writer.write_fstring(converted);
        if (!written)
            return set_error(error, written.error());
        value_out = writer.take_bytes();
        return LU_OK;
    }
    if (destination.name == "Utf8StrProperty" || destination.name == "AnsiStrProperty") {
        if (node.kind != LU_VALUE_UTF8_STRING && node.kind != LU_VALUE_ANSI_STRING) {
            return fail(error, LU_ERROR_INTERNAL,
                        "Converted compact string node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.string_text, text)) {
            return fail(error, LU_ERROR_INTERNAL, "Converted compact string span is invalid");
        }
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Converted compact string exceeds int32 length");
        }
        libuasset::BinaryWriter writer(swapped);
        writer.write_i32(static_cast<std::int32_t>(text.size()));
        writer.write_bytes(text);
        value_out = writer.take_bytes();
        return LU_OK;
    }
    if (destination.name == "NameProperty") {
        if (node.kind != LU_VALUE_NAME) {
            return fail(error, LU_ERROR_INTERNAL,
                        "Converted NameProperty node has an unexpected kind");
        }
        std::string text;
        if (!read_text(document, node.name_text, text)) {
            return fail(error, LU_ERROR_INTERNAL, "Converted name text span is invalid");
        }
        const ValueResult<NameRef> reference = find_existing_name(package, text);
        if (!reference) {
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Converted NameProperty value is not present in the target name table");
        }
        libuasset::BinaryWriter writer(swapped);
        writer.write_name_ref(*reference);
        value_out = writer.take_bytes();
        return LU_OK;
    }
    // EnumProperty or enum-backed ByteProperty.
    if (node.kind != LU_VALUE_ENUM || node.numeric.kind != LU_NUMERIC_INT64) {
        return fail(error, LU_ERROR_INTERNAL,
                    "Converted enum node does not carry a resolved numeric value");
    }
    const lu_enum_schema* schema = nullptr;
    EnumSchemaIndex index;
    const lu_status resolved =
        resolve_enum_writer_schema(package, resolver, destination, schema, index, error);
    if (resolved != LU_OK)
        return resolved;
    std::string name;
    const Status canonical = canonical_enum_name(index, *schema, node.numeric.value.i64, name);
    if (!canonical)
        return set_error(error, canonical.error());
    const ValueResult<NameRef> reference = find_existing_name(package, name);
    if (!reference) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Canonical enum entry name is not present in the target name table");
    }
    libuasset::BinaryWriter writer(swapped);
    writer.write_name_ref(*reference);
    value_out = writer.take_bytes();
    return LU_OK;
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
lu_status build_destination_tag(const Package& package, const PropertyTypeSpec& destination,
                                const TaggedPropertyTag& source, lu_property_tag_desc& out,
                                std::vector<lu_property_type_node>& nodes, lu_error* error) {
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
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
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
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "Modern EnumProperty destination requires enum path and underlying type");
        }
        if (destination.name == "ByteProperty" && destination.children.size() > 1U) {
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "ByteProperty destination has too many type children");
        }
        const Status collected = collect_type_nodes(package, destination, nodes);
        if (!collected)
            return set_error(error, collected.error());
        out.type_nodes = nodes.data();
        out.type_node_count = nodes.size();
        return LU_OK;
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
            return fail(error, LU_ERROR_SCHEMA_UNRESOLVED,
                        "Legacy EnumProperty destination requires an enum type path");
        }
        const ValueResult<NameRef> enum_name =
            find_existing_name(package, destination.children.front().name);
        if (!enum_name)
            return set_error(error, enum_name.error());
        out.has_legacy_enum_name = 1U;
        out.legacy_enum_name = {enum_name->index, enum_name->number};
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_convert_property_value(lu_package* package,
                                            const lu_tagged_stream_range* range,
                                            std::uint32_t ordinal,
                                            const lu_value_type_desc* destination_type,
                                            const lu_value_decode_options* options,
                                            lu_property_value** out_converted, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || destination_type == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and destination type are required");
            }
            const Package& source = package->package;
            if (range->export_index >= source.exports.entries().size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Tagged range export index is outside the export table");
            }
            const ValueResult<PropertyTypeSpec> destination =
                libuasset::value_detail::parse_value_type_descriptor(destination_type,
                                                                     source.limits);
            if (!destination)
                return set_error(error, destination.error());
            EnumSchemaResolver resolver;
            const lu_status option_status = parse_value_decode_options(options, resolver, error);
            if (option_status != LU_OK)
                return option_status;
            lu_property_value* snapshot = nullptr;
            const lu_status converted = lu_package_decode_property_value_as_with_options(
                package, range, ordinal, destination_type, options, &snapshot, error);
            if (converted != LU_OK)
                return converted;
            std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)> owner(
                snapshot, lu_property_value_release);
            if (snapshot == nullptr || snapshot->document.nodes.empty()) {
                return fail(error, LU_ERROR_INTERNAL, "Converted snapshot is empty");
            }
            const DecodedValueNode& root = snapshot->document.nodes.front();
            if ((root.flags & LU_VALUE_FLAG_CONVERTED) == 0U) {
                if (out_converted != nullptr)
                    *out_converted = owner.release();
                return LU_OK;
            }
            const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, *range);
            if (!parsed)
                return set_error(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream");
            }
            const TaggedPropertyTag& tagged = tags[ordinal];
            std::vector<std::uint8_t> encoded_value;
            const lu_status value_status = encode_converted_value(
                package, source, *destination, snapshot->document, resolver, encoded_value, error);
            if (value_status != LU_OK)
                return value_status;
            lu_property_tag_desc descriptor{};
            std::vector<lu_property_type_node> nodes;
            const lu_status descriptor_status =
                build_destination_tag(source, *destination, tagged, descriptor, nodes, error);
            if (descriptor_status != LU_OK)
                return descriptor_status;
            const lu_status replaced = lu_package_replace_tagged_property(
                package, range->export_index, ordinal, &descriptor,
                encoded_value.empty() ? nullptr : encoded_value.data(), encoded_value.size(),
                error);
            if (replaced != LU_OK)
                return replaced;
            if (out_converted != nullptr)
                *out_converted = owner.release();
            return LU_OK;
        },
        GSection, "Unexpected property conversion write failure");
}

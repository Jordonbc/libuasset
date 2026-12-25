#include "blueprint/blueprint_variable.h"

#include <string_view>
#include <utility>

#include "blueprint/blueprint_value_node.h"
#include "blueprint/blueprint_wire.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "property/properties.h"
#include "property/property_values_detail.h"

namespace libuasset::blueprint_variable {
namespace {

using namespace blueprint_wire;

constexpr const char* GSection = "blueprint";
constexpr const char* kVarName = "VarName";
constexpr const char* kVarGuid = "VarGuid";
constexpr const char* kVarType = "VarType";
constexpr const char* kFriendlyName = "FriendlyName";
constexpr const char* kCategory = "Category";
constexpr const char* kPropertyFlags = "PropertyFlags";
constexpr const char* kRepNotifyFunc = "RepNotifyFunc";
constexpr const char* kReplicationCondition = "ReplicationCondition";
constexpr const char* kMetaDataArray = "MetaDataArray";
constexpr const char* kDefaultValue = "DefaultValue";
constexpr std::size_t kMinMetadataElementBytes = 8U;

/** Context carried through variable field decoders. */
struct ParseContext {
    /** Source package. */
    const Package& package;
    /** Validated Blueprint format snapshot. */
    const BlueprintFormat& format;
    /** Parsed nested struct stream. */
    const TaggedPropertyStream& stream;
    /** Exact struct stream bytes. */
    std::span<const std::uint8_t> bytes;
    /** Decoded target. */
    DecodedVariable& out;
};

/** Returns value bytes for a tag from the supplied stream slice. */
ValueResult<std::span<const std::uint8_t>>
tag_value_bytes(const TaggedPropertyTag& tag, std::span<const std::uint8_t> stream_bytes) {
    if (tag.terminator) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Terminator has no value bytes", GSection));
    }
    const std::uint64_t end = tag.value_offset + tag.value_size;
    if (end > stream_bytes.size() || tag.value_offset > end) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Nested field value exceeds its struct stream", GSection,
                                          tag.value_offset));
    }
    return stream_bytes.subspan(static_cast<std::size_t>(tag.value_offset),
                                static_cast<std::size_t>(tag.value_size));
}

/** Converts a nested stream framing error into a Blueprint property error. */
Error normalize_stream_error(Error source) {
    if (source.category == ErrorCategory::malformed_structure) {
        source.category = ErrorCategory::malformed_property;
    }
    source.section = GSection;
    return source;
}

/** Parses one standard FString value into UTF-8 text. */
ValueResult<std::string> parse_fstring(std::span<const std::uint8_t> bytes, bool swapped,
                                       const ParseLimits& limits, const char* field) {
    BinaryReader reader(bytes, swapped);
    const ValueResult<FString> parsed = reader.read_fstring(limits);
    if (!parsed) {
        return std::unexpected(reader_error(parsed.error(), field));
    }
    if (!reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " has trailing bytes", GSection));
    }
    ValueResult<std::string> text = parsed->to_utf8();
    if (!text) {
        return std::unexpected(reader_error(text.error(), field));
    }
    return *text;
}

/** Parses and validates one FName value, resolving its text. */
ValueResult<NameRef> parse_name_value(const Package& package, std::span<const std::uint8_t> bytes,
                                      bool swapped, const char* field, std::string& out_text) {
    BinaryReader reader(bytes, swapped);
    NameRef reference{};
    const Status read = reader.read_name_ref(reference);
    if (!read) {
        return std::unexpected(reader_error(read.error(), field));
    }
    if (!reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " has trailing bytes", GSection));
    }
    const Status valid = package.names.validate_reference(reference, package.limits);
    if (!valid) {
        Error converted = valid.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GSection;
        return std::unexpected(converted);
    }
    const ValueResult<std::string> text = package.names.resolve_utf8(reference);
    if (!text) {
        Error converted = text.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GSection;
        return std::unexpected(converted);
    }
    out_text = *text;
    return reference;
}

/** Builds the type descriptor for a nested tag, returning an error on failure. */
ValueResult<PropertyTypeSpec> tag_type(const Package& package, const TaggedPropertyTag& tag) {
    return value_detail::build_property_type_spec(package, tag);
}

/** Checks a StructProperty field's struct name. */
bool struct_is_guid(const PropertyTypeSpec& type) {
    if (type.name != "StructProperty" || type.children.empty()) {
        return false;
    }
    return type.children[0].name == "Guid" || type.children[0].name == "FGuid";
}

/** Returns true when a StructProperty is an FEdGraphPinType record. */
bool struct_is_pin_type(const PropertyTypeSpec& type) {
    if (type.name != "StructProperty" || type.children.empty()) {
        return false;
    }
    return type.children[0].name == "EdGraphPinType" || type.children[0].name == "FEdGraphPinType";
}

/** Matches a property type root name exactly. */
bool root_is(const TaggedPropertyTag& tag, std::string_view root) {
    return tag.root_type_name == root;
}

/** True for scalar repetition metadata fields that must not be indexed. */
bool scalar_field_index_ok(const TaggedPropertyTag& tag) {
    return !tag.has_array_index || tag.array_index == 0;
}

/** Decodes one MetaDataArray element nested tagged stream. */
Status decode_metadata_element(const Package& package, const BlueprintFormat& format,
                               std::span<const std::uint8_t> bytes, MetadataEntry& entry) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        bytes, false, versions, package.names, package.limits, diagnostics, format.swapped, true);
    if (!parsed) {
        return std::unexpected(normalize_stream_error(parsed.error()));
    }
    if (parsed->consumed_size != bytes.size()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Metadata element stream does not consume its exact array extent", GSection));
    }
    bool found_key = false;
    bool found_value = false;
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            continue;
        }
        const ValueResult<std::span<const std::uint8_t>> value = tag_value_bytes(tag, bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (root_is(tag, "NameProperty") && !found_key) {
            std::string text;
            ValueResult<NameRef> reference =
                parse_name_value(package, *value, format.swapped, "metadata key", text);
            if (!reference) {
                return std::unexpected(reference.error());
            }
            entry.key_ref = *reference;
            entry.key_text = std::move(text);
            found_key = true;
        } else if (root_is(tag, "StrProperty") && !found_value) {
            ValueResult<std::string> text =
                parse_fstring(*value, format.swapped, package.limits, "metadata value");
            if (!text) {
                return std::unexpected(text.error());
            }
            entry.value = std::move(*text);
            found_value = true;
        }
    }
    if (!found_key || !found_value) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Metadata element requires one NameProperty key and one StrProperty value", GSection));
    }
    return {};
}

/** Decodes one MetaDataArray ArrayProperty value. */
Status decode_metadata_array(const Package& package, const BlueprintFormat& format,
                             std::span<const std::uint8_t> bytes,
                             std::vector<MetadataEntry>& out_entries) {
    BinaryReader reader(bytes, format.swapped);
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(reader_error(count_status.error(), kMetaDataArray));
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "MetaDataArray count is negative", GSection));
    }
    constexpr std::int32_t kMaxMetadataEntries = 4096;
    const std::size_t max_entries =
        libuasset::bounded_limit(libuasset::effective_max_metadata_entries(package.limits),
                                 static_cast<std::size_t>(kMaxMetadataEntries));
    if (static_cast<std::size_t>(count) > max_entries) {
        return std::unexpected(
            libuasset::bounded_limit_error(ErrorCategory::malformed_property,
                                           "MetaDataArray count exceeds the configured entry limit",
                                           GSection, 0U, "metadata_array", max_entries));
    }
    if (static_cast<std::uint64_t>(count) > reader.remaining() / kMinMetadataElementBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "MetaDataArray count exceeds remaining bytes", GSection));
    }
    out_entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> element =
            parse_tagged_property_stream(remaining, false, versions, package.names, package.limits,
                                         diagnostics, format.swapped, true);
        if (!element) {
            return std::unexpected(normalize_stream_error(element.error()));
        }
        const std::span<const std::uint8_t> element_bytes =
            remaining.subspan(0U, static_cast<std::size_t>(element->consumed_size));
        MetadataEntry entry;
        const Status decoded = decode_metadata_element(package, format, element_bytes, entry);
        if (!decoded) {
            return decoded;
        }
        const Status skipped = reader.skip(element->consumed_size);
        if (!skipped) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Metadata element extends beyond MetaDataArray",
                                              GSection));
        }
        out_entries.push_back(std::move(entry));
    }
    if (!reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "MetaDataArray has trailing bytes", GSection));
    }
    return {};
}

/** Decodes Category FText into materialized text when its history supports it. */
ValueResult<bool> decode_category_text(const Package& package, const BlueprintFormat& format,
                                       std::span<const std::uint8_t> bytes, std::string& out_text) {
    ValueResult<DecodedPropertyValue> document =
        blueprint_value::decode_ftext_document(package, bytes, format.swapped);
    if (!document) {
        if (document.error().category == ErrorCategory::schema_unresolved ||
            document.error().category == ErrorCategory::unsupported_operation) {
            return false;
        }
        return std::unexpected(document.error());
    }
    ValueResult<std::string> materialized = blueprint_value::materialize_text_node(*document, 0U);
    if (!materialized) {
        if (materialized.error().category == ErrorCategory::unsupported_operation) {
            return false;
        }
        return std::unexpected(materialized.error());
    }
    out_text = std::move(*materialized);
    return true;
}

/** Decodes one parsed nested field matching its expected variable role. */
Status decode_variable_field(const ParseContext& context, const TaggedPropertyTag& tag,
                             DecodedVariable& out) {
    const Package& package = context.package;
    const BlueprintFormat& format = context.format;
    const ValueResult<std::span<const std::uint8_t>> value = tag_value_bytes(tag, context.bytes);
    if (!value) {
        return std::unexpected(value.error());
    }
    const std::string& name = tag.name_text;
    auto mark_unknown = [&]() { ++out.unknown_property_count; };

    if (!scalar_field_index_ok(tag) && name != kMetaDataArray) {
        mark_unknown();
        return {};
    }
    if (name == kVarName) {
        if (!root_is(tag, "NameProperty") || out.has_var_name) {
            if (!root_is(tag, "NameProperty")) {
                mark_unknown();
                return {};
            }
            mark_unknown();
            return {};
        }
        std::string text;
        ValueResult<NameRef> reference =
            parse_name_value(package, *value, format.swapped, kVarName, text);
        if (!reference) {
            return std::unexpected(reference.error());
        }
        out.var_name_ref = *reference;
        out.var_name_text = std::move(text);
        out.has_var_name = true;
        return {};
    }
    if (name == kVarGuid) {
        if (out.has_var_guid) {
            mark_unknown();
            return {};
        }
        const ValueResult<PropertyTypeSpec> type = tag_type(package, tag);
        if (!type || !struct_is_guid(*type)) {
            mark_unknown();
            return {};
        }
        if (value->size() != 16U) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "VarGuid value is not sixteen bytes", GSection));
        }
        BinaryReader reader(*value, format.swapped);
        Guid guid;
        const Status read = reader.read_guid(guid);
        if (!read || !reader.at_end()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "VarGuid value is truncated", GSection));
        }
        out.var_guid = guid;
        out.has_var_guid = true;
        return {};
    }
    if (name == kVarType) {
        if (out.has_var_type) {
            mark_unknown();
            return {};
        }
        const ValueResult<PropertyTypeSpec> type = tag_type(package, tag);
        if (!type || !struct_is_pin_type(*type)) {
            mark_unknown();
            return {};
        }
        std::size_t consumed = 0U;
        ValueResult<DecodedBlueprintPinType> decoded =
            decode_blueprint_pin_type(package, *value, format, consumed);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (consumed != value->size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "VarType custom record did not consume its tag Size",
                                              GSection, tag.value_offset));
        }
        out.var_type = std::move(*decoded);
        out.has_var_type = true;
        return {};
    }
    if (name == kFriendlyName) {
        if (!root_is(tag, "StrProperty")) {
            mark_unknown();
            return {};
        }
        ValueResult<std::string> text =
            parse_fstring(*value, format.swapped, package.limits, kFriendlyName);
        if (!text) {
            return std::unexpected(text.error());
        }
        out.friendly_name = std::move(*text);
        out.has_friendly_name = true;
        return {};
    }
    if (name == kCategory) {
        if (!root_is(tag, "TextProperty")) {
            mark_unknown();
            return {};
        }
        std::string text;
        ValueResult<bool> materialized = decode_category_text(package, format, *value, text);
        if (!materialized) {
            return std::unexpected(materialized.error());
        }
        out.has_category = true;
        out.has_category_text = *materialized;
        if (*materialized) {
            out.category_text = std::move(text);
        }
        return {};
    }
    if (name == kPropertyFlags) {
        if (!root_is(tag, "UInt64Property") && !root_is(tag, "Int64Property")) {
            mark_unknown();
            return {};
        }
        if (value->size() != 8U) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "PropertyFlags value is not eight bytes", GSection));
        }
        BinaryReader reader(*value, format.swapped);
        std::uint64_t flags = 0U;
        const Status read = reader.read_u64(flags);
        if (!read || !reader.at_end()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "PropertyFlags value is malformed", GSection));
        }
        out.property_flags = flags;
        out.has_property_flags = true;
        return {};
    }
    if (name == kRepNotifyFunc) {
        if (!root_is(tag, "NameProperty")) {
            mark_unknown();
            return {};
        }
        std::string text;
        ValueResult<NameRef> reference =
            parse_name_value(package, *value, format.swapped, kRepNotifyFunc, text);
        if (!reference) {
            return std::unexpected(reference.error());
        }
        out.rep_notify_ref = *reference;
        out.rep_notify_text = std::move(text);
        out.has_rep_notify = true;
        return {};
    }
    if (name == kReplicationCondition) {
        if (root_is(tag, "ByteProperty") || root_is(tag, "EnumProperty")) {
            const ValueResult<PropertyTypeSpec> type = tag_type(package, tag);
            bool enum_form = root_is(tag, "EnumProperty");
            if (type && !type->children.empty() && root_is(tag, "ByteProperty")) {
                enum_form = true;
            }
            if (enum_form) {
                std::string text;
                ValueResult<NameRef> reference =
                    parse_name_value(package, *value, format.swapped, kReplicationCondition, text);
                if (!reference) {
                    return std::unexpected(reference.error());
                }
                out.replication_condition_ref = *reference;
                out.replication_condition_text = std::move(text);
                out.has_replication_condition_name = true;
                return {};
            }
            if (value->size() != 1U) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "ReplicationCondition byte is not one byte",
                                                  GSection));
            }
            out.replication_condition = (*value)[0];
            out.has_replication_condition = true;
            return {};
        }
        mark_unknown();
        return {};
    }
    if (name == kMetaDataArray) {
        if (!root_is(tag, "ArrayProperty")) {
            mark_unknown();
            return {};
        }
        const Status decoded = decode_metadata_array(package, format, *value, out.metadata);
        if (!decoded) {
            return decoded;
        }
        return {};
    }
    if (name == kDefaultValue) {
        if (!root_is(tag, "StrProperty")) {
            mark_unknown();
            return {};
        }
        ValueResult<std::string> text =
            parse_fstring(*value, format.swapped, package.limits, kDefaultValue);
        if (!text) {
            return std::unexpected(text.error());
        }
        out.default_value = std::move(*text);
        out.has_default_value = true;
        return {};
    }
    mark_unknown();
    return {};
}

} // namespace

ValueResult<DecodedVariable> decode_variable(const Package& package,
                                             std::span<const std::uint8_t> data,
                                             const BlueprintFormat& format,
                                             std::size_t& out_consumed) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        data, false, versions, package.names, package.limits, diagnostics, format.swapped, true);
    if (!parsed) {
        return std::unexpected(normalize_stream_error(parsed.error()));
    }
    const std::size_t consumed = static_cast<std::size_t>(parsed->consumed_size);
    if (consumed > data.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable struct stream exceeds input", GSection));
    }
    DecodedVariable out;
    out.raw.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(consumed));
    const std::span<const std::uint8_t> exact = data.subspan(0U, consumed);
    ParseContext context{package, format, *parsed, exact, out};
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            continue;
        }
        const Status decoded = decode_variable_field(context, tag, out);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
    }
    out_consumed = consumed;
    return out;
}

} // namespace libuasset::blueprint_variable

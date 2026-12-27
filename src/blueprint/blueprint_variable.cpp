// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_variable.h"

#include <initializer_list>
#include <string_view>
#include <utility>

#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_value_node.h"
#include "blueprint/blueprint_wire.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/properties.h"
#include "property/property_values_detail.h"
#include "property/tagged_stream_writer.h"
#include "property/typed_property_access.h"

namespace libuasset::blueprint_variable {

using namespace blueprint_wire;

namespace {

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

constexpr const char* GWriteSection = "blueprint-variable-write";
constexpr std::size_t GMaxMetadataEntries = 4096U;

Error write_argument_error(const std::string& message) {
    return make_error(ErrorCategory::invalid_argument, message, GWriteSection);
}

Error write_error(ErrorCategory category, const std::string& message) {
    return make_error(category, message, GWriteSection);
}

NameRef require_name_text(const Package& package, const char* text) {
    const std::string_view wanted(text);
    const std::vector<NameEntry>& entries = package.names.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].name.to_utf8() == wanted) {
            return NameRef{static_cast<std::int32_t>(index), 0};
        }
    }
    return NameRef{-1, 0};
}

bool validate_name_ref(const Package& package, const NameRef& ref, std::string& message,
                       const char* field) {
    const Status status = package.names.validate_reference(ref, package.limits);
    if (!status) {
        message = std::string(field) + ": " + status.error().message;
        return false;
    }
    return true;
}

bool validate_enum_path(const Package& package, const NameRef& ref, std::string& message) {
    if (!validate_name_ref(package, ref, message, "ReplicationCondition enum path")) {
        return false;
    }
    const ValueResult<std::string> text = package.names.resolve_utf8(ref);
    if (!text || text->empty() || *text == "None") {
        message = "ReplicationCondition enum path does not resolve to a non-None name";
        return false;
    }
    return true;
}

ValueResult<std::vector<std::uint8_t>> write_fstring_bytes(const char* text, std::size_t size,
                                                           bool swapped, const char* message) {
    if (size > 0U && text == nullptr) {
        return std::unexpected(write_argument_error(message));
    }
    const std::string_view view =
        text == nullptr ? std::string_view() : std::string_view(text, size);
    const ValueResult<FString> parsed = FString::from_utf8(view);
    if (!parsed) {
        return std::unexpected(write_argument_error(message));
    }
    BinaryWriter writer(swapped);
    if (!writer.write_fstring(*parsed)) {
        return std::unexpected(write_argument_error(message));
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>> write_name_bytes(const Package& package, const NameRef& ref,
                                                        bool swapped, const char* field) {
    std::string message;
    if (!validate_name_ref(package, ref, message, field)) {
        return std::unexpected(write_argument_error(message));
    }
    BinaryWriter writer(swapped);
    writer.write_name_ref(ref);
    return writer.take_bytes();
}

Status validate_text_record(const Package& package, const std::uint8_t* data, std::size_t size,
                            bool swapped, const char* field) {
    if (data == nullptr || size == 0U) {
        return std::unexpected(
            write_argument_error(std::string(field) + " FText record is missing"));
    }
    BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped);
    value_detail::DecodeState state(package, package.limits);
    PropertyTypeSpec type;
    type.name = "TextProperty";
    const ValueResult<std::uint32_t> root =
        value_detail::decode_text_value(state, reader, 0U, type, GValueNoIndex, GValueRoleRoot, 0U);
    if (!root) {
        return std::unexpected(write_error(ErrorCategory::malformed_property,
                                           std::string(field) + ": " + root.error().message));
    }
    if (reader.position() != size) {
        return std::unexpected(
            write_error(ErrorCategory::malformed_property,
                        std::string(field) + ": FText record has trailing bytes"));
    }
    return {};
}

TypeNameNode type_tree_node(const NameRef& name,
                            std::initializer_list<TypeNameNode> children = {}) {
    TypeNameNode node;
    node.name = name;
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children.assign(children);
    return node;
}

PropertyTagDescriptor make_tag(const NameRef& name, TypeNameNode tree) {
    PropertyTagDescriptor tag;
    tag.name = name;
    tag.type_tree = std::move(tree);
    return tag;
}

Status append_encoded_entry(std::vector<std::uint8_t>& out, const PropertyTagDescriptor& tag,
                            std::span<const std::uint8_t> value,
                            const PropertyTagEncodingContext& context) {
    std::vector<std::uint8_t> tag_bytes;
    const ValueResult<PropertyTagLayout> layout =
        encode_property_tag(tag, value.size(), context, tag_bytes);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    out.insert(out.end(), tag_bytes.begin(), tag_bytes.end());
    out.insert(out.end(), value.begin(), value.end());
    return {};
}

ValueResult<std::vector<std::uint8_t>>
encode_metadata_entry(const Package& package, const BlueprintFormat& format,
                      const MetadataInput& entry, const NameRef& key_field,
                      const NameRef& value_field, const NameRef& name_property,
                      const NameRef& str_property) {
    if (entry.value_size > 0U && entry.value == nullptr) {
        return std::unexpected(write_argument_error("Missing metadata value bytes"));
    }
    ValueResult<std::vector<std::uint8_t>> key_bytes =
        write_name_bytes(package, entry.key_ref, format.swapped, "MetaDataArray.Key");
    if (!key_bytes) {
        return std::unexpected(key_bytes.error());
    }
    ValueResult<std::vector<std::uint8_t>> metadata_text = write_fstring_bytes(
        entry.value, entry.value_size, format.swapped, "Invalid MetaDataArray value FString");
    if (!metadata_text) {
        return std::unexpected(metadata_text.error());
    }
    const PropertyTagEncodingContext context{&package, nullptr};
    const PropertyTagDescriptor key_tag = make_tag(key_field, type_tree_node(name_property));
    const PropertyTagDescriptor value_tag = make_tag(value_field, type_tree_node(str_property));
    std::vector<std::uint8_t> element_bytes;
    const Status key_status = append_encoded_entry(element_bytes, key_tag, *key_bytes, context);
    if (!key_status) {
        return std::unexpected(key_status.error());
    }
    const Status value_status =
        append_encoded_entry(element_bytes, value_tag, *metadata_text, context);
    if (!value_status) {
        return std::unexpected(value_status.error());
    }
    element_bytes.insert(element_bytes.end(), 8U, 0U);
    return element_bytes;
}

ValueResult<std::vector<std::uint8_t>> encode_variable_impl(const Package& package,
                                                            const BlueprintFormat& format,
                                                            const VariableInput& input) {
    if (package.summary.versions.ue5 < ue5_version::kPropertyTagCompleteTypeName) {
        return std::unexpected(
            write_error(ErrorCategory::unsupported_operation,
                        "FBPVariableDescription legacy tag emission requires struct GUID metadata "
                        "not supplied by the clean-room descriptor"));
    }
    if (package.byte_swapped != format.swapped) {
        return std::unexpected(
            write_argument_error("Blueprint format byte order must match the package byte order"));
    }
    if ((input.friendly_name_size > 0U && input.friendly_name == nullptr) ||
        (input.default_value_size > 0U && input.default_value == nullptr)) {
        return std::unexpected(write_argument_error("Missing variable string or metadata bytes"));
    }
    if (input.metadata.size() > GMaxMetadataEntries) {
        return std::unexpected(
            write_error(ErrorCategory::unsupported_operation,
                        "FBPVariableDescription metadata count exceeds the entry cap"));
    }
    if (input.replication_condition_is_enum &&
        (input.replication_condition_enum_type_path.index < 0 ||
         input.replication_condition_enum_type_path.number != 0)) {
        return std::unexpected(write_argument_error(
            "Enum ReplicationCondition requires replication_condition_enum_type_path"));
    }

    const NameRef n_var_name_field = require_name_text(package, "VarName");
    const NameRef n_var_guid_field = require_name_text(package, "VarGuid");
    const NameRef n_var_type_field = require_name_text(package, "VarType");
    const NameRef n_friendly_field = require_name_text(package, "FriendlyName");
    const NameRef n_category_field = require_name_text(package, "Category");
    const NameRef n_property_flags_field = require_name_text(package, "PropertyFlags");
    const NameRef n_rep_notify_field = require_name_text(package, "RepNotifyFunc");
    const NameRef n_replication_field = require_name_text(package, "ReplicationCondition");
    const NameRef n_metadata_field = require_name_text(package, "MetaDataArray");
    const NameRef n_default_field = require_name_text(package, "DefaultValue");
    const NameRef n_name_property = require_name_text(package, "NameProperty");
    const NameRef n_struct_property = require_name_text(package, "StructProperty");
    const NameRef n_guid_type = require_name_text(package, "Guid");
    const NameRef n_pin_type_name = require_name_text(package, "EdGraphPinType");
    const NameRef n_text_property = require_name_text(package, "TextProperty");
    const NameRef n_str_property = require_name_text(package, "StrProperty");
    const NameRef n_uint64_property = require_name_text(package, "UInt64Property");
    const NameRef n_byte_property = require_name_text(package, "ByteProperty");
    const NameRef n_enum_property = require_name_text(package, "EnumProperty");
    const NameRef n_array_property = require_name_text(package, "ArrayProperty");
    const NameRef n_metadata_struct = require_name_text(package, "BPVariableMetaDataEntry");
    const NameRef n_core_package = require_name_text(package, "/Script/CoreUObject");
    const NameRef n_meta_key_field = require_name_text(package, "Key");
    const NameRef n_meta_value_field = require_name_text(package, "Value");
    const NameRef required_names[] = {
        n_var_name_field,  n_var_guid_field,       n_var_type_field,   n_friendly_field,
        n_category_field,  n_property_flags_field, n_rep_notify_field, n_replication_field,
        n_metadata_field,  n_default_field,        n_name_property,    n_struct_property,
        n_guid_type,       n_pin_type_name,        n_text_property,    n_str_property,
        n_uint64_property, n_byte_property,        n_enum_property,    n_array_property,
        n_metadata_struct, n_core_package,         n_meta_key_field,   n_meta_value_field};
    for (const NameRef& ref : required_names) {
        if (ref.index < 0) {
            return std::unexpected(write_argument_error(
                "Package name table lacks a required Blueprint variable type or field name"));
        }
    }

    const TypeNameNode name_tree = type_tree_node(n_name_property);
    const TypeNameNode guid_tree = type_tree_node(
        n_struct_property, {type_tree_node(n_guid_type, {type_tree_node(n_core_package)})});
    const TypeNameNode pin_tree = type_tree_node(
        n_struct_property, {type_tree_node(n_pin_type_name, {type_tree_node(n_core_package)})});
    const TypeNameNode text_tree = type_tree_node(n_text_property);
    const TypeNameNode str_tree = type_tree_node(n_str_property);
    const TypeNameNode uint64_tree = type_tree_node(n_uint64_property);
    const TypeNameNode byte_tree = type_tree_node(n_byte_property);
    const TypeNameNode metadata_tree = type_tree_node(
        n_array_property,
        {type_tree_node(n_struct_property,
                        {type_tree_node(n_metadata_struct, {type_tree_node(n_core_package)})})});

    std::vector<std::pair<PropertyTagDescriptor, std::vector<std::uint8_t>>> entries;
    entries.reserve(10U);
    auto add_entry = [&](const PropertyTagDescriptor& tag, std::vector<std::uint8_t> value) {
        entries.emplace_back(tag, std::move(value));
    };

    ValueResult<std::vector<std::uint8_t>> value =
        write_name_bytes(package, input.var_name_ref, format.swapped, "VarName");
    if (!value) {
        return std::unexpected(value.error());
    }
    add_entry(make_tag(n_var_name_field, name_tree), std::move(*value));

    {
        BinaryWriter writer(format.swapped);
        writer.write_guid(input.var_guid);
        add_entry(make_tag(n_var_guid_field, guid_tree), writer.take_bytes());
    }
    {
        ValueResult<std::vector<std::uint8_t>> pin_value =
            blueprint_encode::encode_pin_type(package, input.var_type_desc, format);
        if (!pin_value) {
            return std::unexpected(pin_value.error());
        }
        add_entry(make_tag(n_var_type_field, pin_tree), std::move(*pin_value));
    }
    value = write_fstring_bytes(input.friendly_name, input.friendly_name_size, format.swapped,
                                "Invalid FriendlyName FString");
    if (!value) {
        return std::unexpected(value.error());
    }
    add_entry(make_tag(n_friendly_field, str_tree), std::move(*value));
    {
        const Status text_status = validate_text_record(
            package, input.category_ftext, input.category_ftext_size, format.swapped, "Category");
        if (!text_status) {
            return std::unexpected(text_status.error());
        }
        std::vector<std::uint8_t> category(input.category_ftext,
                                           input.category_ftext + input.category_ftext_size);
        add_entry(make_tag(n_category_field, text_tree), std::move(category));
    }
    {
        BinaryWriter writer(format.swapped);
        writer.write_u64(input.property_flags);
        add_entry(make_tag(n_property_flags_field, uint64_tree), writer.take_bytes());
    }
    value = write_name_bytes(package, input.rep_notify_ref, format.swapped, "RepNotifyFunc");
    if (!value) {
        return std::unexpected(value.error());
    }
    add_entry(make_tag(n_rep_notify_field, name_tree), std::move(*value));
    {
        if (input.replication_condition_is_enum) {
            std::string message;
            if (!validate_enum_path(package, input.replication_condition_enum_type_path, message)) {
                return std::unexpected(write_argument_error(message));
            }
            const TypeNameNode enum_tree = type_tree_node(
                n_enum_property, {type_tree_node(input.replication_condition_enum_type_path),
                                  type_tree_node(n_byte_property)});
            value = write_name_bytes(package, input.replication_condition_enum, format.swapped,
                                     "ReplicationCondition");
            if (!value) {
                return std::unexpected(value.error());
            }
            add_entry(make_tag(n_replication_field, enum_tree), std::move(*value));
        } else {
            add_entry(make_tag(n_replication_field, byte_tree),
                      std::vector<std::uint8_t>(1U, input.replication_condition));
        }
    }
    {
        std::vector<std::uint8_t> metadata_value;
        BinaryWriter array_writer(format.swapped);
        array_writer.write_i32(static_cast<std::int32_t>(input.metadata.size()));
        for (const MetadataInput& entry : input.metadata) {
            ValueResult<std::vector<std::uint8_t>> element =
                encode_metadata_entry(package, format, entry, n_meta_key_field, n_meta_value_field,
                                      n_name_property, n_str_property);
            if (!element) {
                return std::unexpected(element.error());
            }
            array_writer.write_bytes(*element);
        }
        metadata_value = array_writer.take_bytes();
        add_entry(make_tag(n_metadata_field, metadata_tree), std::move(metadata_value));
    }
    value = write_fstring_bytes(input.default_value, input.default_value_size, format.swapped,
                                "Invalid DefaultValue FString");
    if (!value) {
        return std::unexpected(value.error());
    }
    add_entry(make_tag(n_default_field, str_tree), std::move(*value));

    const PropertyTagEncodingContext context{&package, nullptr};
    std::vector<std::uint8_t> encoded;
    for (const auto& entry : entries) {
        const Status status = append_encoded_entry(encoded, entry.first, entry.second, context);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    encoded.insert(encoded.end(), 8U, 0U); /* None terminator FName */
    return encoded;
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

ValueResult<std::vector<std::uint8_t>>
encode_variable(const Package& package, const BlueprintFormat& format, const VariableInput& input) {
    return encode_variable_impl(package, format, input);
}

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

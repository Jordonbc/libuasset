#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/blueprint/blueprint_object_write.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/property_values_detail.h"
#include <libuasset/advanced/property/property_stream_write.h>

namespace {

using libuasset::BlueprintFormat;
using libuasset::ErrorCategory;
using libuasset::Guid;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "blueprint-variable-write";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GMaxMetadataEntries = 4096U;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

libuasset::Error argument_error(const std::string& message) {
    return libuasset::make_error(ErrorCategory::invalid_argument, message, GSection);
}

NameRef require_name_text(const Package& package, const char* text) {
    const std::string_view wanted(text);
    const std::vector<libuasset::NameEntry>& entries = package.names.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].name.to_utf8() == wanted) {
            return NameRef{static_cast<std::int32_t>(index), 0};
        }
    }
    return NameRef{-1, 0};
}

bool validate_name_ref(const Package& package, const NameRef& ref, std::string& message,
                       const char* field) {
    const libuasset::Status status = package.names.validate_reference(ref, package.limits);
    if (!status) {
        message = std::string(field) + ": " + status.error().message;
        return false;
    }
    return true;
}
Guid guid_from_bytes(const std::uint8_t bytes[GGuidBytes]) {
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
    for (std::size_t word = 0U; word < 4U; ++word) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[word * 4U + byte])
                     << static_cast<std::uint32_t>(8U * byte);
        }
        words[word] = value;
    }
    return Guid{words[0], words[1], words[2], words[3]};
}

/** Resolves a caller-supplied enum type path to a non-None name-table entry. */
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

bool write_fstring_bytes(const char* text, std::size_t size, bool swapped,
                         std::vector<std::uint8_t>& out) {
    if (size > 0U && text == nullptr) {
        return false;
    }
    const std::string_view view(text == nullptr ? std::string_view()
                                                : std::string_view(text, size));
    const ValueResult<libuasset::FString> parsed = libuasset::FString::from_utf8(view);
    if (!parsed) {
        return false;
    }
    libuasset::BinaryWriter writer(swapped);
    if (!writer.write_fstring(*parsed)) {
        return false;
    }
    out = writer.take_bytes();
    return true;
}

bool write_name_bytes(const Package& package, const NameRef& ref, bool swapped,
                      std::vector<std::uint8_t>& out, std::string& message, const char* field) {
    if (!validate_name_ref(package, ref, message, field)) {
        return false;
    }
    libuasset::BinaryWriter writer(swapped);
    writer.write_name_ref(ref);
    out = writer.take_bytes();
    return true;
}

libuasset::Status validate_text_record(const Package& package, const std::uint8_t* data,
                                       std::size_t size, bool swapped, const char* field) {
    if (data == nullptr || size == 0U) {
        return std::unexpected(argument_error(std::string(field) + " FText record is missing"));
    }
    libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped);
    libuasset::value_detail::DecodeState state(package, package.limits);
    libuasset::PropertyTypeSpec type;
    type.name = "TextProperty";
    const ValueResult<std::uint32_t> root = libuasset::value_detail::decode_text_value(
        state, reader, 0U, type, UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT, 0U);
    if (!root) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::malformed_property,
                                  std::string(field) + ": " + root.error().message, GSection));
    }
    if (reader.position() != size) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::malformed_property,
            std::string(field) + ": FText record has trailing bytes", GSection));
    }
    return {};
}

uasset_status append_manual_entry(const uasset_package* package, const uasset_property_tag_desc* tag,
                              const std::uint8_t* value, std::size_t value_size,
                              std::vector<std::uint8_t>& out, uasset_error* error) {
    std::uint8_t* tag_bytes = nullptr;
    std::size_t tag_size = 0U;
    const uasset_status status =
        uasset_package_encode_property_tag(package, tag, value_size, &tag_bytes, &tag_size, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (tag_bytes != nullptr && tag_size > 0U) {
        out.insert(out.end(), tag_bytes, tag_bytes + tag_size);
    }
    uasset_buffer_release(tag_bytes);
    if (value_size > 0U) {
        out.insert(out.end(), value, value + value_size);
    }
    return UASSET_OK;
}

uasset_status publish(const std::vector<std::uint8_t>& bytes, std::uint8_t** out_data,
                  std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Variable description output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

uasset_status encode_variable(const uasset_package* package_handle,
                          const uasset_blueprint_format& public_format, const BlueprintFormat& format,
                          const uasset_blueprint_variable_desc& desc, std::uint8_t** out_data,
                          std::size_t* out_size, uasset_error* error) {
    const Package& package = package_handle->package;
    if (package.summary.versions.ue5 < libuasset::ue5_version::kPropertyTagCompleteTypeName) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "FBPVariableDescription legacy tag emission requires struct GUID metadata "
                    "not supplied by the clean-room descriptor");
    }
    if (package.byte_swapped != format.swapped) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Blueprint format byte order must match the package byte order");
    }
    if (desc.struct_size != sizeof(uasset_blueprint_variable_desc)) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid variable descriptor size");
    }
    if (desc.reserved[0] != 0U || desc.reserved[1] != 0U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Variable descriptor padding must be zero");
    }
    if ((desc.friendly_name_size > 0U && desc.friendly_name == nullptr) ||
        (desc.default_value_size > 0U && desc.default_value == nullptr) ||
        (desc.metadata_count > 0U && desc.metadata == nullptr)) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing variable string or metadata bytes");
    }
    if (desc.metadata_count > GMaxMetadataEntries) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "FBPVariableDescription metadata count exceeds the entry cap");
    }
    if (desc.replication_condition_is_enum > 1U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "replication_condition_is_enum must be 0 or 1");
    }
    if (desc.replication_condition_is_enum != 0U &&
        (desc.replication_condition_enum_type_path.index < 0 ||
         desc.replication_condition_enum_type_path.number != 0)) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Enum ReplicationCondition requires replication_condition_enum_type_path");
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
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Package name table lacks a required Blueprint variable type or field "
                        "name");
        }
    }

    const bool enum_condition = desc.replication_condition_is_enum != 0U;
    auto type_node = [](const NameRef& name, std::int32_t children) {
        uasset_property_type_node node{};
        node.name = uasset_name_ref{name.index, name.number};
        node.inner_count = children;
        return node;
    };
    uasset_property_type_node name_type_nodes[1] = {type_node(n_name_property, 0)};
    uasset_property_type_node guid_type_nodes[3] = {
        type_node(n_struct_property, 1), type_node(n_guid_type, 1), type_node(n_core_package, 0)};
    uasset_property_type_node pin_type_nodes[3] = {type_node(n_struct_property, 1),
                                               type_node(n_pin_type_name, 1),
                                               type_node(n_core_package, 0)};
    uasset_property_type_node text_type_nodes[1] = {type_node(n_text_property, 0)};
    uasset_property_type_node str_type_nodes[1] = {type_node(n_str_property, 0)};
    uasset_property_type_node uint64_type_nodes[1] = {type_node(n_uint64_property, 0)};
    uasset_property_type_node byte_type_nodes[1] = {type_node(n_byte_property, 0)};
    uasset_property_type_node enum_type_nodes[3] = {};
    uasset_property_type_node metadata_array_nodes[4] = {
        type_node(n_array_property, 1), type_node(n_struct_property, 1),
        type_node(n_metadata_struct, 1), type_node(n_core_package, 0)};

    std::vector<uasset_property_tag_desc> tags;
    std::vector<uasset_property_stream_entry> entries;
    std::vector<std::vector<std::uint8_t>> values;
    tags.reserve(10U);
    entries.reserve(10U);
    values.reserve(10U);
    auto add_entry = [&](const NameRef& name, const uasset_property_type_node* nodes,
                         std::size_t node_count, std::vector<std::uint8_t> value,
                         std::uint8_t flags = 0U) -> uasset_status {
        uasset_property_tag_desc tag{};
        tag.struct_size = static_cast<std::uint32_t>(sizeof(tag));
        tag.name = uasset_name_ref{name.index, name.number};
        tag.type_nodes = nodes;
        tag.type_node_count = node_count;
        tag.flags = flags;
        tags.push_back(tag);
        values.push_back(std::move(value));
        uasset_property_stream_entry entry{};
        entry.tag = &tags.back();
        entry.value = values.back().empty() ? nullptr : values.back().data();
        entry.value_size = values.back().size();
        entries.push_back(entry);
        return UASSET_OK;
    };

    std::string message;
    std::vector<std::uint8_t> value;
    if (!write_name_bytes(package, {desc.var_name.index, desc.var_name.number}, format.swapped,
                          value, message, "VarName")) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str());
    }
    add_entry(n_var_name_field, name_type_nodes, 1U, value);

    {
        libuasset::BinaryWriter writer(format.swapped);
        writer.write_guid(guid_from_bytes(desc.var_guid));
        add_entry(n_var_guid_field, guid_type_nodes, 3U, writer.take_bytes());
    }

    {
        std::uint8_t* pin_bytes = nullptr;
        std::size_t pin_size = 0U;
        const uasset_status pin_status = uasset_blueprint_encode_pin_type(
            package_handle, &desc.var_type, &public_format, &pin_bytes, &pin_size, error);
        if (pin_status != UASSET_OK) {
            return pin_status;
        }
        std::vector<std::uint8_t> pin_value(pin_bytes, pin_bytes + pin_size);
        uasset_buffer_release(pin_bytes);
        add_entry(n_var_type_field, pin_type_nodes, 3U, std::move(pin_value));
    }

    {
        if (!write_fstring_bytes(desc.friendly_name, desc.friendly_name_size, format.swapped,
                                 value)) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid FriendlyName FString");
        }
        add_entry(n_friendly_field, str_type_nodes, 1U, value);
    }

    {
        const libuasset::Status text_status = validate_text_record(
            package, desc.category_ftext, desc.category_ftext_size, format.swapped, "Category");
        if (!text_status) {
            return set_error(error, text_status.error());
        }
        std::vector<std::uint8_t> category(desc.category_ftext,
                                           desc.category_ftext + desc.category_ftext_size);
        add_entry(n_category_field, text_type_nodes, 1U, std::move(category));
    }

    {
        libuasset::BinaryWriter writer(format.swapped);
        writer.write_u64(desc.property_flags);
        add_entry(n_property_flags_field, uint64_type_nodes, 1U, writer.take_bytes());
    }

    {
        if (!write_name_bytes(package, {desc.rep_notify_func.index, desc.rep_notify_func.number},
                              format.swapped, value, message, "RepNotifyFunc")) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str());
        }
        add_entry(n_rep_notify_field, name_type_nodes, 1U, value);
    }

    {
        if (enum_condition) {
            const NameRef enum_value{desc.replication_condition_enum.index,
                                     desc.replication_condition_enum.number};
            const NameRef enum_path{desc.replication_condition_enum_type_path.index,
                                    desc.replication_condition_enum_type_path.number};
            if (!validate_enum_path(package, enum_path, message)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str());
            }
            /* Spec 10 §5.1: EnumProperty(enum type path, ByteProperty). */
            enum_type_nodes[0] = type_node(n_enum_property, 2);
            enum_type_nodes[1] = type_node(enum_path, 0);
            enum_type_nodes[2] = type_node(n_byte_property, 0);
            if (!write_name_bytes(package, enum_value, format.swapped, value, message,
                                  "ReplicationCondition")) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str());
            }
            add_entry(n_replication_field, enum_type_nodes, 3U, value);
        } else {
            value.assign(1U, desc.replication_condition);
            add_entry(n_replication_field, byte_type_nodes, 1U, value);
        }
    }

    {
        std::vector<std::uint8_t> metadata_value;
        libuasset::BinaryWriter array_writer(format.swapped);
        array_writer.write_i32(static_cast<std::int32_t>(desc.metadata_count));
        for (std::size_t index = 0U; index < desc.metadata_count; ++index) {
            const uasset_blueprint_variable_metadata_desc& entry = desc.metadata[index];
            if (entry.value_size > 0U && entry.value == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing metadata value bytes");
            }
            std::vector<std::uint8_t> key_bytes;
            std::vector<std::uint8_t> metadata_text;
            if (!write_name_bytes(package, {entry.key.index, entry.key.number}, format.swapped,
                                  key_bytes, message, "MetaDataArray.Key")) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str());
            }
            if (!write_fstring_bytes(entry.value, entry.value_size, format.swapped,
                                     metadata_text)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid MetaDataArray value FString");
            }
            uasset_property_tag_desc element_tags[2];
            std::memset(element_tags, 0, sizeof element_tags);
            element_tags[0].struct_size = static_cast<std::uint32_t>(sizeof(element_tags[0]));
            element_tags[0].name = uasset_name_ref{n_meta_key_field.index, 0};
            element_tags[0].type_nodes = name_type_nodes;
            element_tags[0].type_node_count = 1U;
            element_tags[1].struct_size = static_cast<std::uint32_t>(sizeof(element_tags[1]));
            element_tags[1].name = uasset_name_ref{n_meta_value_field.index, 0};
            element_tags[1].type_nodes = str_type_nodes;
            element_tags[1].type_node_count = 1U;
            uasset_property_stream_entry element_entries[2];
            std::memset(element_entries, 0, sizeof element_entries);
            element_entries[0].tag = &element_tags[0];
            element_entries[0].value = key_bytes.data();
            element_entries[0].value_size = key_bytes.size();
            element_entries[1].tag = &element_tags[1];
            element_entries[1].value = metadata_text.data();
            element_entries[1].value_size = metadata_text.size();
            std::vector<std::uint8_t> element_bytes;
            const uasset_status key_status =
                append_manual_entry(package_handle, &element_tags[0], key_bytes.data(),
                                    key_bytes.size(), element_bytes, error);
            if (key_status != UASSET_OK) {
                return key_status;
            }
            const uasset_status value_status =
                append_manual_entry(package_handle, &element_tags[1], metadata_text.data(),
                                    metadata_text.size(), element_bytes, error);
            if (value_status != UASSET_OK) {
                return value_status;
            }
            element_bytes.insert(element_bytes.end(), 8U, 0U);
            array_writer.write_bytes(element_bytes);
        }
        metadata_value = array_writer.take_bytes();
        add_entry(n_metadata_field, metadata_array_nodes, 4U, std::move(metadata_value));
    }

    {
        if (!write_fstring_bytes(desc.default_value, desc.default_value_size, format.swapped,
                                 value)) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid DefaultValue FString");
        }
        add_entry(n_default_field, str_type_nodes, 1U, value);
    }

    std::vector<std::uint8_t> encoded;
    for (const uasset_property_stream_entry& entry : entries) {
        const uasset_status entry_status = append_manual_entry(package_handle, entry.tag, entry.value,
                                                           entry.value_size, encoded, error);
        if (entry_status != UASSET_OK) {
            return entry_status;
        }
    }
    encoded.insert(encoded.end(), 8U, 0U); /* None terminator FName */
    return publish(encoded, out_data, out_size, error);
}

} // namespace

uasset_status uasset_blueprint_encode_variable_description(const uasset_package* package,
                                                   const uasset_blueprint_format* format,
                                                   const uasset_blueprint_variable_desc* description,
                                                   std::uint8_t** out_data, std::size_t* out_size,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || description == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, variable descriptor and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed = libuasset::parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            return encode_variable(package, *format, *parsed, *description, out_data, out_size,
                                   error);
        },
        GSection, "Unexpected Blueprint variable description encode failure");
}

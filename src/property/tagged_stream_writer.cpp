// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_stream_writer.h"

#include <limits>
#include <string_view>
#include <utility>

#include "property/property_tag_wire.h"
#include "property/tagged_stream_constants.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "property-tag";
constexpr std::size_t GMaxTypeTreeDepth = 64U;
constexpr std::uint64_t GMaxTypeTreeNodes = 1ULL << 16;

Error tag_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

const NameTable& context_names(const PropertyTagEncodingContext& context) noexcept {
    return context.names != nullptr ? *context.names : context.package->names;
}

Status validate_any_name(const NameTable& names, const NameRef& ref, const ParseLimits& limits,
                         const char* what) {
    const Status validated = names.validate_reference(ref, limits);
    if (!validated) {
        return validated;
    }
    if (names.is_none(ref)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument, what));
    }
    return {};
}

Status validate_optional_extra_name(const NameTable& names, const NameRef& ref,
                                    const ParseLimits& limits) {
    if (ref.is_none_index()) {
        return {};
    }
    const Status validated = names.validate_reference(ref, limits);
    if (!validated) {
        return validated;
    }
    return {};
}

bool has_extra_name(const NameTable& names, const NameRef& ref) noexcept {
    return tagged_has_extra_name(names, ref);
}

bool name_ref_has_value(const NameRef& ref) noexcept {
    return !ref.is_none_index() || ref.number != 0;
}

bool type_tree_has_value(const TypeNameNode& node) noexcept {
    return name_ref_has_value(node.name) || node.inner_count != 0 || !node.children.empty() ||
           !node.name_text.empty();
}

Status reject_legacy_fields_on_modern(const PropertyTagDescriptor& descriptor) {
    if (name_ref_has_value(descriptor.legacy_type)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_type"));
    }
    if (name_ref_has_value(descriptor.legacy_inner_type)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_inner_type"));
    }
    if (name_ref_has_value(descriptor.legacy_value_type)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_value_type"));
    }
    if (name_ref_has_value(descriptor.legacy_struct_name)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_struct_name"));
    }
    if (!descriptor.legacy_struct_guid.is_zero()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_struct_guid"));
    }
    if (name_ref_has_value(descriptor.legacy_enum_name)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern property tag cannot carry legacy_enum_name"));
    }
    return {};
}

Status reject_modern_fields_on_legacy(const PropertyTagDescriptor& descriptor) {
    if (type_tree_has_value(descriptor.type_tree)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Legacy property tag cannot carry a modern type_tree"));
    }
    if (descriptor.flags != 0U) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Legacy property tag cannot carry modern flags"));
    }
    return {};
}

Status validate_type_tree_node(const TypeNameNode& node, const NameTable& names,
                               const ParseLimits& limits, std::size_t depth, std::uint64_t& nodes) {
    if (depth > GMaxTypeTreeDepth) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property type-name tree is too deep"));
    }
    if (nodes >= GMaxTypeTreeNodes) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property type-name tree is too large"));
    }
    const Status named = validate_any_name(names, node.name, limits, "Type-name node is None");
    if (!named) {
        return named;
    }
    if (node.inner_count < 0 ||
        static_cast<std::size_t>(node.inner_count) != node.children.size()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Type-name InnerCount must equal its child count"));
    }
    ++nodes;
    for (const TypeNameNode& child : node.children) {
        const Status child_status =
            validate_type_tree_node(child, names, limits, depth + 1U, nodes);
        if (!child_status) {
            return child_status;
        }
    }
    return {};
}

Status write_type_tree(SaveArchive& archive, const TypeNameNode& node) {
    return transfer_type_name_node(archive, node, TagWireNoHooks{});
}

Status validate_extension_block(const PropertyTagDescriptor& descriptor) {
    if (!descriptor.has_extensions) {
        if (descriptor.overridden_property_operation != 0U ||
            descriptor.experimental_overridable_logic || descriptor.experimental_external_objects) {
            return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                             "Extension payload requires has_extensions"));
        }
        return {};
    }
    const std::uint8_t mask = descriptor.extension_mask;
    if (extension_mask_is_reserved(mask)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Property extension mask bit 0 is reserved"));
    }
    if (extension_mask_has_unknown_bits(mask)) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property extension mask has unknown bits"));
    }
    if (extension_mask_is_overridable(mask)) {
        if (!overridden_property_operation_is_valid(descriptor.overridden_property_operation)) {
            return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                             "OverriddenPropertyOperation is outside 0..6"));
        }
    } else if (descriptor.overridden_property_operation != 0U ||
               descriptor.experimental_overridable_logic) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Overridable payload without its extension mask bit"));
    }
    if (!extension_mask_has_external_objects(mask) && descriptor.experimental_external_objects) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "External objects payload without its mask bit"));
    }
    return {};
}

std::uint8_t derive_modern_flags(const PropertyTagDescriptor& descriptor,
                                 bool bool_property) noexcept {
    std::uint8_t flags = 0U;
    if (descriptor.has_array_index) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagHasArrayIndex);
    }
    if (descriptor.has_property_guid) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagHasPropertyGuid);
    }
    if (descriptor.has_extensions) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagHasExtensions);
    }
    if (descriptor.binary_or_native_serialize) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagHasBinaryOrNativeSerialize);
    }
    if (bool_property && descriptor.bool_true) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagBoolTrue);
    }
    if (descriptor.skipped_serialize) {
        flags = static_cast<std::uint8_t>(flags | GTagFlagSkippedSerialize);
    }
    return flags;
}

Status validate_modern_descriptor(const PropertyTagDescriptor& descriptor, const Package& package,
                                  const NameTable& names, std::string& root_text) {
    const Status legacy_fields = reject_legacy_fields_on_modern(descriptor);
    if (!legacy_fields) {
        return legacy_fields;
    }
    std::uint64_t nodes = 0U;
    const Status tree =
        validate_type_tree_node(descriptor.type_tree, names, package.limits, 0U, nodes);
    if (!tree) {
        return tree;
    }
    const ValueResult<std::string> root = names.resolve_utf8(descriptor.type_tree.name);
    if (!root) {
        return std::unexpected(root.error());
    }
    root_text = *root;
    const bool bool_property = tag_type_is_bool_property(root_text);
    if (bool_property && !descriptor.type_tree.children.empty()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern BoolProperty type tree has children"));
    }
    if (descriptor.bool_true && !bool_property) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "BoolTrue is only valid for BoolProperty"));
    }
    if (descriptor.has_array_index && descriptor.array_index < 0) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "ArrayIndex must be nonnegative"));
    }
    if (!descriptor.has_array_index && descriptor.array_index != 0) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "ArrayIndex requires has_array_index"));
    }
    if (descriptor.skipped_serialize &&
        (descriptor.bool_true || descriptor.binary_or_native_serialize)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "SkippedSerialize conflicts with bool/native flags"));
    }
    if (descriptor.binary_or_native_serialize && (bool_property || descriptor.skipped_serialize)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "BinaryOrNativeSerialize requires a value region"));
    }
    const Status extension = validate_extension_block(descriptor);
    if (!extension) {
        return extension;
    }
    if (tag_flags_have_unknown_bits(descriptor.flags)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Unknown modern property tag flag bits are refused"));
    }
    const std::uint8_t derived = derive_modern_flags(descriptor, bool_property);
    if (descriptor.flags != 0U && descriptor.flags != derived) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Modern flag bits disagree with descriptor fields"));
    }
    return {};
}

Status validate_legacy_descriptor(const PropertyTagDescriptor& descriptor, const Package& package,
                                  const NameTable& names, const VersionView& versions,
                                  std::string& root_text) {
    const Status modern_fields = reject_modern_fields_on_legacy(descriptor);
    if (!modern_fields) {
        return modern_fields;
    }
    const Status type = validate_any_name(names, descriptor.legacy_type, package.limits,
                                          "Legacy Type name is None");
    if (!type) {
        return type;
    }
    const ValueResult<std::string> text = names.resolve_utf8(descriptor.legacy_type);
    if (!text) {
        return std::unexpected(text.error());
    }
    root_text = *text;
    if (descriptor.array_index < 0) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "ArrayIndex must be nonnegative"));
    }
    if (!descriptor.has_array_index && descriptor.array_index != 0) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "ArrayIndex requires has_array_index"));
    }
    if (descriptor.binary_or_native_serialize) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Legacy tags cannot represent BinaryOrNativeSerialize"));
    }
    if (descriptor.skipped_serialize) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Legacy tags cannot represent SkippedSerialize"));
    }
    if (descriptor.bool_true && !tag_type_is_bool_property(root_text)) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Legacy BoolVal is only valid for BoolProperty"));
    }
    const Status extension = validate_extension_block(descriptor);
    if (!extension) {
        return extension;
    }
    if (descriptor.has_extensions && !legacy_tag_has_extension_block(versions)) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Legacy extension block requires UE5 1011"));
    }
    if (descriptor.has_property_guid && !legacy_tag_has_property_guid(versions)) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Legacy PropertyGuid requires UE4 503"));
    }
    const LegacyTagExtras supported = legacy_tag_extras_for(root_text, versions);
    const bool has_struct = has_extra_name(names, descriptor.legacy_struct_name);
    const bool has_struct_guid = !descriptor.legacy_struct_guid.is_zero();
    const bool has_inner = has_extra_name(names, descriptor.legacy_inner_type);
    const bool has_value = has_extra_name(names, descriptor.legacy_value_type);
    const bool has_enum = has_extra_name(names, descriptor.legacy_enum_name);
    for (const NameRef& ref : {descriptor.legacy_inner_type, descriptor.legacy_value_type,
                               descriptor.legacy_struct_name, descriptor.legacy_enum_name}) {
        const Status validated = validate_optional_extra_name(names, ref, package.limits);
        if (!validated) {
            return validated;
        }
    }
    if (root_text == "StructProperty") {
        if (!has_struct) {
            return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                             "Legacy StructProperty needs StructName"));
        }
        if (has_struct_guid && !supported.struct_guid) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Legacy StructGuid requires UE4 441"));
        }
        if (has_inner || has_value || has_enum) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Unexpected legacy Struct extras"));
        }
        return {};
    }
    if (has_struct || has_struct_guid) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Struct extras are only valid for StructProperty"));
    }
    if (root_text == "ByteProperty" || root_text == "EnumProperty") {
        if (root_text == "EnumProperty" && !has_enum) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Legacy EnumProperty needs EnumName"));
        }
        if (has_inner || has_value) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Unexpected legacy enum extras"));
        }
        return {};
    }
    if (has_enum) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "EnumName is only valid for Byte/EnumProperty"));
    }
    if (root_text == "ArrayProperty") {
        if (supported.inner_type) {
            if (!has_inner) {
                return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                                 "Legacy ArrayProperty needs InnerType"));
            }
        } else if (has_inner) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Legacy InnerType requires UE4 282"));
        }
        if (has_value) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Unexpected legacy ValueType"));
        }
        return {};
    }
    if (root_text == "OptionalProperty") {
        if (!has_inner) {
            return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                             "Legacy OptionalProperty needs InnerType"));
        }
        if (has_value) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Unexpected legacy ValueType"));
        }
        return {};
    }
    if (root_text == "SetProperty" || root_text == "MapProperty") {
        if (supported.inner_type) {
            if (!has_inner) {
                return std::unexpected(
                    tag_error(ErrorCategory::invalid_argument, "Legacy Set/Map needs InnerType"));
            }
            if (root_text == "MapProperty" && !has_value) {
                return std::unexpected(
                    tag_error(ErrorCategory::invalid_argument, "Legacy Map needs ValueType"));
            }
        } else if (has_inner || has_value) {
            return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                             "Legacy Set/Map extras require UE4 509"));
        }
        if (root_text == "SetProperty" && has_value) {
            return std::unexpected(
                tag_error(ErrorCategory::invalid_argument, "Unexpected legacy ValueType"));
        }
        return {};
    }
    if (has_inner || has_value) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Legacy extras are invalid for this type"));
    }
    return {};
}

Status compute_layout(const PropertyTagDescriptor& descriptor,
                      const PropertyTagEncodingContext& context, const VersionView& versions,
                      bool modern, PropertyTagLayout& layout, std::string& root_text) {
    const Package& package = *context.package;
    const NameTable& names = context_names(context);
    std::uint64_t cursor = GTagNameRefWireBytes;
    if (modern) {
        const Status status = validate_modern_descriptor(descriptor, package, names, root_text);
        if (!status) {
            return status;
        }
        std::uint64_t nodes = 0U;
        const Status tree =
            validate_type_tree_node(descriptor.type_tree, names, package.limits, 0U, nodes);
        if (!tree) {
            return tree;
        }
        const bool bool_property = tag_type_is_bool_property(root_text);
        layout.modern = true;
        layout.has_value_bytes =
            tag_has_value_region(true, bool_property, descriptor.skipped_serialize);
        cursor += nodes * GPropertyTypeNodeWireBytes;
        layout.size_field_offset = cursor;
        layout.bool_wire_offset = layout.size_field_offset + GTagInt32WireBytes;
        layout.bool_wire_mask = bool_property ? tag_bool_wire_mask(true) : 0U;
        cursor +=
            modern_tag_tail_wire_bytes(descriptor.has_array_index, descriptor.has_property_guid,
                                       descriptor.has_extensions, descriptor.extension_mask);
        layout.tag_size = cursor;
        return {};
    }
    const Status status =
        validate_legacy_descriptor(descriptor, package, names, versions, root_text);
    if (!status) {
        return status;
    }
    const bool bool_property = tag_type_is_bool_property(root_text);
    const LegacyTagExtras extras = legacy_tag_extras_for(root_text, versions);
    layout.modern = false;
    layout.has_value_bytes =
        tag_has_value_region(false, bool_property, descriptor.skipped_serialize);
    cursor += GTagNameRefWireBytes; // Type
    layout.size_field_offset = cursor;
    cursor += GTagInt32WireBytes;
    cursor += GTagInt32WireBytes; // ArrayIndex
    if (extras.bool_value) {
        layout.bool_wire_offset = cursor + legacy_tag_bool_value_offset(extras);
        layout.bool_wire_mask = tag_bool_wire_mask(false);
    }
    cursor += legacy_tag_extras_wire_bytes(extras);
    if (legacy_tag_has_property_guid(versions)) {
        cursor += GTagByteWireBytes;
        if (descriptor.has_property_guid) {
            cursor += GTagGuidWireBytes;
        }
    }
    if (legacy_tag_has_extension_block(versions)) {
        cursor += GTagByteWireBytes;
        if (descriptor.has_extensions) {
            cursor += extension_block_payload_bytes(descriptor.extension_mask);
        }
    }
    layout.tag_size = cursor;
    return {};
}

} // namespace

bool select_tag_generation(const PackageFileVersion& versions) noexcept {
    return tag_encoding_is_modern(versions);
}

ValueResult<PropertyTagLayout> plan_property_tag(const PropertyTagDescriptor& descriptor,
                                                 const PropertyTagEncodingContext& context) {
    if (context.package == nullptr) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Tag encoding requires a target package"));
    }
    const Package& package = *context.package;
    if (context_names(context).empty()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Tag encoding requires a nonempty name table"));
    }
    if (package.summary.versions.is_unversioned_native()) {
        return std::unexpected(tag_error(ErrorCategory::unsupported_unversioned,
                                         "Unversioned packages are unsupported"));
    }
    const NameTable& names = context_names(context);
    const Status named = validate_any_name(names, descriptor.name, package.limits,
                                           "Non-terminator tag cannot use the None name");
    if (!named) {
        return std::unexpected(named.error());
    }
    PropertyTagLayout layout;
    std::string root_text;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const bool modern = select_tag_generation(package.summary.versions);
    const Status status = compute_layout(descriptor, context, versions, modern, layout, root_text);
    if (!status) {
        return std::unexpected(status.error());
    }
    return layout;
}

ValueResult<PropertyTagLayout> encode_property_tag(const PropertyTagDescriptor& descriptor,
                                                   std::uint64_t value_size,
                                                   const PropertyTagEncodingContext& context,
                                                   std::vector<std::uint8_t>& out) {
    if (value_size > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property value size exceeds int32 Size"));
    }
    if (value_size > GMaximumTaggedEntryBytes) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property value exceeds stream limits"));
    }
    PropertyTagLayout layout;
    std::string root_text;
    if (context.package == nullptr) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Tag encoding requires a target package"));
    }
    const Package& package = *context.package;
    const NameTable& names = context_names(context);
    if (names.empty()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Tag encoding requires a nonempty name table"));
    }
    if (package.summary.versions.is_unversioned_native()) {
        return std::unexpected(tag_error(ErrorCategory::unsupported_unversioned,
                                         "Unversioned packages are unsupported"));
    }
    const Status named = validate_any_name(names, descriptor.name, package.limits,
                                           "Non-terminator tag cannot use the None name");
    if (!named) {
        return std::unexpected(named.error());
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const Status planned =
        compute_layout(descriptor, context, versions,
                       select_tag_generation(package.summary.versions), layout, root_text);
    if (!planned) {
        return std::unexpected(planned.error());
    }
    if (!layout.has_value_bytes && value_size != 0U) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Bool/Skipped tag requires a zero value size"));
    }
    BinaryWriter writer(package.byte_swapped);
    SaveArchive archive(writer);
    Status write_status = archive.name_ref(descriptor.name);
    if (!write_status) {
        return std::unexpected(write_status.error());
    }
    if (layout.modern) {
        write_status = write_type_tree(archive, descriptor.type_tree);
        if (!write_status) {
            return std::unexpected(write_status.error());
        }
        const bool bool_property = tag_type_is_bool_property(root_text);
        ModernTagHeaderWire wire;
        wire.size = static_cast<std::int32_t>(value_size);
        wire.flags = descriptor.flags != 0U ? descriptor.flags
                                            : derive_modern_flags(descriptor, bool_property);
        wire.array_index = descriptor.array_index;
        wire.property_guid = descriptor.property_guid;
        wire.extensions.mask = descriptor.extension_mask;
        wire.extensions.overridden_property_operation = descriptor.overridden_property_operation;
        wire.extensions.experimental_overridable_logic = descriptor.experimental_overridable_logic;
        wire.extensions.experimental_external_objects = descriptor.experimental_external_objects;
        write_status = transfer_modern_tag_tail(archive, wire, TagWireNoHooks{});
        if (!write_status) {
            return std::unexpected(write_status.error());
        }
    } else {
        LegacyTagHeaderWire wire;
        wire.legacy_type = descriptor.legacy_type;
        wire.size = static_cast<std::int32_t>(value_size);
        wire.array_index = descriptor.array_index;
        wire.extras.struct_name = descriptor.legacy_struct_name;
        wire.extras.struct_guid = descriptor.legacy_struct_guid;
        wire.extras.bool_value = descriptor.bool_true ? GLegacyBoolTrueByte : 0U;
        wire.extras.enum_name = descriptor.legacy_enum_name;
        wire.extras.inner_type = descriptor.legacy_inner_type;
        wire.extras.value_type = descriptor.legacy_value_type;
        wire.has_property_guid = descriptor.has_property_guid;
        wire.property_guid = descriptor.property_guid;
        wire.has_extensions = descriptor.has_extensions;
        wire.extensions.mask = descriptor.extension_mask;
        wire.extensions.overridden_property_operation = descriptor.overridden_property_operation;
        wire.extensions.experimental_overridable_logic = descriptor.experimental_overridable_logic;
        wire.extensions.experimental_external_objects = descriptor.experimental_external_objects;
        write_status =
            transfer_legacy_tag_header(archive, wire, root_text, versions, TagWireNoHooks{});
        if (!write_status) {
            return std::unexpected(write_status.error());
        }
    }
    if (writer.size() != layout.tag_size) {
        return std::unexpected(tag_error(ErrorCategory::internal_error,
                                         "Computed tag layout disagrees with encoding"));
    }
    if (out.size() > out.max_size() - writer.bytes().size()) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Encoded tag exceeds buffer limits"));
    }
    out.insert(out.end(), writer.bytes().begin(), writer.bytes().end());
    return layout;
}

ValueResult<PropertyTagLayout> encode_property_entry(const PropertyTagDescriptor& descriptor,
                                                     std::span<const std::uint8_t> value,
                                                     const PropertyTagEncodingContext& context,
                                                     std::vector<std::uint8_t>& out) {
    const ValueResult<PropertyTagLayout> planned = plan_property_tag(descriptor, context);
    if (!planned) {
        return std::unexpected(planned.error());
    }
    if (!planned->has_value_bytes && !value.empty()) {
        return std::unexpected(tag_error(ErrorCategory::invalid_argument,
                                         "Bool/Skipped tag must not carry value bytes"));
    }
    if (value.size() > GMaximumTaggedEntryBytes) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property value exceeds stream limits"));
    }
    std::vector<std::uint8_t> tag_bytes;
    const std::uint64_t value_size = planned->has_value_bytes ? value.size() : 0U;
    const ValueResult<PropertyTagLayout> layout =
        encode_property_tag(descriptor, value_size, context, tag_bytes);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    if (tag_bytes.size() > out.max_size() - value.size()) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Encoded property entry is too large"));
    }
    out.insert(out.end(), tag_bytes.begin(), tag_bytes.end());
    if (planned->has_value_bytes) {
        out.insert(out.end(), value.begin(), value.end());
    }
    return layout;
}

ValueResult<std::vector<std::uint8_t>> encode_property_type_tree(const TypeNameNode& root,
                                                                 const Package& package) {
    if (package.summary.versions.is_unversioned_native()) {
        return std::unexpected(tag_error(ErrorCategory::unsupported_unversioned,
                                         "Unversioned packages are unsupported"));
    }
    if (package.names.empty()) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Type-tree encoding requires names"));
    }
    std::uint64_t nodes = 0U;
    const Status tree = validate_type_tree_node(root, package.names, package.limits, 0U, nodes);
    if (!tree) {
        return std::unexpected(tree.error());
    }
    BinaryWriter writer(package.byte_swapped);
    SaveArchive archive(writer);
    const Status written = write_type_tree(archive, root);
    if (!written) {
        return std::unexpected(written.error());
    }
    return writer.take_bytes();
}

Status backpatch_property_tag_size(std::vector<std::uint8_t>& tag, std::uint64_t tag_offset,
                                   std::uint64_t size_field_offset, std::uint64_t value_size,
                                   bool byte_swapped) {
    if (tag_offset > tag.size() || size_field_offset > tag.size() - tag_offset ||
        GTagInt32WireBytes > tag.size() - tag_offset - size_field_offset) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Size field lies outside the tag"));
    }
    if (value_size > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            tag_error(ErrorCategory::invalid_argument, "Property value size exceeds int32 Size"));
    }
    BinaryWriter patch(byte_swapped);
    patch.write_i32(static_cast<std::int32_t>(value_size));
    for (std::size_t index = 0; index < patch.bytes().size(); ++index) {
        tag[static_cast<std::size_t>(tag_offset + size_field_offset + index)] =
            patch.bytes()[index];
    }
    return {};
}

} // namespace libuasset

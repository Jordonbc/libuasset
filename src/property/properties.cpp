// SPDX-License-Identifier: MPL-2.0

#include "property/properties.h"

#include <limits>

#include "property/property_tag_wire.h"
#include "property/tagged_stream_constants.h"

namespace libuasset {

namespace {

struct TypeTreeParseHooks {
    const NameTable& names;
    const ParseLimits& limits;
    std::size_t& node_count;

    Status before_type_node(LoadArchive& archive, std::size_t depth) {
        const std::size_t max_depth = effective_max_nesting_depth(limits);
        const std::size_t max_nodes = effective_max_type_tree_nodes(limits);
        if (depth > max_depth) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property type-name tree exceeds nesting limit",
                                              "property-type-tree", archive.position()));
        }
        if (node_count >= max_nodes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property type-name tree exceeds node limit",
                                              "property-type-tree", archive.position()));
        }
        ++node_count;
        return {};
    }

    Status after_type_node_name(LoadArchive&, TypeNameNode& node) {
        const Status status = names.validate_reference(node.name, limits);
        if (!status) {
            return status;
        }
        ValueResult<std::string> name_text = names.resolve_utf8(node.name);
        if (!name_text) {
            return std::unexpected(name_text.error());
        }
        node.name_text = std::move(*name_text);
        return {};
    }

    Status after_type_node_inner_count(LoadArchive& archive, TypeNameNode& node) {
        if (node.inner_count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property type-name node has negative InnerCount",
                                              "property-type-tree",
                                              archive.position() - GTagInt32WireBytes));
        }
        const std::size_t max_nodes = effective_max_type_tree_nodes(limits);
        const std::uint64_t inner_count = static_cast<std::uint64_t>(node.inner_count);
        const std::uint64_t remaining_nodes = max_nodes - node_count;
        if (inner_count > static_cast<std::uint64_t>(max_nodes) || inner_count > remaining_nodes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property type-name node has excessive InnerCount",
                                              "property-type-tree",
                                              archive.position() - GTagInt32WireBytes));
        }
        if (inner_count > archive.remaining() / GPropertyTypeNodeWireBytes) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Property type-name node InnerCount exceeds remaining input",
                           "property-type-tree", archive.position() - GTagInt32WireBytes));
        }
        return {};
    }
};

ValueResult<TypeNameNode> read_type_node(BinaryReader& reader, const NameTable& names,
                                         const ParseLimits& limits, std::size_t depth,
                                         std::size_t& node_count) {
    LoadArchive archive(reader);
    TypeNameNode node;
    TypeTreeParseHooks hooks{names, limits, node_count};
    const Status status = transfer_type_name_node(archive, node, hooks, depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    return node;
}

struct ExtensionParseHooks {
    Status after_extension_mask(LoadArchive& archive, PropertyExtensionWire& wire) {
        if (extension_mask_is_reserved(wire.mask)) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "Property extension mask bit 0 is reserved and has unknown payload length",
                "property-extensions", archive.position() - GTagByteWireBytes));
        }
        if (extension_mask_has_unknown_bits(wire.mask)) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "Property extension mask contains unknown bits; payload length is indeterminate",
                "property-extensions", archive.position() - GTagByteWireBytes));
        }
        return {};
    }

    Status after_extension_operation(LoadArchive& archive, PropertyExtensionWire& wire) {
        if (!overridden_property_operation_is_valid(wire.overridden_property_operation)) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property, "OverriddenPropertyOperation is outside 0..6",
                "property-extensions", archive.position() - GTagByteWireBytes));
        }
        return {};
    }
};

void apply_extension_wire(TaggedPropertyTag& tag, const PropertyExtensionWire& wire) {
    tag.has_extensions = true;
    tag.extension_mask = wire.mask;
    tag.has_overridable_information = extension_mask_is_overridable(wire.mask);
    tag.overridden_property_operation = wire.overridden_property_operation;
    tag.experimental_overridable_logic = wire.experimental_overridable_logic;
    tag.has_external_objects = extension_mask_has_external_objects(wire.mask);
    tag.experimental_external_objects = wire.experimental_external_objects;
}

struct RootControlParseHooks {
    Status after_root_control_mask(LoadArchive& archive, PropertyRootControlWire& wire) {
        if (root_control_mask_has_unknown_bits(wire.mask)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Root class-control mask contains unknown extension bits",
                           "property-stream", archive.position() - GTagByteWireBytes));
        }
        return {};
    }

    Status after_root_control_operation(LoadArchive& archive, PropertyRootControlWire& wire) {
        if (!overridden_property_operation_is_valid(wire.overridden_operation)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Root OverriddenPropertyOperation is outside 0..6",
                                              "property-stream",
                                              archive.position() - GTagByteWireBytes));
        }
        return {};
    }
};

Status read_root_control(BinaryReader& reader, TaggedPropertyStream& stream) {
    LoadArchive archive(reader);
    PropertyRootControlWire wire;
    RootControlParseHooks hooks;
    const Status status = transfer_root_control(archive, wire, hooks);
    if (!status) {
        return status;
    }
    stream.has_root_class_control = wire.has_root_class_control;
    stream.root_control_mask = wire.mask;
    stream.root_has_overridden_operation = wire.has_overridden_operation;
    stream.root_overridden_operation = wire.overridden_operation;
    return {};
}

struct ModernTagParseHooks : ExtensionParseHooks {
    ModernTagParseHooks(TaggedPropertyTag& tag_value, std::uint64_t start)
        : tag(tag_value), tag_start(start) {}

    Status after_modern_tag_size(LoadArchive& archive, ModernTagHeaderWire& wire) {
        tag.size_field_offset =
            static_cast<std::int32_t>(archive.position() - GTagInt32WireBytes - tag_start);
        if (wire.size < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property tag Size is negative", "property-tag",
                                              archive.position() - GTagInt32WireBytes));
        }
        return {};
    }

    TaggedPropertyTag& tag;
    std::uint64_t tag_start = 0U;
};

struct LegacyTagParseHooks : ExtensionParseHooks {
    LegacyTagParseHooks(const NameTable& names_value, const ParseLimits& limits_value,
                        TaggedPropertyTag& tag_value, std::uint64_t start)
        : names(names_value), limits(limits_value), tag(tag_value), tag_start(start) {}

    Status after_legacy_tag_type(LoadArchive&, LegacyTagHeaderWire& wire,
                                 std::string& root_type_name) {
        const Status status = names.validate_reference(wire.legacy_type, limits);
        if (!status) {
            return status;
        }
        ValueResult<std::string> type_text = names.resolve_utf8(wire.legacy_type);
        if (!type_text) {
            return std::unexpected(type_text.error());
        }
        root_type_name = std::move(*type_text);
        return {};
    }

    Status after_legacy_tag_size(LoadArchive& archive, LegacyTagHeaderWire& wire) {
        tag.size_field_offset =
            static_cast<std::int32_t>(archive.position() - GTagInt32WireBytes - tag_start);
        if (wire.size < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property tag Size is negative", "property-tag",
                                              archive.position() - GTagInt32WireBytes));
        }
        return {};
    }

    Status after_legacy_tag_extra(LoadArchive& archive, const LegacyTagExtras& extras,
                                  LegacyTagExtraField field, LegacyTagExtrasWire& wire) {
        switch (field) {
        case LegacyTagExtraField::struct_name:
            return names.validate_reference(wire.struct_name, limits);
        case LegacyTagExtraField::struct_guid:
            return {};
        case LegacyTagExtraField::bool_value:
            if (wire.bool_value > GLegacyBoolTrueByte) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_property, "Legacy BoolProperty BoolVal is not 0/1",
                    "property-tag", archive.position() - GTagByteWireBytes));
            }
            tag.has_legacy_bool_value = true;
            tag.legacy_bool_value = wire.bool_value == GLegacyBoolTrueByte;
            tag.bool_true = tag.legacy_bool_value;
            tag.bool_wire_offset = archive.position() - GTagByteWireBytes;
            tag.bool_wire_mask = tag_bool_wire_mask(false);
            return {};
        case LegacyTagExtraField::enum_name:
            return names.validate_reference(wire.enum_name, limits);
        case LegacyTagExtraField::inner_type:
            if (extras.value_type) {
                return {};
            }
            return names.validate_reference(wire.inner_type, limits);
        case LegacyTagExtraField::value_type: {
            const Status inner = names.validate_reference(wire.inner_type, limits);
            if (!inner) {
                return inner;
            }
            return names.validate_reference(wire.value_type, limits);
        }
        }
        return {};
    }

    Status after_legacy_property_guid_flag(LoadArchive& archive, LegacyTagHeaderWire& wire) {
        if (wire.has_property_guid_byte > GLegacyBoolTrueByte) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Legacy HasPropertyGuid is not 0/1", "property-tag",
                                              archive.position() - GTagByteWireBytes));
        }
        return {};
    }

    const NameTable& names;
    const ParseLimits& limits;
    TaggedPropertyTag& tag;
    std::uint64_t tag_start = 0U;
};

ValueResult<TaggedPropertyTag> parse_tag_header(BinaryReader& reader, bool modern,
                                                const VersionView& versions, const NameTable& names,
                                                const ParseLimits& limits, Diagnostics& diagnostics,
                                                std::uint64_t tag_start) {
    TaggedPropertyTag tag;
    tag.tag_offset = tag_start;
    tag.modern = modern;
    Status status = reader.read_name_ref(tag.name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = names.validate_reference(tag.name, limits);
    if (!status) {
        return std::unexpected(status.error());
    }
    ValueResult<std::string> name_text = names.resolve_utf8(tag.name);
    if (!name_text) {
        return std::unexpected(name_text.error());
    }
    tag.name_text = std::move(*name_text);
    if (names.is_none(tag.name)) {
        tag.terminator = true;
        tag.tag_size = reader.position() - tag_start;
        return tag;
    }
    if (modern) {
        std::size_t node_count = 0;
        ValueResult<TypeNameNode> root_node = read_type_node(reader, names, limits, 0, node_count);
        if (!root_node) {
            return std::unexpected(root_node.error());
        }
        tag.root_type_name = root_node->name_text;
        tag.type_tree.push_back(std::move(*root_node));
        ModernTagHeaderWire wire;
        ModernTagParseHooks hooks(tag, tag_start);
        LoadArchive archive(reader);
        const Status tail_status = transfer_modern_tag_tail(archive, wire, hooks);
        if (!tail_status) {
            return std::unexpected(tail_status.error());
        }
        tag.size = wire.size;
        tag.flags = wire.flags;
        if (tag_type_is_bool_property(tag.root_type_name)) {
            tag.bool_wire_offset =
                tag_start + static_cast<std::uint64_t>(tag.size_field_offset) + GTagInt32WireBytes;
            tag.bool_wire_mask = tag_bool_wire_mask(true);
        }
        tag.has_array_index = tag_flags_have_array_index(tag.flags);
        tag.array_index = wire.array_index;
        tag.has_property_guid = tag_flags_have_property_guid(tag.flags);
        tag.property_guid = wire.property_guid;
        if (tag_flags_have_extensions(tag.flags)) {
            apply_extension_wire(tag, wire.extensions);
        }
        tag.has_binary_or_native_serialize = tag_flags_have_binary_or_native(tag.flags);
        tag.bool_true = tag_flags_have_bool_true(tag.flags);
        tag.skipped_serialize = tag_flags_have_skipped_serialize(tag.flags);
        if (tag_flags_have_unknown_bits(tag.flags)) {
            tag.has_unknown_flags = true;
            diagnostics.warning(ErrorCategory::none,
                                "Property tag has unknown flag bits 0x" +
                                    std::to_string(tag.flags & GTagFlagUnknownMask),
                                "property-tag", true, tag_start);
        }
    } else {
        LegacyTagHeaderWire wire;
        std::string root_type_name;
        LegacyTagParseHooks hooks(names, limits, tag, tag_start);
        LoadArchive archive(reader);
        const Status header_status =
            transfer_legacy_tag_header(archive, wire, root_type_name, versions, hooks);
        if (!header_status) {
            return std::unexpected(header_status.error());
        }
        const LegacyTagExtras extras = legacy_tag_extras_for(root_type_name, versions);
        tag.legacy_type = wire.legacy_type;
        tag.root_type_name = std::move(root_type_name);
        tag.size = wire.size;
        tag.has_array_index = true;
        tag.array_index = wire.array_index;
        tag.has_legacy_struct_name = extras.struct_name;
        tag.legacy_struct_name = wire.extras.struct_name;
        tag.has_legacy_struct_guid = extras.struct_guid;
        tag.legacy_struct_guid = wire.extras.struct_guid;
        tag.has_legacy_enum_name = extras.enum_name;
        tag.legacy_enum_name = wire.extras.enum_name;
        tag.has_legacy_inner_type = extras.inner_type;
        tag.legacy_inner_type = wire.extras.inner_type;
        tag.has_legacy_value_type = extras.value_type;
        tag.legacy_value_type = wire.extras.value_type;
        tag.has_property_guid = wire.has_property_guid;
        tag.property_guid = wire.property_guid;
        if (wire.has_extensions) {
            apply_extension_wire(tag, wire.extensions);
        }
    }
    tag.tag_size = reader.position() - tag_start;
    const bool tagged_bool = tag_type_is_bool_property(tag.root_type_name);
    if (modern && tag.skipped_serialize) {
        tag.has_value_bytes = false;
        if (tag.size != 0) {
            diagnostics.warning(ErrorCategory::malformed_property,
                                "SkippedSerialize tag has nonzero Size; no value bytes are "
                                "present per specification",
                                "property-tag", true, tag_start);
        }
    } else if (tagged_bool) {
        tag.has_value_bytes = false;
        if (tag.size != 0) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "Tagged BoolProperty has nonzero value Size; no value bytes are expected",
                "property-tag", tag_start));
        }
    } else {
        tag.has_value_bytes = true;
        tag.value_offset = reader.position();
        tag.value_size = static_cast<std::uint64_t>(tag.size);
    }
    return tag;
}

} // namespace

ValueResult<TaggedPropertyTag> parse_single_legacy_property_tag(BinaryReader& reader,
                                                                const VersionView& versions,
                                                                const NameTable& names,
                                                                const ParseLimits& limits,
                                                                Diagnostics& diagnostics) {
    const std::uint64_t tag_start = reader.position();
    ValueResult<TaggedPropertyTag> tag =
        parse_tag_header(reader, false, versions, names, limits, diagnostics, tag_start);
    if (!tag) {
        return std::unexpected(tag.error());
    }
    if (tag->terminator) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Inner property tag is an unexpected None terminator",
                                          "property-tag", tag_start));
    }
    return tag;
}

ValueResult<TaggedPropertyStream>
parse_tagged_property_stream(std::span<const std::uint8_t> bytes, bool class_stream,
                             const VersionView& versions, const NameTable& names,
                             const ParseLimits& limits, Diagnostics& diagnostics, bool byte_swapped,
                             bool retain_raw) {
    BinaryReader reader(bytes, byte_swapped);
    TaggedPropertyStream stream;
    stream.byte_swapped = reader.byte_swapped();
    if (tag_class_stream_has_root_control(class_stream, versions)) {
        const Status status = read_root_control(reader, stream);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const bool modern = tag_encoding_is_modern(versions);
    while (true) {
        const std::uint64_t tag_start = reader.position();
        ValueResult<TaggedPropertyTag> parsed =
            parse_tag_header(reader, modern, versions, names, limits, diagnostics, tag_start);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        TaggedPropertyTag tag = std::move(*parsed);
        if (tag.terminator) {
            stream.terminator_offset = tag_start;
            stream.properties.push_back(std::move(tag));
            break;
        }
        if (stream.properties.size() >= limits.max_property_tags) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tagged stream exceeds property count limit",
                                              "property-tag", tag_start));
        }
        if (tag.has_value_bytes) {
            const ValueResult<std::span<const std::uint8_t>> value =
                reader.read_span(tag.value_size);
            if (!value) {
                return std::unexpected(value.error());
            }
        }
        stream.properties.push_back(std::move(tag));
    }
    stream.consumed_size = reader.position();
    if (retain_raw) {
        stream.raw.assign(bytes.begin(),
                          bytes.begin() + static_cast<std::ptrdiff_t>(reader.position()));
    }
    return stream;
}

ValueResult<std::vector<std::uint8_t>>
replace_tagged_property_value(const TaggedPropertyStream& stream, std::size_t property_index,
                              std::span<const std::uint8_t> new_value) {
    if (property_index >= stream.properties.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Property index out of range"));
    }
    const TaggedPropertyTag& tag = stream.properties[property_index];
    if (tag.terminator) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Cannot replace the terminator property"));
    }
    if (!tag.has_value_bytes) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Property has no value region to replace"));
    }
    if (new_value.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Property value too large for tag Size"));
    }
    if (tag.tag_offset > stream.raw.size() || tag.tag_size > stream.raw.size() - tag.tag_offset ||
        tag.value_offset != tag.tag_offset + tag.tag_size ||
        tag.value_size > stream.raw.size() - tag.value_offset || tag.size_field_offset < 0 ||
        tag.tag_size < GTagInt32WireBytes ||
        static_cast<std::uint64_t>(tag.size_field_offset) > tag.tag_size - GTagInt32WireBytes) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "Tagged property offsets exceed raw stream"));
    }
    std::vector<std::uint8_t> result;
    const std::size_t retained = stream.raw.size() - static_cast<std::size_t>(tag.value_size);
    if (new_value.size() > result.max_size() - retained) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Replacement tagged stream is too large"));
    }
    result.reserve(retained + new_value.size());
    result.insert(result.end(), stream.raw.begin(),
                  stream.raw.begin() + static_cast<std::ptrdiff_t>(tag.tag_offset));
    const std::size_t tag_bytes_start = result.size();
    result.insert(result.end(), stream.raw.begin() + static_cast<std::ptrdiff_t>(tag.tag_offset),
                  stream.raw.begin() + static_cast<std::ptrdiff_t>(tag.value_offset));
    BinaryWriter size_writer(stream.byte_swapped);
    size_writer.write_i32(static_cast<std::int32_t>(new_value.size()));
    const std::uint64_t size_position =
        tag_bytes_start + static_cast<std::uint64_t>(tag.size_field_offset);
    for (std::size_t index = 0; index < size_writer.bytes().size(); ++index) {
        result[size_position + index] = size_writer.bytes()[index];
    }
    result.insert(result.end(), new_value.begin(), new_value.end());
    result.insert(result.end(),
                  stream.raw.begin() +
                      static_cast<std::ptrdiff_t>(tag.value_offset + tag.value_size),
                  stream.raw.end());
    return result;
}

} // namespace libuasset

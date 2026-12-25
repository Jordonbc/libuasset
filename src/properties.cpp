#include "properties.h"

#include <limits>

#include "tagged_stream_constants.h"

namespace libuasset {

namespace {

constexpr std::uint64_t kUint8Width = 1;
constexpr std::uint64_t kInt32Width = 4;
constexpr std::uint32_t kLegacyBoolTrueValue = 1U;
constexpr std::uint32_t kMaxOverriddenPropertyOperation = GMaxOverriddenPropertyOperation;
constexpr std::uint32_t kExtensionMaskReserved = GExtensionMaskReserved;
constexpr std::uint32_t kExtensionMaskOverridable = GExtensionMaskOverridable;
constexpr std::uint32_t kExtensionMaskExternalObjects = GExtensionMaskExternalObjects;
constexpr std::uint32_t kExtensionMaskKnown = GExtensionMaskKnown;
constexpr std::uint32_t kRootControlMaskOverridden = GRootControlMaskOverridden;
constexpr std::uint32_t kRootControlMaskKnown = GRootControlMaskOverridden;
constexpr std::uint32_t kTagFlagHasArrayIndex = GTagFlagHasArrayIndex;
constexpr std::uint32_t kTagFlagHasPropertyGuid = GTagFlagHasPropertyGuid;
constexpr std::uint32_t kTagFlagHasExtensions = GTagFlagHasExtensions;
constexpr std::uint32_t kTagFlagHasBinaryOrNativeSerialize = GTagFlagHasBinaryOrNativeSerialize;
constexpr std::uint32_t kTagFlagBoolTrue = GTagFlagBoolTrue;
constexpr std::uint32_t kTagFlagSkippedSerialize = GTagFlagSkippedSerialize;
constexpr std::uint32_t kTagFlagUnknownMask = GTagFlagUnknownMask;

constexpr std::size_t kMinTypeNameNodeBytes = kInt32Width + 8U;

ValueResult<TypeNameNode> read_type_node(BinaryReader& reader, const VersionView& versions,
                                         const NameTable& names, const ParseLimits& limits,
                                         std::size_t depth, std::size_t& node_count) {
    (void)versions;
    const std::size_t max_depth = effective_max_nesting_depth(limits);
    const std::size_t max_nodes = effective_max_type_tree_nodes(limits);
    if (depth > max_depth) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type-name tree exceeds nesting limit",
                                          "property-type-tree", reader.position()));
    }
    if (node_count >= max_nodes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type-name tree exceeds node limit",
                                          "property-type-tree", reader.position()));
    }
    ++node_count;
    TypeNameNode node;
    Status status = reader.read_name_ref(node.name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = names.validate_reference(node.name, limits);
    if (!status) {
        return std::unexpected(status.error());
    }
    ValueResult<std::string> name_text = names.resolve_utf8(node.name);
    if (!name_text) {
        return std::unexpected(name_text.error());
    }
    node.name_text = std::move(*name_text);
    status = reader.read_i32(node.inner_count);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (node.inner_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type-name node has negative InnerCount",
                                          "property-type-tree", reader.position() - kInt32Width));
    }
    const std::uint64_t inner_count = static_cast<std::uint64_t>(node.inner_count);
    const std::uint64_t remaining_nodes = max_nodes - node_count;
    if (inner_count > static_cast<std::uint64_t>(max_nodes) || inner_count > remaining_nodes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type-name node has excessive InnerCount",
                                          "property-type-tree", reader.position() - kInt32Width));
    }
    if (inner_count > reader.remaining() / kMinTypeNameNodeBytes) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Property type-name node InnerCount exceeds remaining input",
                       "property-type-tree", reader.position() - kInt32Width));
    }
    node.children.reserve(static_cast<std::size_t>(inner_count));
    for (std::int32_t index = 0; index < node.inner_count; ++index) {
        ValueResult<TypeNameNode> child =
            read_type_node(reader, versions, names, limits, depth + 1, node_count);
        if (!child) {
            return std::unexpected(child.error());
        }
        node.children.push_back(std::move(*child));
    }
    return node;
}

/** Reads an optional tag ArrayIndex; nonnegative validation occurs on value decode. */
Status read_tag_array_index(BinaryReader& reader, TaggedPropertyTag& tag) {
    tag.has_array_index = true;
    return reader.read_i32(tag.array_index);
}

Status read_extension_block(BinaryReader& reader, TaggedPropertyTag& tag,
                            const ParseLimits& limits) {
    (void)limits;
    std::uint8_t mask = 0;
    Status status = reader.read_u8(mask);
    if (!status) {
        return status;
    }
    tag.has_extensions = true;
    tag.extension_mask = mask;
    if ((mask & kExtensionMaskReserved) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Property extension mask bit 0 is reserved and has unknown payload length",
                       "property-extensions", reader.position() - kUint8Width));
    }
    if ((mask & ~kExtensionMaskKnown) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Property extension mask contains unknown bits; payload length is indeterminate",
            "property-extensions", reader.position() - kUint8Width));
    }
    if ((mask & kExtensionMaskOverridable) != 0U) {
        tag.has_overridable_information = true;
        status = reader.read_u8(tag.overridden_property_operation);
        if (!status) {
            return status;
        }
        if (tag.overridden_property_operation > kMaxOverriddenPropertyOperation) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property, "OverriddenPropertyOperation is outside 0..6",
                "property-extensions", reader.position() - kUint8Width));
        }
        status = reader.read_bool32(tag.experimental_overridable_logic);
        if (!status) {
            return status;
        }
    }
    if ((mask & kExtensionMaskExternalObjects) != 0U) {
        tag.has_external_objects = true;
        return reader.read_bool32(tag.experimental_external_objects);
    }
    return {};
}

Status read_root_control(BinaryReader& reader, TaggedPropertyStream& stream) {
    std::uint8_t mask = 0;
    Status status = reader.read_u8(mask);
    if (!status) {
        return status;
    }
    stream.has_root_class_control = true;
    stream.root_control_mask = mask;
    if (mask == 0U) {
        return {};
    }
    if ((mask & ~kRootControlMaskKnown) != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Root class-control mask contains unknown extension bits",
                                          "property-stream", reader.position() - kUint8Width));
    }
    status = reader.read_u8(stream.root_overridden_operation);
    if (!status) {
        return status;
    }
    if (stream.root_overridden_operation > kMaxOverriddenPropertyOperation) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Root OverriddenPropertyOperation is outside 0..6",
                                          "property-stream", reader.position() - kUint8Width));
    }
    stream.root_has_overridden_operation = true;
    return {};
}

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
        ValueResult<TypeNameNode> root_node =
            read_type_node(reader, versions, names, limits, 0, node_count);
        if (!root_node) {
            return std::unexpected(root_node.error());
        }
        tag.root_type_name = root_node->name_text;
        tag.type_tree.push_back(std::move(*root_node));
        tag.size_field_offset = static_cast<std::int32_t>(reader.position() - tag_start);
        status = reader.read_i32(tag.size);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (tag.size < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property tag Size is negative", "property-tag",
                                              reader.position() - kInt32Width));
        }
        const std::uint64_t flags_offset = reader.position();
        status = reader.read_u8(tag.flags);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (tag.root_type_name == "BoolProperty") {
            tag.bool_wire_offset = flags_offset;
            tag.bool_wire_mask = kTagFlagBoolTrue;
        }
        if ((tag.flags & kTagFlagHasArrayIndex) != 0U) {
            status = read_tag_array_index(reader, tag);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if ((tag.flags & kTagFlagHasPropertyGuid) != 0U) {
            tag.has_property_guid = true;
            status = reader.read_guid(tag.property_guid);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if ((tag.flags & kTagFlagHasExtensions) != 0U) {
            status = read_extension_block(reader, tag, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if ((tag.flags & kTagFlagHasBinaryOrNativeSerialize) != 0U) {
            tag.has_binary_or_native_serialize = true;
        }
        if ((tag.flags & kTagFlagBoolTrue) != 0U) {
            tag.bool_true = true;
        }
        if ((tag.flags & kTagFlagSkippedSerialize) != 0U) {
            tag.skipped_serialize = true;
        }
        if ((tag.flags & kTagFlagUnknownMask) != 0U) {
            tag.has_unknown_flags = true;
            diagnostics.warning(ErrorCategory::none,
                                "Property tag has unknown flag bits 0x" +
                                    std::to_string(tag.flags & kTagFlagUnknownMask),
                                "property-tag", true, tag_start);
        }
    } else {
        status = reader.read_name_ref(tag.legacy_type);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(tag.legacy_type, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<std::string> type_text = names.resolve_utf8(tag.legacy_type);
        if (!type_text) {
            return std::unexpected(type_text.error());
        }
        tag.root_type_name = std::move(*type_text);
        tag.size_field_offset = static_cast<std::int32_t>(reader.position() - tag_start);
        status = reader.read_i32(tag.size);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (tag.size < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property tag Size is negative", "property-tag",
                                              reader.position() - kInt32Width));
        }
        status = read_tag_array_index(reader, tag);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (tag.root_type_name == "StructProperty") {
            tag.has_legacy_struct_name = true;
            status = reader.read_name_ref(tag.legacy_struct_name);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_struct_name, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (versions.ue4_at_least(ue4_version::kStructGuidInPropertyTag)) {
                tag.has_legacy_struct_guid = true;
                status = reader.read_guid(tag.legacy_struct_guid);
                if (!status) {
                    return std::unexpected(status.error());
                }
            }
        } else if (tag.root_type_name == "BoolProperty") {
            const std::uint64_t bool_offset = reader.position();
            std::uint8_t bool_byte = 0;
            status = reader.read_u8(bool_byte);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (bool_byte > kLegacyBoolTrueValue) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Legacy BoolProperty BoolVal is not 0/1",
                                                  "property-tag", reader.position() - kUint8Width));
            }
            tag.has_legacy_bool_value = true;
            tag.legacy_bool_value = bool_byte == kLegacyBoolTrueValue;
            tag.bool_true = tag.legacy_bool_value;
            tag.bool_wire_offset = bool_offset;
            tag.bool_wire_mask = kLegacyBoolTrueValue;
        } else if (tag.root_type_name == "ByteProperty" || tag.root_type_name == "EnumProperty") {
            tag.has_legacy_enum_name = true;
            status = reader.read_name_ref(tag.legacy_enum_name);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_enum_name, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (tag.root_type_name == "ArrayProperty" &&
                   versions.ue4_at_least(ue4_version::kArrayPropertyInnerTags)) {
            tag.has_legacy_inner_type = true;
            status = reader.read_name_ref(tag.legacy_inner_type);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_inner_type, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (tag.root_type_name == "OptionalProperty") {
            tag.has_legacy_inner_type = true;
            status = reader.read_name_ref(tag.legacy_inner_type);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_inner_type, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (tag.root_type_name == "SetProperty" &&
                   versions.ue4_at_least(ue4_version::kSetMapTagSupport)) {
            tag.has_legacy_inner_type = true;
            status = reader.read_name_ref(tag.legacy_inner_type);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_inner_type, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (tag.root_type_name == "MapProperty" &&
                   versions.ue4_at_least(ue4_version::kSetMapTagSupport)) {
            tag.has_legacy_inner_type = true;
            tag.has_legacy_value_type = true;
            status = reader.read_name_ref(tag.legacy_inner_type);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_name_ref(tag.legacy_value_type);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_inner_type, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.legacy_value_type, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue4_at_least(ue4_version::kPropertyGuidInTag)) {
            std::uint8_t has_guid = 0;
            status = reader.read_u8(has_guid);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (has_guid > kLegacyBoolTrueValue) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Legacy HasPropertyGuid is not 0/1",
                                                  "property-tag", reader.position() - kUint8Width));
            }
            if (has_guid == kLegacyBoolTrueValue) {
                tag.has_property_guid = true;
                status = reader.read_guid(tag.property_guid);
                if (!status) {
                    return std::unexpected(status.error());
                }
            }
        }
        if (versions.ue5_at_least(ue5_version::kPropertyTagExtension)) {
            status = read_extension_block(reader, tag, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }
    tag.tag_size = reader.position() - tag_start;
    const bool tagged_bool = tag.root_type_name == "BoolProperty";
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
    if (class_stream && versions.ue5_at_least(ue5_version::kPropertyTagExtension)) {
        const Status status = read_root_control(reader, stream);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const bool modern = versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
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
        tag.tag_size < kInt32Width ||
        static_cast<std::uint64_t>(tag.size_field_offset) > tag.tag_size - kInt32Width) {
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

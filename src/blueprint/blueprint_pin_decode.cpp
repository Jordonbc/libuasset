// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_decode.h"

#include <utility>

#include "blueprint/blueprint_wire.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "property/property_values_detail.h"

namespace libuasset {

namespace {

/** Pre-EDGRAPHPINTYPE_SERIALIZATION layouts are not specified. */
constexpr std::int32_t GMinSupportedUe4Version = 324;
/** FBlueprintsObjectVersion where the optimized owning-node Pins array gate applies. */
constexpr std::int32_t GEdGraphPinOptimizedBlueprintsVersion = 4;
/** FFrameworkObjectVersion where pin names became FName. */
constexpr std::int32_t GPinsStoreFNameFrameworkVersion = 31;
/** FUE5MainStreamObjectVersion where EdGraphPinSourceIndex is serialized. */
constexpr std::int32_t GPinSourceIndexUe5MainVersion = 50;
/** Maximum number of entries accepted in one optimized Pins array. */
constexpr std::uint64_t GMaxPinEntries = 65536U;
/** Minimum bytes per optimized pin array entry (the null marker). */
constexpr std::uint64_t GMinPinEntryBytes = 4U;
/** Persistent editor-only UEdGraphPin Flags bit masks. */
constexpr std::uint32_t GPinFlagHidden = 1U << 0U;
constexpr std::uint32_t GPinFlagNotConnectable = 1U << 1U;
constexpr std::uint32_t GPinFlagDefaultValueIsReadOnly = 1U << 2U;
constexpr std::uint32_t GPinFlagDefaultValueIgnored = 1U << 3U;
constexpr std::uint32_t GPinFlagAdvancedView = 1U << 4U;
constexpr std::uint32_t GPinFlagOrphanedPin = 1U << 5U;
constexpr std::uint32_t GPinFlagHasSnappedChild = 1U << 6U;
constexpr std::uint32_t GPinFlagHasSnappedParent = 1U << 7U;

/** Converts a nested FText error into a Blueprint property error. */
Error text_error(const Error& source, const char* field) {
    Error converted = source;
    if (converted.category == ErrorCategory::malformed_structure) {
        converted.category = ErrorCategory::malformed_property;
    }
    converted.section = blueprint_wire::GBlueprintSection;
    converted.message = std::string(field) + ": " + converted.message;
    return converted;
}

/**
 * Validates one native FText record and returns its exact span and header.
 */
ValueResult<DecodedBlueprintTextSpan> decode_text_field(const Package& package,
                                                        BinaryReader& reader, const char* field) {
    const std::uint64_t start = reader.position();
    if (reader.remaining() == 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + ": text field is truncated",
                                          blueprint_wire::GBlueprintSection, start));
    }
    const std::span<const std::uint8_t> remaining(reader.data() + start,
                                                  static_cast<std::size_t>(reader.remaining()));
    value_detail::DecodeState state(package, package.limits);
    PropertyTypeSpec type;
    type.name = "TextProperty";
    BinaryReader text_reader(remaining, reader.byte_swapped());
    const ValueResult<std::uint32_t> root = value_detail::decode_text_value(
        state, text_reader, start, type, GValueNoIndex, GValueRoleRoot, 0U);
    if (!root) {
        return std::unexpected(text_error(root.error(), field));
    }
    const std::uint64_t consumed = text_reader.position();
    const Status skipped = reader.skip(consumed);
    if (!skipped) {
        return std::unexpected(blueprint_wire::reader_error(skipped.error(), field));
    }
    DecodedBlueprintTextSpan span;
    span.offset = start;
    span.size = consumed;
    span.flags = state.doc.nodes[*root].text_flags;
    span.history = state.doc.nodes[*root].text_history;
    span.present = true;
    return span;
}

/** Decodes and validates one PinName in FName or legacy FString form. */
ValueResult<std::string> decode_pin_name(BinaryReader& reader, const Package& package,
                                         bool use_fname, NameRef& out_ref) {
    if (!use_fname) {
        return blueprint_wire::decode_fstring_utf8(reader, package.limits, "PinName");
    }
    const ValueResult<NameRef> reference =
        blueprint_wire::decode_validated_name_ref(reader, package, "PinName");
    if (!reference) {
        return std::unexpected(reference.error());
    }
    out_ref = *reference;
    const ValueResult<std::string> text = package.names.resolve_utf8(*reference);
    if (!text) {
        Error converted = text.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = blueprint_wire::GBlueprintSection;
        converted.message = std::string("PinName: ") + converted.message;
        return std::unexpected(converted);
    }
    return *text;
}

/** Skips bytes consumed by a nested decoder, propagating truncation errors. */
Status skip_consumed(BinaryReader& reader, std::size_t consumed, const char* field) {
    const Status skipped = reader.skip(consumed);
    if (!skipped) {
        return std::unexpected(blueprint_wire::reader_error(skipped.error(), field));
    }
    return {};
}

} // namespace

ValueResult<DecodedBlueprintPin> decode_blueprint_pin(const Package& package,
                                                      std::span<const std::uint8_t> data,
                                                      const BlueprintFormat& format,
                                                      std::size_t& out_consumed) {
    using namespace blueprint_wire;
    if (format.file_version_ue4 < GMinSupportedUe4Version) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "UEdGraphPin serialization before UE4 324 is unsupported",
                                          GBlueprintSection));
    }
    BinaryReader reader(data, format.swapped);
    DecodedBlueprintPin pin;

    std::uint64_t offset = reader.position();
    const Status owning_status = read_i32_field(reader, "OwningNode", pin.owning_node);
    if (!owning_status) {
        return std::unexpected(owning_status.error());
    }
    const Status owning_ref = validate_package_ref(package, pin.owning_node, "OwningNode", offset);
    if (!owning_ref) {
        return std::unexpected(owning_ref.error());
    }
    const Status pin_id_status = read_guid_field(reader, "PinId", pin.pin_id);
    if (!pin_id_status) {
        return std::unexpected(pin_id_status.error());
    }

    const bool use_fname = format.framework_object_version >= GPinsStoreFNameFrameworkVersion;
    pin.pin_name_is_fname = use_fname;
    ValueResult<std::string> pin_name =
        decode_pin_name(reader, package, use_fname, pin.pin_name_ref);
    if (!pin_name) {
        return std::unexpected(pin_name.error());
    }
    pin.pin_name = std::move(*pin_name);

    if (format.has_editor_only_data) {
        ValueResult<DecodedBlueprintTextSpan> friendly =
            decode_text_field(package, reader, "PinFriendlyName");
        if (!friendly) {
            return std::unexpected(friendly.error());
        }
        pin.friendly_name = *friendly;
    }
    if (format.ue5_main_stream_version >= GPinSourceIndexUe5MainVersion) {
        const Status source_status = read_i32_field(reader, "SourceIndex", pin.source_index);
        if (!source_status) {
            return std::unexpected(source_status.error());
        }
        pin.has_source_index = true;
    }

    ValueResult<std::string> tooltip = decode_fstring_utf8(reader, package.limits, "PinToolTip");
    if (!tooltip) {
        return std::unexpected(tooltip.error());
    }
    pin.pin_tool_tip = std::move(*tooltip);

    const Status direction_status = read_u8_field(reader, "Direction", pin.direction);
    if (!direction_status) {
        return std::unexpected(direction_status.error());
    }

    std::size_t consumed = 0U;
    ValueResult<DecodedBlueprintPinType> pin_type = decode_blueprint_pin_type(
        package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
    if (!pin_type) {
        return std::unexpected(pin_type.error());
    }
    const Status pin_type_skip = skip_consumed(reader, consumed, "PinType");
    if (!pin_type_skip) {
        return std::unexpected(pin_type_skip.error());
    }
    pin.pin_type = std::move(*pin_type);

    ValueResult<std::string> default_value =
        decode_fstring_utf8(reader, package.limits, "DefaultValue");
    if (!default_value) {
        return std::unexpected(default_value.error());
    }
    pin.default_value = std::move(*default_value);

    ValueResult<std::string> auto_default =
        decode_fstring_utf8(reader, package.limits, "AutogeneratedDefaultValue");
    if (!auto_default) {
        return std::unexpected(auto_default.error());
    }
    pin.autogenerated_default_value = std::move(*auto_default);

    offset = reader.position();
    const Status default_object_status =
        read_i32_field(reader, "DefaultObject", pin.default_object);
    if (!default_object_status) {
        return std::unexpected(default_object_status.error());
    }
    const Status default_object_ref =
        validate_package_ref(package, pin.default_object, "DefaultObject", offset);
    if (!default_object_ref) {
        return std::unexpected(default_object_ref.error());
    }
    pin.has_default_object = pin.default_object != 0;

    ValueResult<DecodedBlueprintTextSpan> default_text =
        decode_text_field(package, reader, "DefaultTextValue");
    if (!default_text) {
        return std::unexpected(default_text.error());
    }
    pin.default_text_value = *default_text;

    consumed = 0U;
    ValueResult<DecodedBlueprintPinRefList> linked = decode_blueprint_pin_ref_array(
        package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
    if (!linked) {
        return std::unexpected(linked.error());
    }
    const Status linked_skip = skip_consumed(reader, consumed, "LinkedTo");
    if (!linked_skip) {
        return std::unexpected(linked_skip.error());
    }
    pin.linked_to = std::move(*linked);

    consumed = 0U;
    ValueResult<DecodedBlueprintPinRefList> sub_pins = decode_blueprint_pin_ref_array(
        package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
    if (!sub_pins) {
        return std::unexpected(sub_pins.error());
    }
    const Status sub_skip = skip_consumed(reader, consumed, "SubPins");
    if (!sub_skip) {
        return std::unexpected(sub_skip.error());
    }
    pin.sub_pins = std::move(*sub_pins);

    consumed = 0U;
    ValueResult<DecodedBlueprintPinRef> parent = decode_blueprint_pin_ref(
        package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
    if (!parent) {
        return std::unexpected(parent.error());
    }
    const Status parent_skip = skip_consumed(reader, consumed, "ParentPin");
    if (!parent_skip) {
        return std::unexpected(parent_skip.error());
    }
    pin.parent_pin = *parent;

    consumed = 0U;
    ValueResult<DecodedBlueprintPinRef> pass_through = decode_blueprint_pin_ref(
        package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
    if (!pass_through) {
        return std::unexpected(pass_through.error());
    }
    const Status pass_skip = skip_consumed(reader, consumed, "ReferencePassThroughConnection");
    if (!pass_skip) {
        return std::unexpected(pass_skip.error());
    }
    pin.reference_pass_through = *pass_through;

    if (format.has_editor_only_data) {
        const Status guid_status = read_guid_field(reader, "PersistentGuid", pin.persistent_guid);
        if (!guid_status) {
            return std::unexpected(guid_status.error());
        }
        pin.has_persistent_guid = true;
        const Status flags_status = read_u32_field(reader, "Flags", pin.flags);
        if (!flags_status) {
            return std::unexpected(flags_status.error());
        }
        pin.has_flags = true;
        pin.is_hidden = (pin.flags & GPinFlagHidden) != 0U;
        pin.is_not_connectable = (pin.flags & GPinFlagNotConnectable) != 0U;
        pin.is_default_value_read_only = (pin.flags & GPinFlagDefaultValueIsReadOnly) != 0U;
        pin.is_default_value_ignored = (pin.flags & GPinFlagDefaultValueIgnored) != 0U;
        pin.is_advanced_view = (pin.flags & GPinFlagAdvancedView) != 0U;
        pin.is_orphaned_pin = (pin.flags & GPinFlagOrphanedPin) != 0U;
        pin.has_snapped_child = (pin.flags & GPinFlagHasSnappedChild) != 0U;
        pin.has_snapped_parent = (pin.flags & GPinFlagHasSnappedParent) != 0U;
    }

    out_consumed = static_cast<std::size_t>(reader.position());
    return pin;
}

ValueResult<DecodedBlueprintPinList> decode_blueprint_pin_array(const Package& package,
                                                                std::span<const std::uint8_t> data,
                                                                const BlueprintFormat& format,
                                                                std::size_t& out_consumed) {
    using namespace blueprint_wire;
    if (format.blueprints_object_version < GEdGraphPinOptimizedBlueprintsVersion) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "UEdGraphNode Pins array before EdGraphPinOptimized is unsupported",
                       GBlueprintSection));
    }
    BinaryReader reader(data, format.swapped);
    std::int32_t count = 0;
    const Status count_status = read_i32_field(reader, "PinCount", count);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Pin array count is negative", GBlueprintSection));
    }
    const std::uint64_t count64 = static_cast<std::uint64_t>(count);
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package.limits), static_cast<std::size_t>(GMaxPinEntries));
    if (count64 > max_entries) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::unsupported_operation,
            "Pin array count " + std::to_string(count) + " exceeds the configured entry cap",
            GBlueprintSection, reader.position(), "pin_array", max_entries));
    }
    if (count64 > reader.remaining() / GMinPinEntryBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Pin array count " + std::to_string(count) +
                                              " exceeds remaining input for minimum entries",
                                          GBlueprintSection));
    }

    DecodedBlueprintPinList list;
    list.entries.reserve(static_cast<std::size_t>(count64));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedBlueprintPinEntry entry;
        bool is_null = false;
        const Status null_status = read_bool_field(reader, "bNullPtr", is_null);
        if (!null_status) {
            return std::unexpected(null_status.error());
        }
        if (is_null) {
            entry.is_null = true;
            list.entries.push_back(std::move(entry));
            continue;
        }
        std::int32_t owning_node = 0;
        const std::uint64_t owning_offset = reader.position();
        const Status owning_status = read_i32_field(reader, "OwningNode", owning_node);
        if (!owning_status) {
            return std::unexpected(owning_status.error());
        }
        const Status owning_ref =
            validate_package_ref(package, owning_node, "OwningNode", owning_offset);
        if (!owning_ref) {
            return std::unexpected(owning_ref.error());
        }
        Guid pin_id;
        const Status pin_id_status = read_guid_field(reader, "PinId", pin_id);
        if (!pin_id_status) {
            return std::unexpected(pin_id_status.error());
        }
        std::size_t consumed = 0U;
        ValueResult<DecodedBlueprintPin> body = decode_blueprint_pin(
            package, data.subspan(static_cast<std::size_t>(reader.position())), format, consumed);
        if (!body) {
            return std::unexpected(body.error());
        }
        if (body->owning_node != owning_node || !(body->pin_id == pin_id)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Pin array reference header does not match its pin body",
                           GBlueprintSection, owning_offset));
        }
        const Status skip_status = skip_consumed(reader, consumed, "PinBody");
        if (!skip_status) {
            return std::unexpected(skip_status.error());
        }
        entry.is_null = false;
        entry.pin = std::move(*body);
        list.entries.push_back(std::move(entry));
    }
    out_consumed = static_cast<std::size_t>(reader.position());
    return list;
}

} // namespace libuasset

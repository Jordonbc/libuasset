// SPDX-License-Identifier: MPL-2.0

#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "core/versioning.h"

namespace libuasset::ftext_detail {
namespace {

constexpr std::size_t GCountWireBytes = 4U;
constexpr std::uint64_t GMinFormatArgumentValueBytes = 2U;
constexpr std::uint64_t GMinArgumentDataBytes = 6U;
constexpr std::int8_t GHistoryBase = 0;
constexpr std::int8_t GHistoryNamedFormat = 1;
constexpr std::int8_t GHistoryOrderedFormat = 2;
constexpr std::int8_t GHistoryArgumentFormat = 3;
constexpr std::int8_t GHistoryAsNumber = 4;
constexpr std::int8_t GHistoryAsPercent = 5;
constexpr std::int8_t GHistoryAsCurrency = 6;
constexpr std::int8_t GHistoryAsDate = 7;
constexpr std::int8_t GHistoryAsTime = 8;
constexpr std::int8_t GHistoryAsDateTime = 9;
constexpr std::int8_t GHistoryTransform = 10;
constexpr std::int8_t GHistoryStringTableEntry = 11;
constexpr std::int8_t GHistoryTextGenerator = 12;
constexpr std::int8_t GHistoryNone = -1;
constexpr std::uint32_t GTextKnownFlags = 0x1fU;
constexpr std::uint32_t GTextCultureInvariantFlag = 0x02U;
constexpr std::uint32_t GTextSaveOnlyFlags = 0x14U;
constexpr std::int8_t GArgumentTypeInt = 0;
constexpr std::int8_t GArgumentTypeUInt = 1;
constexpr std::int8_t GArgumentTypeFloat = 2;
constexpr std::int8_t GArgumentTypeDouble = 3;
constexpr std::int8_t GArgumentTypeText = 4;
constexpr std::int8_t GArgumentTypeGender = 5;
constexpr std::int8_t GDateStyleDefault = 0;
constexpr std::int8_t GDateStyleCustom = 5;
constexpr std::uint8_t GTransformToUpper = 1U;
constexpr std::int32_t GEditorInvariantKeyStability =
    custom_version::kEditorCultureInvariantTextSerializationKeyStability;

} // namespace

PropertyTypeSpec leaf_type(std::string_view name) {
    PropertyTypeSpec type;
    type.name = name;
    return type;
}

ValueResult<std::uint32_t> create_named_node(DecodeState& state, std::uint32_t parent,
                                             std::uint32_t kind, std::uint32_t role,
                                             std::string_view field_name,
                                             std::string_view type_name) {
    const ValueResult<std::uint32_t> node = state.create_node(parent, kind, role, 0);
    if (!node)
        return std::unexpected(node.error());
    Status status = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!status)
        return std::unexpected(status.error());
    status = state.set_type_text(*node, type_name);
    if (!status)
        return std::unexpected(status.error());
    return *node;
}

ValueResult<std::uint32_t> decode_archive_bool_field(DecodeState& state, BinaryReader& reader,
                                                     std::uint64_t base_offset,
                                                     std::uint32_t parent,
                                                     std::string_view field_name) {
    const std::uint64_t start = base_offset + reader.position();
    bool value = false;
    const Status read = reader.read_bool32(value);
    if (!read)
        return std::unexpected(normalized(read.error()));
    const ValueResult<std::uint32_t> node =
        create_named_node(state, parent, GValueKindBool, GValueRoleTextField, field_name, "bool");
    if (!node)
        return std::unexpected(node.error());
    state.doc.nodes[*node].boolean = value ? 1U : 0U;
    state.finish_value(*node, start, base_offset + reader.position() - start);
    state.attach_child(parent, *node);
    return *node;
}

ValueResult<std::uint32_t> decode_typed_field(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset, std::uint32_t parent,
                                              std::uint32_t role, std::string_view field_name,
                                              const PropertyTypeSpec& type, std::size_t depth,
                                              const DecodeGates& gates) {
    const std::uint64_t start = base_offset + reader.position();
    ValueResult<std::uint32_t> node;
    if (type.name == "TextProperty") {
        node = decode_text_value_with_gates(state, reader, base_offset, type, parent, role,
                                            depth + 1U, gates);
        if (!node)
            return std::unexpected(normalized(node.error()));
        DecodedValueNode& decoded = state.doc.nodes[*node];
        decoded.value_offset = start;
        decoded.value_size = base_offset + reader.position() - start;
        const Status type_status = state.set_type_text(*node, "TextProperty");
        if (!type_status)
            return std::unexpected(type_status.error());
    } else {
        node = value_detail::decode_typed_value(state, reader, base_offset, type, parent, role,
                                                depth + 1U, true, nullptr);
        if (!node)
            return std::unexpected(normalized(node.error()));
    }
    const Status named = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!named)
        return std::unexpected(named.error());
    state.attach_child(parent, *node);
    return *node;
}

ValueResult<std::uint32_t> decode_format_argument_value(DecodeState& state, BinaryReader& reader,
                                                        std::uint64_t base_offset,
                                                        std::uint32_t parent, std::uint32_t role,
                                                        std::size_t depth,
                                                        const DecodeGates& gates) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindStruct, role, 0);
    if (!created)
        return std::unexpected(created.error());
    const std::uint32_t argument_node = *created;
    const Status type_text = state.set_type_text(argument_node, "FormatArgumentValue");
    if (!type_text)
        return std::unexpected(type_text.error());
    const std::uint64_t type_offset = base_offset + reader.position();
    std::int8_t argument_type = 0;
    const Status type_read = reader.read_i8(argument_type);
    if (!type_read)
        return std::unexpected(normalized(type_read.error()));
    if (argument_type < GArgumentTypeInt || argument_type > GArgumentTypeGender)
        return std::unexpected(malformed("Format argument type is outside 0..5",
                                         base_offset + reader.position() - 1U));
    const ValueResult<std::uint32_t> type_node = create_named_node(
        state, argument_node, GValueKindInt8, GValueRoleField, "Type", "Int8Property");
    if (!type_node)
        return std::unexpected(type_node.error());
    state.doc.nodes[*type_node].numeric.kind = NumericKind::int8;
    state.doc.nodes[*type_node].numeric.value.i8 = argument_type;
    state.finish_value(*type_node, type_offset, 1U);
    state.attach_child(argument_node, *type_node);
    const char* value_type = "Int64Property";
    switch (argument_type) {
    case GArgumentTypeInt:
        value_type = "Int64Property";
        break;
    case GArgumentTypeUInt:
    case GArgumentTypeGender:
        value_type = "UInt64Property";
        break;
    case GArgumentTypeFloat:
        value_type = "FloatProperty";
        break;
    case GArgumentTypeDouble:
        value_type = "DoubleProperty";
        break;
    case GArgumentTypeText:
        value_type = "TextProperty";
        break;
    default:
        break;
    }
    const ValueResult<std::uint32_t> value_node =
        decode_typed_field(state, reader, base_offset, argument_node, GValueRoleField, "Value",
                           leaf_type(value_type), depth, gates);
    if (!value_node)
        return std::unexpected(value_node.error());
    state.doc.nodes[argument_node].value_offset = start;
    state.doc.nodes[argument_node].value_size = base_offset + reader.position() - start;
    if (parent != GValueNoIndex)
        state.attach_child(parent, argument_node);
    return argument_node;
}

/** Decodes FFormatArgumentData using specification 12.3 section 1.5.
 * The ArgumentName string class and Type-field gates are named without
 * enumerated ordinals in specification 28 section 5, so auto mode returns
 * schema_unresolved and callers must select both layouts explicitly. Int width
 * needs the unresolved FUE5ReleaseStreamObjectVersion GUID; UInt width is absent
 * from the specification and likewise requires an explicit caller gate. */
ValueResult<std::uint32_t> decode_format_argument_data(DecodeState& state, BinaryReader& reader,
                                                       std::uint64_t base_offset,
                                                       std::uint32_t parent, std::uint32_t role,
                                                       std::size_t depth,
                                                       const DecodeGates& gates) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindStruct, role, 0);
    if (!created)
        return std::unexpected(created.error());
    const std::uint32_t data_node = *created;
    const Status type_text = state.set_type_text(data_node, "FormatArgumentData");
    if (!type_text)
        return std::unexpected(type_text.error());

    bool name_is_fstring = true;
    const Status name_gate = resolve_gate(
        gates.argument_name_is_fstring, false, false,
        "ArgumentFormat ArgumentName string class gate VER_UE4_K2NODE_VAR_REFERENCEGUIDS ordinal "
        "is unresolved; supply argument_name_is_fstring",
        base_offset + reader.position(), name_is_fstring);
    if (!name_gate)
        return std::unexpected(name_gate.error());
    const ValueResult<std::uint32_t> name_node = decode_typed_field(
        state, reader, base_offset, data_node, GValueRoleField, "ArgumentName",
        leaf_type(name_is_fstring ? "StrProperty" : "TextProperty"), depth, gates);
    if (!name_node)
        return std::unexpected(name_node.error());

    bool has_variant = true;
    const Status variant_gate =
        resolve_gate(gates.argument_data_has_variant_type, false, false,
                     "FFormatArgumentData Type field gate FEditorObjectVersion::"
                     "TextFormatArgumentDataIsVariant ordinal is unresolved; supply "
                     "argument_data_has_variant_type",
                     base_offset + reader.position(), has_variant);
    if (!variant_gate)
        return std::unexpected(variant_gate.error());

    std::uint8_t resolved_type = static_cast<std::uint8_t>(GArgumentTypeText);
    if (has_variant) {
        const ValueResult<std::uint32_t> type_node =
            decode_typed_field(state, reader, base_offset, data_node, GValueRoleField, "Type",
                               leaf_type("ByteProperty"), depth, gates);
        if (!type_node)
            return std::unexpected(type_node.error());
        resolved_type = state.doc.nodes[*type_node].byte_value;
        if (resolved_type > static_cast<std::uint8_t>(GArgumentTypeGender))
            return std::unexpected(malformed("FormatArgumentData Type is outside 0..5",
                                             base_offset + reader.position()));
    }

    const char* value_type = nullptr;
    bool int64_support = false;
    switch (resolved_type) {
    case GArgumentTypeInt: {
        const Status int_gate =
            resolve_gate(gates.argument_data_int64_support, false, false,
                         "FFormatArgumentData integer width requires unresolved "
                         "FUE5ReleaseStreamObjectVersion TextFormatArgumentData64bitSupport key",
                         base_offset + reader.position(), int64_support);
        if (!int_gate)
            return std::unexpected(int_gate.error());
        value_type = int64_support ? "Int64Property" : "IntProperty";
        break;
    }
    case GArgumentTypeUInt: {
        bool uint64_support = false;
        const Status uint_gate = resolve_gate(
            gates.argument_data_uint64_support, false, false,
            "FFormatArgumentData UInt width is not specified by 12.3 section 1.5 and no caller "
            "width gate was supplied",
            base_offset + reader.position(), uint64_support);
        if (!uint_gate)
            return std::unexpected(uint_gate.error());
        value_type = uint64_support ? "UInt64Property" : "UInt32Property";
        break;
    }
    case GArgumentTypeFloat:
        value_type = "FloatProperty";
        break;
    case GArgumentTypeDouble:
        value_type = "DoubleProperty";
        break;
    case GArgumentTypeText:
        value_type = "TextProperty";
        break;
    case GArgumentTypeGender:
        value_type = "ByteProperty";
        break;
    default:
        return std::unexpected(
            malformed("FormatArgumentData Type is outside 0..5", base_offset + reader.position()));
    }
    const ValueResult<std::uint32_t> value_node =
        decode_typed_field(state, reader, base_offset, data_node, GValueRoleField, "Value",
                           leaf_type(value_type), depth, gates);
    if (!value_node)
        return std::unexpected(value_node.error());

    state.doc.nodes[data_node].value_offset = start;
    state.doc.nodes[data_node].value_size = base_offset + reader.position() - start;
    if (parent != GValueNoIndex)
        state.attach_child(parent, data_node);
    return data_node;
}

ValueResult<std::uint32_t>
decode_text_value_with_gates(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                             const PropertyTypeSpec& type, std::uint32_t parent, std::uint32_t role,
                             std::size_t depth, const DecodeGates& gates) {
    (void)type;
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(
            malformed("FText nesting exceeds the depth limit", base_offset + reader.position()));
    }
    if (!state.versions.ue4_at_least(ue4_version::kTextHistory))
        return decode_legacy_text_value(state, reader, base_offset, parent, role, gates);

    const std::uint64_t start = base_offset + reader.position();
    std::uint32_t flags = 0U;
    const Status flags_read = reader.read_u32(flags);
    if (!flags_read)
        return std::unexpected(normalized(flags_read.error()));
    if ((flags & ~GTextKnownFlags) != 0U)
        return std::unexpected(
            malformed("FText flags contain unknown bits", base_offset + reader.position() - 4U));
    if ((flags & GTextSaveOnlyFlags) != 0U) {
        const std::uint32_t masked = flags & ~GTextSaveOnlyFlags;
        state.diagnostics.info("FText stored flags " + std::to_string(flags) +
                                   " mask save-only bits to " + std::to_string(masked),
                               GTextSection);
    }
    std::int8_t history = 0;
    const Status history_read = reader.read_i8(history);
    if (!history_read)
        return std::unexpected(normalized(history_read.error()));
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindText, role, 0);
    if (!created)
        return std::unexpected(created.error());
    const std::uint32_t root = *created;
    state.doc.nodes[root].text_flags = flags;
    state.doc.nodes[root].text_history = history;
    state.doc.nodes[root].has_text_history = true;
    const Status root_type = state.set_type_text(root, "TextProperty");
    if (!root_type)
        return std::unexpected(root_type.error());

    if (history == GHistoryNone) {
        const bool marker_serialized =
            state.versions.custom_at_least(kEditorObjectVersionKey, GEditorInvariantKeyStability);
        if (marker_serialized) {
            const ValueResult<std::uint32_t> marker = decode_archive_bool_field(
                state, reader, base_offset, root, "HasCultureInvariantString");
            if (!marker)
                return std::unexpected(marker.error());
            if (state.doc.nodes[*marker].boolean != 0U) {
                const ValueResult<std::uint32_t> invariant = decode_typed_field(
                    state, reader, base_offset, root, GValueRoleTextField, "CultureInvariantString",
                    leaf_type("StrProperty"), depth, gates);
                if (!invariant)
                    return std::unexpected(invariant.error());
            }
        }
        (void)start;
        return root;
    }
    if (history < GHistoryBase || history > GHistoryTextGenerator)
        return std::unexpected(unresolved("Unknown FText history type cannot be skipped",
                                          base_offset + reader.position() - 1U));
    if ((flags & GTextCultureInvariantFlag) != 0U)
        return std::unexpected(malformed("Serialized FText history carries the culture-invariant "
                                         "flag",
                                         base_offset + reader.position() - 1U));
    switch (history) {
    case GHistoryBase: {
        const char* const fields[] = {"Namespace", "Key", "SourceString"};
        for (const char* field : fields) {
            const ValueResult<std::uint32_t> node =
                decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, field,
                                   leaf_type("StrProperty"), depth, gates);
            if (!node)
                return std::unexpected(node.error());
        }
        if (state.versions.add_dev_notes_to_ftext() &&
            !state.package.summary.is_filter_editor_only()) {
            const ValueResult<std::uint32_t> notes =
                decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                                   "DevNotes", leaf_type("StrProperty"), depth, gates);
            if (!notes)
                return std::unexpected(notes.error());
        }
        break;
    }
    case GHistoryNamedFormat: {
        const ValueResult<std::uint32_t> format =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "FormatText",
                               leaf_type("TextProperty"), depth, gates);
        if (!format)
            return std::unexpected(format.error());
        const Status named =
            decode_named_format_arguments(state, reader, base_offset, root, depth, gates);
        if (!named)
            return std::unexpected(named.error());
        break;
    }
    case GHistoryOrderedFormat: {
        const ValueResult<std::uint32_t> format =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "FormatText",
                               leaf_type("TextProperty"), depth, gates);
        if (!format)
            return std::unexpected(format.error());
        const std::uint64_t args_start = base_offset + reader.position();
        std::int32_t count = 0;
        const Status count_read = reader.read_i32(count);
        if (!count_read)
            return std::unexpected(normalized(count_read.error()));
        const std::uint64_t argument_limit =
            GValueMaxTextArguments < state.limits.max_container_elements
                ? GValueMaxTextArguments
                : state.limits.max_container_elements;
        if (count < 0 || static_cast<std::uint64_t>(count) > argument_limit ||
            static_cast<std::uint64_t>(count) > reader.remaining() / GMinFormatArgumentValueBytes)
            return std::unexpected(
                malformed("OrderedFormat argument count is invalid", args_start));
        const ValueResult<std::uint32_t> args = create_named_node(
            state, root, GValueKindArray, GValueRoleTextField, "Arguments", "Array");
        if (!args)
            return std::unexpected(args.error());
        state.doc.nodes[*args].element_count = static_cast<std::uint64_t>(count);
        for (std::int32_t index = 0; index < count; ++index) {
            const ValueResult<std::uint32_t> argument = decode_format_argument_value(
                state, reader, base_offset, *args, GValueRoleElement, depth, gates);
            if (!argument)
                return std::unexpected(argument.error());
        }
        state.finish_value(*args, args_start, base_offset + reader.position() - args_start);
        state.attach_child(root, *args);
        break;
    }
    case GHistoryArgumentFormat: {
        const ValueResult<std::uint32_t> format =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "FormatText",
                               leaf_type("TextProperty"), depth, gates);
        if (!format)
            return std::unexpected(format.error());
        const std::uint64_t args_start = base_offset + reader.position();
        std::int32_t count = 0;
        const Status count_read = reader.read_i32(count);
        if (!count_read)
            return std::unexpected(normalized(count_read.error()));
        const std::uint64_t argument_limit =
            GValueMaxTextArguments < state.limits.max_container_elements
                ? GValueMaxTextArguments
                : state.limits.max_container_elements;
        if (count < 0 || static_cast<std::uint64_t>(count) > argument_limit ||
            static_cast<std::uint64_t>(count) > reader.remaining() / GMinArgumentDataBytes)
            return std::unexpected(
                malformed("ArgumentFormat argument count is invalid", args_start));
        const ValueResult<std::uint32_t> args = create_named_node(
            state, root, GValueKindArray, GValueRoleTextField, "Arguments", "Array");
        if (!args)
            return std::unexpected(args.error());
        state.doc.nodes[*args].element_count = static_cast<std::uint64_t>(count);
        for (std::int32_t index = 0; index < count; ++index) {
            const ValueResult<std::uint32_t> argument = decode_format_argument_data(
                state, reader, base_offset, *args, GValueRoleElement, depth, gates);
            if (!argument)
                return std::unexpected(argument.error());
        }
        state.finish_value(*args, args_start, base_offset + reader.position() - args_start);
        state.attach_child(root, *args);
        break;
    }
    case GHistoryAsNumber:
    case GHistoryAsPercent: {
        const Status common = decode_number_common(state, reader, base_offset, root, depth, gates);
        if (!common)
            return std::unexpected(common.error());
        break;
    }
    case GHistoryAsCurrency: {
        bool has_currency = false;
        const Status currency_gate = resolve_gate(
            gates.currency_code_present, false, false,
            "AsCurrency CurrencyCode gate VER_UE4_ADDED_CURRENCY_CODE_TO_FTEXT ordinal is "
            "unresolved; supply currency_code_present",
            base_offset + reader.position(), has_currency);
        if (!currency_gate)
            return std::unexpected(currency_gate.error());
        if (has_currency) {
            const ValueResult<std::uint32_t> currency =
                decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                                   "CurrencyCode", leaf_type("StrProperty"), depth, gates);
            if (!currency)
                return std::unexpected(currency.error());
        }
        const Status common = decode_number_common(state, reader, base_offset, root, depth, gates);
        if (!common)
            return std::unexpected(common.error());
        break;
    }
    case GHistoryAsDate: {
        const ValueResult<std::uint32_t> ticks =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                               "SourceDateTime", leaf_type("Int64Property"), depth, gates);
        if (!ticks)
            return std::unexpected(ticks.error());
        const ValueResult<std::uint32_t> style =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "DateStyle",
                               leaf_type("Int8Property"), depth, gates);
        if (!style)
            return std::unexpected(style.error());
        const std::int8_t style_value = state.doc.nodes[*style].numeric.value.i8;
        if (style_value < GDateStyleDefault || style_value > GDateStyleCustom)
            return std::unexpected(
                malformed("FText DateStyle is outside 0..5", base_offset + reader.position()));
        if (state.versions.ue4_at_least(ue4_version::kTextHistoryDateTimeZone)) {
            const ValueResult<std::uint32_t> zone =
                decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                                   "TimeZone", leaf_type("StrProperty"), depth, gates);
            if (!zone)
                return std::unexpected(zone.error());
        }
        const ValueResult<std::uint32_t> culture =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "CultureName",
                               leaf_type("StrProperty"), depth, gates);
        if (!culture)
            return std::unexpected(culture.error());
        break;
    }
    case GHistoryAsTime: {
        const ValueResult<std::uint32_t> ticks =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                               "SourceDateTime", leaf_type("Int64Property"), depth, gates);
        if (!ticks)
            return std::unexpected(ticks.error());
        const ValueResult<std::uint32_t> style =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "TimeStyle",
                               leaf_type("Int8Property"), depth, gates);
        if (!style)
            return std::unexpected(style.error());
        const std::int8_t style_value = state.doc.nodes[*style].numeric.value.i8;
        if (style_value < GDateStyleDefault || style_value > GDateStyleCustom)
            return std::unexpected(
                malformed("FText TimeStyle is outside 0..5", base_offset + reader.position()));
        const ValueResult<std::uint32_t> zone =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "TimeZone",
                               leaf_type("StrProperty"), depth, gates);
        if (!zone)
            return std::unexpected(zone.error());
        const ValueResult<std::uint32_t> culture =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "CultureName",
                               leaf_type("StrProperty"), depth, gates);
        if (!culture)
            return std::unexpected(culture.error());
        break;
    }
    case GHistoryAsDateTime: {
        const ValueResult<std::uint32_t> ticks =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                               "SourceDateTime", leaf_type("Int64Property"), depth, gates);
        if (!ticks)
            return std::unexpected(ticks.error());
        const ValueResult<std::uint32_t> date_style =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "DateStyle",
                               leaf_type("Int8Property"), depth, gates);
        if (!date_style)
            return std::unexpected(date_style.error());
        const ValueResult<std::uint32_t> time_style =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "TimeStyle",
                               leaf_type("Int8Property"), depth, gates);
        if (!time_style)
            return std::unexpected(time_style.error());
        const std::int8_t date_style_value = state.doc.nodes[*date_style].numeric.value.i8;
        const std::int8_t time_style_value = state.doc.nodes[*time_style].numeric.value.i8;
        if (date_style_value < GDateStyleDefault || date_style_value > GDateStyleCustom ||
            time_style_value < GDateStyleDefault || time_style_value > GDateStyleCustom)
            return std::unexpected(malformed("FText date/time style is outside 0..5",
                                             base_offset + reader.position()));
        if (date_style_value == GDateStyleCustom) {
            const ValueResult<std::uint32_t> pattern =
                decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                                   "CustomPattern", leaf_type("StrProperty"), depth, gates);
            if (!pattern)
                return std::unexpected(pattern.error());
        }
        const ValueResult<std::uint32_t> zone =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "TimeZone",
                               leaf_type("StrProperty"), depth, gates);
        if (!zone)
            return std::unexpected(zone.error());
        const ValueResult<std::uint32_t> culture =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "CultureName",
                               leaf_type("StrProperty"), depth, gates);
        if (!culture)
            return std::unexpected(culture.error());
        break;
    }
    case GHistoryTransform: {
        const ValueResult<std::uint32_t> source =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "SourceText",
                               leaf_type("TextProperty"), depth, gates);
        if (!source)
            return std::unexpected(source.error());
        const ValueResult<std::uint32_t> transform_type =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                               "TransformType", leaf_type("ByteProperty"), depth, gates);
        if (!transform_type)
            return std::unexpected(transform_type.error());
        if (state.doc.nodes[*transform_type].byte_value > GTransformToUpper)
            return std::unexpected(
                malformed("FText TransformType is outside 0..1", base_offset + reader.position()));
        break;
    }
    case GHistoryStringTableEntry: {
        const ValueResult<std::uint32_t> table_id =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "TableId",
                               leaf_type("NameProperty"), depth, gates);
        if (!table_id)
            return std::unexpected(table_id.error());
        const ValueResult<std::uint32_t> key =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField, "Key",
                               leaf_type("StrProperty"), depth, gates);
        if (!key)
            return std::unexpected(key.error());
        break;
    }
    case GHistoryTextGenerator: {
        const ValueResult<std::uint32_t> generator_id =
            decode_typed_field(state, reader, base_offset, root, GValueRoleTextField,
                               "GeneratorTypeID", leaf_type("NameProperty"), depth, gates);
        if (!generator_id)
            return std::unexpected(generator_id.error());
        const DecodedValueNode& id_node = state.doc.nodes[*generator_id];
        const bool is_none = !id_node.has_name_ref || state.package.names.is_none(id_node.name_ref);
        if (!is_none) {
            const std::uint64_t count_start = base_offset + reader.position();
            std::int32_t count = 0;
            const Status count_read = reader.read_i32(count);
            if (!count_read)
                return std::unexpected(normalized(count_read.error()));
            if (count < 0 ||
                static_cast<std::uint64_t>(count) > state.limits.max_string_characters ||
                static_cast<std::uint64_t>(count) > reader.remaining())
                return std::unexpected(
                    malformed("TextGenerator contents count is invalid", count_start));
            const ValueResult<std::span<const std::uint8_t>> bytes =
                reader.read_span(static_cast<std::uint64_t>(count));
            if (!bytes)
                return std::unexpected(normalized(bytes.error()));
            const ValueResult<std::uint32_t> contents =
                create_named_node(state, root, GValueKindByteArray, GValueRoleTextField,
                                  "GeneratorContents", "Array<uint8>");
            if (!contents)
                return std::unexpected(contents.error());
            DecodedValueNode& node = state.doc.nodes[*contents];
            node.element_count = static_cast<std::uint64_t>(count);
            node.payload_offset = count_start + GCountWireBytes;
            node.payload_size = static_cast<std::uint64_t>(count);
            state.finish_value(*contents, count_start,
                               GCountWireBytes + static_cast<std::uint64_t>(count));
            state.attach_child(root, *contents);
        }
        break;
    }
    default:
        return std::unexpected(
            unresolved("Unsupported FText history type", base_offset + reader.position() - 1U));
    }
    return root;
}

ValueResult<DecodedPropertyValue> decode_ftext_buffer(const Package& source, bool byte_swapped,
                                                      std::span<const std::uint8_t> data,
                                                      const DecodeGates& gates,
                                                      std::string_view property_name,
                                                      std::size_t& consumed) {
    const bool legacy = !source.summary.versions.ue4_at_least(ue4_version::kTextHistory);
    if (legacy && gates.legacy_namespace_key == kGateAuto) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Pre-history FText requires an explicit legacy_namespace_key gate value 1 or 2",
            GTextSection));
    }
    BinaryReader reader(data, byte_swapped);
    DecodeState state(source, source.limits);
    state.byte_swapped = byte_swapped;
    state.doc.byte_swapped = byte_swapped;
    const ValueResult<std::uint32_t> root = decode_text_value_with_gates(
        state, reader, 0U, leaf_type("TextProperty"), GValueNoIndex, GValueRoleRoot, 0U, gates);
    if (!root)
        return std::unexpected(root.error());
    const std::size_t used = static_cast<std::size_t>(reader.position());
    if (used == 0U)
        return std::unexpected(malformed("FText record consumed no bytes", 0U));
    state.doc.nodes[*root].value_offset = 0U;
    state.doc.nodes[*root].value_size = used;
    if (!property_name.empty()) {
        const Status named =
            state.set_text(state.doc.nodes[*root].property_name_text, property_name);
        if (!named)
            return std::unexpected(named.error());
    }
    state.doc.diagnostics = state.diagnostics.items();
    state.doc.value_bytes.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(used));
    consumed = used;
    return std::move(state.doc);
}

} // namespace libuasset::ftext_detail

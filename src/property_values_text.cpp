#include "property_values_detail.h"

#include <limits>
#include <string_view>

#include "name_property_codec.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GTextSection = "ftext-value";
constexpr std::uint32_t GTextKnownFlags = 0x1fU;
constexpr std::uint32_t GTextCultureInvariantFlag = 0x02U;
constexpr int32_t GEditorInvariantKeyStability =
    custom_version::kEditorCultureInvariantTextSerializationKeyStability;
constexpr std::int8_t GHistoryNone = -1;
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
constexpr std::int8_t GArgumentTypeInt = 0;
constexpr std::int8_t GArgumentTypeUInt = 1;
constexpr std::int8_t GArgumentTypeFloat = 2;
constexpr std::int8_t GArgumentTypeDouble = 3;
constexpr std::int8_t GArgumentTypeText = 4;
constexpr std::int8_t GArgumentTypeGender = 5;
constexpr std::int8_t GDateStyleCustom = 5;
constexpr std::uint8_t GTransformToUpper = 1U;

/** Creates a leaf type descriptor by name. */
PropertyTypeSpec leaf_type(std::string_view name) {
    PropertyTypeSpec type;
    type.name = name;
    return type;
}

/** Sets and attaches a decoded node's field name. */
ValueResult<std::uint32_t> decode_text_field(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset, std::uint32_t parent,
                                             std::string_view field_name,
                                             const PropertyTypeSpec& type, std::size_t depth,
                                             bool bare = true) {
    const ValueResult<std::uint32_t> node =
        decode_typed_value(state, reader, base_offset, type, parent, LU_VALUE_ROLE_TEXT_FIELD,
                           depth + 1U, bare, nullptr);
    if (!node) {
        return std::unexpected(node.error());
    }
    const Status named =
        state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!named) {
        return std::unexpected(named.error());
    }
    state.attach_child(parent, *node);
    return *node;
}

/** Creates a named structural node attached to its parent. */
ValueResult<std::uint32_t> create_named_node(DecodeState& state, std::uint32_t parent,
                                             std::uint32_t kind, std::uint32_t role,
                                             std::string_view field_name,
                                             std::string_view type_name) {
    const ValueResult<std::uint32_t> node = state.create_node(parent, kind, role, 0);
    if (!node) {
        return std::unexpected(node.error());
    }
    Status status = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = state.set_type_text(*node, type_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    return *node;
}

/** Decodes and attaches a generic 4-byte archive boolean text field. */
ValueResult<std::uint32_t> decode_archive_bool_field(DecodeState& state, BinaryReader& reader,
                                                     std::uint64_t base_offset,
                                                     std::uint32_t parent,
                                                     std::string_view field_name) {
    const std::uint64_t start = base_offset + reader.position();
    bool value = false;
    const Status read = reader.read_bool32(value);
    if (!read) {
        return std::unexpected(normalize_value_error(read.error()));
    }
    const ValueResult<std::uint32_t> node =
        create_named_node(state, parent, LU_VALUE_BOOL, LU_VALUE_ROLE_TEXT_FIELD, field_name,
                          "bool");
    if (!node) {
        return std::unexpected(node.error());
    }
    state.doc.nodes[*node].boolean = value ? 1U : 0U;
    state.finish_value(*node, start, base_offset + reader.position() - start);
    state.attach_child(parent, *node);
    return *node;
}

/** Decodes one FFormatArgumentValue record into a named STRUCT node. */
ValueResult<std::uint32_t> decode_format_argument_value(DecodeState& state, BinaryReader& reader,
                                                        std::uint64_t base_offset,
                                                        std::uint32_t parent, std::uint32_t role,
                                                        std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_STRUCT, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t argument_node = *created;
    const Status type_text = state.set_type_text(argument_node, "FormatArgumentValue");
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    const std::uint64_t type_offset = base_offset + reader.position();
    std::int8_t argument_type = 0;
    const Status type_read = reader.read_i8(argument_type);
    if (!type_read) {
        return std::unexpected(normalize_value_error(type_read.error()));
    }
    if (argument_type < GArgumentTypeInt || argument_type > GArgumentTypeGender) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Format argument type is outside 0..5", GTextSection,
                                          base_offset + reader.position() - 1U));
    }
    const ValueResult<std::uint32_t> type_node =
        create_named_node(state, argument_node, LU_VALUE_INT8, LU_VALUE_ROLE_FIELD, "Type",
                          "Int8Property");
    if (!type_node) {
        return std::unexpected(type_node.error());
    }
    state.doc.nodes[*type_node].numeric.kind = LU_NUMERIC_INT8;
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
        decode_typed_value(state, reader, base_offset, leaf_type(value_type), argument_node,
                           LU_VALUE_ROLE_FIELD, depth + 1U, true, nullptr);
    if (!value_node) {
        return std::unexpected(value_node.error());
    }
    const Status value_name =
        state.set_text(state.doc.nodes[*value_node].property_name_text, "Value");
    if (!value_name) {
        return std::unexpected(value_name.error());
    }
    state.attach_child(argument_node, *value_node);
    state.doc.nodes[argument_node].value_offset = start;
    state.doc.nodes[argument_node].value_size = base_offset + reader.position() - start;
    state.attach_child(parent, argument_node);
    return argument_node;
}

/** Decodes the common AsNumber/AsPercent/AsCurrency source value and culture fields. */
Status decode_number_common(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                            std::uint32_t root, std::size_t depth) {
    const ValueResult<std::uint32_t> source =
        decode_format_argument_value(state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD,
                                     depth);
    if (!source) {
        return std::unexpected(source.error());
    }
    const Status source_name =
        state.set_text(state.doc.nodes[*source].property_name_text, "SourceValue");
    if (!source_name) {
        return source_name;
    }
    const std::uint64_t bool_start = base_offset + reader.position();
    bool has_options = false;
    const Status read_bool = reader.read_bool32(has_options);
    if (!read_bool) {
        return std::unexpected(normalize_value_error(read_bool.error()));
    }
    const ValueResult<std::uint32_t> options_marker =
        create_named_node(state, root, LU_VALUE_BOOL, LU_VALUE_ROLE_TEXT_FIELD, "HasFormatOptions",
                          "bool");
    if (!options_marker) {
        return std::unexpected(options_marker.error());
    }
    state.doc.nodes[*options_marker].boolean = has_options ? 1U : 0U;
    state.finish_value(*options_marker, bool_start, base_offset + reader.position() - bool_start);
    state.attach_child(root, *options_marker);
    if (has_options) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "FNumberFormattingOptions requires an unresolved FEditorObjectVersion ordinal",
            GTextSection, base_offset + reader.position()));
    }
    const ValueResult<std::uint32_t> culture =
        decode_text_field(state, reader, base_offset, root, "CultureName", leaf_type("StrProperty"),
                          depth);
    if (!culture) {
        return std::unexpected(culture.error());
    }
    return {};
}

} // namespace

ValueResult<std::uint32_t> decode_text_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role,
                                             std::size_t depth) {
    (void)type;
    const std::uint64_t start = base_offset + reader.position();
    if (!state.versions.ue4_at_least(ue4_version::kTextHistory)) {
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "Pre-history FText top-level layout requires an unresolved UE4 version ordinal",
            GTextSection, start));
    }
    std::uint32_t flags = 0U;
    const Status flags_read = reader.read_u32(flags);
    if (!flags_read) {
        return std::unexpected(normalize_value_error(flags_read.error()));
    }
    if ((flags & ~GTextKnownFlags) != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FText flags contain unknown bits", GTextSection,
                                          base_offset + reader.position() - 4U));
    }
    std::int8_t history = 0;
    const Status history_read = reader.read_i8(history);
    if (!history_read) {
        return std::unexpected(normalize_value_error(history_read.error()));
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_TEXT, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t root = *created;
    state.doc.nodes[root].text_flags = flags;
    state.doc.nodes[root].text_history = history;
    state.doc.nodes[root].has_text_history = true;
    const Status root_type = state.set_type_text(root, "TextProperty");
    if (!root_type) {
        return std::unexpected(root_type.error());
    }

    if (history == GHistoryNone) {
        const bool marker_serialized = state.versions.custom_at_least(
            kEditorObjectVersionKey, GEditorInvariantKeyStability);
        if (marker_serialized) {
            const ValueResult<std::uint32_t> marker =
                decode_archive_bool_field(state, reader, base_offset, root,
                                          "HasCultureInvariantString");
            if (!marker) {
                return std::unexpected(marker.error());
            }
            if (state.doc.nodes[*marker].boolean != 0U) {
                const ValueResult<std::uint32_t> invariant =
                    decode_text_field(state, reader, base_offset, root, "CultureInvariantString",
                                      leaf_type("StrProperty"), depth);
                if (!invariant) {
                    return std::unexpected(invariant.error());
                }
            }
        }
        (void)start;
        return root;
    }
    if (history < GHistoryBase || history > GHistoryTextGenerator) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Unknown FText history type cannot be skipped",
                                          GTextSection, base_offset + reader.position() - 1U));
    }
    if ((flags & GTextCultureInvariantFlag) != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Serialized FText history carries the culture-invariant flag",
                                          GTextSection, base_offset + reader.position() - 1U));
    }
    switch (history) {
    case GHistoryBase: {
        const char* const fields[] = {"Namespace", "Key", "SourceString"};
        for (const char* field : fields) {
            const ValueResult<std::uint32_t> node =
                decode_text_field(state, reader, base_offset, root, field, leaf_type("StrProperty"),
                                  depth);
            if (!node) {
                return std::unexpected(node.error());
            }
        }
        if (state.versions.add_dev_notes_to_ftext()) {
            const ValueResult<std::uint32_t> notes =
                decode_text_field(state, reader, base_offset, root, "DevNotes",
                                  leaf_type("StrProperty"), depth);
            if (!notes) {
                return std::unexpected(notes.error());
            }
        }
        break;
    }
    case GHistoryNamedFormat: {
        const ValueResult<std::uint32_t> format =
            decode_text_field(state, reader, base_offset, root, "FormatText",
                              leaf_type("TextProperty"), depth);
        if (!format) {
            return std::unexpected(format.error());
        }
        const std::uint64_t count_start = base_offset + reader.position();
        std::int32_t count = 0;
        const Status count_read = reader.read_i32(count);
        if (!count_read) {
            return std::unexpected(normalize_value_error(count_read.error()));
        }
        if (count < 0 || static_cast<std::uint64_t>(count) > GValueMaxTextArguments) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "NamedFormat argument count is invalid", GTextSection,
                                              count_start));
        }
        if (count != 0) {
            return std::unexpected(make_error(
                ErrorCategory::schema_unresolved,
                "NamedFormat argument key string encoding is unresolved (U-001)", GTextSection,
                count_start));
        }
        const ValueResult<std::uint32_t> args =
            create_named_node(state, root, LU_VALUE_ARRAY, LU_VALUE_ROLE_TEXT_FIELD, "Arguments",
                              "Array");
        if (!args) {
            return std::unexpected(args.error());
        }
        state.finish_value(*args, count_start, base_offset + reader.position() - count_start);
        state.attach_child(root, *args);
        break;
    }
    case GHistoryOrderedFormat: {
        const ValueResult<std::uint32_t> format =
            decode_text_field(state, reader, base_offset, root, "FormatText",
                              leaf_type("TextProperty"), depth);
        if (!format) {
            return std::unexpected(format.error());
        }
        const std::uint64_t args_start = base_offset + reader.position();
        std::int32_t count = 0;
        const Status count_read = reader.read_i32(count);
        if (!count_read) {
            return std::unexpected(normalize_value_error(count_read.error()));
        }
        if (count < 0 || static_cast<std::uint64_t>(count) > GValueMaxTextArguments ||
            static_cast<std::uint64_t>(count) > reader.remaining() / 2U) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "OrderedFormat argument count is invalid",
                                              GTextSection, args_start));
        }
        const ValueResult<std::uint32_t> args =
            create_named_node(state, root, LU_VALUE_ARRAY, LU_VALUE_ROLE_TEXT_FIELD, "Arguments",
                              "Array");
        if (!args) {
            return std::unexpected(args.error());
        }
        state.doc.nodes[*args].element_count = static_cast<std::uint64_t>(count);
        for (std::int32_t index = 0; index < count; ++index) {
            const ValueResult<std::uint32_t> argument =
                decode_format_argument_value(state, reader, base_offset, *args,
                                             LU_VALUE_ROLE_ELEMENT, depth);
            if (!argument) {
                return std::unexpected(argument.error());
            }
        }
        state.finish_value(*args, args_start, base_offset + reader.position() - args_start);
        state.attach_child(root, *args);
        break;
    }
    case GHistoryArgumentFormat:
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "ArgumentFormat requires unresolved FEditorObjectVersion and FUE5ReleaseStream gates",
            GTextSection, base_offset + reader.position()));
    case GHistoryAsNumber:
    case GHistoryAsPercent: {
        const Status common =
            decode_number_common(state, reader, base_offset, root, depth);
        if (!common) {
            return std::unexpected(common.error());
        }
        break;
    }
    case GHistoryAsCurrency:
        return std::unexpected(make_error(
            ErrorCategory::schema_unresolved,
            "AsCurrency requires an unresolved VER_UE4_ADDED_CURRENCY_CODE_TO_FTEXT ordinal",
            GTextSection, base_offset + reader.position()));
    case GHistoryAsDate: {
        const ValueResult<std::uint32_t> ticks =
            decode_text_field(state, reader, base_offset, root, "SourceDateTime",
                              leaf_type("Int64Property"), depth);
        if (!ticks) {
            return std::unexpected(ticks.error());
        }
        const ValueResult<std::uint32_t> style =
            decode_text_field(state, reader, base_offset, root, "DateStyle",
                              leaf_type("Int8Property"), depth);
        if (!style) {
            return std::unexpected(style.error());
        }
        if (state.versions.ue4_at_least(ue4_version::kTextHistoryDateTimeZone)) {
            const ValueResult<std::uint32_t> zone =
                decode_text_field(state, reader, base_offset, root, "TimeZone",
                                  leaf_type("StrProperty"), depth);
            if (!zone) {
                return std::unexpected(zone.error());
            }
        }
        const ValueResult<std::uint32_t> culture =
            decode_text_field(state, reader, base_offset, root, "CultureName",
                              leaf_type("StrProperty"), depth);
        if (!culture) {
            return std::unexpected(culture.error());
        }
        break;
    }
    case GHistoryAsTime: {
        const ValueResult<std::uint32_t> ticks =
            decode_text_field(state, reader, base_offset, root, "SourceDateTime",
                              leaf_type("Int64Property"), depth);
        if (!ticks) {
            return std::unexpected(ticks.error());
        }
        const ValueResult<std::uint32_t> style =
            decode_text_field(state, reader, base_offset, root, "TimeStyle",
                              leaf_type("Int8Property"), depth);
        if (!style) {
            return std::unexpected(style.error());
        }
        const ValueResult<std::uint32_t> zone =
            decode_text_field(state, reader, base_offset, root, "TimeZone",
                              leaf_type("StrProperty"), depth);
        if (!zone) {
            return std::unexpected(zone.error());
        }
        const ValueResult<std::uint32_t> culture =
            decode_text_field(state, reader, base_offset, root, "CultureName",
                              leaf_type("StrProperty"), depth);
        if (!culture) {
            return std::unexpected(culture.error());
        }
        break;
    }
    case GHistoryAsDateTime: {
        const ValueResult<std::uint32_t> ticks =
            decode_text_field(state, reader, base_offset, root, "SourceDateTime",
                              leaf_type("Int64Property"), depth);
        if (!ticks) {
            return std::unexpected(ticks.error());
        }
        const ValueResult<std::uint32_t> date_style =
            decode_text_field(state, reader, base_offset, root, "DateStyle",
                              leaf_type("Int8Property"), depth);
        if (!date_style) {
            return std::unexpected(date_style.error());
        }
        const ValueResult<std::uint32_t> time_style =
            decode_text_field(state, reader, base_offset, root, "TimeStyle",
                              leaf_type("Int8Property"), depth);
        if (!time_style) {
            return std::unexpected(time_style.error());
        }
        const std::int8_t date_style_value =
            state.doc.nodes[*date_style].numeric.value.i8;
        if (date_style_value == GDateStyleCustom) {
            const ValueResult<std::uint32_t> pattern =
                decode_text_field(state, reader, base_offset, root, "CustomPattern",
                                  leaf_type("StrProperty"), depth);
            if (!pattern) {
                return std::unexpected(pattern.error());
            }
        }
        const ValueResult<std::uint32_t> zone =
            decode_text_field(state, reader, base_offset, root, "TimeZone",
                              leaf_type("StrProperty"), depth);
        if (!zone) {
            return std::unexpected(zone.error());
        }
        const ValueResult<std::uint32_t> culture =
            decode_text_field(state, reader, base_offset, root, "CultureName",
                              leaf_type("StrProperty"), depth);
        if (!culture) {
            return std::unexpected(culture.error());
        }
        break;
    }
    case GHistoryTransform: {
        const ValueResult<std::uint32_t> source =
            decode_text_field(state, reader, base_offset, root, "SourceText",
                              leaf_type("TextProperty"), depth);
        if (!source) {
            return std::unexpected(source.error());
        }
        const ValueResult<std::uint32_t> transform_type =
            decode_text_field(state, reader, base_offset, root, "TransformType",
                              leaf_type("ByteProperty"), depth);
        if (!transform_type) {
            return std::unexpected(transform_type.error());
        }
        if (state.doc.nodes[*transform_type].byte_value > GTransformToUpper) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FText TransformType is outside 0..1", GTextSection,
                                              base_offset + reader.position()));
        }
        break;
    }
    case GHistoryStringTableEntry: {
        const ValueResult<std::uint32_t> table_id =
            decode_text_field(state, reader, base_offset, root, "TableId",
                              leaf_type("NameProperty"), depth);
        if (!table_id) {
            return std::unexpected(table_id.error());
        }
        const ValueResult<std::uint32_t> key =
            decode_text_field(state, reader, base_offset, root, "Key", leaf_type("StrProperty"),
                              depth);
        if (!key) {
            return std::unexpected(key.error());
        }
        break;
    }
    case GHistoryTextGenerator: {
        const ValueResult<std::uint32_t> generator_id =
            decode_text_field(state, reader, base_offset, root, "GeneratorTypeID",
                              leaf_type("NameProperty"), depth);
        if (!generator_id) {
            return std::unexpected(generator_id.error());
        }
        const DecodedValueNode& id_node = state.doc.nodes[*generator_id];
        const bool is_none = !id_node.has_name_ref ||
                             state.package.names.is_none(id_node.name_ref);
        if (!is_none) {
            const std::uint64_t count_start = base_offset + reader.position();
            std::int32_t count = 0;
            const Status count_read = reader.read_i32(count);
            if (!count_read) {
                return std::unexpected(normalize_value_error(count_read.error()));
            }
            if (count < 0 || static_cast<std::uint64_t>(count) > state.limits.max_string_characters ||
                static_cast<std::uint64_t>(count) > reader.remaining()) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "TextGenerator contents count is invalid",
                                                  GTextSection, count_start));
            }
            const ValueResult<std::span<const std::uint8_t>> bytes =
                reader.read_span(static_cast<std::uint64_t>(count));
            if (!bytes) {
                return std::unexpected(normalize_value_error(bytes.error()));
            }
            const ValueResult<std::uint32_t> contents =
                create_named_node(state, root, LU_VALUE_BYTE_ARRAY, LU_VALUE_ROLE_TEXT_FIELD,
                                  "GeneratorContents", "Array<uint8>");
            if (!contents) {
                return std::unexpected(contents.error());
            }
            DecodedValueNode& node = state.doc.nodes[*contents];
            node.element_count = static_cast<std::uint64_t>(count);
            node.payload_offset = count_start + 4U;
            node.payload_size = static_cast<std::uint64_t>(count);
            state.finish_value(*contents, count_start, 4U + static_cast<std::uint64_t>(count));
            state.attach_child(root, *contents);
        }
        break;
    }
    default:
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Unsupported FText history type", GTextSection,
                                          base_offset + reader.position() - 1U));
    }
    return root;
}

} // namespace libuasset::value_detail

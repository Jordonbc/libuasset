#include "ftext_decode_util.h"
#include "ftext_value_internal.h"

#include <optional>

#include "versioning.h"

namespace libuasset::ftext_detail {

Status decode_number_options(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                             std::uint32_t parent, std::size_t depth, const DecodeGates& gates) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        create_named_node(state, parent, LU_VALUE_STRUCT, LU_VALUE_ROLE_TEXT_FIELD, "Options",
                          "NumberFormattingOptions");
    if (!created)
        return std::unexpected(created.error());
    const std::uint32_t options = *created;

    bool always_sign = false;
    std::optional<std::int32_t> editor = state.versions.custom_version(kEditorObjectVersionKey);
    const bool editor_provably_absent = !editor.has_value() || *editor == 0;
    const Status always_sign_gate = resolve_gate(
        gates.options_always_sign, editor_provably_absent, false,
        "FNumberFormattingOptions AddedAlwaysSign ordinal is unresolved for stored Dev-Editor "
        "versions",
        base_offset + reader.position(), always_sign);
    if (!always_sign_gate)
        return std::unexpected(always_sign_gate.error());
    if (always_sign) {
        const ValueResult<std::uint32_t> sign =
            decode_archive_bool_field(state, reader, base_offset, options, "AlwaysSign");
        if (!sign)
            return std::unexpected(sign.error());
    }
    const ValueResult<std::uint32_t> grouping =
        decode_archive_bool_field(state, reader, base_offset, options, "UseGrouping");
    if (!grouping)
        return std::unexpected(grouping.error());
    const ValueResult<std::uint32_t> rounding =
        decode_typed_field(state, reader, base_offset, options, LU_VALUE_ROLE_TEXT_FIELD,
                           "RoundingMode", leaf_type("Int8Property"), depth, gates);
    if (!rounding)
        return std::unexpected(rounding.error());
    const std::int8_t rounding_value = state.doc.nodes[*rounding].numeric.value.i8;
    if (rounding_value < 0 || rounding_value > 6)
        return std::unexpected(malformed("FNumberFormattingOptions RoundingMode is outside 0..6",
                                         base_offset + reader.position()));
    const char* const limits[] = {"MinimumIntegralDigits", "MaximumIntegralDigits",
                                  "MinimumFractionalDigits", "MaximumFractionalDigits"};
    for (const char* field : limits) {
        const ValueResult<std::uint32_t> node =
            decode_typed_field(state, reader, base_offset, options, LU_VALUE_ROLE_TEXT_FIELD,
                               field, leaf_type("IntProperty"), depth, gates);
        if (!node)
            return std::unexpected(node.error());
    }
    state.finish_value(options, start, base_offset + reader.position() - start);
    state.attach_child(parent, options);
    return {};
}

Status decode_number_common(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                            std::uint32_t root, std::size_t depth, const DecodeGates& gates) {
    const ValueResult<std::uint32_t> source =
        decode_format_argument_value(state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD,
                                     depth, gates);
    if (!source)
        return std::unexpected(source.error());
    const Status source_name =
        state.set_text(state.doc.nodes[*source].property_name_text, "SourceValue");
    if (!source_name)
        return source_name;
    const std::uint64_t bool_start = base_offset + reader.position();
    bool has_options = false;
    const Status read_bool = reader.read_bool32(has_options);
    if (!read_bool)
        return std::unexpected(normalized(read_bool.error()));
    const ValueResult<std::uint32_t> options_marker =
        create_named_node(state, root, LU_VALUE_BOOL, LU_VALUE_ROLE_TEXT_FIELD, "HasFormatOptions",
                          "bool");
    if (!options_marker)
        return std::unexpected(options_marker.error());
    state.doc.nodes[*options_marker].boolean = has_options ? 1U : 0U;
    state.finish_value(*options_marker, bool_start, base_offset + reader.position() - bool_start);
    state.attach_child(root, *options_marker);
    if (has_options) {
        const Status options =
            decode_number_options(state, reader, base_offset, root, depth, gates);
        if (!options)
            return std::unexpected(options.error());
    }
    const ValueResult<std::uint32_t> culture =
        decode_typed_field(state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD,
                           "CultureName", leaf_type("StrProperty"), depth, gates);
    if (!culture)
        return std::unexpected(culture.error());
    return {};
}

} // namespace libuasset::ftext_detail

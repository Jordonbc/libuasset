// SPDX-License-Identifier: MPL-2.0

#include "property/ftext_layout_wire.h"

#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/name_property_codec.h"

namespace libuasset::ftext_detail {

namespace {

constexpr const char* GBaseSection = "ftext-base";
constexpr int8_t GHistoryBase = 0;
constexpr const char* GNoneSection = "ftext-none";
constexpr int8_t GHistoryNone = -1;
/** FEditorObjectVersion::CultureInvariantTextSerializationKeyStability. */
constexpr int32_t GInvariantKeyStability =
    custom_version::kEditorCultureInvariantTextSerializationKeyStability;
constexpr uint32_t GNoString = 0;
constexpr uint32_t GPresentString = 1;
constexpr const char* GTableSection = "ftext-string-table";
constexpr int8_t GStringTableHistory = 11;

} // namespace

ValueResult<BaseLayout> parse_base_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    BaseLayout layout{};
    const ValueResult<uint32_t> flags = read_prefix(reader, GHistoryBase, GBaseSection);
    if (!flags)
        return std::unexpected(flags.error());
    layout.flags = *flags;
    for (StringPosition* part : {&layout.name_space, &layout.key, &layout.source}) {
        const ValueResult<StringPosition> field = read_string_position(reader, package.limits);
        if (!field)
            return std::unexpected(field.error());
        *part = *field;
    }
    layout.has_dev_notes =
        versions.add_dev_notes_to_ftext() && !package.summary.is_filter_editor_only();
    if (layout.has_dev_notes) {
        const ValueResult<StringPosition> notes = read_string_position(reader, package.limits);
        if (!notes)
            return std::unexpected(notes.error());
        layout.dev_notes = *notes;
    }
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Base FText does not exactly consume the tagged value",
                                          GBaseSection, reader.position()));
    return layout;
}

ValueResult<NoneLayout> parse_none_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<uint32_t> flags = read_prefix(reader, GHistoryNone, GNoneSection, true);
    if (!flags)
        return std::unexpected(flags.error());
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    NoneLayout result{};
    result.flags = *flags;
    // An absent or older Dev-Editor entry means no serialized marker.
    result.marker_serialized =
        versions.custom_at_least(kEditorObjectVersionKey, GInvariantKeyStability);
    if (result.marker_serialized) {
        uint32_t marker = GNoString;
        const Status status = reader.read_u32(marker);
        if (!status)
            return std::unexpected(status.error());
        if (marker != GNoString && marker != GPresentString)
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FText invariant string marker must be 0 or 1",
                                              GNoneSection));
        if (marker == GPresentString) {
            const ValueResult<StringPosition> part = read_string_position(reader, package.limits);
            if (!part)
                return std::unexpected(part.error());
            result.invariant_string = *part;
        }
    }
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "None FText does not consume the full tagged value",
                                          GNoneSection, reader.position()));
    return result;
}

ValueResult<TableLayout> parse_table_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<uint32_t> flags = read_prefix(reader, GStringTableHistory, GTableSection);
    if (!flags)
        return std::unexpected(flags.error());
    const ValueResult<std::span<const uint8_t>> name_bytes =
        reader.read_span(property_detail::GNamePropertyWireBytes);
    if (!name_bytes)
        return std::unexpected(name_bytes.error());
    const ValueResult<NameRef> id = property_detail::read_bare_name_property(package, *name_bytes);
    if (!id)
        return std::unexpected(id.error());
    const ValueResult<StringPosition> key = read_string_position(reader, package.limits);
    if (!key)
        return std::unexpected(key.error());
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StringTableEntry does not consume the full tagged value",
                                          GTableSection, reader.position()));
    return TableLayout{*flags, *id, *key};
}

} // namespace libuasset::ftext_detail

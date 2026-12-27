// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <algorithm>
#include <memory>
#include <span>
#include <vector>

#include "format/binary_io.h"
#include "package/package.h"
#include "property/typed_property_access.h"

namespace libuasset::ftext_detail {

inline constexpr int32_t GUE4TextHistory = 368; // VER_UE4_FTEXT_HISTORY.
inline constexpr uint32_t GKnownFlags = 0x1f;
inline constexpr uint32_t GCultureInvariant = 0x02;

/** The validated field and its enclosing export span. */
struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    std::span<const uint8_t> wire() const noexcept {
        return payload.subspan(offset, size);
    }
};

/** A serialized FString range relative to the start of the history value. */
struct StringPosition {
    size_t offset = 0;
    size_t size = 0;
};

/** Identify the requested plain TextProperty without inferring a tagged stream.
 */
inline ValueResult<Field> locate(const Package& package, PropertyStreamRange range,
                                 uint32_t ordinal, bool require_modern, const char* section) {
    if (!package.summary.versions.ue4_at_least(GUE4TextHistory))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Pre-history FText layout is not supported", section));
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid TextProperty ordinal", section));
    const TaggedPropertyTag& tag = tags[ordinal];
    if ((require_modern && (!tag.modern || tag.bool_true)) ||
        tag.root_type_name != "TextProperty" || !tag.has_value_bytes || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects) ||
        (tag.modern &&
         (!tag.type_tree.front().children.empty() || tag.type_tree.front().name.number != 0)) ||
        (!tag.modern && tag.legacy_type.number != 0))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported plain TextProperty", section));
    return Field{parsed->payload, static_cast<size_t>(parsed->offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size)};
}

/** Load and validate the common flags and explicitly requested history ID. */
inline ValueResult<uint32_t> read_prefix(BinaryReader& reader, int8_t expected_history,
                                         const char* section, bool allow_invariant = false) {
    uint32_t flags = 0;
    Status status = reader.read_u32(flags);
    if (!status)
        return std::unexpected(status.error());
    int8_t history = 0;
    status = reader.read_i8(history);
    if (!status)
        return std::unexpected(status.error());
    if (history != expected_history || (flags & ~GKnownFlags) ||
        (!allow_invariant && (flags & GCultureInvariant)))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "FText flags or history do not match the requested codec",
                                          section));
    return flags;
}

/** Consume and validate one FString and return its exact raw wire range. */
inline ValueResult<StringPosition> read_string_position(BinaryReader& reader,
                                                        const ParseLimits& limits) {
    const size_t start = static_cast<size_t>(reader.position());
    const ValueResult<FString> parsed = reader.read_fstring(limits);
    if (!parsed)
        return std::unexpected(parsed.error());
    return StringPosition{start, static_cast<size_t>(reader.position()) - start};
}

/** Replace one validated FString with a same-size record in a private export
 * copy; exact no-ops do not mutate the package. */
inline Status replace_field(Package& package, uint32_t export_index, const Field& field,
                            StringPosition part, std::span<const uint8_t> bytes,
                            const char* section) {
    if (bytes.size() != part.size)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "FText edit would change the wire length", section));
    const size_t offset = field.offset + part.offset;
    if (std::equal(bytes.begin(), bytes.end(), field.payload.data() + offset))
        return {};
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy(bytes.begin(), bytes.end(), replacement.begin() + static_cast<ptrdiff_t>(offset));
    const ExportEntry& item = package.exports.entries()[export_index];
    return package.set_export_payload(export_index, replacement,
                                      item.script_serialization_start_offset,
                                      item.script_serialization_end_offset);
}

} // namespace libuasset::ftext_detail

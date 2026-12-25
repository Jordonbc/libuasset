#pragma once

#include <algorithm>
#include <memory>

#include "api/common/c_api_tagged_internal.h"
#include "property/fstring_value_internal.h"

namespace libuasset::c_api_detail::ftext_wire {

using FStringOwner = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;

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
inline ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                                 uint32_t ordinal, bool require_modern, const char* section) {
    if (!package.summary.versions.ue4_at_least(GUE4TextHistory))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Pre-history FText layout is not supported", section));
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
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
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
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

/** Decode a previously validated field into its existing owned FString ABI. */
inline lu_status own_field(bool swapped, std::span<const uint8_t> wire, StringPosition part,
                           const ParseLimits& limits, FStringOwner& out, lu_error* error) {
    lu_fstring_value* value = nullptr;
    const lu_status status = decode_fstring_value_with_limits(swapped, wire.data() + part.offset,
                                                              part.size, limits, &value, error);
    if (status == LU_OK)
        out.reset(value);
    return status;
}

/** Replace one validated FString with a same-size record in a private export
 * copy; exact no-ops do not mutate the package. */
inline lu_status replace_field(Package& package, uint32_t export_index, const Field& field,
                               StringPosition part, const lu_fstring_value* value, lu_error* error,
                               const char* section) {
    size_t width = 0;
    uint8_t* bytes = nullptr;
    const lu_status encoded = lu_fstring_encode(value, package.byte_swapped, &bytes, &width, error);
    if (encoded != LU_OK)
        return encoded;
    const std::unique_ptr<uint8_t, decltype(&lu_buffer_release)> owner(bytes, lu_buffer_release);
    if (width != part.size)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "FText edit would change the wire length", section);
    const size_t offset = field.offset + part.offset;
    if (std::equal(bytes, bytes + width, field.payload.data() + offset))
        return LU_OK;
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy_n(bytes, width, replacement.begin() + static_cast<ptrdiff_t>(offset));
    const ExportEntry& item = package.exports.entries()[export_index];
    const Status stored = package.set_export_payload(export_index, replacement,
                                                     item.script_serialization_start_offset,
                                                     item.script_serialization_end_offset);
    return stored ? LU_OK : set_error(error, stored.error());
}

} // namespace libuasset::c_api_detail::ftext_wire

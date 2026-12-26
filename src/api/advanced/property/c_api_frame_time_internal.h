#pragma once

#include <libuasset/advanced/property/frame_time.h>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include <libuasset/advanced/property/core_struct.h>

#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stock_struct.h"

namespace libuasset::c_api_detail::frame_time_detail {

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

constexpr const char* GSection = "tagged-frame-time";
constexpr const char* GFrameTimeName = "FrameTime";
constexpr const char* GFrameRateName = "FrameRate";
constexpr const char* GQualifiedFrameTimeName = "QualifiedFrameTime";
constexpr const char* GTimecodeName = "Timecode";
constexpr const char* GFrameNumberName = "FrameNumber";
constexpr const char* GSubFrameName = "SubFrame";
constexpr const char* GNumeratorName = "Numerator";
constexpr const char* GDenominatorName = "Denominator";
constexpr const char* GTimeFieldName = "Time";
constexpr const char* GRateFieldName = "Rate";
constexpr const char* GHoursName = "Hours";
constexpr const char* GMinutesName = "Minutes";
constexpr const char* GSecondsName = "Seconds";
constexpr const char* GFramesName = "Frames";
constexpr const char* GDropFrameName = "bDropFrame";
constexpr const char* GIntPropertyName = "IntProperty";
constexpr const char* GUInt32PropertyName = "UInt32Property";
constexpr const char* GFloatPropertyName = "FloatProperty";
constexpr const char* GBoolPropertyName = "BoolProperty";
constexpr std::uint32_t GMemberWireBytes = sizeof(std::uint32_t);

/** One parsed tagged stream with its absolute payload offset and optional tag. */
struct LocatedStream {
    ParsedTaggedExport parsed;
    std::uint64_t offset = 0;
    std::uint32_t export_index = 0;
    const TaggedPropertyTag* tag = nullptr;
};

/** Maps one timecode member name to its node flag and expected property type. */
struct TimecodeField {
    const char* name;
    uint32_t member;
    const char* type_name;
    bool is_bool;
};

constexpr TimecodeField GTimecodeFields[] = {
    {GHoursName, UASSET_TIMECODE_HOURS, GIntPropertyName, false},
    {GMinutesName, UASSET_TIMECODE_MINUTES, GIntPropertyName, false},
    {GSecondsName, UASSET_TIMECODE_SECONDS, GIntPropertyName, false},
    {GFramesName, UASSET_TIMECODE_FRAMES, GIntPropertyName, false},
    {GDropFrameName, UASSET_TIMECODE_DROP_FRAME, GBoolPropertyName, true}};

inline uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

inline uasset_status report_framing(uasset_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
}

/** True when a modern or legacy tag carries one exact scalar property type. */
inline bool expected_scalar_property(const TaggedPropertyTag& tag,
                                     std::string_view type_name) noexcept {
    if (tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag))
        return false;
    if (!tag.modern)
        return std::string_view(tag.root_type_name) == type_name;
    if (tag.type_tree.size() != 1U)
        return false;
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && std::string_view(scalar.name_text) == type_name &&
           scalar.children.empty();
}

/** True when a modern or legacy tag carries one exact tagged BoolProperty. */
inline bool expected_bool_property(const TaggedPropertyTag& tag) noexcept {
    if (tag.has_binary_or_native_serialize || tag.has_overridable_information ||
        tag.has_external_objects)
        return false;
    if (!tag.modern)
        return tag.root_type_name == GBoolPropertyName;
    if (tag.type_tree.size() != 1U)
        return false;
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && scalar.name_text == GBoolPropertyName &&
           scalar.children.empty();
}

/** True when a modern or legacy tag identifies one exact stock tagged struct. */
inline bool expected_nested_stock_struct(const Package& package, const TaggedPropertyTag& tag,
                                         std::string_view structure_name) {
    return !tag.has_binary_or_native_serialize && !unsupported_stock_struct_semantics(tag) &&
           stock_struct_named(package.names, tag, structure_name);
}

/** True when a struct member carries a nonzero array index or explicit modern flag. */
inline bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

/** Parses one bounded tagged stream without accepting unknown tag flags. */
inline uasset_status open_stream(const Package& package, const uasset_tagged_stream_range& range,
                                 LocatedStream& out, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return report_framing(error, parsed.error());
    if (!understood_struct_framing(parsed->stream))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Unknown property tag flags in stock nested struct");
    out.parsed = std::move(*parsed);
    out.offset = range.offset;
    out.export_index = range.export_index;
    out.tag = nullptr;
    return UASSET_OK;
}

/** Parses an outer stream and validates one exact stock tagged struct property. */
inline uasset_status open_stock_property(const Package& package,
                                         const uasset_tagged_stream_range& outer, uint32_t ordinal,
                                         std::string_view structure_name, LocatedStream& out,
                                         uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed)
        return report_framing(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Property ordinal outside the stock tagged stream");
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        !stock_struct_named(package.names, tag, structure_name))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock nested tagged struct");
    if (tag.array_index < 0)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct property array index is negative");
    out.parsed = std::move(*parsed);
    out.offset = outer.offset;
    out.export_index = outer.export_index;
    out.tag = &out.parsed.stream.properties[ordinal];
    return UASSET_OK;
}

/** Parses one nested struct field value as its own tagged stream. */
inline uasset_status open_nested_struct_value(const Package& package, const LocatedStream& parent,
                                              const TaggedPropertyTag& field, LocatedStream& out,
                                              uasset_error* error) {
    if (!field.has_value_bytes)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Nested struct field has no value bytes");
    const uasset_tagged_stream_range range{parent.offset + field.value_offset, field.value_size,
                                           parent.export_index, 0};
    return open_stream(package, range, out, error);
}

/** Validates and returns the exact four-byte wire span of one scalar member. */
inline uasset_status read_member_wire(const LocatedStream& stream, const TaggedPropertyTag& field,
                                      std::span<const std::uint8_t>& wire, uasset_error* error) {
    if (!field.has_value_bytes || field.value_size != GMemberWireBytes)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct scalar member must have exactly four value bytes");
    const std::uint64_t start = stream.offset + field.value_offset;
    if (start > stream.parsed.payload.size() ||
        field.value_size > stream.parsed.payload.size() - start)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct scalar member exceeds the export payload");
    wire = stream.parsed.payload.subspan(static_cast<std::size_t>(start),
                                         static_cast<std::size_t>(field.value_size));
    return UASSET_OK;
}

/** Reads one scalar member as a signed or unsigned 32-bit wire value. */
template <typename Value>
inline uasset_status read_member_word(const Package& package, const LocatedStream& stream,
                                      const TaggedPropertyTag& field, Value& out,
                                      uasset_error* error) {
    std::span<const std::uint8_t> wire;
    const uasset_status located = read_member_wire(stream, field, wire, error);
    if (located != UASSET_OK)
        return located;
    BinaryReader reader(wire, package.byte_swapped);
    Status status;
    if constexpr (std::is_signed_v<Value>)
        status = reader.read_i32(out);
    else
        status = reader.read_u32(out);
    if (!status)
        return report_framing(error, status.error());
    return UASSET_OK;
}

inline bool expected_frame_time_member(const Package& package, const TaggedPropertyTag& tag,
                                       bool frame) {
    if (tag.modern) {
        if (tag.type_tree.size() != 1 || unsupported_stock_struct_semantics(tag))
            return false;
        if (frame)
            return (tag.skipped_serialize || tag.has_binary_or_native_serialize) &&
                   stock_struct_identity(tag) == GFrameNumberName;
        const TypeNameNode& scalar = tag.type_tree.front();
        return !tag.has_binary_or_native_serialize && scalar.name.number == 0 &&
               scalar.name_text == GFloatPropertyName && scalar.children.empty();
    }
    if (unsupported_stock_struct_semantics(tag))
        return false;
    if (frame)
        return stock_struct_named(package.names, tag, GFrameNumberName);
    return tag.root_type_name == GFloatPropertyName;
}

/** Reads FFrameTime FrameNumber and SubFrame members from one nested stream. */
inline uasset_status read_frame_time_members(const Package& package, const LocatedStream& stream,
                                             uasset_frame_time_value& result, uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool frame = tag.name_text == GFrameNumberName;
        if (!frame && tag.name_text != GSubFrameName)
            continue;
        const uint32_t member =
            frame ? UASSET_FRAME_TIME_FRAME_NUMBER : UASSET_FRAME_TIME_SUB_FRAME;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameTime child");
        seen |= member;
        if (!expected_frame_time_member(package, tag, frame))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        std::span<const std::uint8_t> wire;
        const uasset_status located = read_member_wire(stream, tag, wire, error);
        if (located != UASSET_OK)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "FrameTime child must have exactly four value bytes");
        if (frame) {
            uasset_core_struct_value value{};
            const uasset_status status = uasset_core_struct_decode(
                UASSET_CORE_FRAME_NUMBER, static_cast<uint8_t>(package.byte_swapped), wire.data(),
                wire.size(), &value, error);
            if (status != UASSET_OK)
                return status;
            result.frame_number = value.value.frame_number;
        } else {
            BinaryReader reader(wire, package.byte_swapped);
            const Status status = reader.read_u32(result.sub_frame_bits);
            if (!status)
                return report_framing(error, status.error());
        }
        result.present |= member;
    }
    return UASSET_OK;
}

/** Reads FFrameRate Numerator and Denominator members from one nested stream. */
inline uasset_status read_frame_rate_members(const Package& package, const LocatedStream& stream,
                                             uasset_frame_rate_value& result, uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool numerator = tag.name_text == GNumeratorName;
        if (!numerator && tag.name_text != GDenominatorName)
            continue;
        const uint32_t member =
            numerator ? UASSET_FRAME_RATE_NUMERATOR : UASSET_FRAME_RATE_DENOMINATOR;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameRate child");
        seen |= member;
        if (!expected_scalar_property(tag, GUInt32PropertyName))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameRate child type or flags");
        if (tag.skipped_serialize)
            continue;
        uint32_t value = 0;
        const uasset_status status = read_member_word(package, stream, tag, value, error);
        if (status != UASSET_OK)
            return status;
        if (numerator)
            result.numerator = value;
        else
            result.denominator = value;
        result.present |= member;
    }
    return UASSET_OK;
}

/** Reads FTimecode scalar and bool members from one nested stream. */
inline uasset_status read_timecode_members(const Package& package, const LocatedStream& stream,
                                           uasset_timecode_value& result, uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        for (const TimecodeField& field : GTimecodeFields) {
            if (tag.name_text != field.name)
                continue;
            if ((seen & field.member) != 0 || array_indexed(tag))
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Duplicate or array-indexed Timecode child");
            seen |= field.member;
            if (field.is_bool) {
                if (!expected_bool_property(tag))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode Bool child type or flags");
                if (tag.skipped_serialize)
                    break;
                result.drop_frame = tag.bool_true ? 1U : 0U;
            } else {
                if (!expected_scalar_property(tag, field.type_name))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode child type or flags");
                if (tag.skipped_serialize)
                    break;
                std::int32_t value = 0;
                const uasset_status status = read_member_word(package, stream, tag, value, error);
                if (status != UASSET_OK)
                    return status;
                if (field.member == UASSET_TIMECODE_HOURS)
                    result.hours = value;
                else if (field.member == UASSET_TIMECODE_MINUTES)
                    result.minutes = value;
                else if (field.member == UASSET_TIMECODE_SECONDS)
                    result.seconds = value;
                else
                    result.frames = value;
            }
            result.present |= field.member;
            break;
        }
    }
    return UASSET_OK;
}

/** Reads nested FFrameTime/FQualifiedFrameTime Time and Rate members. */
inline uasset_status read_qualified_frame_time_members(const Package& package,
                                                       const LocatedStream& stream,
                                                       uasset_qualified_frame_time_value& result,
                                                       uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool time_field = tag.name_text == GTimeFieldName;
        if (!time_field && tag.name_text != GRateFieldName)
            continue;
        const uint32_t member =
            time_field ? UASSET_QUALIFIED_FRAME_TIME_TIME : UASSET_QUALIFIED_FRAME_TIME_RATE;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed QualifiedFrameTime child");
        seen |= member;
        if (!expected_nested_stock_struct(package, tag,
                                          time_field ? GFrameTimeName : GFrameRateName))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported QualifiedFrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        LocatedStream child;
        const uasset_status opened = open_nested_struct_value(package, stream, tag, child, error);
        if (opened != UASSET_OK)
            return opened;
        if (time_field) {
            uasset_frame_time_value decoded{};
            const uasset_status status = read_frame_time_members(package, child, decoded, error);
            if (status != UASSET_OK)
                return status;
            result.time = decoded;
        } else {
            uasset_frame_rate_value decoded{};
            const uasset_status status = read_frame_rate_members(package, child, decoded, error);
            if (status != UASSET_OK)
                return status;
            result.rate = decoded;
        }
        result.present |= member;
    }
    return UASSET_OK;
}

/** Computes the export-absolute offset of one validated scalar member span. */
inline uasset_status member_offset(const LocatedStream& stream, const TaggedPropertyTag& field,
                                   std::size_t& offset, uasset_error* error) {
    std::span<const std::uint8_t> wire;
    const uasset_status located = read_member_wire(stream, field, wire, error);
    if (located != UASSET_OK)
        return located;
    const std::uint64_t start = stream.offset + field.value_offset;
    if (start > stream.parsed.payload.size() ||
        field.value_size > stream.parsed.payload.size() - start)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct scalar member exceeds the export payload");
    offset = static_cast<std::size_t>(start);
    return UASSET_OK;
}

/** Applies a staged same-size replacement to the export payload. */
inline uasset_status apply_replacement(uasset_package* package, uint32_t export_index,
                                       const std::vector<std::uint8_t>& replacement,
                                       const LocatedStream& stream, uasset_error* error) {
    if (std::equal(replacement.begin(), replacement.end(), stream.parsed.payload.begin())) {
        return UASSET_OK;
    }
    const ExportEntry& entry = package->package.exports.entries()[export_index];
    const Status applied = package->package.set_export_payload(
        export_index, replacement, entry.script_serialization_start_offset,
        entry.script_serialization_end_offset);
    return applied ? UASSET_OK : set_error(error, applied.error());
}

/** Patches one FrameTime member stream into replacement bytes. */
inline uasset_status patch_frame_time_members(uasset_package* package, const Package& source,
                                              const LocatedStream& stream,
                                              const uasset_frame_time_value& value,
                                              std::vector<std::uint8_t>& replacement,
                                              uint32_t& stored, uasset_error* error) {
    uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool frame = tag.name_text == GFrameNumberName;
        if (!frame && tag.name_text != GSubFrameName)
            continue;
        const uint32_t member =
            frame ? UASSET_FRAME_TIME_FRAME_NUMBER : UASSET_FRAME_TIME_SUB_FRAME;
        if ((seen & member) != 0U || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameTime child");
        seen |= member;
        if (!expected_frame_time_member(source, tag, frame))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        stored |= member;
        if ((value.present & member) == 0U)
            continue;
        std::size_t offset = 0U;
        const uasset_status located = member_offset(stream, tag, offset, error);
        if (located != UASSET_OK)
            return located;
        if (frame) {
            uasset_core_struct_value core{};
            core.kind = UASSET_CORE_FRAME_NUMBER;
            core.value.frame_number = value.frame_number;
            const uasset_status encoded =
                uasset_core_struct_encode(&core, static_cast<uint8_t>(source.byte_swapped),
                                          replacement.data() + offset, GMemberWireBytes, error);
            if (encoded != UASSET_OK)
                return encoded;
        } else {
            BinaryWriter writer(source.byte_swapped);
            writer.write_u32(value.sub_frame_bits);
            std::copy(writer.view().begin(), writer.view().end(),
                      replacement.begin() + static_cast<std::ptrdiff_t>(offset));
        }
    }
    if ((value.present & ~stored) != 0U)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Cannot replace an omitted or skipped FrameTime member");
    (void)package;
    return UASSET_OK;
}

/** Patches one FrameRate member stream into replacement bytes. */
inline uasset_status patch_frame_rate_members(const Package& source, const LocatedStream& stream,
                                              const uasset_frame_rate_value& value,
                                              std::vector<std::uint8_t>& replacement,
                                              uint32_t& stored, uasset_error* error) {
    uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool numerator = tag.name_text == GNumeratorName;
        if (!numerator && tag.name_text != GDenominatorName)
            continue;
        const uint32_t member =
            numerator ? UASSET_FRAME_RATE_NUMERATOR : UASSET_FRAME_RATE_DENOMINATOR;
        if ((seen & member) != 0U || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameRate child");
        seen |= member;
        if (!expected_scalar_property(tag, GUInt32PropertyName))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameRate child type or flags");
        if (tag.skipped_serialize)
            continue;
        stored |= member;
        if ((value.present & member) == 0U)
            continue;
        std::size_t offset = 0U;
        const uasset_status located = member_offset(stream, tag, offset, error);
        if (located != UASSET_OK)
            return located;
        BinaryWriter writer(source.byte_swapped);
        writer.write_u32(numerator ? value.numerator : value.denominator);
        std::copy(writer.view().begin(), writer.view().end(),
                  replacement.begin() + static_cast<std::ptrdiff_t>(offset));
    }
    if ((value.present & ~stored) != 0U)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Cannot replace an omitted or skipped FrameRate member");
    return UASSET_OK;
}

/** Patches Timecode scalar and inline bool members into replacement bytes. */
inline uasset_status patch_timecode_members(const Package& source, const LocatedStream& stream,
                                            const uasset_timecode_value& value,
                                            std::vector<std::uint8_t>& replacement,
                                            uint32_t& stored, uasset_error* error) {
    uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        for (const TimecodeField& field : GTimecodeFields) {
            if (tag.name_text != field.name)
                continue;
            if ((seen & field.member) != 0U || array_indexed(tag))
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Duplicate or array-indexed Timecode child");
            seen |= field.member;
            if (field.is_bool) {
                if (!expected_bool_property(tag))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode Bool child type or flags");
                if (tag.skipped_serialize)
                    break;
                stored |= field.member;
                if ((value.present & field.member) == 0U)
                    break;
                if (tag.bool_wire_mask == 0U || tag.bool_wire_offset < tag.tag_offset ||
                    tag.bool_wire_offset - tag.tag_offset >= tag.tag_size)
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Inline bool lies outside its tag header");
                const std::uint64_t start = stream.offset + tag.bool_wire_offset;
                if (start >= replacement.size())
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Inline bool exceeds the export payload");
                std::uint8_t& byte = replacement[static_cast<std::size_t>(start)];
                byte =
                    static_cast<std::uint8_t>((byte & ~tag.bool_wire_mask) |
                                              (value.drop_frame != 0U ? tag.bool_wire_mask : 0U));
            } else {
                if (!expected_scalar_property(tag, field.type_name))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode child type or flags");
                if (tag.skipped_serialize)
                    break;
                stored |= field.member;
                if ((value.present & field.member) == 0U)
                    break;
                std::size_t offset = 0U;
                const uasset_status located = member_offset(stream, tag, offset, error);
                if (located != UASSET_OK)
                    return located;
                std::int32_t selected = value.hours;
                if (field.member == UASSET_TIMECODE_MINUTES)
                    selected = value.minutes;
                else if (field.member == UASSET_TIMECODE_SECONDS)
                    selected = value.seconds;
                else if (field.member == UASSET_TIMECODE_FRAMES)
                    selected = value.frames;
                BinaryWriter writer(source.byte_swapped);
                writer.write_i32(selected);
                std::copy(writer.view().begin(), writer.view().end(),
                          replacement.begin() + static_cast<std::ptrdiff_t>(offset));
            }
            break;
        }
    }
    if ((value.present & ~stored) != 0U)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Cannot replace an omitted or skipped Timecode member");
    return UASSET_OK;
}

/** Returns one stock property's nested stream and validates outer framing. */
inline uasset_status open_property_nested(const Package& source,
                                          const uasset_tagged_stream_range& outer, uint32_t ordinal,
                                          const char* name, LocatedStream& property,
                                          LocatedStream& nested, uasset_error* error) {
    uasset_status status = open_stock_property(source, outer, ordinal, name, property, error);
    if (status != UASSET_OK)
        return status;
    const TaggedPropertyTag& tag = *property.tag;
    const uasset_tagged_stream_range range{outer.offset + tag.value_offset, tag.value_size,
                                           outer.export_index, 0};
    return open_stream(source, range, nested, error);
}

} // namespace libuasset::c_api_detail::frame_time_detail

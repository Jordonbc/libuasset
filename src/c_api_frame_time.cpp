#include "libuasset/libuasset_frame_time.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include "libuasset/libuasset_core_struct.h"

#include "c_api_tagged_internal.h"
#include "tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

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
    {GHoursName, LU_TIMECODE_HOURS, GIntPropertyName, false},
    {GMinutesName, LU_TIMECODE_MINUTES, GIntPropertyName, false},
    {GSecondsName, LU_TIMECODE_SECONDS, GIntPropertyName, false},
    {GFramesName, LU_TIMECODE_FRAMES, GIntPropertyName, false},
    {GDropFrameName, LU_TIMECODE_DROP_FRAME, GBoolPropertyName, true}};

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

lu_status report_framing(lu_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
}

/** True when a modern or legacy tag carries one exact scalar property type. */
bool expected_scalar_property(const TaggedPropertyTag& tag, std::string_view type_name) noexcept {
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
bool expected_bool_property(const TaggedPropertyTag& tag) noexcept {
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
bool expected_nested_stock_struct(const Package& package, const TaggedPropertyTag& tag,
                                  std::string_view structure_name) {
    return !tag.has_binary_or_native_serialize &&
           !unsupported_stock_struct_semantics(tag) &&
           stock_struct_named(package.names, tag, structure_name);
}

/** True when a struct member carries a nonzero array index or explicit modern flag. */
bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

/** Parses one bounded tagged stream without accepting unknown tag flags. */
lu_status open_stream(const Package& package, const lu_tagged_stream_range& range,
                      LocatedStream& out, lu_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return report_framing(error, parsed.error());
    if (!understood_struct_framing(parsed->stream))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Unknown property tag flags in stock nested struct");
    out.parsed = std::move(*parsed);
    out.offset = range.offset;
    out.export_index = range.export_index;
    out.tag = nullptr;
    return LU_OK;
}

/** Parses an outer stream and validates one exact stock tagged struct property. */
lu_status open_stock_property(const Package& package, const lu_tagged_stream_range& outer,
                              uint32_t ordinal, std::string_view structure_name,
                              LocatedStream& out, lu_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed)
        return report_framing(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return fail(error, LU_ERROR_INVALID_ARGUMENT,
                    "Property ordinal outside the stock tagged stream");
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        !stock_struct_named(package.names, tag, structure_name))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock nested tagged struct");
    if (tag.array_index < 0)
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Stock struct property array index is negative");
    out.parsed = std::move(*parsed);
    out.offset = outer.offset;
    out.export_index = outer.export_index;
    out.tag = &out.parsed.stream.properties[ordinal];
    return LU_OK;
}

/** Parses one nested struct field value as its own tagged stream. */
lu_status open_nested_struct_value(const Package& package, const LocatedStream& parent,
                                   const TaggedPropertyTag& field, LocatedStream& out,
                                   lu_error* error) {
    if (!field.has_value_bytes)
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Nested struct field has no value bytes");
    const lu_tagged_stream_range range{parent.offset + field.value_offset, field.value_size,
                                       parent.export_index, 0};
    return open_stream(package, range, out, error);
}

/** Validates and returns the exact four-byte wire span of one scalar member. */
lu_status read_member_wire(const LocatedStream& stream, const TaggedPropertyTag& field,
                           std::span<const std::uint8_t>& wire, lu_error* error) {
    if (!field.has_value_bytes || field.value_size != GMemberWireBytes)
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Stock struct scalar member must have exactly four value bytes");
    const std::uint64_t start = stream.offset + field.value_offset;
    if (start > stream.parsed.payload.size() ||
        field.value_size > stream.parsed.payload.size() - start)
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Stock struct scalar member exceeds the export payload");
    wire = stream.parsed.payload.subspan(static_cast<std::size_t>(start),
                                         static_cast<std::size_t>(field.value_size));
    return LU_OK;
}

/** Reads one scalar member as a signed or unsigned 32-bit wire value. */
template <typename Value>
lu_status read_member_word(const Package& package, const LocatedStream& stream,
                           const TaggedPropertyTag& field, Value& out, lu_error* error) {
    std::span<const std::uint8_t> wire;
    const lu_status located = read_member_wire(stream, field, wire, error);
    if (located != LU_OK)
        return located;
    BinaryReader reader(wire, package.byte_swapped);
    Status status;
    if constexpr (std::is_signed_v<Value>)
        status = reader.read_i32(out);
    else
        status = reader.read_u32(out);
    if (!status)
        return report_framing(error, status.error());
    return LU_OK;
}

bool expected_frame_time_member(const Package& package, const TaggedPropertyTag& tag, bool frame) {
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
lu_status read_frame_time_members(const Package& package, const LocatedStream& stream,
                                  lu_frame_time_value& result, lu_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool frame = tag.name_text == GFrameNumberName;
        if (!frame && tag.name_text != GSubFrameName)
            continue;
        const uint32_t member = frame ? LU_FRAME_TIME_FRAME_NUMBER : LU_FRAME_TIME_SUB_FRAME;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameTime child");
        seen |= member;
        if (!expected_frame_time_member(package, tag, frame))
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        std::span<const std::uint8_t> wire;
        const lu_status located = read_member_wire(stream, tag, wire, error);
        if (located != LU_OK)
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "FrameTime child must have exactly four value bytes");
        if (frame) {
            lu_core_struct_value value{};
            const lu_status status =
                lu_core_struct_decode(LU_CORE_FRAME_NUMBER, static_cast<uint8_t>(package.byte_swapped),
                                      wire.data(), wire.size(), &value, error);
            if (status != LU_OK)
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
    return LU_OK;
}

/** Reads FFrameRate Numerator and Denominator members from one nested stream. */
lu_status read_frame_rate_members(const Package& package, const LocatedStream& stream,
                                  lu_frame_rate_value& result, lu_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.parsed.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool numerator = tag.name_text == GNumeratorName;
        if (!numerator && tag.name_text != GDenominatorName)
            continue;
        const uint32_t member = numerator ? LU_FRAME_RATE_NUMERATOR : LU_FRAME_RATE_DENOMINATOR;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameRate child");
        seen |= member;
        if (!expected_scalar_property(tag, GUInt32PropertyName))
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameRate child type or flags");
        if (tag.skipped_serialize)
            continue;
        uint32_t value = 0;
        const lu_status status = read_member_word(package, stream, tag, value, error);
        if (status != LU_OK)
            return status;
        if (numerator)
            result.numerator = value;
        else
            result.denominator = value;
        result.present |= member;
    }
    return LU_OK;
}

/** Reads FTimecode scalar and bool members from one nested stream. */
lu_status read_timecode_members(const Package& package, const LocatedStream& stream,
                                lu_timecode_value& result, lu_error* error) {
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
                return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Duplicate or array-indexed Timecode child");
            seen |= field.member;
            if (field.is_bool) {
                if (!expected_bool_property(tag))
                    return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode Bool child type or flags");
                if (tag.skipped_serialize)
                    break;
                result.drop_frame = tag.bool_true ? 1U : 0U;
            } else {
                if (!expected_scalar_property(tag, field.type_name))
                    return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Timecode child type or flags");
                if (tag.skipped_serialize)
                    break;
                std::int32_t value = 0;
                const lu_status status = read_member_word(package, stream, tag, value, error);
                if (status != LU_OK)
                    return status;
                if (field.member == LU_TIMECODE_HOURS)
                    result.hours = value;
                else if (field.member == LU_TIMECODE_MINUTES)
                    result.minutes = value;
                else if (field.member == LU_TIMECODE_SECONDS)
                    result.seconds = value;
                else
                    result.frames = value;
            }
            result.present |= field.member;
            break;
        }
    }
    return LU_OK;
}

/** Reads nested FFrameTime/FQualifiedFrameTime Time and Rate members. */
lu_status read_qualified_frame_time_members(const Package& package, const LocatedStream& stream,
                                            lu_qualified_frame_time_value& result,
                                            lu_error* error) {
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
            time_field ? LU_QUALIFIED_FRAME_TIME_TIME : LU_QUALIFIED_FRAME_TIME_RATE;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed QualifiedFrameTime child");
        seen |= member;
        if (!expected_nested_stock_struct(package, tag,
                                          time_field ? GFrameTimeName : GFrameRateName))
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported QualifiedFrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        LocatedStream child;
        const lu_status opened = open_nested_struct_value(package, stream, tag, child, error);
        if (opened != LU_OK)
            return opened;
        if (time_field) {
            lu_frame_time_value decoded{};
            const lu_status status = read_frame_time_members(package, child, decoded, error);
            if (status != LU_OK)
                return status;
            result.time = decoded;
        } else {
            lu_frame_rate_value decoded{};
            const lu_status status = read_frame_rate_members(package, child, decoded, error);
            if (status != LU_OK)
                return status;
            result.rate = decoded;
        }
        result.present |= member;
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_get_frame_time_property(lu_package* package,
                                             const lu_tagged_stream_range* outer, uint32_t ordinal,
                                             lu_frame_time_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");
            LocatedStream property;
            lu_status status = open_stock_property(package->package, *outer, ordinal,
                                                   GFrameTimeName, property, error);
            if (status != LU_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const lu_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != LU_OK)
                return status;
            lu_frame_time_value result{};
            status = read_frame_time_members(package->package, nested, result, error);
            if (status == LU_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged FrameTime read failure");
}

lu_status lu_package_get_frame_rate_property(lu_package* package,
                                             const lu_tagged_stream_range* outer, uint32_t ordinal,
                                             lu_frame_rate_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");
            LocatedStream property;
            lu_status status = open_stock_property(package->package, *outer, ordinal,
                                                   GFrameRateName, property, error);
            if (status != LU_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const lu_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != LU_OK)
                return status;
            lu_frame_rate_value result{};
            status = read_frame_rate_members(package->package, nested, result, error);
            if (status == LU_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged FrameRate read failure");
}

lu_status lu_package_get_qualified_frame_time_property(lu_package* package,
                                                       const lu_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       lu_qualified_frame_time_value* out,
                                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");
            LocatedStream property;
            lu_status status = open_stock_property(package->package, *outer, ordinal,
                                                   GQualifiedFrameTimeName, property, error);
            if (status != LU_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const lu_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != LU_OK)
                return status;
            lu_qualified_frame_time_value result{};
            status = read_qualified_frame_time_members(package->package, nested, result, error);
            if (status == LU_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged QualifiedFrameTime read failure");
}

lu_status lu_package_get_timecode_property(lu_package* package,
                                           const lu_tagged_stream_range* outer, uint32_t ordinal,
                                           lu_timecode_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");
            LocatedStream property;
            lu_status status = open_stock_property(package->package, *outer, ordinal,
                                                   GTimecodeName, property, error);
            if (status != LU_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const lu_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != LU_OK)
                return status;
            lu_timecode_value result{};
            status = read_timecode_members(package->package, nested, result, error);
            if (status == LU_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged Timecode read failure");
}

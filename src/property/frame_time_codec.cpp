// SPDX-License-Identifier: MPL-2.0

#include "property/frame_time_codec.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "property/numeric_scalar_codec.h"
#include "property/tagged_stock_struct.h"
#include "property/tagged_stock_struct_access.h"

namespace libuasset::property_detail {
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
constexpr StockMemberAccess GScalarMemberAccess{
    GSection, "Stock struct scalar member must have exactly four value bytes",
    "Stock struct scalar member exceeds the export payload",
    "Stock struct scalar member exceeds the export payload", GMemberWireBytes};

/** Maps one timecode member name to its presence bit and expected property type. */
struct TimecodeField {
    const char* name;
    std::uint32_t member;
    const char* type_name;
    bool is_bool;
};

constexpr TimecodeField GTimecodeFields[] = {
    {GHoursName, GTimecodeHours, GIntPropertyName, false},
    {GMinutesName, GTimecodeMinutes, GIntPropertyName, false},
    {GSecondsName, GTimecodeSeconds, GIntPropertyName, false},
    {GFramesName, GTimecodeFrames, GIntPropertyName, false},
    {GDropFrameName, GTimecodeDropFrame, GBoolPropertyName, true}};

Error fail(ErrorCategory category, const char* message) {
    return stock_struct_error(GSection, category, message);
}

/** True when a modern or legacy tag carries one exact tagged BoolProperty. */
bool expected_bool_property(const TaggedPropertyTag& tag) noexcept {
    if (tag.has_binary_or_native_serialize || tag.has_overridable_information ||
        tag.has_external_objects) {
        return false;
    }
    if (!tag.modern) {
        return tag.root_type_name == GBoolPropertyName;
    }
    if (tag.type_tree.size() != 1U) {
        return false;
    }
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && scalar.name_text == GBoolPropertyName &&
           scalar.children.empty();
}

/** True when a modern or legacy tag identifies one exact stock tagged struct. */
bool expected_nested_stock_struct(const Package& package, const TaggedPropertyTag& tag,
                                  std::string_view structure_name) {
    return !tag.has_binary_or_native_serialize && !unsupported_stock_struct_semantics(tag) &&
           stock_struct_named(package.names, tag, structure_name);
}

/** True when a struct member carries a nonzero array index or explicit modern flag. */
bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return stock_member_array_indexed(tag);
}

/** Parses one bounded tagged stream without accepting unknown tag flags. */
ValueResult<LocatedStockStream> open_stream(const Package& package, PropertyStreamRange range) {
    return open_stock_stream(package, range, GSection,
                             "Unknown property tag flags in stock nested struct");
}

/** Parses an outer stream and validates one exact stock tagged struct property. */
ValueResult<LocatedStockStream> open_stock_property(const Package& package,
                                                    PropertyStreamRange outer,
                                                    std::uint32_t ordinal,
                                                    std::string_view structure_name) {
    ValueResult<LocatedStockStream> out = open_stock_struct_property(
        package, outer, ordinal, GSection, "Property ordinal outside the stock tagged stream",
        "Selected property is not a supported stock nested tagged struct");
    if (!out) {
        return std::unexpected(out.error());
    }
    if (!stock_struct_named(package.names, *out->tag, structure_name)) {
        return std::unexpected(
            fail(ErrorCategory::unsupported_operation,
                 "Selected property is not a supported stock nested tagged struct"));
    }
    const Status index_status = validate_stock_array_index(*out->tag, GSection);
    if (!index_status) {
        return std::unexpected(index_status.error());
    }
    return out;
}

/** Parses one nested struct field value as its own tagged stream. */
ValueResult<LocatedStockStream> open_nested_struct_value(const Package& package,
                                                         const LocatedStockStream& parent,
                                                         const TaggedPropertyTag& field) {
    return open_nested_stock_stream(package, parent, field, GSection,
                                    "Unknown property tag flags in stock nested struct");
}

/** Decodes one four-byte scalar member of the selected numeric kind. */
ValueResult<NumericValue> read_member_scalar(const Package& package,
                                             const LocatedStockStream& stream,
                                             const TaggedPropertyTag& field, NumericKind kind) {
    return read_stock_scalar_member(package, stream, field, kind, GScalarMemberAccess);
}

/** True when the tag carries the exact FFrameNumber native scalar identity. */
bool expected_frame_number(const Package& package, const TaggedPropertyTag& tag) {
    if (tag.modern) {
        return tag.type_tree.size() == 1 && !unsupported_stock_struct_semantics(tag) &&
               (tag.skipped_serialize || tag.has_binary_or_native_serialize) &&
               stock_struct_identity(tag) == GFrameNumberName;
    }
    if (unsupported_stock_struct_semantics(tag)) {
        return false;
    }
    return stock_struct_named(package.names, tag, GFrameNumberName);
}

bool expected_frame_time_member(const Package& package, const TaggedPropertyTag& tag, bool frame) {
    if (!frame) {
        return stock_scalar_property_named(tag, GFloatPropertyName);
    }
    return expected_frame_number(package, tag);
}

/** Reads FFrameTime FrameNumber and SubFrame members from one nested stream. */
ValueResult<DecodedFrameTime> read_frame_time_members(const Package& package,
                                                      const LocatedStockStream& stream) {
    DecodedFrameTime result{};
    std::uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool frame = tag.name_text == GFrameNumberName;
        if (!frame && tag.name_text != GSubFrameName) {
            continue;
        }
        const std::uint32_t member = frame ? GFrameTimeFrameNumber : GFrameTimeSubFrame;
        if ((seen & member) != 0 || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed FrameTime child"));
        }
        seen |= member;
        if (!expected_frame_time_member(package, tag, frame)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported FrameTime child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        const ValueResult<NumericValue> decoded = read_member_scalar(
            package, stream, tag, frame ? NumericKind::int32 : NumericKind::uint32);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (frame) {
            result.frame_number = decoded->value.i32;
        } else {
            result.sub_frame_bits = decoded->value.u32;
        }
        result.present |= member;
    }
    return result;
}

/** Reads FFrameRate Numerator and Denominator members from one nested stream. */
ValueResult<DecodedFrameRate> read_frame_rate_members(const Package& package,
                                                      const LocatedStockStream& stream) {
    DecodedFrameRate result{};
    std::uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool numerator = tag.name_text == GNumeratorName;
        if (!numerator && tag.name_text != GDenominatorName) {
            continue;
        }
        const std::uint32_t member = numerator ? GFrameRateNumerator : GFrameRateDenominator;
        if ((seen & member) != 0 || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed FrameRate child"));
        }
        seen |= member;
        if (!stock_scalar_property_named(tag, GUInt32PropertyName)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported FrameRate child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        const ValueResult<NumericValue> decoded =
            read_member_scalar(package, stream, tag, NumericKind::uint32);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (numerator) {
            result.numerator = decoded->value.u32;
        } else {
            result.denominator = decoded->value.u32;
        }
        result.present |= member;
    }
    return result;
}

/** Reads FTimecode scalar and bool members from one nested stream. */
ValueResult<DecodedTimecode> read_timecode_members(const Package& package,
                                                   const LocatedStockStream& stream) {
    DecodedTimecode result{};
    std::uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        for (const TimecodeField& field : GTimecodeFields) {
            if (tag.name_text != field.name) {
                continue;
            }
            if ((seen & field.member) != 0 || array_indexed(tag)) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Duplicate or array-indexed Timecode child"));
            }
            seen |= field.member;
            if (field.is_bool) {
                if (!expected_bool_property(tag)) {
                    return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                                "Unsupported Timecode Bool child type or flags"));
                }
                if (tag.skipped_serialize) {
                    break;
                }
                result.drop_frame = tag.bool_true ? 1U : 0U;
            } else {
                if (!stock_scalar_property_named(tag, field.type_name)) {
                    return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                                "Unsupported Timecode child type or flags"));
                }
                if (tag.skipped_serialize) {
                    break;
                }
                const ValueResult<NumericValue> decoded =
                    read_member_scalar(package, stream, tag, NumericKind::int32);
                if (!decoded) {
                    return std::unexpected(decoded.error());
                }
                if (field.member == GTimecodeHours) {
                    result.hours = decoded->value.i32;
                } else if (field.member == GTimecodeMinutes) {
                    result.minutes = decoded->value.i32;
                } else if (field.member == GTimecodeSeconds) {
                    result.seconds = decoded->value.i32;
                } else {
                    result.frames = decoded->value.i32;
                }
            }
            result.present |= field.member;
            break;
        }
    }
    return result;
}

/** Reads nested FFrameTime/FQualifiedFrameTime Time and Rate members. */
ValueResult<DecodedQualifiedFrameTime>
read_qualified_frame_time_members(const Package& package, const LocatedStockStream& stream) {
    DecodedQualifiedFrameTime result{};
    std::uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool time_field = tag.name_text == GTimeFieldName;
        if (!time_field && tag.name_text != GRateFieldName) {
            continue;
        }
        const std::uint32_t member = time_field ? GQualifiedFrameTimeTime : GQualifiedFrameTimeRate;
        if ((seen & member) != 0 || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed QualifiedFrameTime child"));
        }
        seen |= member;
        if (!expected_nested_stock_struct(package, tag,
                                          time_field ? GFrameTimeName : GFrameRateName)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported QualifiedFrameTime child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        const ValueResult<LocatedStockStream> child =
            open_nested_struct_value(package, stream, tag);
        if (!child) {
            return std::unexpected(child.error());
        }
        if (time_field) {
            ValueResult<DecodedFrameTime> decoded = read_frame_time_members(package, *child);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            result.time = *decoded;
        } else {
            ValueResult<DecodedFrameRate> decoded = read_frame_rate_members(package, *child);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            result.rate = *decoded;
        }
        result.present |= member;
    }
    return result;
}

/** Writes one scalar word into a staged replacement span. */
Status write_scalar(const Package& source, std::vector<std::uint8_t>& replacement,
                    const LocatedStockStream& stream, const TaggedPropertyTag& field,
                    NumericKind kind, const NumericValue& value) {
    return write_stock_scalar_member(source, replacement, stream, field, kind, value,
                                     GScalarMemberAccess);
}

/** Patches one FrameTime member stream into replacement bytes. */
Status patch_frame_time_members(const Package& source, const LocatedStockStream& stream,
                                const DecodedFrameTime& value,
                                std::vector<std::uint8_t>& replacement, std::uint32_t& stored) {
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool frame = tag.name_text == GFrameNumberName;
        if (!frame && tag.name_text != GSubFrameName) {
            continue;
        }
        const std::uint32_t member = frame ? GFrameTimeFrameNumber : GFrameTimeSubFrame;
        if ((seen & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed FrameTime child"));
        }
        seen |= member;
        if (!expected_frame_time_member(source, tag, frame)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported FrameTime child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        stored |= member;
        if ((value.present & member) == 0U) {
            continue;
        }
        NumericValue scalar{};
        if (frame) {
            scalar.kind = NumericKind::int32;
            scalar.value.i32 = value.frame_number;
        } else {
            scalar.kind = NumericKind::uint32;
            scalar.value.u32 = value.sub_frame_bits;
        }
        const Status written = write_scalar(source, replacement, stream, tag, scalar.kind, scalar);
        if (!written) {
            return std::unexpected(written.error());
        }
    }
    if ((value.present & ~stored) != 0U) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped FrameTime member"));
    }
    return {};
}

/** Patches one FrameRate member stream into replacement bytes. */
Status patch_frame_rate_members(const Package& source, const LocatedStockStream& stream,
                                const DecodedFrameRate& value,
                                std::vector<std::uint8_t>& replacement, std::uint32_t& stored) {
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool numerator = tag.name_text == GNumeratorName;
        if (!numerator && tag.name_text != GDenominatorName) {
            continue;
        }
        const std::uint32_t member = numerator ? GFrameRateNumerator : GFrameRateDenominator;
        if ((seen & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed FrameRate child"));
        }
        seen |= member;
        if (!stock_scalar_property_named(tag, GUInt32PropertyName)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported FrameRate child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        stored |= member;
        if ((value.present & member) == 0U) {
            continue;
        }
        NumericValue scalar{};
        scalar.kind = NumericKind::uint32;
        scalar.value.u32 = numerator ? value.numerator : value.denominator;
        const Status written = write_scalar(source, replacement, stream, tag, scalar.kind, scalar);
        if (!written) {
            return std::unexpected(written.error());
        }
    }
    if ((value.present & ~stored) != 0U) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped FrameRate member"));
    }
    return {};
}

/** Patches Timecode scalar and inline bool members into replacement bytes. */
Status patch_timecode_members(const Package& source, const LocatedStockStream& stream,
                              const DecodedTimecode& value, std::vector<std::uint8_t>& replacement,
                              std::uint32_t& stored) {
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : stream.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        for (const TimecodeField& field : GTimecodeFields) {
            if (tag.name_text != field.name) {
                continue;
            }
            if ((seen & field.member) != 0U || array_indexed(tag)) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Duplicate or array-indexed Timecode child"));
            }
            seen |= field.member;
            if (field.is_bool) {
                if (!expected_bool_property(tag)) {
                    return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                                "Unsupported Timecode Bool child type or flags"));
                }
                if (tag.skipped_serialize) {
                    break;
                }
                stored |= field.member;
                if ((value.present & field.member) == 0U) {
                    break;
                }
                if (tag.bool_wire_mask == 0U || tag.bool_wire_offset < tag.tag_offset ||
                    tag.bool_wire_offset - tag.tag_offset >= tag.tag_size) {
                    return std::unexpected(fail(ErrorCategory::malformed_property,
                                                "Inline bool lies outside its tag header"));
                }
                const std::uint64_t start = stream.offset + tag.bool_wire_offset;
                if (start >= replacement.size()) {
                    return std::unexpected(fail(ErrorCategory::malformed_property,
                                                "Inline bool exceeds the export payload"));
                }
                std::uint8_t& byte = replacement[static_cast<std::size_t>(start)];
                byte =
                    static_cast<std::uint8_t>((byte & ~tag.bool_wire_mask) |
                                              (value.drop_frame != 0U ? tag.bool_wire_mask : 0U));
            } else {
                if (!stock_scalar_property_named(tag, field.type_name)) {
                    return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                                "Unsupported Timecode child type or flags"));
                }
                if (tag.skipped_serialize) {
                    break;
                }
                stored |= field.member;
                if ((value.present & field.member) == 0U) {
                    break;
                }
                std::int32_t selected = value.hours;
                if (field.member == GTimecodeMinutes) {
                    selected = value.minutes;
                } else if (field.member == GTimecodeSeconds) {
                    selected = value.seconds;
                } else if (field.member == GTimecodeFrames) {
                    selected = value.frames;
                }
                NumericValue scalar{};
                scalar.kind = NumericKind::int32;
                scalar.value.i32 = selected;
                const Status written =
                    write_scalar(source, replacement, stream, tag, scalar.kind, scalar);
                if (!written) {
                    return std::unexpected(written.error());
                }
            }
            break;
        }
    }
    if ((value.present & ~stored) != 0U) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped Timecode member"));
    }
    return {};
}

/** Opens one stock property's nested stream and validates outer framing. */
ValueResult<LocatedStockStream> open_property_nested(const Package& source,
                                                     PropertyStreamRange outer,
                                                     std::uint32_t ordinal, const char* name) {
    ValueResult<LocatedStockStream> property = open_stock_property(source, outer, ordinal, name);
    if (!property) {
        return std::unexpected(property.error());
    }
    const TaggedPropertyTag& tag = *property->tag;
    const PropertyStreamRange range{outer.offset + tag.value_offset, tag.value_size,
                                    outer.export_index, 0};
    return open_stream(source, range);
}

/** Applies a staged same-size replacement to the export payload. */
Status apply_replacement(Package& package, std::uint32_t export_index,
                         const std::vector<std::uint8_t>& replacement,
                         const LocatedStockStream& stream) {
    return apply_stock_replacement(package, export_index, replacement, stream.payload);
}

} // namespace

ValueResult<DecodedFrameTime>
read_frame_time_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GFrameTimeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    return read_frame_time_members(package, *nested);
}

ValueResult<DecodedFrameRate>
read_frame_rate_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GFrameRateName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    return read_frame_rate_members(package, *nested);
}

ValueResult<DecodedQualifiedFrameTime> read_qualified_frame_time_property(const Package& package,
                                                                          PropertyStreamRange outer,
                                                                          std::uint32_t ordinal) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GQualifiedFrameTimeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    return read_qualified_frame_time_members(package, *nested);
}

ValueResult<DecodedTimecode>
read_timecode_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GTimecodeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    return read_timecode_members(package, *nested);
}

Status write_frame_time_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                                 const DecodedFrameTime& value) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GFrameTimeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    std::uint32_t stored = 0U;
    const Status patched = patch_frame_time_members(package, *nested, value, replacement, stored);
    if (!patched) {
        return std::unexpected(patched.error());
    }
    return apply_replacement(package, outer.export_index, replacement, *nested);
}

Status write_frame_rate_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                                 const DecodedFrameRate& value) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GFrameRateName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    std::uint32_t stored = 0U;
    const Status patched = patch_frame_rate_members(package, *nested, value, replacement, stored);
    if (!patched) {
        return std::unexpected(patched.error());
    }
    return apply_replacement(package, outer.export_index, replacement, *nested);
}

Status write_timecode_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                               const DecodedTimecode& value) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GTimecodeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    std::uint32_t stored = 0U;
    const Status patched = patch_timecode_members(package, *nested, value, replacement, stored);
    if (!patched) {
        return std::unexpected(patched.error());
    }
    return apply_replacement(package, outer.export_index, replacement, *nested);
}

Status write_qualified_frame_time_property(Package& package, PropertyStreamRange outer,
                                           std::uint32_t ordinal,
                                           const DecodedQualifiedFrameTime& value) {
    ValueResult<LocatedStockStream> nested =
        open_property_nested(package, outer, ordinal, GQualifiedFrameTimeName);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    std::uint32_t seen = 0U;
    std::uint32_t editable = 0U;
    for (const TaggedPropertyTag& tag : nested->stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool time_field = tag.name_text == GTimeFieldName;
        if (!time_field && tag.name_text != GRateFieldName) {
            continue;
        }
        const std::uint32_t member = time_field ? GQualifiedFrameTimeTime : GQualifiedFrameTimeRate;
        if ((seen & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed QualifiedFrameTime child"));
        }
        seen |= member;
        if (!expected_nested_stock_struct(package, tag,
                                          time_field ? GFrameTimeName : GFrameRateName)) {
            return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                        "Unsupported QualifiedFrameTime child type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        editable |= member;
        if ((value.present & member) == 0U) {
            continue;
        }
        ValueResult<LocatedStockStream> child = open_nested_struct_value(package, *nested, tag);
        if (!child) {
            return std::unexpected(child.error());
        }
        Status patched;
        if (time_field) {
            if (value.time.present == 0U) {
                return std::unexpected(fail(ErrorCategory::invalid_argument,
                                            "Selected FrameTime child has no members"));
            }
            std::uint32_t child_stored = 0U;
            patched =
                patch_frame_time_members(package, *child, value.time, replacement, child_stored);
        } else {
            if (value.rate.present == 0U) {
                return std::unexpected(fail(ErrorCategory::invalid_argument,
                                            "Selected FrameRate child has no members"));
            }
            std::uint32_t child_stored = 0U;
            patched =
                patch_frame_rate_members(package, *child, value.rate, replacement, child_stored);
        }
        if (!patched) {
            return std::unexpected(patched.error());
        }
    }
    if ((value.present & ~editable) != 0U) {
        return std::unexpected(
            fail(ErrorCategory::unsupported_operation,
                 "Cannot replace an omitted or skipped QualifiedFrameTime member"));
    }
    return apply_replacement(package, outer.export_index, replacement, *nested);
}

} // namespace libuasset::property_detail

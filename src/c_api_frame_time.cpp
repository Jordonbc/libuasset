#include "libuasset/libuasset_frame_time.h"

#include "libuasset/libuasset_core_struct.h"

#include "c_api_tagged_internal.h"
#include "tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "tagged-frame-time";

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

lu_status report_framing(lu_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
}

bool expected_type(const Package& package, const TaggedPropertyTag& tag, bool frame) {
    if (tag.modern) {
        if (tag.type_tree.size() != 1 || unsupported_stock_struct_semantics(tag))
            return false;
        if (frame)
            return (tag.skipped_serialize || tag.has_binary_or_native_serialize) &&
                   stock_struct_identity(tag) == "FrameNumber";
        const TypeNameNode& scalar = tag.type_tree.front();
        return !tag.has_binary_or_native_serialize && scalar.name.number == 0 &&
               scalar.name_text == "FloatProperty" && scalar.children.empty();
    }
    if (unsupported_stock_struct_semantics(tag))
        return false;
    if (frame)
        return stock_struct_named(package.names, tag, "FrameNumber");
    return tag.root_type_name == "FloatProperty";
}

/** Interpret only two named properties, never positional/native FrameTime. */
lu_status read_members(const Package& package, const ParsedTaggedExport& nested, size_t offset,
                       lu_frame_time_value& result, lu_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool frame = tag.name_text == "FrameNumber";
        if (!frame && tag.name_text != "SubFrame")
            continue;
        const uint32_t member = frame ? LU_FRAME_TIME_FRAME_NUMBER : LU_FRAME_TIME_SUB_FRAME;
        const bool array_indexed = tag.modern ? tag.has_array_index : tag.array_index != 0;
        if ((seen & member) != 0 || array_indexed)
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed FrameTime child");
        seen |= member;
        if (!expected_type(package, tag, frame))
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported FrameTime child type or flags");
        if (tag.skipped_serialize)
            continue;
        if (!tag.has_value_bytes || tag.value_size != sizeof(uint32_t))
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "FrameTime child must have exactly four value bytes");

        const size_t start = offset + static_cast<size_t>(tag.value_offset);
        const std::span<const uint8_t> wire = nested.payload.subspan(start, tag.value_size);
        if (frame) {
            lu_core_struct_value value{};
            const lu_status status = lu_core_struct_decode(
                LU_CORE_FRAME_NUMBER, static_cast<uint8_t>(package.byte_swapped), wire.data(),
                wire.size(), &value, error);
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

} // namespace

lu_status lu_package_get_frame_time_property(lu_package* package,
                                             const lu_tagged_stream_range* outer, uint32_t ordinal,
                                             lu_frame_time_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");

            const auto parsed = parse_tagged_export(package->package, *outer);
            if (!parsed)
                return report_framing(error, parsed.error());
            const auto& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "FrameTime ordinal is out of range");
            const TaggedPropertyTag& tag = tags[ordinal];
            if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
                tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
                !stock_struct_named(package->package.names, tag, "FrameTime"))
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Selected property is not stock nested tagged FrameTime");
            if (tag.array_index < 0)
                return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                            "FrameTime array index is negative");

            const lu_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            const auto nested = parse_tagged_export(package->package, range);
            if (!nested)
                return report_framing(error, nested.error());
            if (!understood_struct_framing(nested->stream))
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Unknown nested FrameTime property flags");
            lu_frame_time_value result{};
            const lu_status status = read_members(package->package, *nested,
                                                  static_cast<size_t>(range.offset), result, error);
            if (status == LU_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged FrameTime read failure");
}

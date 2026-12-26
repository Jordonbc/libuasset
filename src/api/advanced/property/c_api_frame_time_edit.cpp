#include "api/advanced/property/c_api_frame_time_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::c_api_detail::frame_time_detail;

uasset_status uasset_package_set_frame_time_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal,
                                                     const uasset_frame_time_value* value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            LocatedStream property;
            LocatedStream nested;
            uasset_status status = open_property_nested(package->package, *outer, ordinal,
                                                        GFrameTimeName, property, nested, error);
            if (status != UASSET_OK)
                return status;
            std::vector<std::uint8_t> replacement(nested.parsed.payload.begin(),
                                                  nested.parsed.payload.end());
            uint32_t stored = 0U;
            status = patch_frame_time_members(package, package->package, nested, *value,
                                              replacement, stored, error);
            if (status != UASSET_OK)
                return status;
            return apply_replacement(package, outer->export_index, replacement, nested, error);
        },
        GSection, "Unexpected tagged FrameTime edit failure");
}

uasset_status uasset_package_set_frame_rate_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal,
                                                     const uasset_frame_rate_value* value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            LocatedStream property;
            LocatedStream nested;
            uasset_status status = open_property_nested(package->package, *outer, ordinal,
                                                        GFrameRateName, property, nested, error);
            if (status != UASSET_OK)
                return status;
            std::vector<std::uint8_t> replacement(nested.parsed.payload.begin(),
                                                  nested.parsed.payload.end());
            uint32_t stored = 0U;
            status = patch_frame_rate_members(package->package, nested, *value, replacement, stored,
                                              error);
            if (status != UASSET_OK)
                return status;
            return apply_replacement(package, outer->export_index, replacement, nested, error);
        },
        GSection, "Unexpected tagged FrameRate edit failure");
}

uasset_status uasset_package_set_timecode_property(uasset_package* package,
                                                   const uasset_tagged_stream_range* outer,
                                                   uint32_t ordinal,
                                                   const uasset_timecode_value* value,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            constexpr uint32_t GTimecodeMembers = UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES |
                                                  UASSET_TIMECODE_SECONDS | UASSET_TIMECODE_FRAMES |
                                                  UASSET_TIMECODE_DROP_FRAME;
            if (!package || !outer || !value || value->present == 0U || value->drop_frame > 1U ||
                (value->present & ~GTimecodeMembers) != 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            LocatedStream property;
            LocatedStream nested;
            uasset_status status = open_property_nested(package->package, *outer, ordinal,
                                                        GTimecodeName, property, nested, error);
            if (status != UASSET_OK)
                return status;
            std::vector<std::uint8_t> replacement(nested.parsed.payload.begin(),
                                                  nested.parsed.payload.end());
            uint32_t stored = 0U;
            status = patch_timecode_members(package->package, nested, *value, replacement, stored,
                                            error);
            if (status != UASSET_OK)
                return status;
            return apply_replacement(package, outer->export_index, replacement, nested, error);
        },
        GSection, "Unexpected tagged Timecode edit failure");
}

uasset_status uasset_package_set_qualified_frame_time_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    const uasset_qualified_frame_time_value* value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            if ((value->present &
                 ~(UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE)) != 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Unknown QualifiedFrameTime member mask");
            LocatedStream property;
            LocatedStream nested;
            uasset_status status =
                open_property_nested(package->package, *outer, ordinal, GQualifiedFrameTimeName,
                                     property, nested, error);
            if (status != UASSET_OK)
                return status;
            std::vector<std::uint8_t> replacement(nested.parsed.payload.begin(),
                                                  nested.parsed.payload.end());
            uint32_t seen = 0U;
            uint32_t editable = 0U;
            for (const TaggedPropertyTag& tag : nested.parsed.stream.properties) {
                if (tag.terminator)
                    break;
                if (tag.name.number != 0)
                    continue;
                const bool time_field = tag.name_text == GTimeFieldName;
                if (!time_field && tag.name_text != GRateFieldName)
                    continue;
                const uint32_t member = time_field ? UASSET_QUALIFIED_FRAME_TIME_TIME
                                                   : UASSET_QUALIFIED_FRAME_TIME_RATE;
                if ((seen & member) != 0U || array_indexed(tag))
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate or array-indexed QualifiedFrameTime child");
                seen |= member;
                if (!expected_nested_stock_struct(package->package, tag,
                                                  time_field ? GFrameTimeName : GFrameRateName))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported QualifiedFrameTime child type or flags");
                if (tag.skipped_serialize)
                    continue;
                editable |= member;
                if ((value->present & member) == 0U)
                    continue;
                LocatedStream child;
                status = open_nested_struct_value(package->package, nested, tag, child, error);
                if (status != UASSET_OK)
                    return status;
                if (time_field) {
                    if (value->time.present == 0U)
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Selected FrameTime child has no members");
                    uint32_t child_stored = 0U;
                    status = patch_frame_time_members(package, package->package, child, value->time,
                                                      replacement, child_stored, error);
                } else {
                    if (value->rate.present == 0U)
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Selected FrameRate child has no members");
                    uint32_t child_stored = 0U;
                    status = patch_frame_rate_members(package->package, child, value->rate,
                                                      replacement, child_stored, error);
                }
                if (status != UASSET_OK)
                    return status;
            }
            if ((value->present & ~editable) != 0U)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot replace an omitted or skipped QualifiedFrameTime member");
            return apply_replacement(package, outer->export_index, replacement, nested, error);
        },
        GSection, "Unexpected tagged QualifiedFrameTime edit failure");
}

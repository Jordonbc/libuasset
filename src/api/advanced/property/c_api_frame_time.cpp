#include "api/advanced/property/c_api_frame_time_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::c_api_detail::frame_time_detail;

uasset_status uasset_package_get_frame_time_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal, uasset_frame_time_value* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            uasset_status status = open_stock_property(package->package, *outer, ordinal,
                                                       GFrameTimeName, property, error);
            if (status != UASSET_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const uasset_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                                   outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != UASSET_OK)
                return status;
            uasset_frame_time_value result{};
            status = read_frame_time_members(package->package, nested, result, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged FrameTime read failure");
}

uasset_status uasset_package_get_frame_rate_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal, uasset_frame_rate_value* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            uasset_status status = open_stock_property(package->package, *outer, ordinal,
                                                       GFrameRateName, property, error);
            if (status != UASSET_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const uasset_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                                   outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != UASSET_OK)
                return status;
            uasset_frame_rate_value result{};
            status = read_frame_rate_members(package->package, nested, result, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged FrameRate read failure");
}

uasset_status uasset_package_get_qualified_frame_time_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    uasset_qualified_frame_time_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            uasset_status status = open_stock_property(package->package, *outer, ordinal,
                                                       GQualifiedFrameTimeName, property, error);
            if (status != UASSET_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const uasset_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                                   outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != UASSET_OK)
                return status;
            uasset_qualified_frame_time_value result{};
            status = read_qualified_frame_time_members(package->package, nested, result, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged QualifiedFrameTime read failure");
}

uasset_status uasset_package_get_timecode_property(uasset_package* package,
                                                   const uasset_tagged_stream_range* outer,
                                                   uint32_t ordinal, uasset_timecode_value* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            uasset_status status = open_stock_property(package->package, *outer, ordinal,
                                                       GTimecodeName, property, error);
            if (status != UASSET_OK)
                return status;
            const TaggedPropertyTag& tag = *property.tag;
            const uasset_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                                   outer->export_index, 0};
            LocatedStream nested;
            status = open_stream(package->package, range, nested, error);
            if (status != UASSET_OK)
                return status;
            uasset_timecode_value result{};
            status = read_timecode_members(package->package, nested, result, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged Timecode read failure");
}

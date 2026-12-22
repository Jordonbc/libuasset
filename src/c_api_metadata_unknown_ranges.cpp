#include "libuasset/libuasset.h"

#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

#include "package.h"
#include "c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

extern "C" {

uint32_t lu_package_unknown_range_count(const lu_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const std::vector<libuasset::UnknownByteRange> ranges =
        libuasset::collect_unknown_ranges(package->package);
    return static_cast<uint32_t>(ranges.size());
} catch (...) {
    return 0U;
}

lu_status lu_package_get_unknown_range(const lu_package* package, uint32_t index,
                                       lu_unknown_range_info* out_info, lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    const std::vector<libuasset::UnknownByteRange> ranges =
        libuasset::collect_unknown_ranges(package->package);
    if (index >= ranges.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Unknown range index is out of range");
    }
    const libuasset::UnknownByteRange& range = ranges[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_unknown_range_info));
    switch (range.region) {
    case libuasset::UnknownRangeRegion::header_gap:
        out_info->region = LU_UNKNOWN_RANGE_HEADER;
        break;
    case libuasset::UnknownRangeRegion::data_gap:
        out_info->region = LU_UNKNOWN_RANGE_DATA;
        break;
    case libuasset::UnknownRangeRegion::trailer_gap:
        out_info->region = LU_UNKNOWN_RANGE_TRAILER;
        break;
    }
    out_info->offset = range.offset;
    out_info->size = range.size;
    return LU_OK;
} catch (const std::bad_alloc&) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Failed to allocate unknown range result", "unknown-ranges");
} catch (...) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Unexpected failure reading unknown ranges", "unknown-ranges");
}

} // extern "C"

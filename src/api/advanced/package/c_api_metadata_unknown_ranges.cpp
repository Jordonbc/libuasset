// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

extern "C" {

uint32_t uasset_package_unknown_range_count(const uasset_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const std::vector<libuasset::UnknownByteRange> ranges =
        libuasset::collect_unknown_ranges(package->package);
    return static_cast<uint32_t>(ranges.size());
} catch (...) {
    return 0U;
}

uasset_status uasset_package_get_unknown_range(const uasset_package* package, uint32_t index,
                                               uasset_unknown_range_info* out_info,
                                               uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    const std::vector<libuasset::UnknownByteRange> ranges =
        libuasset::collect_unknown_ranges(package->package);
    if (index >= ranges.size()) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Unknown range index is out of range");
    }
    const libuasset::UnknownByteRange& range = ranges[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_unknown_range_info));
    switch (range.region) {
    case libuasset::UnknownRangeRegion::header_gap:
        out_info->region = UASSET_UNKNOWN_RANGE_HEADER;
        break;
    case libuasset::UnknownRangeRegion::data_gap:
        out_info->region = UASSET_UNKNOWN_RANGE_DATA;
        break;
    case libuasset::UnknownRangeRegion::trailer_gap:
        out_info->region = UASSET_UNKNOWN_RANGE_TRAILER;
        break;
    }
    out_info->offset = range.offset;
    out_info->size = range.size;
    return UASSET_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Failed to allocate unknown range result", "unknown-ranges");
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Unexpected failure reading unknown ranges", "unknown-ranges");
}

} // extern "C"

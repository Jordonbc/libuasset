#include "libuasset/libuasset_strip_data_flags.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"

namespace {

using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "strip-data-flags";
constexpr std::size_t GStripDataFlagsSize = 2U;

} // namespace

lu_status lu_strip_data_flags_decode(const uint8_t* data, size_t size, lu_strip_data_flags* out,
                                     size_t* out_consumed, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (data == nullptr || out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Input bytes and output are required",
                            GSection);
    }
    if (size < GStripDataFlagsSize) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "FStripDataFlags prefix is truncated", GSection);
    }
    lu_strip_data_flags result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.global_strip_flags = data[0];
    result.class_strip_flags = data[1];
    *out = result;
    if (out_consumed != nullptr) {
        *out_consumed = GStripDataFlagsSize;
    }
    return LU_OK;
}

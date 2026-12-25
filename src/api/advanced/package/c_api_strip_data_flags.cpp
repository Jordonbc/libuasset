#include <libuasset/advanced/package/strip_data_flags.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "strip-data-flags";
constexpr std::size_t GStripDataFlagsSize = 2U;
constexpr std::uint8_t GKnownGlobalFlags =
    static_cast<std::uint8_t>(LU_STRIP_GLOBAL_FLAG_EDITOR_ONLY | LU_STRIP_GLOBAL_FLAG_AUDIO_VISUAL |
                              LU_STRIP_GLOBAL_FLAG_NEEDED_FOR_COOKING);

} // namespace

lu_status lu_strip_data_flags_decode(const uint8_t* data, size_t size, lu_strip_data_flags* out,
                                     size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (data == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input bytes and output are required", GSection);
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
            result.editor_only_strip_flag =
                (data[0] & LU_STRIP_GLOBAL_FLAG_EDITOR_ONLY) != 0U ? 1U : 0U;
            result.audio_visual_strip_flag =
                (data[0] & LU_STRIP_GLOBAL_FLAG_AUDIO_VISUAL) != 0U ? 1U : 0U;
            result.needed_for_cooking_strip_flag =
                (data[0] & LU_STRIP_GLOBAL_FLAG_NEEDED_FOR_COOKING) != 0U ? 1U : 0U;
            result.unknown_global_bits = static_cast<std::uint8_t>(data[0] & ~GKnownGlobalFlags);
            result.has_unknown_global_bits = result.unknown_global_bits != 0U ? 1U : 0U;
            *out = result;
            if (out_consumed != nullptr) {
                *out_consumed = GStripDataFlagsSize;
            }
            return LU_OK;
        },
        GSection);
}

lu_status lu_strip_data_flags_encode(uint8_t global_strip_flags, uint8_t class_strip_flags,
                                     uint8_t* out, size_t size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out == nullptr || size != GStripDataFlagsSize) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Output buffer must be exactly two bytes", GSection);
            }
            out[0] = global_strip_flags;
            out[1] = class_strip_flags;
            return LU_OK;
        },
        GSection);
}

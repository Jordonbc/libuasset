// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include "api/common/c_api_internal.h"
#include "format/wire_bits.h"

/**
 * Thin C ABI wrappers around the shared wire-bit conversions in format/.
 */
namespace libuasset::c_api_detail {

/**
 * Widens one binary32 bit pattern to its exact binary64 bit pattern without
 * host floating-point arithmetic, so subnormals stay exact under
 * flush-to-zero arithmetic modes.
 *
 * @param input Caller-supplied binary32 bits in the low 32 bits.
 * @param out Receives the binary64 bit pattern on success.
 * @param error Optional diagnostics output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for nonzero high bits, or
 * UASSET_ERROR_UNSUPPORTED_OPERATION for NaN payloads.
 */
inline uasset_status widen_binary64(std::uint64_t input, std::uint64_t& out,
                                    uasset_error* error) noexcept {
    switch (widen_binary64_bits(input, out)) {
    case Binary64WidenOutcome::high_bits:
        return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 "Binary32 component has nonzero high bits", "lwc-promotion");
    case Binary64WidenOutcome::nan:
        return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                 "NaN promotion is unsupported; retain the source raw bits",
                                 "lwc-promotion");
    case Binary64WidenOutcome::ok:
        break;
    }
    return UASSET_OK;
}

/** Widens a bounded run of binary32 component words, staging in the output. */
inline uasset_status widen_binary64_lanes(const std::uint64_t* src, std::uint64_t* dst,
                                          std::size_t lanes, uasset_error* error) noexcept {
    for (std::size_t index = 0U; index < lanes; ++index) {
        const uasset_status status = widen_binary64(src[index], dst[index], error);
        if (status != UASSET_OK) {
            return status;
        }
    }
    return UASSET_OK;
}

} // namespace libuasset::c_api_detail

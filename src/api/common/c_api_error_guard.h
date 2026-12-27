// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <new>
#include <stdexcept>

#include "api/common/c_api_internal.h"

namespace libuasset::c_api_detail {

/**
 * Contains C++ exceptions at one public C ABI entry point.
 *
 * Clears error before invoking operation and converts allocation, bounds and
 * unexpected exceptions into allocation-free structured failures with
 * no_output set. Successful operations leave error cleared.
 *
 * @param error Optional structured error output.
 * @param section Logical API section name.
 * @param unexpected Diagnostic text for unexpected exceptions.
 * @param operation Operation returning a public status.
 * @return Operation status or a structured internal error status.
 */
template <typename Operation>
uasset_status guard_c_api_operation(uasset_error* error, const char* section,
                                    const char* unexpected, Operation operation) noexcept {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    try {
        return operation();
    } catch (const std::bad_alloc&) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", section);
    } catch (const std::length_error&) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                 "Operation exceeded supported bounds", section);
    } catch (...) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, unexpected, section);
    }
}

} // namespace libuasset::c_api_detail

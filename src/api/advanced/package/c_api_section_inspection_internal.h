// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <libuasset/advanced/package/section_inspection.h>

#include "api/common/c_api_internal.h"
#include "package/package_section_inspection.h"

/** Opaque immutable selective package inspection snapshot handle. */
struct uasset_package_inspection {
    /** Decoded summary and selected table snapshot. */
    libuasset::SectionInspectionSnapshot snapshot;
};

namespace libuasset::inspection_api {

/** Error section for selective inspection API argument and lookup failures. */
inline constexpr const char* kInspectionSection = "section-inspection";
/** Stack capacity for allocation-free inspection diagnostics. */
inline constexpr std::size_t kInspectionMessageCapacity = 160U;

/**
 * Returns true when a section bit was loaded into the snapshot.
 *
 * @param snapshot Decoded inspection snapshot.
 * @param section Section bit to test.
 * @return True when the effective loaded mask includes the section.
 */
inline bool loaded(const SectionInspectionSnapshot& snapshot,
                   uasset_inspection_section_flags section) noexcept {
    return (snapshot.loaded_sections & static_cast<std::uint32_t>(section)) != 0U;
}

/**
 * Reports invalid or unloaded access to one optional table.
 *
 * @param error Optional structured error output.
 * @param table_name Human-readable table or section name.
 * @return UASSET_ERROR_INVALID_ARGUMENT status.
 */
inline uasset_status table_unavailable_error(uasset_error* error, const char* table_name) {
    char message[kInspectionMessageCapacity] = {};
    if (table_name != nullptr) {
        c_api_detail::copy_c_string(message, sizeof(message), table_name);
    }
    const std::string_view copied(message);
    constexpr const char* kSuffix = " was not loaded by this inspection";
    c_api_detail::copy_c_string(message + copied.size(), sizeof(message) - copied.size(), kSuffix);
    return c_api_detail::set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, message,
                                           kInspectionSection);
}

/**
 * Clears error, checks the handle, and requires one loaded optional section.
 *
 * @param inspection Inspection handle to validate.
 * @param section Required loaded section bit.
 * @param table_name Human-readable section name for diagnostics.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
inline uasset_status section_ready(const uasset_package_inspection* inspection,
                                   uasset_inspection_section_flags section, const char* table_name,
                                   uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (inspection == nullptr) {
        return c_api_detail::set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                               "Inspection must be non-NULL", kInspectionSection);
    }
    if (!loaded(inspection->snapshot, section)) {
        return table_unavailable_error(error, table_name);
    }
    return UASSET_OK;
}

/**
 * Reports one invalid argument or index without changing outputs.
 *
 * @param error Optional structured error output.
 * @param message Diagnostic message.
 * @return UASSET_ERROR_INVALID_ARGUMENT status.
 */
inline uasset_status invalid_get_argument(uasset_error* error, const char* message) {
    return c_api_detail::set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, message,
                                           kInspectionSection);
}

/**
 * Runs one inspection operation with exception containment.
 *
 * The operation is expected to have cleared error through section_ready or an
 * explicit entry clear. Allocation and unexpected exceptions are converted to
 * structured internal errors without throwing across the C ABI.
 *
 * @param error Optional structured error output.
 * @param operation Operation returning a public status.
 * @param unexpected Diagnostic message for unexpected exceptions.
 * @param allocation_message Diagnostic message for allocation failure.
 * @param map_length_error True to map length_error separately, false to route it
 *        through the unexpected failure message.
 * @return UASSET_OK or a structured failure status.
 */
template <typename Operation>
uasset_status guarded_inspection_operation(uasset_error* error, Operation operation,
                                           const char* unexpected,
                                           const char* allocation_message = "Allocation failed",
                                           bool map_length_error = true) noexcept {
    try {
        return operation();
    } catch (const std::bad_alloc&) {
        return c_api_detail::set_bounded_error(error, UASSET_ERROR_INTERNAL, allocation_message,
                                               kInspectionSection);
    } catch (const std::length_error&) {
        if (!map_length_error) {
            return c_api_detail::set_bounded_error(error, UASSET_ERROR_INTERNAL, unexpected,
                                                   kInspectionSection);
        }
        return c_api_detail::set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                               "Operation exceeded supported bounds",
                                               kInspectionSection);
    } catch (...) {
        return c_api_detail::set_bounded_error(error, UASSET_ERROR_INTERNAL, unexpected,
                                               kInspectionSection);
    }
}

/**
 * Allocates output strings with bad_alloc containment.
 *
 * @param outputs String values paired with caller output handles.
 * @param error Optional structured error output.
 * @param allocation_message Diagnostic message for allocation failure.
 * @return UASSET_OK, invalid_argument, or internal_error status.
 */
inline uasset_status
inspection_strings(std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
                   uasset_error* error, const char* allocation_message) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status { return c_api_detail::make_uasset_strings(outputs, error); },
        "Unexpected inspection string copy failure", allocation_message, false);
}

} // namespace libuasset::inspection_api

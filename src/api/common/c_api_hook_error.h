// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/** Copies a fixed-size public error buffer without reading past its bound. */
inline std::string bounded_error_text(const char* data, std::size_t capacity) {
    if (data == nullptr || capacity == 0U) {
        return {};
    }
    std::size_t length = 0U;
    while (length < capacity && data[length] != '\0') {
        ++length;
    }
    return std::string(data, length);
}

/**
 * Maps raw public status storage bits to the internal error taxonomy.
 *
 * Reads already-extracted integer bits so out-of-range C ABI enum values do not
 * undergo an enum load before validation.
 *
 * @param status_bits Raw storage representation of a public status value.
 * @return Corresponding internal error category; unknown values map to internal_error.
 */
inline ErrorCategory
hook_error_category_bits(std::underlying_type_t<uasset_status> status_bits) noexcept {
    using StatusBits = std::underlying_type_t<uasset_status>;
    switch (status_bits) {
    case static_cast<StatusBits>(UASSET_OK):
        return ErrorCategory::none;
    case static_cast<StatusBits>(UASSET_ERROR_INVALID_ARGUMENT):
        return ErrorCategory::invalid_argument;
    case static_cast<StatusBits>(UASSET_ERROR_IO):
        return ErrorCategory::io_error;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_VERSION):
        return ErrorCategory::unsupported_version;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_COOKED):
        return ErrorCategory::unsupported_cooked;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_SEGMENT):
        return ErrorCategory::unsupported_segment;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_UNVERSIONED):
        return ErrorCategory::unsupported_unversioned;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_CONTAINER):
        return ErrorCategory::unsupported_container;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT):
        return ErrorCategory::unsupported_text_format;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_COMPRESSION):
        return ErrorCategory::unsupported_compression;
    case static_cast<StatusBits>(UASSET_ERROR_MALFORMED_STRUCTURE):
        return ErrorCategory::malformed_structure;
    case static_cast<StatusBits>(UASSET_ERROR_MALFORMED_PROPERTY):
        return ErrorCategory::malformed_property;
    case static_cast<StatusBits>(UASSET_ERROR_SCHEMA_UNRESOLVED):
        return ErrorCategory::schema_unresolved;
    case static_cast<StatusBits>(UASSET_ERROR_HASH_MISMATCH):
        return ErrorCategory::hash_mismatch;
    case static_cast<StatusBits>(UASSET_ERROR_PRESERVATION):
        return ErrorCategory::preservation;
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_OPERATION):
        return ErrorCategory::unsupported_operation;
    case static_cast<StatusBits>(UASSET_ERROR_INTERNAL):
        return ErrorCategory::internal_error;
    }
    return ErrorCategory::internal_error;
}

/** Maps a public callback status code to the internal error taxonomy. */
inline ErrorCategory hook_error_category(uasset_status status) noexcept {
    return hook_error_category_bits(enum_storage_bits(status));
}

/** Converts a public callback status/error into an internal Error. */
inline Error hook_error_from_status(uasset_status status, const uasset_error& public_error,
                                    const char* default_section, std::uint64_t default_offset) {
    Error result;
    result.category = hook_error_category_bits(enum_storage_bits(status));
    const std::string message =
        bounded_error_text(public_error.message, sizeof(public_error.message));
    result.message = message.empty() ? std::string("External callback failed") : message;
    const std::string section =
        bounded_error_text(public_error.section, sizeof(public_error.section));
    result.section =
        section.empty() ? std::string(default_section == nullptr ? "" : default_section) : section;
    result.path = bounded_error_text(public_error.path, sizeof(public_error.path));
    result.limit = bounded_error_text(public_error.limit, sizeof(public_error.limit));
    result.has_offset = public_error.has_offset != 0U || default_offset != 0U;
    result.offset = public_error.has_offset != 0U ? public_error.offset : default_offset;
    result.no_output = true;
    return result;
}

} // namespace libuasset::c_api_detail

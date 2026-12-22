#pragma once

#include <cstdint>
#include <cstddef>
#include <string>

#include "error.h"
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/** Copies a fixed-size public error buffer without reading past its bound. */
inline std::string bounded_error_text(const char* data, std::size_t capacity) {
    std::size_t length = 0U;
    while (length < capacity && data[length] != '\0') {
        ++length;
    }
    return std::string(data, length);
}

/** Converts a public callback status/error into an internal Error. */
inline Error hook_error_from_status(lu_status status, const lu_error& public_error,
                                    const char* default_section, std::uint64_t default_offset) {
    ErrorCategory category = ErrorCategory::internal_error;
    switch (status) {
    case LU_ERROR_INVALID_ARGUMENT:
        category = ErrorCategory::invalid_argument;
        break;
    case LU_ERROR_IO:
        category = ErrorCategory::io_error;
        break;
    case LU_ERROR_UNSUPPORTED_VERSION:
        category = ErrorCategory::unsupported_version;
        break;
    case LU_ERROR_MALFORMED_STRUCTURE:
        category = ErrorCategory::malformed_structure;
        break;
    case LU_ERROR_MALFORMED_PROPERTY:
        category = ErrorCategory::malformed_property;
        break;
    case LU_ERROR_SCHEMA_UNRESOLVED:
        category = ErrorCategory::schema_unresolved;
        break;
    case LU_ERROR_UNSUPPORTED_OPERATION:
        category = ErrorCategory::unsupported_operation;
        break;
    case LU_ERROR_PRESERVATION:
        category = ErrorCategory::preservation;
        break;
    default:
        category = ErrorCategory::internal_error;
        break;
    }
    Error result;
    result.category = category;
    const std::string message =
        bounded_error_text(public_error.message, sizeof(public_error.message));
    result.message = message.empty() ? std::string("External callback failed") : message;
    const std::string section =
        bounded_error_text(public_error.section, sizeof(public_error.section));
    result.section = section.empty() ? std::string(default_section) : section;
    result.has_offset = public_error.has_offset != 0U;
    result.offset = result.has_offset ? public_error.offset : default_offset;
    return result;
}

} // namespace libuasset::c_api_detail

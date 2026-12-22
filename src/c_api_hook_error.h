#pragma once

#include <cstdint>
#include <cstddef>
#include <string>

#include "error.h"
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

/** Maps a public callback status code to the internal error taxonomy. */
inline ErrorCategory hook_error_category(lu_status status) noexcept {
    switch (status) {
    case LU_OK:
        return ErrorCategory::none;
    case LU_ERROR_INVALID_ARGUMENT:
        return ErrorCategory::invalid_argument;
    case LU_ERROR_IO:
        return ErrorCategory::io_error;
    case LU_ERROR_UNSUPPORTED_VERSION:
        return ErrorCategory::unsupported_version;
    case LU_ERROR_UNSUPPORTED_COOKED:
        return ErrorCategory::unsupported_cooked;
    case LU_ERROR_UNSUPPORTED_SEGMENT:
        return ErrorCategory::unsupported_segment;
    case LU_ERROR_UNSUPPORTED_UNVERSIONED:
        return ErrorCategory::unsupported_unversioned;
    case LU_ERROR_UNSUPPORTED_CONTAINER:
        return ErrorCategory::unsupported_container;
    case LU_ERROR_UNSUPPORTED_TEXT_FORMAT:
        return ErrorCategory::unsupported_text_format;
    case LU_ERROR_UNSUPPORTED_COMPRESSION:
        return ErrorCategory::unsupported_compression;
    case LU_ERROR_MALFORMED_STRUCTURE:
        return ErrorCategory::malformed_structure;
    case LU_ERROR_MALFORMED_PROPERTY:
        return ErrorCategory::malformed_property;
    case LU_ERROR_SCHEMA_UNRESOLVED:
        return ErrorCategory::schema_unresolved;
    case LU_ERROR_HASH_MISMATCH:
        return ErrorCategory::hash_mismatch;
    case LU_ERROR_PRESERVATION:
        return ErrorCategory::preservation;
    case LU_ERROR_UNSUPPORTED_OPERATION:
        return ErrorCategory::unsupported_operation;
    case LU_ERROR_INTERNAL:
        return ErrorCategory::internal_error;
    }
    return ErrorCategory::internal_error;
}

/** Converts a public callback status/error into an internal Error. */
inline Error hook_error_from_status(lu_status status, const lu_error& public_error,
                                    const char* default_section, std::uint64_t default_offset) {
    Error result;
    result.category = hook_error_category(status);
    const std::string message =
        bounded_error_text(public_error.message, sizeof(public_error.message));
    result.message = message.empty() ? std::string("External callback failed") : message;
    const std::string section =
        bounded_error_text(public_error.section, sizeof(public_error.section));
    result.section = section.empty() ? std::string(default_section == nullptr ? "" : default_section)
                                     : section;
    result.path = bounded_error_text(public_error.path, sizeof(public_error.path));
    result.limit = bounded_error_text(public_error.limit, sizeof(public_error.limit));
    result.has_offset = public_error.has_offset != 0U || default_offset != 0U;
    result.offset = public_error.has_offset != 0U ? public_error.offset : default_offset;
    result.no_output = true;
    return result;
}

} // namespace libuasset::c_api_detail

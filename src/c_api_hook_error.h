#pragma once

#include <cstdint>
#include <string>

#include "error.h"
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/** Converts a public callback status/error into an internal Error. */
inline Error hook_error_from_status(lu_status status, const lu_error& public_error,
                                    const char* default_section, std::uint64_t default_offset) {
    ErrorCategory category = ErrorCategory::internal_error;
    switch (status) {
    case LU_ERROR_INVALID_ARGUMENT:
        category = ErrorCategory::invalid_argument;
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
    result.message = public_error.message[0] != '\0'
                         ? std::string(public_error.message)
                         : std::string("External callback failed");
    result.section = public_error.section[0] != '\0' ? std::string(public_error.section)
                                                      : std::string(default_section);
    result.has_offset = public_error.has_offset != 0U;
    result.offset = result.has_offset ? public_error.offset : default_offset;
    return result;
}

} // namespace libuasset::c_api_detail

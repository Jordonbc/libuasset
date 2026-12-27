// SPDX-License-Identifier: MPL-2.0

#include "core/error.h"
namespace libuasset {

std::string_view error_category_name(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::none:
        return "ok";
    case ErrorCategory::invalid_argument:
        return "invalid-argument";
    case ErrorCategory::io_error:
        return "io-error";
    case ErrorCategory::unsupported_version:
        return "unsupported-version";
    case ErrorCategory::unsupported_cooked:
        return "unsupported-cooked";
    case ErrorCategory::unsupported_segment:
        return "unsupported-segment";
    case ErrorCategory::unsupported_unversioned:
        return "unsupported-unversioned";
    case ErrorCategory::unsupported_container:
        return "unsupported-container";
    case ErrorCategory::unsupported_text_format:
        return "unsupported-text-format";
    case ErrorCategory::unsupported_compression:
        return "unsupported-compression";
    case ErrorCategory::malformed_structure:
        return "malformed-structure";
    case ErrorCategory::malformed_property:
        return "malformed-property";
    case ErrorCategory::schema_unresolved:
        return "schema-unresolved";
    case ErrorCategory::hash_mismatch:
        return "hash-mismatch";
    case ErrorCategory::preservation:
        return "preservation-error";
    case ErrorCategory::unsupported_operation:
        return "unsupported-operation";
    case ErrorCategory::internal_error:
        return "internal-error";
    }
    return "internal-error";
}

} // namespace libuasset

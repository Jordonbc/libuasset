#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace libuasset {

// Error taxonomy follows Specifications/27-Validation.md section 5 and
// Specifications/22-Unsupported-And-Cooked-Inputs.md section 5.
enum class ErrorCategory {
    none = 0,
    invalid_argument,
    io_error,
    unsupported_version,
    unsupported_cooked,
    unsupported_segment,
    unsupported_unversioned,
    unsupported_container,
    unsupported_text_format,
    unsupported_compression,
    malformed_structure,
    malformed_property,
    schema_unresolved,
    hash_mismatch,
    preservation,
    unsupported_operation,
    internal_error,
};

std::string_view error_category_name(ErrorCategory category) noexcept;

struct Error {
    ErrorCategory category = ErrorCategory::internal_error;
    std::string message;
    std::string section;
    std::uint64_t offset = 0;
    bool has_offset = false;

    bool empty() const noexcept { return category == ErrorCategory::none && message.empty(); }
};

using Status = std::expected<void, Error>;
using Result = Status;

template <typename T> using ValueResult = std::expected<T, Error>;

inline Error make_error(ErrorCategory category, std::string message) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    return error;
}

inline Error make_error(ErrorCategory category, std::string message, std::string section) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    error.section = std::move(section);
    return error;
}

inline Error make_error(ErrorCategory category, std::string message, std::string section,
                        std::uint64_t offset) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    error.section = std::move(section);
    error.offset = offset;
    error.has_offset = true;
    return error;
}

template <typename T>
inline std::unexpected<Error> propagate_error(const Error& error) {
    return std::unexpected<Error>(error);
}

enum class Severity {
    info,
    warning,
    error,
};

struct Diagnostic {
    Severity severity = Severity::info;
    ErrorCategory category = ErrorCategory::none;
    std::string message;
    std::string section;
    std::uint64_t offset = 0;
    bool has_offset = false;
};

class Diagnostics {
public:
    void add(Severity severity, ErrorCategory category, std::string message,
             std::string section = {}, bool has_offset = false, std::uint64_t offset = 0) {
        Diagnostic diagnostic;
        diagnostic.severity = severity;
        diagnostic.category = category;
        diagnostic.message = std::move(message);
        diagnostic.section = std::move(section);
        diagnostic.offset = offset;
        diagnostic.has_offset = has_offset;
        items_.push_back(std::move(diagnostic));
    }

    void info(std::string message, std::string section = {}) {
        add(Severity::info, ErrorCategory::none, std::move(message), std::move(section));
    }

    void warning(ErrorCategory category, std::string message, std::string section = {},
                 bool has_offset = false, std::uint64_t offset = 0) {
        add(Severity::warning, category, std::move(message), std::move(section), has_offset,
            offset);
    }

    void merge(const Diagnostics& other) {
        items_.insert(items_.end(), other.items_.begin(), other.items_.end());
    }

    const std::vector<Diagnostic>& items() const noexcept { return items_; }
    std::vector<Diagnostic>& items() noexcept { return items_; }
    bool has_warnings() const noexcept { return !items_.empty(); }
    void clear() noexcept { items_.clear(); }

private:
    std::vector<Diagnostic> items_;
};

} // namespace libuasset

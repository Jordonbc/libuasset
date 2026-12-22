#include "package_util.h"

#include <string_view>
#include <utility>

namespace libuasset {

namespace {

/** Folds an ASCII letter to lowercase without locale dependence. */
char fold_ascii(char value) noexcept {
    return (value >= 'A' && value <= 'Z') ? static_cast<char>(value + ('a' - 'A')) : value;
}

} // namespace

bool object_paths_equal(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (fold_ascii(left[index]) != fold_ascii(right[index])) {
            return false;
        }
    }
    return true;
}

Error add_source_context(Error error, const std::string& source_name) {
    if (!source_name.empty()) {
        error.message = source_name + ": " + error.message;
    }
    if (error.category == ErrorCategory::unsupported_cooked ||
        error.category == ErrorCategory::unsupported_segment ||
        error.category == ErrorCategory::unsupported_unversioned ||
        error.category == ErrorCategory::unsupported_container ||
        error.category == ErrorCategory::unsupported_text_format ||
        error.category == ErrorCategory::unsupported_version ||
        error.category == ErrorCategory::unsupported_compression ||
        error.category == ErrorCategory::hash_mismatch ||
        error.category == ErrorCategory::preservation) {
        error.message += " (no output or partial modification was produced)";
    }
    return error;
}

bool is_all_zero(std::span<const std::uint8_t> bytes) noexcept {
    for (std::uint8_t byte : bytes) {
        if (byte != 0) {
            return false;
        }
    }
    return true;
}

} // namespace libuasset

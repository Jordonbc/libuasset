// SPDX-License-Identifier: MPL-2.0

#include "package/package_util.h"

#include <string_view>
#include <utility>

#include "core/ascii_case.h"
#include "core/versioning.h"

namespace libuasset {

namespace {

/** A named package flag bit included in unsupported-flag diagnostics. */
struct NamedPackageFlag {
    /** Flag bit mask. */
    std::uint32_t bit;
    /** Symbolic flag name reported to callers. */
    const char* name;
};

/** Known unsupported package flags in specification table order. */
constexpr NamedPackageFlag kUnsupportedPackageFlags[] = {
    {package_flags::kCooked, "PKG_Cooked"},
    {package_flags::kUnversionedProperties, "PKG_UnversionedProperties"},
    {package_flags::kLoadUncooked, "PKG_LoadUncooked"},
    {package_flags::kCookGenerated, "PKG_CookGenerated"},
    {package_flags::kFilterEditorOnly, "PKG_FilterEditorOnly"},
};

} // namespace

std::string describe_unsupported_package_flags(std::uint32_t flags) {
    std::string names;
    for (const NamedPackageFlag& flag : kUnsupportedPackageFlags) {
        if ((flags & flag.bit) == 0U) {
            continue;
        }
        if (!names.empty()) {
            names += ", ";
        }
        names += flag.name;
    }
    return names;
}

bool object_paths_equal(std::string_view left, std::string_view right) noexcept {
    return ascii_equals_fold(left, right);
}

bool package_contains_name_case_insensitive(std::span<const std::string> names,
                                            std::string_view candidate) noexcept {
    for (const std::string& existing : names) {
        if (ascii_equals_fold(existing, candidate)) {
            return true;
        }
    }
    return false;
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
        error.category == ErrorCategory::unsupported_operation ||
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

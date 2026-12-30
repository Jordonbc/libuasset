// SPDX-License-Identifier: MPL-2.0

#include "property/property_edit_helpers.h"

#include <limits>

#include "package/package_lookup.h"
#include "package/package_util.h"

namespace libuasset::property_edit_detail {

namespace {

constexpr const char* GSection = "property-edit";

Error edit_error(ErrorCategory category, const char* message, const char* section) {
    return make_error(category, message, section != nullptr ? section : GSection);
}

} // namespace

bool is_reference_property_type(std::string_view name) noexcept {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "InterfaceProperty" ||
           name == "WeakObjectProperty" || name == "LazyObjectProperty";
}

ValueResult<std::int32_t> resolve_reference_index(const Package& package, bool is_null,
                                                  const std::string& path, const char* section) {
    if (is_null) {
        return 0;
    }
    if (path.empty()) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path must be non-empty or NULL",
                                          section));
    }
    const ValueResult<PackageLookupMatch> match = find_object_path_matches(package, path);
    if (!match) {
        return std::unexpected(match.error());
    }
    if (match->match_count > 1U) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path is ambiguous in package tables",
                                          section));
    }
    const std::string package_path = package.summary.package_name.is_semantically_empty()
                                         ? std::string()
                                         : package.summary.package_name.to_utf8();
    const bool is_package_path = !package_path.empty() && object_paths_equal(package_path, path);
    if (match->match_count == 0U) {
        if (is_package_path) {
            return std::int32_t{0};
        }
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path does not match a package object",
                                          section));
    }
    if (is_package_path) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path is ambiguous in package tables",
                                          section));
    }
    if (match->index >= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference package index exceeds the package range",
                                          section));
    }
    return match->is_export ? static_cast<std::int32_t>(match->index) + 1
                            : -static_cast<std::int32_t>(match->index) - 1;
}

ValueResult<NumericValue> convert_numeric_edit(const NumericEditInput& input,
                                               const NumericType& type, const char* section) {
    NumericValue result{};
    result.kind = type.kind;
    switch (type.kind) {
    case NumericKind::int8:
    case NumericKind::int16:
    case NumericKind::int32:
    case NumericKind::int64:
        if (input.kind != NumericEditInputKind::signed_integer) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not a signed integer",
                                              section));
        }
        break;
    case NumericKind::uint16:
    case NumericKind::uint32:
    case NumericKind::uint64:
        if (input.kind != NumericEditInputKind::unsigned_integer) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not an unsigned integer",
                                              section));
        }
        break;
    case NumericKind::float32:
        if (input.kind != NumericEditInputKind::floating_point) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not floating point", section));
        }
        result.value.f32 = input.float_bits;
        return result;
    case NumericKind::float64:
        if (input.kind != NumericEditInputKind::floating_point) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not floating point", section));
        }
        result.value.f64 = input.floating_point;
        return result;
    default:
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Stored numeric type is unsupported", section));
    }
    switch (type.kind) {
    case NumericKind::int8:
        if (input.signed_integer < std::numeric_limits<std::int8_t>::min() ||
            input.signed_integer > std::numeric_limits<std::int8_t>::max()) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement int8 is out of range", section));
        }
        result.value.i8 = static_cast<std::int8_t>(input.signed_integer);
        break;
    case NumericKind::int16:
        if (input.signed_integer < std::numeric_limits<std::int16_t>::min() ||
            input.signed_integer > std::numeric_limits<std::int16_t>::max()) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement int16 is out of range", section));
        }
        result.value.i16 = static_cast<std::int16_t>(input.signed_integer);
        break;
    case NumericKind::int32:
        if (input.signed_integer < std::numeric_limits<std::int32_t>::min() ||
            input.signed_integer > std::numeric_limits<std::int32_t>::max()) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement int32 is out of range", section));
        }
        result.value.i32 = static_cast<std::int32_t>(input.signed_integer);
        break;
    case NumericKind::int64:
        result.value.i64 = input.signed_integer;
        break;
    case NumericKind::uint16:
        if (input.unsigned_integer > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement uint16 is out of range", section));
        }
        result.value.u16 = static_cast<std::uint16_t>(input.unsigned_integer);
        break;
    case NumericKind::uint32:
        if (input.unsigned_integer > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement uint32 is out of range", section));
        }
        result.value.u32 = static_cast<std::uint32_t>(input.unsigned_integer);
        break;
    case NumericKind::uint64:
        result.value.u64 = input.unsigned_integer;
        break;
    default:
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Stored numeric type is unsupported", section));
    }
    return result;
}

} // namespace libuasset::property_edit_detail

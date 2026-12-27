// SPDX-License-Identifier: MPL-2.0

#include "package/package_object_class.h"

#include <algorithm>
#include <string>

namespace libuasset {

namespace {

constexpr std::string_view GCoreUObject = "/Script/CoreUObject";

/** Class paths are compared case-insensitively without locale transformations. */
constexpr char lower_ascii(char byte) noexcept {
    return byte >= 'A' && byte <= 'Z' ? static_cast<char>(byte + ('a' - 'A')) : byte;
}

/** Only None or the expected native package may appear in an explicit qualifier. */
bool package_name_agrees(const Package& package, const ImportEntry& entry,
                         std::string_view expected_package) {
    return !entry.has_package_name ||
           (entry.package_name.number == 0 && package.names.is_none(entry.package_name)) ||
           package_name_is_ascii(package, entry.package_name, expected_package);
}

} // namespace

bool package_ascii_name_equal(std::string_view found, std::string_view expected) noexcept {
    return std::ranges::equal(found, expected, {}, lower_ascii, lower_ascii);
}

bool package_name_is_ascii(const Package& package, const NameRef& name, std::string_view expected) {
    if (name.number != 0) {
        return false;
    }
    const ValueResult<std::string> resolved = resolve_name_ref(package, name);
    return resolved && package_ascii_name_equal(*resolved, expected);
}

const ImportEntry* package_import_at(const Package& package, std::int32_t index) noexcept {
    const std::vector<ImportEntry>& imports = package.imports.entries();
    if (index >= 0) {
        return nullptr;
    }
    const std::size_t offset = static_cast<std::size_t>(-static_cast<std::int64_t>(index) - 1);
    return offset < imports.size() ? &imports[offset] : nullptr;
}

// A flattened path can hide a contradictory OuterIndex when an explicit
// PackageName is stored. Prove the real import chain instead of relying on it.
bool is_exact_native_class(const Package& package, std::int32_t class_index,
                           std::string_view package_path, std::string_view class_name) {
    const ImportEntry* type = package_import_at(package, class_index);
    if (type == nullptr || type->import_optional ||
        !package_name_is_ascii(package, type->object_name, class_name) ||
        !package_name_is_ascii(package, type->class_package, GCoreUObject) ||
        !package_name_is_ascii(package, type->class_name, "Class") ||
        !package_name_agrees(package, *type, package_path)) {
        return false;
    }
    // An explicit non-None PackageName supplies the top-level package segment
    // and terminates outer resolution (spec 06 section 5 step 3). A native
    // class import may therefore have no outer package import at all.
    const bool has_explicit_package =
        type->has_package_name &&
        !(type->package_name.number == 0 && package.names.is_none(type->package_name));
    if (has_explicit_package && type->outer_index == 0) {
        return true;
    }
    const ImportEntry* outer = package_import_at(package, type->outer_index);
    return outer != nullptr && !outer->import_optional && outer->outer_index == 0 &&
           package_name_is_ascii(package, outer->object_name, package_path) &&
           package_name_is_ascii(package, outer->class_package, GCoreUObject) &&
           package_name_is_ascii(package, outer->class_name, "Package") &&
           package_name_agrees(package, *outer, package_path);
}

bool is_exact_core_uobject_class(const Package& package, std::int32_t class_index,
                                 std::string_view class_name) {
    return is_exact_native_class(package, class_index, GCoreUObject, class_name);
}

} // namespace libuasset

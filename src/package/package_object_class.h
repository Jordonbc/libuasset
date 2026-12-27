// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <string_view>

#include "package/package.h"

namespace libuasset {

/** Compare exact class and package path spellings using ASCII case folding only. */
bool package_ascii_name_equal(std::string_view found, std::string_view expected) noexcept;

/** Test an exact unsuffixed FName against an ASCII case-insensitive class/package name. */
bool package_name_is_ascii(const Package& package, const NameRef& name, std::string_view expected);

/** Resolve a negative serialized import reference without flattening its class or outer. */
const ImportEntry* package_import_at(const Package& package, std::int32_t reference) noexcept;

/** Verify the actual import chain for an exact native class, not a flattened guess. */
bool is_exact_native_class(const Package& package, std::int32_t index,
                           std::string_view package_path, std::string_view class_name);

/** Verify the actual import chain for an exact native CoreUObject class. */
bool is_exact_core_uobject_class(const Package& package, std::int32_t index,
                                 std::string_view class_name);

} // namespace libuasset

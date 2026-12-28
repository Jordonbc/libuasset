// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Extracts the package component before the first object separator '.' or ':'.
 *
 * Returns the substring before the earliest '.' or ':' byte, or the full path
 * when no separator exists. Cut semantics match the classic soft-object-path
 * package extraction rule.
 *
 * @param path Object, soft-object or package path text.
 * @return The leading package component, or the full path when no separator exists.
 */
std::string package_component_from_path(std::string_view path);

/**
 * Extracts the package part of one soft object path table entry.
 *
 * Resolves the stored package/asset path FName for the modern and legacy
 * FName+FString variants, and trims the legacy full FString path at the first
 * '.' or ':' separator by computing the cut position on a view and resizing
 * the owned decoded string in place. Name-reference resolution errors are
 * returned unchanged.
 *
 * @param package Package owning the soft object path.
 * @param path Soft object path entry to inspect.
 * @param empty_for_none When true, a resolved package text equal to the literal
 *        "None" is reported as an empty package part; when false the literal
 *        text is preserved. Name-table None references always yield empty.
 * @param out_package Receives the extracted package part.
 * @return Empty Status on success or the name-reference resolution error.
 */
Status package_extract_soft_path_package(const Package& package, const SoftObjectPath& path,
                                         bool empty_for_none, std::string& out_package);

} // namespace libuasset

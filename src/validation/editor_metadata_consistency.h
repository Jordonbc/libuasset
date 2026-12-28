// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Appends semantic warnings for parsed editor metadata and asset-registry
 * cross-consistency.
 *
 * This read-side validation covers stale present/empty offsets, count
 * mismatches, duplicate metadata/registry/searchable/thumbnail entries,
 * unresolved metadata object paths (for example editor data left behind after
 * object removal), and registry dependency bitset count consistency. It never
 * rewrites package bytes and never promotes these stale-editor warnings to
 * structural rejection. Existing diagnostics in the package are not modified.
 *
 * @param package Parsed package to inspect.
 * @param diagnostics Destination receiving warning diagnostics; appended in
 *        deterministic package order.
 */
void validate_editor_metadata_consistency(const Package& package, Diagnostics& diagnostics);

} // namespace libuasset

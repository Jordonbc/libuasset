// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"
#include "package/package_object_view.h"

namespace libuasset {

/** Import or export object table selector for semantic metadata resolution. */
enum class MetadataObjectKind { imports, exports };

/** Resolution state of one semantic identity component. */
enum class MetadataIdentityState { resolved, absent, unavailable, unresolved };

/** Semantic metadata for one import or export object. */
struct ObjectMetadataResolution {
    /** Resolved short object name. */
    std::string name;
    /** Canonical object path when object_path_state is resolved. */
    std::string path;
    /** Canonical class path when class_path_state is resolved. */
    std::string class_path;
    /** Short class name exposed by the resolution report. */
    std::string class_name;
    /** Exported asset flag (exports only). */
    bool is_asset = false;
    /** Object path resolution state. */
    MetadataIdentityState object_path_state = MetadataIdentityState::absent;
    /** Class path resolution state. */
    MetadataIdentityState class_path_state = MetadataIdentityState::absent;
    /** True when the import ClassPackage field resolved to a non-None name. */
    bool class_package_present = false;
    /** Resolved import ClassPackage text for legacy class-path formatting. */
    std::string class_package;
    /** True when the import ClassName or export class leaf resolved. */
    bool class_name_present = false;
};

/**
 * Decodes raw public object-kind bits into the internal selector.
 *
 * @param kind_bits Raw uasset_object_kind representation.
 * @param out Receives the decoded selector on success.
 * @return True when kind_bits is a defined import or export value.
 */
bool metadata_object_kind_from_bits(std::uint32_t kind_bits, MetadataObjectKind& out) noexcept;

/**
 * Validates a metadata request index against the view's logical table counts.
 *
 * @param view Object table view supplying logical counts.
 * @param kind Selected object table.
 * @param index Zero-based object index.
 * @return Diagnostic message, or nullptr when the index is in range.
 */
const char* metadata_object_request_error(const PackageObjectView& view, MetadataObjectKind kind,
                                          std::uint32_t index) noexcept;

/**
 * Resolves semantic metadata and identity states for one import or export.
 *
 * @param view Object table view whose tables are read.
 * @param kind Selected object table.
 * @param index Zero-based object index.
 * @param package_path_hint Optional package-segment fallback.
 * @return Resolved metadata or structured error for malformed data.
 */
ValueResult<ObjectMetadataResolution> resolve_object_metadata(const PackageObjectView& view,
                                                              MetadataObjectKind kind,
                                                              std::uint32_t index,
                                                              std::string_view package_path_hint);

} // namespace libuasset

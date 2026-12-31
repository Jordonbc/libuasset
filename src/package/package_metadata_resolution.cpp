// SPDX-License-Identifier: MPL-2.0

#include "package/package_metadata_resolution.h"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "package/package_paths_internal.h"
#include "package/package_util.h"

namespace libuasset {
namespace {

/** Object path text paired with its resolution state. */
struct ResolvedObjectPath {
    /** Canonical path, or relative path when unresolved; empty when unavailable. */
    std::string path;
    /** Resolution state for the path. */
    MetadataIdentityState state = MetadataIdentityState::absent;
};

/** Derives one object path and maps availability/segment presence to a state. */
ValueResult<ResolvedObjectPath> resolve_metadata_path(const PackageObjectView& view,
                                                      std::int32_t package_index,
                                                      std::string_view package_path_hint) {
    ValueResult<ObjectPathDerivation> derived =
        derive_object_path(view, package_index, package_path_hint);
    if (!derived) {
        return std::unexpected(derived.error());
    }
    ResolvedObjectPath result;
    if (!derived->available) {
        result.state = MetadataIdentityState::unavailable;
        return result;
    }
    result.path = std::move(derived->object_path);
    result.state = derived->package_segment.empty() ? MetadataIdentityState::unresolved
                                                    : MetadataIdentityState::resolved;
    return result;
}

/** Resolves an import object's metadata and class identity. */
ValueResult<ObjectMetadataResolution> resolve_import_metadata(const PackageObjectView& view,
                                                              std::uint32_t index,
                                                              std::string_view package_path_hint) {
    const ImportEntry& entry = view.imports[index];
    ObjectMetadataResolution result;
    ValueResult<std::string> name = resolve_name_ref(view, entry.object_name);
    if (!name) {
        return std::unexpected(name.error());
    }
    result.name = std::move(*name);

    const std::int32_t reference = -static_cast<std::int32_t>(index) - 1;
    ValueResult<ResolvedObjectPath> path =
        resolve_metadata_path(view, reference, package_path_hint);
    if (!path) {
        return std::unexpected(path.error());
    }
    result.path = std::move(path->path);
    result.object_path_state = path->state;

    ValueResult<std::string> class_package = resolve_name_ref(view, entry.class_package);
    if (!class_package) {
        return std::unexpected(class_package.error());
    }
    if (!view.names->is_none(entry.class_package) && !class_package->empty()) {
        result.class_package_present = true;
        result.class_package = std::move(*class_package);
    }
    ValueResult<std::string> class_name = resolve_name_ref(view, entry.class_name);
    if (!class_name) {
        return std::unexpected(class_name.error());
    }
    if (!view.names->is_none(entry.class_name) && !class_name->empty()) {
        result.class_name_present = true;
        result.class_name = std::move(*class_name);
    }
    if (result.class_package_present && result.class_name_present) {
        result.class_path = result.class_package;
        result.class_path.push_back('.');
        result.class_path += result.class_name;
        result.class_path_state = MetadataIdentityState::resolved;
    } else if (!result.class_package_present && !result.class_name_present) {
        result.class_path_state = MetadataIdentityState::absent;
    } else {
        result.class_path_state = MetadataIdentityState::unresolved;
        result.class_path.clear();
    }
    return result;
}

/** Resolves an export object's metadata and class identity. */
ValueResult<ObjectMetadataResolution> resolve_export_metadata(const PackageObjectView& view,
                                                              std::uint32_t index,
                                                              std::string_view package_path_hint) {
    const ExportEntry& entry = view.exports[index];
    ObjectMetadataResolution result;
    ValueResult<std::string> name = resolve_name_ref(view, entry.object_name);
    if (!name) {
        return std::unexpected(name.error());
    }
    result.name = std::move(*name);
    result.is_asset = entry.is_asset;

    const std::uint64_t package_index = static_cast<std::uint64_t>(index) + 1U;
    if (package_index > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Export index exceeds package index range",
                                          "object-reference"));
    }
    ValueResult<ResolvedObjectPath> path =
        resolve_metadata_path(view, static_cast<std::int32_t>(package_index), package_path_hint);
    if (!path) {
        return std::unexpected(path.error());
    }
    result.path = std::move(path->path);
    result.object_path_state = path->state;

    if (entry.class_index == 0) {
        result.class_name = "Class";
        result.class_name_present = true;
        result.class_path.clear();
        ValueResult<ResolvedObjectPath> evidence =
            resolve_metadata_path(view, static_cast<std::int32_t>(package_index), {});
        if (!evidence) {
            return std::unexpected(evidence.error());
        }
        if (evidence->state == MetadataIdentityState::resolved &&
            object_paths_equal(evidence->path, "/Script/CoreUObject.Class")) {
            result.class_path = "/Script/CoreUObject.Class";
            result.class_path_state = MetadataIdentityState::resolved;
        } else {
            result.class_path_state = MetadataIdentityState::unresolved;
        }
        return result;
    }

    const std::int32_t class_index = entry.class_index;
    const bool target_is_import = class_index < 0;
    const std::size_t target_table_count = target_is_import ? view.import_count : view.export_count;
    const std::size_t target_index =
        target_is_import ? static_cast<std::size_t>(-static_cast<std::int64_t>(class_index) - 1)
                         : static_cast<std::size_t>(static_cast<std::int64_t>(class_index) - 1);
    const bool target_table_available =
        target_is_import ? view.imports_available : view.exports_available;

    ValueResult<ObjectPathDerivation> derived =
        derive_object_path(view, class_index, package_path_hint);
    if (!derived) {
        return std::unexpected(derived.error());
    }
    if (!target_table_available || target_index >= target_table_count) {
        result.class_path_state = MetadataIdentityState::unavailable;
        return result;
    }

    const NameRef class_object_name = target_is_import ? view.imports[target_index].object_name
                                                       : view.exports[target_index].object_name;
    ValueResult<std::string> class_name = resolve_name_ref(view, class_object_name);
    if (!class_name) {
        return std::unexpected(class_name.error());
    }
    result.class_name = std::move(*class_name);
    result.class_name_present = !result.class_name.empty();

    if (!derived->available) {
        result.class_path_state = MetadataIdentityState::unavailable;
        return result;
    }
    result.class_path = std::move(derived->object_path);
    result.class_path_state = (result.class_name_present && !derived->package_segment.empty())
                                  ? MetadataIdentityState::resolved
                                  : MetadataIdentityState::unresolved;
    return result;
}

} // namespace

bool metadata_object_kind_from_bits(std::uint32_t kind_bits, MetadataObjectKind& out) noexcept {
    if (kind_bits == 1U) {
        out = MetadataObjectKind::imports;
        return true;
    }
    if (kind_bits == 2U) {
        out = MetadataObjectKind::exports;
        return true;
    }
    return false;
}

const char* metadata_object_request_error(const PackageObjectView& view, MetadataObjectKind kind,
                                          std::uint32_t index) noexcept {
    if (kind == MetadataObjectKind::imports) {
        if (index >= view.import_count) {
            return "Import object index is out of range";
        }
        if (index > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) - 1U) {
            return "Import index exceeds the package index range";
        }
        return nullptr;
    }
    if (index >= view.export_count) {
        return "Export object index is out of range";
    }
    return nullptr;
}

ValueResult<ObjectMetadataResolution> resolve_object_metadata(const PackageObjectView& view,
                                                              MetadataObjectKind kind,
                                                              std::uint32_t index,
                                                              std::string_view package_path_hint) {
    if (const char* request_error = metadata_object_request_error(view, kind, index)) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, request_error, "object-reference"));
    }
    if (kind == MetadataObjectKind::imports) {
        if (!view.imports_available) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Import table was not loaded", "object-reference"));
        }
        if (index >= view.imports.size()) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Import table is shorter than the logical import count", "object-reference"));
        }
        return resolve_import_metadata(view, index, package_path_hint);
    }
    if (!view.exports_available) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export table was not loaded", "object-reference"));
    }
    if (index >= view.exports.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export table is shorter than the logical export count",
                                          "object-reference"));
    }
    return resolve_export_metadata(view, index, package_path_hint);
}

} // namespace libuasset

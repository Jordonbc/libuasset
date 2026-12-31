// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_lookup.h"
#include "package/package_metadata_resolution.h"
#include "package/package_object_view.h"
#include "package/package_util.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package-semantic";

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_get_metadata(uasset_package* package,
                                          uasset_package_metadata* out_metadata,
                                          uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package metadata failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr) {
                return invalid(error, "Package and output metadata must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            uasset_package_metadata result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.package_flags = p.summary.package_flags;
            result.effective_package_flags = p.summary.effective_package_flags();
            result.file_version_ue4 = p.summary.versions.ue4;
            result.file_version_ue5 = p.summary.versions.ue5;
            result.name_count = static_cast<std::uint32_t>(p.names.size());
            result.import_count = static_cast<std::uint32_t>(p.imports.size());
            result.export_count = static_cast<std::uint32_t>(p.exports.size());
            const std::string package_name = p.summary.package_name.to_utf8();
            const uasset_status status =
                make_uasset_strings({{&package_name, &result.package_name}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = result;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_object_metadata(uasset_package* package, uasset_object_kind kind,
                                                 std::uint32_t index,
                                                 uasset_object_metadata* out_metadata,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object metadata failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr) {
                return invalid(error, "Package and output metadata must be non-NULL");
            }
            const std::uint32_t kind_bits = static_cast<std::uint32_t>(enum_storage_bits(kind));
            libuasset::MetadataObjectKind parsed_kind = libuasset::MetadataObjectKind::imports;
            if (!libuasset::metadata_object_kind_from_bits(kind_bits, parsed_kind)) {
                return invalid(error, "Object kind is invalid");
            }
            const libuasset::PackageObjectView view =
                libuasset::make_package_object_view(package->package);
            if (const char* request_error =
                    libuasset::metadata_object_request_error(view, parsed_kind, index)) {
                return invalid(error, request_error);
            }
            libuasset::ValueResult<libuasset::ObjectMetadataResolution> resolution =
                libuasset::resolve_object_metadata(view, parsed_kind, index, {});
            if (!resolution) {
                return set_error(error, resolution.error());
            }
            const bool is_export = parsed_kind == libuasset::MetadataObjectKind::exports;
            std::string class_path;
            if (parsed_kind == libuasset::MetadataObjectKind::imports) {
                if (resolution->class_package_present) {
                    class_path = resolution->class_package;
                }
                if (resolution->class_name_present) {
                    if (!class_path.empty()) {
                        class_path.push_back('.');
                    }
                    class_path += resolution->class_name;
                }
            } else {
                const bool zero_class = index < package->package.exports.size() &&
                                        package->package.exports[index].class_index == 0;
                if (!zero_class) {
                    class_path = resolution->class_path;
                }
            }
            uasset_object_metadata result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.kind = kind_bits;
            result.index = index;
            result.is_asset = is_export && resolution->is_asset ? 1U : 0U;
            const uasset_status status = make_uasset_strings({{&resolution->name, &result.name},
                                                              {&resolution->path, &result.path},
                                                              {&class_path, &result.class_path}},
                                                             error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = result;
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_name(uasset_package* package, const char* name,
                                       uasset_lookup_result* out_result,
                                       std::uint32_t* out_name_index,
                                       std::uint32_t* out_match_count, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name lookup failure", [&]() -> uasset_status {
            if (package == nullptr || name == nullptr || out_result == nullptr ||
                out_name_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, name and output pointers must be non-NULL");
            }
            const libuasset::PackageLookupMatch match =
                libuasset::find_name_matches(package->package, name);
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (match.match_count == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (match.match_count > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = match.match_count;
            if (match.match_count > 0U) {
                *out_name_index = match.index;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_object_by_name(uasset_package* package, const char* name,
                                                 uasset_lookup_result* out_result,
                                                 uasset_object_kind* out_kind,
                                                 std::uint32_t* out_index,
                                                 std::uint32_t* out_match_count,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object name lookup failure", [&]() -> uasset_status {
            if (package == nullptr || name == nullptr || out_result == nullptr ||
                out_kind == nullptr || out_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, name and output pointers must be non-NULL");
            }
            libuasset::ValueResult<libuasset::PackageLookupMatch> match =
                libuasset::find_object_name_matches(package->package, name);
            if (!match) {
                return set_error(error, match.error());
            }
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (match->match_count == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (match->match_count > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = match->match_count;
            if (match->match_count > 0U) {
                *out_kind = match->is_export ? UASSET_OBJECT_EXPORT : UASSET_OBJECT_IMPORT;
                *out_index = match->index;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_object_by_path(uasset_package* package, const char* path,
                                                 uasset_lookup_result* out_result,
                                                 uasset_object_kind* out_kind,
                                                 std::uint32_t* out_index,
                                                 std::uint32_t* out_match_count,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object path lookup failure", [&]() -> uasset_status {
            if (package == nullptr || path == nullptr || out_result == nullptr ||
                out_kind == nullptr || out_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, path and output pointers must be non-NULL");
            }
            libuasset::ValueResult<libuasset::PackageLookupMatch> match =
                libuasset::find_object_path_matches(package->package, path);
            if (!match) {
                return set_error(error, match.error());
            }
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (match->match_count == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (match->match_count > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = match->match_count;
            if (match->match_count > 0U) {
                *out_kind = match->is_export ? UASSET_OBJECT_EXPORT : UASSET_OBJECT_IMPORT;
                *out_index = match->index;
            }
            return UASSET_OK;
        });
}

} // extern "C"

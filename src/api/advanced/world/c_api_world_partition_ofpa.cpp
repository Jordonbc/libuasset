// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_partition_naming.h"
#include "world/world_partition_ofpa_references.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "ofpa";
constexpr const char* GKeepRefClass = "/Script/Engine.WorldDataLayers";
constexpr const char* GDoNotLoadObjectsTag = "DontLoadExternalObjectsTag";
constexpr const char* GDoNotLoadFoldersTag = "DontLoadExternalFoldersTag";

static_assert(static_cast<std::uint32_t>(libuasset::OfpaPackageKind::none) ==
                      UASSET_OFPA_PACKAGE_NONE &&
                  static_cast<std::uint32_t>(libuasset::OfpaPackageKind::external_actors) ==
                      UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS &&
                  static_cast<std::uint32_t>(libuasset::OfpaPackageKind::external_objects) ==
                      UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS &&
                  static_cast<std::uint32_t>(libuasset::OfpaPackageKind::content_bundle) ==
                      UASSET_OFPA_PACKAGE_CONTENT_BUNDLE &&
                  static_cast<std::uint32_t>(libuasset::OfpaPackageKind::edl) ==
                      UASSET_OFPA_PACKAGE_EDL,
              "private OFPA package kind values must match the public ABI");

} // namespace

uasset_status uasset_ofpa_should_level_keep_ref_if_external(const char* class_path,
                                                            uint8_t* out_keep,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (class_path == nullptr || out_keep == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", GSection);
            }
            *out_keep = std::string_view(class_path) == GKeepRefClass ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA keep-ref check failure");
}

uasset_status uasset_ofpa_classify_package_path(const char* package_path, uint32_t* out_kind,
                                                uint32_t* out_scheme, uint8_t* out_has_scheme,
                                                uasset_string* out_prefix,
                                                uasset_string* out_base_filename,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package_path == nullptr || out_kind == nullptr || out_scheme == nullptr ||
                out_has_scheme == nullptr || out_prefix == nullptr ||
                out_base_filename == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package path and all outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::OfpaPackagePathClassification> classified =
                libuasset::classify_ofpa_package_path(std::string_view(package_path));
            if (!classified) {
                return set_error(error, classified.error());
            }
            const std::string prefix(classified->prefix);
            const std::string base_filename(classified->base_filename);
            const uasset_status strings_status = make_uasset_strings(
                {{&prefix, out_prefix}, {&base_filename, out_base_filename}}, error);
            if (strings_status != UASSET_OK) {
                return strings_status;
            }
            *out_kind = static_cast<std::uint32_t>(classified->kind);
            *out_scheme = classified->scheme;
            *out_has_scheme = classified->has_scheme ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA package path classification failure");
}

uasset_status uasset_ofpa_validate_external_package_name(const char* package_path,
                                                         const char* actor_path,
                                                         uint8_t* out_matches,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package_path == nullptr || actor_path == nullptr || out_matches == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package path, actor path and output are required", GSection);
            }
            const std::string_view path(package_path);
            const libuasset::ValueResult<libuasset::OfpaPackagePathClassification> classified =
                libuasset::classify_ofpa_package_path(path);
            if (!classified) {
                return set_error(error, classified.error());
            }
            const bool external_objects =
                classified->kind == libuasset::OfpaPackageKind::external_objects;
            const libuasset::OfpaPackagingScheme scheme =
                static_cast<libuasset::OfpaPackagingScheme>(classified->scheme);
            if (external_objects && scheme != libuasset::OfpaPackagingScheme::reduced) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "External object packages must use the Reduced scheme",
                                    GSection);
            }
            const libuasset::ValueResult<std::string> key =
                libuasset::ofpa_actor_key_base36(actor_path);
            if (!key) {
                return set_error(error, key.error());
            }
            std::string expected;
            if (scheme == libuasset::OfpaPackagingScheme::original) {
                expected.append(key->substr(0U, 2U));
                expected.push_back('/');
                expected.append(key->substr(2U, 2U));
                expected.push_back('/');
                expected.append(key->substr(4U));
            } else {
                expected.append(key->substr(0U, 1U));
                expected.push_back('/');
                expected.append(key->substr(1U, 2U));
                expected.push_back('/');
                expected.append(key->substr(3U));
            }
            const std::string suffix = "/" + expected;
            *out_matches =
                path.size() >= suffix.size() && path.substr(path.size() - suffix.size()) == suffix
                    ? 1U
                    : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA package name validation failure");
}

uasset_status uasset_ofpa_loading_tags_allow_external(const char* const* tags, uint32_t count,
                                                      uint8_t* out_allow_external_objects,
                                                      uint8_t* out_allow_external_folders,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((tags == nullptr && count != 0U) || out_allow_external_objects == nullptr ||
                out_allow_external_folders == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tags and outputs are required", GSection);
            }
            std::uint8_t allow_objects = 1U;
            std::uint8_t allow_folders = 1U;
            for (uint32_t index = 0U; index < count; ++index) {
                if (tags[index] == nullptr) {
                    continue;
                }
                if (std::string_view(tags[index]) == GDoNotLoadObjectsTag) {
                    allow_objects = 0U;
                } else if (std::string_view(tags[index]) == GDoNotLoadFoldersTag) {
                    allow_folders = 0U;
                }
            }
            *out_allow_external_objects = allow_objects;
            *out_allow_external_folders = allow_folders;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA loading tag check failure");
}

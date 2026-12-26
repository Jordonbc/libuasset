#include <libuasset/advanced/world/world_partition.h>

#include <cstring>
#include <string>
#include <string_view>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_partition_naming.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "ofpa";
constexpr const char* GActorRoot = "__ExternalActors__";
constexpr const char* GObjectRoot = "__ExternalObjects__";
constexpr const char* GContentBundle = "ContentBundle";
constexpr const char* GEdl = "EDL";
constexpr const char* GKeepRefClass = "/Script/Engine.WorldDataLayers";
constexpr const char* GDoNotLoadObjectsTag = "DontLoadExternalObjectsTag";
constexpr const char* GDoNotLoadFoldersTag = "DontLoadExternalFoldersTag";

/** Finds a path segment bounded by slashes. */
std::size_t find_segment(std::string_view path, std::string_view segment) {
    std::size_t position = 0U;
    while (true) {
        const std::size_t found = path.find(segment, position);
        if (found == std::string_view::npos) {
            return std::string_view::npos;
        }
        const bool left = found == 0U || path[found - 1U] == '/';
        const std::size_t after = found + segment.size();
        const bool right = after == path.size() || path[after] == '/';
        if (left && right) {
            return found;
        }
        position = found + 1U;
    }
}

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
            const std::string_view path(package_path);
            const std::size_t actors_pos = find_segment(path, GActorRoot);
            const std::size_t objects_pos = find_segment(path, GObjectRoot);
            if (actors_pos == std::string_view::npos && objects_pos == std::string_view::npos) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Path is not an OFPA external package", GSection);
            }
            const bool external_objects =
                objects_pos != std::string_view::npos &&
                (actors_pos == std::string_view::npos || objects_pos < actors_pos);
            const std::size_t root_pos = external_objects ? objects_pos : actors_pos;
            const std::size_t root_len =
                external_objects ? std::strlen(GObjectRoot) : std::strlen(GActorRoot);
            const std::size_t slash = path.find_last_of('/');
            if (slash == std::string_view::npos || slash + 1U >= path.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "OFPA package path has no base filename", GSection);
            }
            const std::string_view base = path.substr(slash + 1U);
            std::uint32_t scheme = 0U;
            std::uint8_t has_scheme = 0U;
            if (base.size() == 21U || base.size() == 22U) {
                const libuasset::ValueResult<std::uint32_t> inferred =
                    libuasset::ofpa_infer_scheme(base);
                if (inferred) {
                    scheme = *inferred;
                    has_scheme = 1U;
                }
            }
            const std::size_t after_root = root_pos + root_len;
            std::uint32_t kind = external_objects ? UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS
                                                  : UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS;
            if (!external_objects && after_root < path.size() && path[after_root] == '/') {
                const std::size_t next = after_root + 1U;
                if (path.substr(next, std::strlen(GContentBundle)) == GContentBundle &&
                    (next + std::strlen(GContentBundle) == path.size() ||
                     path[next + std::strlen(GContentBundle)] == '/')) {
                    kind = UASSET_OFPA_PACKAGE_CONTENT_BUNDLE;
                } else if (path.substr(next, std::strlen(GEdl)) == GEdl &&
                           (next + std::strlen(GEdl) == path.size() ||
                            path[next + std::strlen(GEdl)] == '/')) {
                    kind = UASSET_OFPA_PACKAGE_EDL;
                }
            }
            if (has_scheme == 0U) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "OFPA base filename length is neither 21 nor 22", GSection);
            }
            const std::string prefix(path.substr(0U, slash));
            const std::string base_filename(base);
            const uasset_status strings_status = make_uasset_strings(
                {{&prefix, out_prefix}, {&base_filename, out_base_filename}}, error);
            if (strings_status != UASSET_OK) {
                return strings_status;
            }
            *out_kind = kind;
            *out_scheme = scheme;
            *out_has_scheme = has_scheme;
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
            const std::size_t actors_pos = find_segment(path, GActorRoot);
            const std::size_t objects_pos = find_segment(path, GObjectRoot);
            if (actors_pos == std::string_view::npos && objects_pos == std::string_view::npos) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Path is not an OFPA external package", GSection);
            }
            const bool external_objects =
                objects_pos != std::string_view::npos &&
                (actors_pos == std::string_view::npos || objects_pos < actors_pos);
            const std::size_t slash = path.find_last_of('/');
            if (slash == std::string_view::npos || slash + 1U >= path.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "OFPA package path has no base filename", GSection);
            }
            const std::string_view base = path.substr(slash + 1U);
            const libuasset::ValueResult<std::uint32_t> inferred =
                libuasset::ofpa_infer_scheme(base);
            if (!inferred) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "OFPA base filename length is neither 21 nor 22", GSection);
            }
            const libuasset::OfpaPackagingScheme scheme =
                static_cast<libuasset::OfpaPackagingScheme>(*inferred);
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

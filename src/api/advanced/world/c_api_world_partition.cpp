// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/cityhash64.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_metadata.h"
#include "world/world_partition_naming.h"
#include "world/world_serialization_internal.h"

namespace {

using libuasset::ActorMetaDataVersion;
using libuasset::Error;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-partition";
constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";
constexpr std::size_t GBase36BufferBytes = 26U;

/** Copies a required UTF-8 argument or reports invalid_argument. */
uasset_status require_text(const char* text, const char* name, uasset_error* error) {
    if (text == nullptr || text[0] == '\0') {
        std::string message = std::string(name) + " is required";
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message.c_str(), GSection);
    }
    return UASSET_OK;
}

/** True when an asset-registry object contains both actor metadata tags. */
bool has_actor_registry_tags(const libuasset::RegistryObjectEntry& object) {
    bool has_class = false;
    bool has_metadata = false;
    for (const libuasset::RegistryTag& tag : object.tags) {
        const std::string key = tag.key.to_utf8();
        if (key == GActorMetaDataClassKey) {
            has_class = true;
        } else if (key == GActorMetaDataKey) {
            has_metadata = true;
        }
    }
    return has_class && has_metadata;
}

} // namespace

uasset_status uasset_ofpa_actor_key_base36(const char* actor_path, char* out_base36,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_base36 == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is required", GSection);
            }
            if (actor_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Actor path is required",
                                    GSection);
            }
            ValueResult<std::string> key = libuasset::ofpa_actor_key_base36(actor_path);
            if (!key) {
                return set_error(error, key.error());
            }
            std::memset(out_base36, 0, GBase36BufferBytes);
            std::memcpy(out_base36, key->data(), key->size());
            out_base36[key->size()] = '\0';
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA key derivation failure");
}

uasset_status uasset_ofpa_actor_path_guid(const char* actor_path, uint32_t out_guid_words[4],
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_guid_words == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output GUID words are required", GSection);
            }
            if (actor_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Actor path is required",
                                    GSection);
            }
            ValueResult<std::array<std::uint32_t, 4>> words =
                libuasset::ofpa_actor_path_guid(actor_path);
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA actor GUID derivation failure");
}

uasset_status uasset_world_partition_guid_base36(const uint32_t guid_words[4], char* out_base36,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (guid_words == nullptr || out_base36 == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "GUID words and output buffer are required", GSection);
            }
            const std::string key = libuasset::world_partition_guid_base36(guid_words);
            std::memset(out_base36, 0, GBase36BufferBytes);
            std::memcpy(out_base36, key.data(), key.size());
            out_base36[key.size()] = '\0';
            return UASSET_OK;
        },
        GSection, "Unexpected GUID Base36 formatting failure");
}

uasset_status uasset_ofpa_actor_package_path(const char* actor_path, const char* mount_point,
                                             const char* package_path, const char* short_name,
                                             uint32_t scheme, uint8_t external_objects,
                                             uasset_string* out_package_path, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_package_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output string is required", GSection);
            }
            const uasset_status actor_check = require_text(actor_path, "Actor path", error);
            if (actor_check != UASSET_OK) {
                return actor_check;
            }
            if (mount_point == nullptr || short_name == nullptr || package_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Mount point, package path and short name are required",
                                    GSection);
            }
            if (scheme > static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Packaging scheme is invalid", GSection);
            }
            const libuasset::OfpaPackagingScheme parsed_scheme =
                external_objects != 0U ? libuasset::OfpaPackagingScheme::reduced
                                       : static_cast<libuasset::OfpaPackagingScheme>(scheme);
            ValueResult<std::string> path = libuasset::ofpa_actor_package_path(
                actor_path, mount_point, package_path, short_name, parsed_scheme,
                external_objects != 0U);
            if (!path) {
                return set_error(error, path.error());
            }
            return make_uasset_string(*path, out_package_path, error);
        },
        GSection, "Unexpected OFPA path formatting failure");
}

uasset_status uasset_ofpa_infer_packaging_scheme(const char* base_filename, uint32_t* out_scheme,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_scheme == nullptr || base_filename == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Filename and output are required", GSection);
            }
            ValueResult<std::uint32_t> scheme = libuasset::ofpa_infer_scheme(base_filename);
            if (!scheme) {
                return set_error(error, scheme.error());
            }
            *out_scheme = *scheme;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA scheme inference failure");
}

uasset_status uasset_ofpa_resolve_packaging_scheme(uint8_t has_stored_scheme,
                                                   uint32_t stored_scheme,
                                                   uint8_t has_release_stream_version,
                                                   int32_t release_stream_version,
                                                   uint8_t converting_to_external,
                                                   uint32_t* out_scheme, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_scheme == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Scheme output is required", GSection);
            }
            if (has_stored_scheme != 0U &&
                stored_scheme > static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Stored packaging scheme value is invalid", GSection);
            }
            uint32_t resolved = 0U;
            if (converting_to_external != 0U) {
                resolved = static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced);
            } else if (has_stored_scheme != 0U) {
                resolved = stored_scheme;
            } else if (has_release_stream_version != 0U &&
                       release_stream_version >=
                           libuasset::custom_version::kUe5ReleaseAddLevelActorPackagingScheme) {
                resolved = static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced);
            } else {
                resolved = static_cast<uint32_t>(libuasset::OfpaPackagingScheme::original);
            }
            *out_scheme = resolved;
            return UASSET_OK;
        },
        GSection, "Unexpected packaging scheme resolution failure");
}

uasset_status uasset_ofpa_content_bundle_prefix(const char* external_actors_root,
                                                const char* container_guid_text,
                                                const char* relative_path,
                                                uasset_string* out_prefix, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_prefix == nullptr || external_actors_root == nullptr ||
                container_guid_text == nullptr || relative_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Prefix inputs and output are required", GSection);
            }
            std::string path(external_actors_root);
            path.append("/ContentBundle/");
            path.append(container_guid_text);
            path.push_back('/');
            path.append(relative_path);
            return make_uasset_string(path, out_prefix, error);
        },
        GSection, "Unexpected content-bundle prefix failure");
}

uasset_status uasset_ofpa_edl_prefix(const char* external_actors_root, const char* edl_guid_text,
                                     const char* object_path_root, const char* relative_path,
                                     uasset_string* out_prefix, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_prefix == nullptr || external_actors_root == nullptr ||
                edl_guid_text == nullptr || object_path_root == nullptr ||
                relative_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Prefix inputs and output are required", GSection);
            }
            std::string path(external_actors_root);
            path.append("/EDL/");
            path.append(edl_guid_text);
            path.push_back('/');
            path.append(object_path_root);
            path.push_back('/');
            path.append(relative_path);
            return make_uasset_string(path, out_prefix, error);
        },
        GSection, "Unexpected EDL prefix failure");
}

uasset_status uasset_world_partition_format_cell_name(
    const char* world_short_name, const char* grid_name, int64_t x, int64_t y, int64_t z,
    uint8_t has_data_layer_hash, uint32_t data_layer_hash, uint8_t has_content_bundle_hash,
    uint32_t content_bundle_hash, uasset_string* out_name, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_name == nullptr || world_short_name == nullptr || grid_name == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Cell name inputs and output are required", GSection);
            }
            const std::string name = libuasset::format_spatial_cell_name(
                world_short_name, grid_name, x, y, z, has_data_layer_hash != 0U, data_layer_hash,
                has_content_bundle_hash != 0U, content_bundle_hash);
            return make_uasset_string(name, out_name, error);
        },
        GSection, "Unexpected cell name formatting failure");
}

uasset_status uasset_world_partition_spatial_cell_guid(const char* grid_name, int64_t x, int64_t y,
                                                       int64_t z, uint32_t data_layer_id,
                                                       uint32_t content_bundle_hash,
                                                       int32_t cell_size, uint32_t* out_guid_words,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (grid_name == nullptr || out_guid_words == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Grid name and output are required", GSection);
            }
            ValueResult<std::array<std::uint32_t, 4>> words = libuasset::spatial_cell_guid(
                grid_name, x, y, z, data_layer_id, content_bundle_hash, cell_size);
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected cell GUID derivation failure");
}

uasset_status uasset_world_partition_guid_cityhash64(const uint32_t* guid_words, uint64_t* out_hash,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (guid_words == nullptr || out_hash == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "GUID words and output are required", GSection);
            }
            *out_hash = libuasset::guid_cityhash64(guid_words);
            return UASSET_OK;
        },
        GSection, "Unexpected GUID CityHash64 failure");
}

uasset_status uasset_world_partition_guid_type_hash(const uint32_t* guid_words, uint32_t* out_hash,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (guid_words == nullptr || out_hash == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "GUID words and output are required", GSection);
            }
            *out_hash = libuasset::guid_type_hash(guid_words);
            return UASSET_OK;
        },
        GSection, "Unexpected GUID GetTypeHash failure");
}

uasset_status uasset_world_partition_runtime_cell_guid(
    const char* cell_name_id, uint32_t data_layer_id, const uint32_t content_bundle_guid_words[4],
    const char* partition_name, int32_t hlod_index, int32_t cell_size, uint32_t* out_guid_words,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (cell_name_id == nullptr || content_bundle_guid_words == nullptr ||
                partition_name == nullptr || out_guid_words == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Cell name, content bundle, partition and output are required",
                                    GSection);
            }
            ValueResult<std::array<std::uint32_t, 4>> words = libuasset::runtime_hash_set_cell_guid(
                cell_name_id, data_layer_id, content_bundle_guid_words, partition_name, hlod_index,
                cell_size);
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected runtime cell GUID derivation failure");
}

uasset_status uasset_ofpa_content_bundle_actor_path(const char* external_actors_root,
                                                    const char* container_guid_text,
                                                    const char* relative_path,
                                                    const char* actor_path, uint32_t scheme,
                                                    uasset_string* out_path, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (external_actors_root == nullptr || container_guid_text == nullptr ||
                relative_path == nullptr || out_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Content bundle path inputs and output are required", GSection);
            }
            const uasset_status actor_check = require_text(actor_path, "Actor path", error);
            if (actor_check != UASSET_OK) {
                return actor_check;
            }
            if (scheme > static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Packaging scheme is invalid", GSection);
            }
            ValueResult<std::string> path = libuasset::ofpa_content_bundle_actor_path(
                external_actors_root, container_guid_text, relative_path, actor_path,
                static_cast<libuasset::OfpaPackagingScheme>(scheme));
            if (!path) {
                return set_error(error, path.error());
            }
            return make_uasset_string(*path, out_path, error);
        },
        GSection, "Unexpected content bundle actor path failure");
}

uasset_status uasset_ofpa_edl_actor_path(const char* external_actors_root,
                                         const char* edl_guid_text, const char* object_path_root,
                                         const char* relative_path, const char* actor_path,
                                         uint32_t scheme, uasset_string* out_path,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (external_actors_root == nullptr || edl_guid_text == nullptr ||
                object_path_root == nullptr || relative_path == nullptr || out_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "EDL path inputs and output are required", GSection);
            }
            const uasset_status actor_check = require_text(actor_path, "Actor path", error);
            if (actor_check != UASSET_OK) {
                return actor_check;
            }
            if (scheme > static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Packaging scheme is invalid", GSection);
            }
            ValueResult<std::string> path = libuasset::ofpa_edl_actor_path(
                external_actors_root, edl_guid_text, object_path_root, relative_path, actor_path,
                static_cast<libuasset::OfpaPackagingScheme>(scheme));
            if (!path) {
                return set_error(error, path.error());
            }
            return make_uasset_string(*path, out_path, error);
        },
        GSection, "Unexpected EDL actor path failure");
}

uasset_status uasset_world_partition_cityhash64(const uint8_t* data, size_t size,
                                                uint64_t* out_hash, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64(bytes);
            return UASSET_OK;
        },
        GSection, "Unexpected CityHash64 failure");
}

uasset_status uasset_world_partition_cityhash64_with_seed(const uint8_t* data, size_t size,
                                                          uint64_t seed, uint64_t* out_hash,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64_with_seed(bytes, seed);
            return UASSET_OK;
        },
        GSection, "Unexpected seeded CityHash64 failure");
}

uasset_status uasset_world_partition_cityhash64_with_seeds(const uint8_t* data, size_t size,
                                                           uint64_t seed0, uint64_t seed1,
                                                           uint64_t* out_hash,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64_with_seeds(bytes, seed0, seed1);
            return UASSET_OK;
        },
        GSection, "Unexpected double-seeded CityHash64 failure");
}

uasset_status
uasset_level_instance_id_hash_policy(const uint8_t* container_id, size_t container_size,
                                     const uint8_t* actor_fname_bytes, size_t actor_fname_size,
                                     const uint8_t* package_short_name_bytes,
                                     size_t package_short_name_size, uint8_t is_game_world,
                                     uint64_t* out_hash, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container_id == nullptr || out_hash == nullptr ||
                (actor_fname_bytes == nullptr && actor_fname_size != 0U) ||
                (package_short_name_bytes == nullptr && package_short_name_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container bytes and output are required", GSection);
            }
            const std::span<const std::uint8_t> container(container_id, container_size);
            const std::span<const std::uint8_t> name =
                actor_fname_bytes == nullptr
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(actor_fname_bytes, actor_fname_size);
            const std::span<const std::uint8_t> package_name =
                package_short_name_bytes == nullptr
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(package_short_name_bytes,
                                                    package_short_name_size);
            *out_hash = libuasset::level_instance_id_hash_policy(container, name, package_name,
                                                                 is_game_world != 0U);
            return UASSET_OK;
        },
        GSection, "Unexpected FLevelInstanceID hash policy failure");
}

uasset_status uasset_level_instance_id_build(
    const uint32_t container_id_words[4], const uint8_t* actor_fname_bytes, size_t actor_fname_size,
    const uint8_t* package_short_name_bytes, size_t package_short_name_size,
    uasset_name_ref actor_name, uasset_name_ref package_short_name, uint8_t is_game_world,
    uasset_level_instance_id* out_id, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container_id_words == nullptr || out_id == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container words and output are required", GSection);
            }
            std::uint8_t container_bytes[16] = {};
            for (std::size_t word = 0U; word < 4U; ++word) {
                for (std::size_t byte = 0U; byte < 4U; ++byte) {
                    container_bytes[word * 4U + byte] = static_cast<std::uint8_t>(
                        (container_id_words[word] >> (byte * 8U)) & 0xFFU);
                }
            }
            std::uint64_t hash = 0U;
            const uasset_status hash_status = uasset_level_instance_id_hash_policy(
                container_bytes, sizeof(container_bytes), actor_fname_bytes, actor_fname_size,
                package_short_name_bytes, package_short_name_size, is_game_world, &hash, error);
            if (hash_status != UASSET_OK) {
                return hash_status;
            }
            uasset_level_instance_id result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.hash = hash;
            for (std::size_t word = 0U; word < 4U; ++word) {
                result.container_id_words[word] = container_id_words[word];
            }
            result.actor_name = actor_name;
            result.package_short_name = package_short_name;
            result.is_game_world = is_game_world != 0U ? 1U : 0U;
            result.has_hash = 1U;
            *out_id = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FLevelInstanceID build failure");
}

uasset_status uasset_level_instance_id_equals(const uasset_level_instance_id* left,
                                              const uasset_level_instance_id* right,
                                              uint8_t* out_equal, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (left == nullptr || right == nullptr || out_equal == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handles and output are required", GSection);
            }
            const auto size_valid = [](const uasset_level_instance_id* value) {
                return value->struct_size == 0U ||
                       value->struct_size >= sizeof(uasset_level_instance_id);
            };
            if (!size_valid(left) || !size_valid(right)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "FLevelInstanceID struct_size is too small", GSection);
            }
            bool equal = left->hash == right->hash &&
                         left->actor_name.index == right->actor_name.index &&
                         left->actor_name.number == right->actor_name.number &&
                         left->package_short_name.index == right->package_short_name.index &&
                         left->package_short_name.number == right->package_short_name.number;
            for (std::size_t word = 0U; word < 4U && equal; ++word) {
                equal = left->container_id_words[word] == right->container_id_words[word];
            }
            *out_equal = equal ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected FLevelInstanceID equality failure");
}

uasset_status uasset_actor_metadata_parse(const char* base64, uasset_actor_metadata** out_metadata,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (base64 == nullptr || out_metadata == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Base64 text and output are required", GSection);
            }
            ValueResult<libuasset::ActorMetaDataParsed> parsed =
                libuasset::parse_actor_metadata_base64(base64);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            uasset_actor_metadata* handle = new uasset_actor_metadata();
            handle->versions = std::move(parsed->versions);
            handle->descriptor = std::move(parsed->descriptor);
            *out_metadata = handle;
            return UASSET_OK;
        },
        GSection, "Unexpected ActorMetaData parse failure");
}

uint32_t uasset_actor_metadata_version_count(const uasset_actor_metadata* metadata) {
    return metadata == nullptr ? 0U : static_cast<uint32_t>(metadata->versions.size());
}

uasset_status uasset_actor_metadata_get_version(const uasset_actor_metadata* metadata,
                                                uint32_t index, uasset_actor_metadata_version* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (metadata == nullptr || out == nullptr || index >= metadata->versions.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            const ActorMetaDataVersion& source = metadata->versions[index];
            uasset_actor_metadata_version result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.key_words[0] = source.key.a;
            result.key_words[1] = source.key.b;
            result.key_words[2] = source.key.c;
            result.key_words[3] = source.key.d;
            result.version = source.version;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected ActorMetaData version read failure");
}

uasset_status uasset_actor_metadata_get_descriptor(const uasset_actor_metadata* metadata,
                                                   const uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (metadata == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GSection);
            }
            *out_data = metadata->descriptor.empty() ? nullptr : metadata->descriptor.data();
            *out_size = metadata->descriptor.size();
            return UASSET_OK;
        },
        GSection, "Unexpected ActorMetaData descriptor read failure");
}

void uasset_actor_metadata_release(uasset_actor_metadata* metadata) {
    delete metadata;
}

uasset_status
uasset_world_partition_descriptor_classify(const uint8_t* descriptor_bytes, size_t descriptor_size,
                                           const uasset_actor_metadata_version* versions,
                                           uint32_t version_count, uint8_t* out_opaque_required,
                                           uasset_string* out_reason, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_opaque_required == nullptr ||
                (descriptor_bytes == nullptr && descriptor_size != 0U) ||
                (versions == nullptr && version_count != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor inputs and output are required", GSection);
            }
            std::vector<ActorMetaDataVersion> parsed;
            parsed.reserve(version_count);
            for (uint32_t index = 0U; index < version_count; ++index) {
                ActorMetaDataVersion entry;
                entry.key.a = versions[index].key_words[0];
                entry.key.b = versions[index].key_words[1];
                entry.key.c = versions[index].key_words[2];
                entry.key.d = versions[index].key_words[3];
                entry.version = versions[index].version;
                parsed.push_back(entry);
            }
            std::string reason;
            const libuasset::Status status =
                libuasset::validate_actor_metadata_versions(parsed, reason);
            if (!status) {
                return set_error(error, status.error());
            }
            if (out_reason != nullptr) {
                const uasset_status string_status = make_uasset_string(reason, out_reason, error);
                if (string_status != UASSET_OK) {
                    return string_status;
                }
            }
            *out_opaque_required = 1U;
            return UASSET_OK;
        },
        GSection, "Unexpected descriptor classification failure");
}

uasset_status uasset_actor_metadata_classify_descriptor(const uasset_actor_metadata* metadata,
                                                        uint8_t* out_opaque_required,
                                                        uasset_string* out_reason,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (metadata == nullptr || out_opaque_required == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Metadata handle and output are required", GSection);
            }
            std::string reason;
            const libuasset::Status status =
                libuasset::validate_actor_metadata_versions(metadata->versions, reason);
            if (!status) {
                return set_error(error, status.error());
            }
            if (out_reason != nullptr) {
                const uasset_status string_status = make_uasset_string(reason, out_reason, error);
                if (string_status != UASSET_OK) {
                    return string_status;
                }
            }
            *out_opaque_required = 1U;
            return UASSET_OK;
        },
        GSection, "Unexpected ActorMetaData descriptor classification failure");
}

uasset_status uasset_package_decode_world_partition_cell_streaming_data(
    const uasset_package* package, const uint8_t* data, size_t size,
    uasset_string* out_package_name, uasset_string* out_world_asset, size_t* out_consumed,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_package_name == nullptr || out_world_asset == nullptr ||
                out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, source.byte_swapped);
            ValueResult<libuasset::WpCellStreamingDataDecoded> decoded =
                libuasset::decode_wp_cell_streaming_data(source, reader);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            OwnedUassetString owned_package_name;
            const uasset_status first =
                make_uasset_string(decoded->package_name, owned_package_name.out(), error);
            if (first != UASSET_OK) {
                return first;
            }
            OwnedUassetString owned_world_asset;
            const uasset_status second =
                make_uasset_string(decoded->world_asset, owned_world_asset.out(), error);
            if (second != UASSET_OK) {
                return second;
            }
            *out_package_name = owned_package_name.release();
            *out_world_asset = owned_world_asset.release();
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected cell streaming data failure");
}

uasset_status uasset_package_get_actor_registry_metadata(const uasset_package* package,
                                                         uint32_t object_index,
                                                         uasset_string* out_class_path,
                                                         uasset_actor_metadata** out_metadata,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_class_path == nullptr || out_metadata == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::AssetRegistrySection& registry = package->package.asset_registry;
            if (object_index >= registry.objects.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Registry object index is out of range", GSection);
            }
            const libuasset::RegistryObjectEntry& object = registry.objects[object_index];
            const libuasset::FString* class_value = nullptr;
            const libuasset::FString* metadata_value = nullptr;
            for (const libuasset::RegistryTag& tag : object.tags) {
                const std::string key = tag.key.to_utf8();
                if (key == GActorMetaDataClassKey) {
                    class_value = &tag.value;
                } else if (key == GActorMetaDataKey) {
                    metadata_value = &tag.value;
                }
            }
            if (class_value == nullptr || metadata_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "ActorMetaData registry tags are absent", GSection);
            }
            ValueResult<libuasset::ActorMetaDataParsed> parsed =
                libuasset::parse_actor_metadata_base64(metadata_value->to_utf8());
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::unique_ptr<uasset_actor_metadata> handle(new uasset_actor_metadata());
            handle->versions = std::move(parsed->versions);
            handle->descriptor = std::move(parsed->descriptor);
            const uasset_status string_status =
                make_uasset_string(class_value->to_utf8(), out_class_path, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_metadata = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry metadata failure");
}

uasset_status uasset_package_find_actor_registry_metadata(
    const uasset_package* package, uint8_t* out_found, uint32_t* out_object_index,
    uasset_string* out_class_path, uasset_actor_metadata** out_metadata, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_found == nullptr || out_object_index == nullptr ||
                out_class_path == nullptr || out_metadata == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::AssetRegistrySection& registry = package->package.asset_registry;
            for (std::uint32_t index = 0U; index < registry.objects.size(); ++index) {
                if (!has_actor_registry_tags(registry.objects[index])) {
                    continue;
                }
                uasset_string class_path = {nullptr, 0U};
                uasset_actor_metadata* metadata = nullptr;
                const uasset_status status = uasset_package_get_actor_registry_metadata(
                    package, index, &class_path, &metadata, error);
                if (status != UASSET_OK) {
                    return status;
                }
                *out_object_index = index;
                *out_class_path = class_path;
                *out_metadata = metadata;
                *out_found = 1U;
                return UASSET_OK;
            }
            *out_found = 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry metadata search failure");
}

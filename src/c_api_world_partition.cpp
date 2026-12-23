#include <libuasset/libuasset_world_partition.h>

#include <array>
#include <cstring>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "cityhash64.h"
#include "package.h"
#include "package_tables.h"
#include "world_partition_descriptor.h"
#include "world_partition_metadata.h"
#include "world_partition_naming.h"

namespace {

using libuasset::ActorMetaDataVersion;
using libuasset::Error;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-partition";
constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";
constexpr std::size_t GBase36BufferBytes = 26U;

/** Copies a required UTF-8 argument or reports invalid_argument. */
lu_status require_text(const char* text, const char* name, lu_error* error) {
    if (text == nullptr || text[0] == '\0') {
        std::string message = std::string(name) + " is required";
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, message.c_str(), GSection);
    }
    return LU_OK;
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

lu_status lu_ofpa_actor_key_base36(const char* actor_path, char* out_base36, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_base36 == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is required", GSection);
            }
            const lu_status checked = require_text(actor_path, "Actor path", error);
            if (checked != LU_OK) {
                return checked;
            }
            ValueResult<std::string> key = libuasset::ofpa_actor_key_base36(actor_path);
            if (!key) {
                return set_error(error, key.error());
            }
            std::memset(out_base36, 0, GBase36BufferBytes);
            std::memcpy(out_base36, key->data(), key->size());
            out_base36[key->size()] = '\0';
            return LU_OK;
        },
        GSection, "Unexpected OFPA key derivation failure");
}

lu_status lu_ofpa_actor_path_guid(const char* actor_path, uint32_t out_guid_words[4],
                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_guid_words == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Output GUID words are required", GSection);
            }
            const lu_status checked = require_text(actor_path, "Actor path", error);
            if (checked != LU_OK) {
                return checked;
            }
            ValueResult<std::array<std::uint32_t, 4>> words =
                libuasset::ofpa_actor_path_guid(actor_path);
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            return LU_OK;
        },
        GSection, "Unexpected OFPA actor GUID derivation failure");
}

lu_status lu_world_partition_guid_base36(const uint32_t guid_words[4], char* out_base36,
                                         lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (guid_words == nullptr || out_base36 == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "GUID words and output buffer are required", GSection);
            }
            const std::string key = libuasset::world_partition_guid_base36(guid_words);
            std::memset(out_base36, 0, GBase36BufferBytes);
            std::memcpy(out_base36, key.data(), key.size());
            out_base36[key.size()] = '\0';
            return LU_OK;
        },
        GSection, "Unexpected GUID Base36 formatting failure");
}

lu_status lu_ofpa_actor_package_path(const char* actor_path, const char* mount_point,
                                     const char* package_path, const char* short_name,
                                     uint32_t scheme, uint8_t external_objects,
                                     lu_string* out_package_path, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_package_path == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Output string is required", GSection);
            }
            const lu_status actor_check = require_text(actor_path, "Actor path", error);
            if (actor_check != LU_OK) {
                return actor_check;
            }
            if (mount_point == nullptr || short_name == nullptr || package_path == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Mount point, package path and short name are required",
                                    GSection);
            }
            if (scheme > static_cast<uint32_t>(libuasset::OfpaPackagingScheme::reduced)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Packaging scheme is invalid", GSection);
            }
            const libuasset::OfpaPackagingScheme parsed_scheme =
                external_objects != 0U
                    ? libuasset::OfpaPackagingScheme::reduced
                    : static_cast<libuasset::OfpaPackagingScheme>(scheme);
            ValueResult<std::string> path = libuasset::ofpa_actor_package_path(
                actor_path, mount_point, package_path, short_name, parsed_scheme,
                external_objects != 0U);
            if (!path) {
                return set_error(error, path.error());
            }
            return make_lu_string(*path, out_package_path, error);
        },
        GSection, "Unexpected OFPA path formatting failure");
}

lu_status lu_ofpa_infer_packaging_scheme(const char* base_filename, uint32_t* out_scheme,
                                         lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_scheme == nullptr || base_filename == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Filename and output are required", GSection);
            }
            ValueResult<std::uint32_t> scheme =
                libuasset::ofpa_infer_scheme(base_filename);
            if (!scheme) {
                return set_error(error, scheme.error());
            }
            *out_scheme = *scheme;
            return LU_OK;
        },
        GSection, "Unexpected OFPA scheme inference failure");
}

lu_status lu_ofpa_content_bundle_prefix(const char* external_actors_root,
                                        const char* container_guid_text,
                                        const char* relative_path, lu_string* out_prefix,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_prefix == nullptr || external_actors_root == nullptr ||
                container_guid_text == nullptr || relative_path == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Prefix inputs and output are required", GSection);
            }
            std::string path(external_actors_root);
            path.append("/ContentBundle/");
            path.append(container_guid_text);
            path.push_back('/');
            path.append(relative_path);
            return make_lu_string(path, out_prefix, error);
        },
        GSection, "Unexpected content-bundle prefix failure");
}

lu_status lu_ofpa_edl_prefix(const char* external_actors_root, const char* edl_guid_text,
                             const char* object_path_root, const char* relative_path,
                             lu_string* out_prefix, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_prefix == nullptr || external_actors_root == nullptr || edl_guid_text == nullptr ||
                object_path_root == nullptr || relative_path == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Prefix inputs and output are required", GSection);
            }
            std::string path(external_actors_root);
            path.append("/EDL/");
            path.append(edl_guid_text);
            path.push_back('/');
            path.append(object_path_root);
            path.push_back('/');
            path.append(relative_path);
            return make_lu_string(path, out_prefix, error);
        },
        GSection, "Unexpected EDL prefix failure");
}

lu_status lu_world_partition_format_cell_name(
    const char* world_short_name, const char* grid_name, int64_t x, int64_t y, int64_t z,
    uint8_t has_data_layer_hash, uint32_t data_layer_hash, uint8_t has_content_bundle_hash,
    uint32_t content_bundle_hash, lu_string* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_name == nullptr || world_short_name == nullptr || grid_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Cell name inputs and output are required", GSection);
            }
            const std::string name = libuasset::format_spatial_cell_name(
                world_short_name, grid_name, x, y, z, has_data_layer_hash != 0U,
                data_layer_hash, has_content_bundle_hash != 0U, content_bundle_hash);
            return make_lu_string(name, out_name, error);
        },
        GSection, "Unexpected cell name formatting failure");
}

lu_status lu_world_partition_spatial_cell_guid(
    const char* grid_name, int64_t x, int64_t y, int64_t z, uint32_t data_layer_id,
    uint32_t content_bundle_hash, int32_t cell_size, uint32_t* out_guid_words, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (grid_name == nullptr || out_guid_words == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Grid name and output are required", GSection);
            }
            ValueResult<std::array<std::uint32_t, 4>> words =
                libuasset::spatial_cell_guid(grid_name, x, y, z, data_layer_id,
                                             content_bundle_hash, cell_size);
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            return LU_OK;
        },
        GSection, "Unexpected cell GUID derivation failure");
}

lu_status lu_world_partition_guid_cityhash64(const uint32_t* guid_words, uint64_t* out_hash,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (guid_words == nullptr || out_hash == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "GUID words and output are required", GSection);
            }
            *out_hash = libuasset::guid_cityhash64(guid_words);
            return LU_OK;
        },
        GSection, "Unexpected GUID CityHash64 failure");
}

lu_status lu_world_partition_cityhash64(const uint8_t* data, size_t size, uint64_t* out_hash,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64(bytes);
            return LU_OK;
        },
        GSection, "Unexpected CityHash64 failure");
}

lu_status lu_world_partition_cityhash64_with_seed(const uint8_t* data, size_t size, uint64_t seed,
                                                  uint64_t* out_hash, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64_with_seed(bytes, seed);
            return LU_OK;
        },
        GSection, "Unexpected seeded CityHash64 failure");
}

lu_status lu_world_partition_cityhash64_with_seeds(const uint8_t* data, size_t size,
                                                   uint64_t seed0, uint64_t seed1,
                                                   uint64_t* out_hash, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_hash == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out_hash = libuasset::cityhash64_with_seeds(bytes, seed0, seed1);
            return LU_OK;
        },
        GSection, "Unexpected double-seeded CityHash64 failure");
}

lu_status lu_actor_metadata_parse(const char* base64, lu_actor_metadata** out_metadata,
                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (base64 == nullptr || out_metadata == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Base64 text and output are required", GSection);
            }
            ValueResult<libuasset::ActorMetaDataParsed> parsed =
                libuasset::parse_actor_metadata_base64(base64);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            lu_actor_metadata* handle = new lu_actor_metadata();
            handle->versions = std::move(parsed->versions);
            handle->descriptor = std::move(parsed->descriptor);
            *out_metadata = handle;
            return LU_OK;
        },
        GSection, "Unexpected ActorMetaData parse failure");
}

uint32_t lu_actor_metadata_version_count(const lu_actor_metadata* metadata) {
    return metadata == nullptr ? 0U : static_cast<uint32_t>(metadata->versions.size());
}

lu_status lu_actor_metadata_get_version(const lu_actor_metadata* metadata, uint32_t index,
                                        lu_actor_metadata_version* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (metadata == nullptr || out == nullptr || index >= metadata->versions.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            const ActorMetaDataVersion& source = metadata->versions[index];
            lu_actor_metadata_version result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.key_words[0] = source.key.a;
            result.key_words[1] = source.key.b;
            result.key_words[2] = source.key.c;
            result.key_words[3] = source.key.d;
            result.version = source.version;
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected ActorMetaData version read failure");
}

lu_status lu_actor_metadata_get_descriptor(const lu_actor_metadata* metadata,
                                           const uint8_t** out_data, size_t* out_size,
                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (metadata == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GSection);
            }
            *out_data = metadata->descriptor.empty() ? nullptr : metadata->descriptor.data();
            *out_size = metadata->descriptor.size();
            return LU_OK;
        },
        GSection, "Unexpected ActorMetaData descriptor read failure");
}

void lu_actor_metadata_release(lu_actor_metadata* metadata) {
    delete metadata;
}

lu_status lu_world_partition_descriptor_classify(
    const uint8_t* descriptor_bytes, size_t descriptor_size,
    const lu_actor_metadata_version* versions, uint32_t version_count,
    uint8_t* out_opaque_required, lu_string* out_reason, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_opaque_required == nullptr ||
                (descriptor_bytes == nullptr && descriptor_size != 0U) ||
                (versions == nullptr && version_count != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
                const lu_status string_status = make_lu_string(reason, out_reason, error);
                if (string_status != LU_OK) {
                    return string_status;
                }
            }
            *out_opaque_required = 1U;
            return LU_OK;
        },
        GSection, "Unexpected descriptor classification failure");
}

lu_status lu_actor_metadata_classify_descriptor(const lu_actor_metadata* metadata,
                                                uint8_t* out_opaque_required,
                                                lu_string* out_reason, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (metadata == nullptr || out_opaque_required == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Metadata handle and output are required", GSection);
            }
            std::string reason;
            const libuasset::Status status =
                libuasset::validate_actor_metadata_versions(metadata->versions, reason);
            if (!status) {
                return set_error(error, status.error());
            }
            if (out_reason != nullptr) {
                const lu_status string_status = make_lu_string(reason, out_reason, error);
                if (string_status != LU_OK) {
                    return string_status;
                }
            }
            *out_opaque_required = 1U;
            return LU_OK;
        },
        GSection, "Unexpected ActorMetaData descriptor classification failure");
}

lu_status lu_package_decode_world_partition_cell_streaming_data(
    const lu_package* package, const uint8_t* data, size_t size, lu_string* out_package_name,
    lu_string* out_world_asset, size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_package_name == nullptr || out_world_asset == nullptr ||
                out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, source.byte_swapped);
            libuasset::ParseLimits limits = source.limits;
            ValueResult<libuasset::FString> package_name = reader.read_fstring(limits);
            if (!package_name) {
                return set_error(error, package_name.error());
            }
            const libuasset::VersionView versions(source.summary.versions,
                                                  source.summary.custom_versions);
            libuasset::Diagnostics diagnostics;
            ValueResult<libuasset::SoftObjectPath> world_asset = libuasset::read_soft_object_path(
                reader, versions, source.names, limits, diagnostics);
            if (!world_asset) {
                return set_error(error, world_asset.error());
            }
            const std::string package_utf8 = package_name->to_utf8();
            const std::string asset_utf8 =
                libuasset::c_api_detail::format_soft_object_path(source, *world_asset);
            const lu_status first = make_lu_string(package_utf8, out_package_name, error);
            if (first != LU_OK) {
                return first;
            }
            const lu_status second = make_lu_string(asset_utf8, out_world_asset, error);
            if (second != LU_OK) {
                lu_string_release(out_package_name);
                return second;
            }
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected cell streaming data failure");
}

lu_status lu_package_get_actor_registry_metadata(const lu_package* package,
                                                 uint32_t object_index,
                                                 lu_string* out_class_path,
                                                 lu_actor_metadata** out_metadata,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_class_path == nullptr || out_metadata == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::AssetRegistrySection& registry =
                package->package.asset_registry;
            if (object_index >= registry.objects.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "ActorMetaData registry tags are absent", GSection);
            }
            ValueResult<libuasset::ActorMetaDataParsed> parsed =
                libuasset::parse_actor_metadata_base64(metadata_value->to_utf8());
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            lu_actor_metadata* handle = new lu_actor_metadata();
            handle->versions = std::move(parsed->versions);
            handle->descriptor = std::move(parsed->descriptor);
            const lu_status string_status =
                make_lu_string(class_value->to_utf8(), out_class_path, error);
            if (string_status != LU_OK) {
                delete handle;
                return string_status;
            }
            *out_metadata = handle;
            return LU_OK;
        },
        GSection, "Unexpected actor registry metadata failure");
}

lu_status lu_package_find_actor_registry_metadata(
    const lu_package* package, uint8_t* out_found, uint32_t* out_object_index,
    lu_string* out_class_path, lu_actor_metadata** out_metadata, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_found == nullptr || out_object_index == nullptr ||
                out_class_path == nullptr || out_metadata == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::AssetRegistrySection& registry =
                package->package.asset_registry;
            for (std::uint32_t index = 0U; index < registry.objects.size(); ++index) {
                if (!has_actor_registry_tags(registry.objects[index])) {
                    continue;
                }
                lu_string class_path = {nullptr, 0U};
                lu_actor_metadata* metadata = nullptr;
                const lu_status status = lu_package_get_actor_registry_metadata(
                    package, index, &class_path, &metadata, error);
                if (status != LU_OK) {
                    return status;
                }
                *out_object_index = index;
                *out_class_path = class_path;
                *out_metadata = metadata;
                *out_found = 1U;
                return LU_OK;
            }
            *out_found = 0U;
            return LU_OK;
        },
        GSection, "Unexpected actor registry metadata search failure");
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

#include "api/advanced/property/soft_path_decode_internal.h"
#include "package/package.h"
#include "package/package_export_metadata.h"

#include "api/common/c_api_diagnostic_detail.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/**
 * Resolves a metadata NameRef to a UTF-8 string.
 *
 * @param package Package providing the name table.
 * @param reference Name reference to resolve.
 * @param out Receives the resolved string.
 * @return Empty Status on success or malformed_structure Error.
 */
libuasset::Status resolve_metadata_name(const libuasset::Package& package,
                                        const libuasset::NameRef& reference, std::string& out) {
    libuasset::ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    out = std::move(*resolved);
    return {};
}

/**
 * Returns a human-readable trailer access-mode name.
 *
 * @param access_mode Raw trailer access mode byte.
 * @return Static display string.
 */
const char* trailer_access_mode_name(std::uint8_t access_mode) {
    switch (access_mode) {
    case 0U:
        return "Local";
    case 1U:
        return "Referenced";
    case 2U:
        return "Virtualized";
    default:
        return "Unknown";
    }
}

/**
 * Converts a private extraction state to the public metadata state value.
 *
 * @param state Private extraction state.
 * @return Public uasset_metadata_state value.
 */
std::uint8_t export_metadata_state(libuasset::ExportMetadataState state) {
    switch (state) {
    case libuasset::ExportMetadataState::absent:
        return static_cast<std::uint8_t>(UASSET_METADATA_ABSENT);
    case libuasset::ExportMetadataState::present:
        return static_cast<std::uint8_t>(UASSET_METADATA_PRESENT);
    case libuasset::ExportMetadataState::unsupported:
        return static_cast<std::uint8_t>(UASSET_METADATA_UNSUPPORTED);
    case libuasset::ExportMetadataState::unavailable:
        return static_cast<std::uint8_t>(UASSET_METADATA_UNAVAILABLE);
    }
    return static_cast<std::uint8_t>(UASSET_METADATA_UNAVAILABLE);
}

} // namespace

extern "C" {

uint32_t uasset_package_asset_registry_object_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.asset_registry.objects.size());
}

uasset_status uasset_package_get_asset_registry_object(uasset_package* package, uint32_t index,
                                                       uasset_string* out_object_path,
                                                       uasset_string* out_class_name,
                                                       uint32_t* out_tag_count,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected asset registry object read failure",
        [&]() -> uasset_status {
            if (package == nullptr || out_object_path == nullptr || out_class_name == nullptr ||
                out_tag_count == nullptr || out_object_path == out_class_name) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output pointers must be non-NULL and distinct");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (index >= objects.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry object index is out of range");
            }
            const libuasset::RegistryObjectEntry& entry = objects[index];
            const std::string path = entry.object_path.to_utf8();
            const std::string class_name = entry.object_class_name.to_utf8();
            OwnedUassetString path_result;
            OwnedUassetString class_result;
            const uasset_status path_status = make_uasset_string(path, path_result.out(), error);
            if (path_status != UASSET_OK) {
                return path_status;
            }
            const uasset_status class_status =
                make_uasset_string(class_name, class_result.out(), error);
            if (class_status != UASSET_OK) {
                return class_status;
            }
            *out_object_path = path_result.release();
            *out_class_name = class_result.release();
            *out_tag_count = static_cast<uint32_t>(entry.tags.size());
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_asset_registry_tag(uasset_package* package, uint32_t object_index,
                                                    uint32_t tag_index, uasset_string* out_key,
                                                    uasset_string* out_value, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected asset registry tag read failure",
        [&]() -> uasset_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (object_index >= objects.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry object index is out of range");
            }
            const std::vector<libuasset::RegistryTag>& tags = objects[object_index].tags;
            if (tag_index >= tags.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry tag index is out of range");
            }
            const std::string key = tags[tag_index].key.to_utf8();
            const std::string value = tags[tag_index].value.to_utf8();
            return make_uasset_strings({{&key, out_key}, {&value, out_value}}, error);
        });
}

uasset_status uasset_asset_registry_describe_extra_dependency_flags(uint32_t flags,
                                                                    uasset_string* out_flags,
                                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected extra dependency flag formatting failure",
        [&]() -> uasset_status {
            if (out_flags == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output string must be non-NULL");
            }
            std::string names;
            if (flags == 0U) {
                names = "None";
            } else {
                const std::uint32_t build = UASSET_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_BUILD;
                const std::uint32_t propagate =
                    UASSET_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_PROPAGATE_MANAGE;
                if ((flags & build) != 0U) {
                    names += "Build";
                }
                if ((flags & propagate) != 0U) {
                    if (!names.empty()) {
                        names += ", ";
                    }
                    names += "PropagateManage";
                }
                const std::uint32_t unknown = flags & ~(build | propagate);
                if (unknown != 0U) {
                    if (!names.empty()) {
                        names += ", ";
                    }
                    char buffer[24] = {0};
                    std::snprintf(buffer, sizeof(buffer), "UNKNOWN_0x%08X", unknown);
                    names += buffer;
                }
            }
            return make_uasset_string(names, out_flags, error);
        });
}

uint32_t uasset_package_asset_registry_extra_dependency_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(
                     package->package.asset_registry.dependency.extra_package_dependencies.size());
}

uasset_status uasset_package_get_asset_registry_extra_dependency(uasset_package* package,
                                                                 uint32_t index,
                                                                 uasset_name_ref* out_name,
                                                                 uint32_t* out_flags,
                                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected extra dependency read failure",
        [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr || out_flags == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ExtraPackageDependency>& dependencies =
                package->package.asset_registry.dependency.extra_package_dependencies;
            if (index >= dependencies.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Extra dependency index is out of range");
            }
            const libuasset::ExtraPackageDependency& dependency = dependencies[index];
            out_name->index = dependency.name.index;
            out_name->number = dependency.name.number;
            *out_flags = dependency.flags;
            return UASSET_OK;
        });
}

uint32_t uasset_package_metadata_object_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.metadata.object_entries.size());
}

uasset_status uasset_package_get_metadata_object(uasset_package* package, uint32_t index,
                                                 uasset_string* out_object_path,
                                                 uint32_t* out_tag_count, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (package == nullptr || out_object_path == nullptr || out_tag_count == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const std::string path =
                libuasset::format_soft_object_path(package->package, entries[index].object_path);
            const uasset_status status = make_uasset_string(path, out_object_path, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_tag_count = static_cast<uint32_t>(entries[index].tags.size());
            return UASSET_OK;
        },
        "metadata-sections", "Unexpected metadata object read failure");
}

uasset_status uasset_package_get_metadata_object_key(uasset_package* package, uint32_t index,
                                                     uasset_soft_path_decoded* out_key,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and metadata object key output must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const libuasset::MetadataObjectEntry& entry = entries[index];
            const libuasset::VersionView versions(package->package.summary.versions,
                                                  package->package.summary.custom_versions);
            uasset_soft_path_decoded result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            const uasset_status status = libuasset::c_api_detail::export_soft_path_decoded(
                package->package, entry.object_path, entry.soft_object_path_index, versions, result,
                error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_key = result;
            return UASSET_OK;
        },
        "metadata-sections", "Unexpected metadata object key failure");
}

uasset_status uasset_package_get_metadata_object_tag(uasset_package* package, uint32_t object_index,
                                                     uint32_t tag_index, uasset_string* out_key,
                                                     uasset_string* out_value,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (object_index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const std::vector<libuasset::MetadataTag>& tags = entries[object_index].tags;
            if (tag_index >= tags.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata tag index is out of range");
            }
            std::string key;
            const libuasset::Status status =
                resolve_metadata_name(package->package, tags[tag_index].key, key);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            const std::string value = tags[tag_index].value.to_utf8();
            return make_uasset_strings({{&key, out_key}, {&value, out_value}}, error);
        },
        "metadata-sections", "Unexpected metadata tag read failure");
}

uint32_t uasset_package_metadata_root_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.metadata.root_entries.size());
}

uasset_status uasset_package_get_metadata_root(uasset_package* package, uint32_t index,
                                               uasset_string* out_key, uasset_string* out_value,
                                               uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataRootEntry>& entries =
                package->package.metadata.root_entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata root index is out of range");
            }
            std::string key;
            const libuasset::Status status =
                resolve_metadata_name(package->package, entries[index].key, key);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            const std::string value = entries[index].value.to_utf8();
            return make_uasset_strings({{&key, out_key}, {&value, out_value}}, error);
        },
        "metadata-sections", "Unexpected metadata root read failure");
}

uint32_t uasset_package_searchable_name_entry_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.searchable_names.entries.size());
}

uasset_status uasset_package_get_searchable_name_entry(uasset_package* package,
                                                       uint32_t entry_index,
                                                       int32_t* out_package_index,
                                                       uint32_t* out_name_count,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected searchable name entry failure",
        [&]() -> uasset_status {
            if (package == nullptr || out_package_index == nullptr || out_name_count == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Searchable name entry index is out of range");
            }
            *out_package_index = entries[entry_index].package_index;
            *out_name_count = static_cast<uint32_t>(entries[entry_index].names.size());
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_searchable_name(uasset_package* package, uint32_t entry_index,
                                                 uint32_t name_index, uasset_string* out_name,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected searchable name failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size() || name_index >= entries[entry_index].names.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Searchable name index is out of range");
            }
            libuasset::ValueResult<std::string> resolved = libuasset::resolve_name_ref(
                package->package, entries[entry_index].names[name_index]);
            if (!resolved) {
                set_error(error, resolved.error());
                return status_from_category(resolved.error().category);
            }
            return make_uasset_string(*resolved, out_name, error);
        });
}

uint32_t uasset_package_thumbnail_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.thumbnails.entries.size());
}

uasset_status uasset_package_get_thumbnail(uasset_package* package, uint32_t index,
                                           uasset_thumbnail_info* out_info,
                                           uasset_string* out_object_class_name,
                                           uasset_string* out_object_path, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected thumbnail read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_object_class_name == nullptr ||
                out_object_path == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ThumbnailTableEntry>& entries =
                package->package.thumbnails.entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Thumbnail index is out of range");
            }
            const libuasset::ThumbnailTableEntry& entry = entries[index];
            const std::string class_name = entry.object_class_name.to_utf8();
            const std::string object_path = entry.object_path_without_package_name.to_utf8();
            uasset_thumbnail_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_thumbnail_info));
            staged_info.width = entry.thumbnail.width;
            staged_info.height = entry.thumbnail.height;
            staged_info.is_jpeg = entry.thumbnail.is_jpeg ? 1U : 0U;
            staged_info.original_file_offset = entry.original_file_offset;
            staged_info.compressed_size =
                static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
            staged_info.payload_offset = entry.original_payload_offset;
            const uasset_status status = make_uasset_strings(
                {{&class_name, out_object_class_name}, {&object_path, out_object_path}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_world_tile_info(uasset_package* package,
                                                 uasset_world_tile_info* out_info,
                                                 uasset_string* out_layer_name,
                                                 uasset_string* out_parent_tile_package_name,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected world tile read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_layer_name == nullptr ||
                out_parent_tile_package_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::WorldTileInfoSection& section = package->package.world_tile_info;
            uasset_world_tile_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_world_tile_info));
            staged_info.present = section.present ? 1U : 0U;
            std::string layer_name;
            std::string parent_tile;
            if (section.present) {
                const libuasset::WorldTileInfo& info = section.info;
                staged_info.position_x = info.position_x;
                staged_info.position_y = info.position_y;
                staged_info.position_z = info.position_z;
                for (std::size_t index = 0; index < info.bounds.size(); ++index) {
                    staged_info.bounds[index] = info.bounds[index];
                }
                staged_info.layer_reserved0 = info.layer.reserved0;
                staged_info.layer_reserved1_x = info.layer.reserved1_x;
                staged_info.layer_reserved1_y = info.layer.reserved1_y;
                staged_info.layer_streaming_distance = info.layer.streaming_distance;
                staged_info.z_order = info.z_order;
                staged_info.lod_count = static_cast<std::uint32_t>(info.lod_info.size());
                staged_info.hide_in_tile_view = info.hide_in_tile_view ? 1U : 0U;
                staged_info.layer_distance_streaming_enabled =
                    info.layer.distance_streaming_enabled ? 1U : 0U;
                layer_name = info.layer.name.to_utf8();
                parent_tile = info.parent_tile_package_name.to_utf8();
            }
            const uasset_status status = make_uasset_strings(
                {{&layer_name, out_layer_name}, {&parent_tile, out_parent_tile_package_name}},
                error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_world_tile_lod(uasset_package* package, uint32_t index,
                                                uasset_world_tile_lod_info* out_info,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected world tile LOD failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const libuasset::WorldTileInfoSection& section = package->package.world_tile_info;
            if (!section.present || index >= section.info.lod_info.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "World tile LOD index is out of range or absent");
            }
            const libuasset::WorldTileLodInfo& lod = section.info.lod_info[index];
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_world_tile_lod_info));
            out_info->relative_streaming_distance = lod.relative_streaming_distance;
            out_info->reserved0 = lod.reserved0;
            out_info->reserved1 = lod.reserved1;
            out_info->reserved2 = lod.reserved2;
            out_info->reserved3 = lod.reserved3;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_trailer_info(uasset_package* package,
                                              uasset_trailer_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected trailer info failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_trailer_info));
            out_info->present = trailer.present ? 1U : 0U;
            if (trailer.present) {
                out_info->version = trailer.version;
                out_info->num_payloads = trailer.num_payloads;
                out_info->header_length = trailer.header_length;
                out_info->entry_count = static_cast<std::uint32_t>(trailer.entries.size());
                out_info->payloads_data_length = trailer.payloads_data_length;
                out_info->trailer_length = trailer.trailer_length;
                out_info->offset = trailer.offset;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_trailer_entry(uasset_package* package, uint32_t index,
                                               uasset_trailer_entry_info* out_info,
                                               uasset_string* out_access_mode_name,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected trailer entry failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_access_mode_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            if (!trailer.present || index >= trailer.entries.size()) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Trailer entry index is out of range or trailer is absent");
            }
            const libuasset::TrailerLookupEntry& entry = trailer.entries[index];
            const std::string mode_name = trailer_access_mode_name(entry.access_mode);
            uasset_trailer_entry_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_trailer_entry_info));
            staged_info.flags = entry.flags;
            staged_info.filter_flags = entry.filter_flags;
            staged_info.access_mode = entry.access_mode;
            staged_info.offset_in_file = entry.offset_in_file;
            staged_info.compressed_size = entry.compressed_size;
            staged_info.raw_size = entry.raw_size;
            std::memcpy(staged_info.identifier, entry.identifier.data(), entry.identifier.size());
            const uasset_status status = make_uasset_string(mode_name, out_access_mode_name, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_export_metadata(uasset_package* package, uint32_t export_index,
                                                 uasset_export_metadata* out_metadata,
                                                 uasset_string* out_parent_class,
                                                 uasset_string* out_generated_class,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected export metadata failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr || out_parent_class == nullptr ||
                out_generated_class == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            if (export_index >= p.exports.entries().size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export index is out of range");
            }
            const libuasset::ExportClassMetadata extracted =
                libuasset::extract_export_class_metadata(p, export_index);
            uasset_export_metadata staged{};
            staged.struct_size = static_cast<std::uint32_t>(sizeof(uasset_export_metadata));
            staged.parent_class_state = export_metadata_state(extracted.parent_class_state);
            staged.generated_class_state = export_metadata_state(extracted.generated_class_state);
            const uasset_status status =
                make_uasset_strings({{&extracted.parent_class_path, out_parent_class},
                                     {&extracted.generated_class_path, out_generated_class}},
                                    error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = staged;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_diagnostic_detail(uasset_package* package, uint32_t index,
                                                   uasset_diagnostic_info* out_info,
                                                   uasset_string* out_category,
                                                   uasset_string* out_section,
                                                   uasset_string* out_message,
                                                   uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected diagnostic detail failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_category == nullptr ||
                out_section == nullptr || out_message == nullptr || out_category == out_section ||
                out_category == out_message || out_section == out_message) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output pointers must be non-NULL and distinct");
            }
            const std::vector<libuasset::Diagnostic>& diagnostics =
                package->package.diagnostics.items();
            if (index >= diagnostics.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Diagnostic index is out of range");
            }
            const libuasset::Diagnostic& diagnostic = diagnostics[index];
            const uasset_diagnostic_info staged_info = make_diagnostic_info(diagnostic);
            const std::string category(libuasset::error_category_name(diagnostic.category));
            const std::string message = diagnostic.message;
            uasset_string staged_category{};
            uasset_string staged_section{};
            uasset_string staged_message{};
            const uasset_status status =
                make_uasset_strings({{&category, &staged_category},
                                     {&diagnostic.section, &staged_section},
                                     {&message, &staged_message}},
                                    error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = staged_info;
            *out_category = staged_category;
            *out_section = staged_section;
            *out_message = staged_message;
            return UASSET_OK;
        });
}

} // extern "C"

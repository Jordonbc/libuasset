#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <utility>

#include "core/versioning.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/soft_path_decoded_internal.h"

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
 * Extracts a single object reference property from a tagged property stream.
 *
 * @param package Package containing names and tables for reference resolution.
 * @param stream Parsed tagged property stream.
 * @param stream_bytes Bytes that were parsed.
 * @param property_name Property FName to locate.
 * @param out_state Receives the metadata state.
 * @param out_path Receives the resolved object path when present.
 */
void extract_reference_property(const libuasset::Package& package,
                                const libuasset::TaggedPropertyStream& stream,
                                std::span<const std::uint8_t> stream_bytes,
                                std::string_view property_name, std::uint8_t& out_state,
                                std::string& out_path) {
    for (const libuasset::TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator || tag.name_text != property_name) {
            continue;
        }
        if (tag.skipped_serialize) {
            out_state = static_cast<std::uint8_t>(LU_METADATA_ABSENT);
            return;
        }
        if (tag.has_binary_or_native_serialize ||
            (tag.root_type_name != "ObjectProperty" && tag.root_type_name != "ClassProperty")) {
            out_state = static_cast<std::uint8_t>(LU_METADATA_UNSUPPORTED);
            return;
        }
        if (!tag.has_value_bytes || tag.value_size != 4U ||
            tag.value_offset > stream_bytes.size() || stream_bytes.size() - tag.value_offset < 4U) {
            out_state = static_cast<std::uint8_t>(LU_METADATA_UNSUPPORTED);
            return;
        }
        const std::uint8_t* value = stream_bytes.data() + tag.value_offset;
        std::uint32_t raw = 0U;
        if (package.byte_swapped) {
            raw = (static_cast<std::uint32_t>(value[0]) << 24U) |
                  (static_cast<std::uint32_t>(value[1]) << 16U) |
                  (static_cast<std::uint32_t>(value[2]) << 8U) |
                  static_cast<std::uint32_t>(value[3]);
        } else {
            raw = static_cast<std::uint32_t>(value[0]) |
                  (static_cast<std::uint32_t>(value[1]) << 8U) |
                  (static_cast<std::uint32_t>(value[2]) << 16U) |
                  (static_cast<std::uint32_t>(value[3]) << 24U);
        }
        const std::int32_t package_index = static_cast<std::int32_t>(raw);
        if (package_index == 0) {
            out_state = static_cast<std::uint8_t>(LU_METADATA_PRESENT);
            out_path.clear();
            return;
        }
        libuasset::ValueResult<std::string> resolved =
            libuasset::resolve_object_path(package, package_index);
        if (!resolved) {
            out_state = static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE);
            return;
        }
        out_state = static_cast<std::uint8_t>(LU_METADATA_PRESENT);
        out_path = std::move(*resolved);
        return;
    }
    out_state = static_cast<std::uint8_t>(LU_METADATA_ABSENT);
}

/**
 * Sets both class metadata states on a staged export metadata result.
 */
void set_export_class_state(lu_export_metadata& metadata, std::uint8_t state) {
    metadata.parent_class_state = state;
    metadata.generated_class_state = state;
}

} // namespace

extern "C" {

uint32_t lu_package_asset_registry_object_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.asset_registry.objects.size());
}

lu_status lu_package_get_asset_registry_object(lu_package* package, uint32_t index,
                                               lu_string* out_object_path,
                                               lu_string* out_class_name, uint32_t* out_tag_count,
                                               lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected asset registry object read failure",
        [&]() -> lu_status {
            if (package == nullptr || out_object_path == nullptr || out_class_name == nullptr ||
                out_tag_count == nullptr || out_object_path == out_class_name) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output pointers must be non-NULL and distinct");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (index >= objects.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry object index is out of range");
            }
            const libuasset::RegistryObjectEntry& entry = objects[index];
            const std::string path = entry.object_path.to_utf8();
            const std::string class_name = entry.object_class_name.to_utf8();
            OwnedLuString path_result;
            OwnedLuString class_result;
            const lu_status path_status = make_lu_string(path, path_result.out(), error);
            if (path_status != LU_OK) {
                return path_status;
            }
            const lu_status class_status = make_lu_string(class_name, class_result.out(), error);
            if (class_status != LU_OK) {
                return class_status;
            }
            *out_object_path = path_result.release();
            *out_class_name = class_result.release();
            *out_tag_count = static_cast<uint32_t>(entry.tags.size());
            return LU_OK;
        });
}

lu_status lu_package_get_asset_registry_tag(lu_package* package, uint32_t object_index,
                                            uint32_t tag_index, lu_string* out_key,
                                            lu_string* out_value, lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected asset registry tag read failure",
        [&]() -> lu_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (object_index >= objects.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry object index is out of range");
            }
            const std::vector<libuasset::RegistryTag>& tags = objects[object_index].tags;
            if (tag_index >= tags.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry tag index is out of range");
            }
            const std::string key = tags[tag_index].key.to_utf8();
            const std::string value = tags[tag_index].value.to_utf8();
            return make_lu_strings({{&key, out_key}, {&value, out_value}}, error);
        });
}

lu_status lu_asset_registry_describe_extra_dependency_flags(uint32_t flags, lu_string* out_flags,
                                                            lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected extra dependency flag formatting failure",
        [&]() -> lu_status {
            if (out_flags == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output string must be non-NULL");
            }
            std::string names;
            if (flags == 0U) {
                names = "None";
            } else {
                const std::uint32_t build = LU_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_BUILD;
                const std::uint32_t propagate =
                    LU_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_PROPAGATE_MANAGE;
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
            return make_lu_string(names, out_flags, error);
        });
}

uint32_t lu_package_asset_registry_extra_dependency_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(
                     package->package.asset_registry.dependency.extra_package_dependencies.size());
}

lu_status lu_package_get_asset_registry_extra_dependency(lu_package* package, uint32_t index,
                                                         lu_name_ref* out_name, uint32_t* out_flags,
                                                         lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected extra dependency read failure", [&]() -> lu_status {
            if (package == nullptr || out_name == nullptr || out_flags == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ExtraPackageDependency>& dependencies =
                package->package.asset_registry.dependency.extra_package_dependencies;
            if (index >= dependencies.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Extra dependency index is out of range");
            }
            const libuasset::ExtraPackageDependency& dependency = dependencies[index];
            out_name->index = dependency.name.index;
            out_name->number = dependency.name.number;
            *out_flags = dependency.flags;
            return LU_OK;
        });
}

uint32_t lu_package_metadata_object_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.metadata.object_entries.size());
}

lu_status lu_package_get_metadata_object(lu_package* package, uint32_t index,
                                         lu_string* out_object_path, uint32_t* out_tag_count,
                                         lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (error != nullptr) {
                lu_error_clear(error);
            }
            if (package == nullptr || out_object_path == nullptr || out_tag_count == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const std::string path =
                format_soft_object_path(package->package, entries[index].object_path);
            const lu_status status = make_lu_string(path, out_object_path, error);
            if (status != LU_OK) {
                return status;
            }
            *out_tag_count = static_cast<uint32_t>(entries[index].tags.size());
            return LU_OK;
        },
        "metadata-sections", "Unexpected metadata object read failure");
}

lu_status lu_package_get_metadata_object_key(lu_package* package, uint32_t index,
                                             lu_soft_path_decoded* out_key, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (error != nullptr) {
                lu_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and metadata object key output must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const libuasset::MetadataObjectEntry& entry = entries[index];
            const libuasset::VersionView versions(package->package.summary.versions,
                                                  package->package.summary.custom_versions);
            lu_soft_path_decoded result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            const lu_status status = libuasset::c_api_detail::export_soft_path_decoded(
                package->package, entry.object_path, entry.soft_object_path_index, versions, result,
                error);
            if (status != LU_OK) {
                return status;
            }
            *out_key = result;
            return LU_OK;
        },
        "metadata-sections", "Unexpected metadata object key failure");
}

lu_status lu_package_get_metadata_object_tag(lu_package* package, uint32_t object_index,
                                             uint32_t tag_index, lu_string* out_key,
                                             lu_string* out_value, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (error != nullptr) {
                lu_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (object_index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Metadata object index is out of range");
            }
            const std::vector<libuasset::MetadataTag>& tags = entries[object_index].tags;
            if (tag_index >= tags.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
            return make_lu_strings({{&key, out_key}, {&value, out_value}}, error);
        },
        "metadata-sections", "Unexpected metadata tag read failure");
}

uint32_t lu_package_metadata_root_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.metadata.root_entries.size());
}

lu_status lu_package_get_metadata_root(lu_package* package, uint32_t index, lu_string* out_key,
                                       lu_string* out_value, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (error != nullptr) {
                lu_error_clear(error);
            }
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::MetadataRootEntry>& entries =
                package->package.metadata.root_entries;
            if (index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
            return make_lu_strings({{&key, out_key}, {&value, out_value}}, error);
        },
        "metadata-sections", "Unexpected metadata root read failure");
}

uint32_t lu_package_searchable_name_entry_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.searchable_names.entries.size());
}

lu_status lu_package_get_searchable_name_entry(lu_package* package, uint32_t entry_index,
                                               int32_t* out_package_index, uint32_t* out_name_count,
                                               lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected searchable name entry failure", [&]() -> lu_status {
            if (package == nullptr || out_package_index == nullptr || out_name_count == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Searchable name entry index is out of range");
            }
            *out_package_index = entries[entry_index].package_index;
            *out_name_count = static_cast<uint32_t>(entries[entry_index].names.size());
            return LU_OK;
        });
}

lu_status lu_package_get_searchable_name(lu_package* package, uint32_t entry_index,
                                         uint32_t name_index, lu_string* out_name,
                                         lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected searchable name failure", [&]() -> lu_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size() || name_index >= entries[entry_index].names.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Searchable name index is out of range");
            }
            libuasset::ValueResult<std::string> resolved = libuasset::resolve_name_ref(
                package->package, entries[entry_index].names[name_index]);
            if (!resolved) {
                set_error(error, resolved.error());
                return status_from_category(resolved.error().category);
            }
            return make_lu_string(*resolved, out_name, error);
        });
}

uint32_t lu_package_thumbnail_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.thumbnails.entries.size());
}

lu_status lu_package_get_thumbnail(lu_package* package, uint32_t index, lu_thumbnail_info* out_info,
                                   lu_string* out_object_class_name, lu_string* out_object_path,
                                   lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected thumbnail read failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_object_class_name == nullptr ||
                out_object_path == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ThumbnailTableEntry>& entries =
                package->package.thumbnails.entries;
            if (index >= entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Thumbnail index is out of range");
            }
            const libuasset::ThumbnailTableEntry& entry = entries[index];
            const std::string class_name = entry.object_class_name.to_utf8();
            const std::string object_path = entry.object_path_without_package_name.to_utf8();
            lu_thumbnail_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(lu_thumbnail_info));
            staged_info.width = entry.thumbnail.width;
            staged_info.height = entry.thumbnail.height;
            staged_info.is_jpeg = entry.thumbnail.is_jpeg ? 1U : 0U;
            staged_info.original_file_offset = entry.original_file_offset;
            staged_info.compressed_size =
                static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
            staged_info.payload_offset = entry.original_payload_offset;
            const lu_status status = make_lu_strings(
                {{&class_name, out_object_class_name}, {&object_path, out_object_path}}, error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = staged_info;
            return LU_OK;
        });
}

lu_status lu_package_get_world_tile_info(lu_package* package, lu_world_tile_info* out_info,
                                         lu_string* out_layer_name,
                                         lu_string* out_parent_tile_package_name, lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected world tile read failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_layer_name == nullptr ||
                out_parent_tile_package_name == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::WorldTileInfoSection& section = package->package.world_tile_info;
            lu_world_tile_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(lu_world_tile_info));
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
            const lu_status status = make_lu_strings(
                {{&layer_name, out_layer_name}, {&parent_tile, out_parent_tile_package_name}},
                error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = staged_info;
            return LU_OK;
        });
}

lu_status lu_package_get_world_tile_lod(lu_package* package, uint32_t index,
                                        lu_world_tile_lod_info* out_info, lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected world tile LOD failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const libuasset::WorldTileInfoSection& section = package->package.world_tile_info;
            if (!section.present || index >= section.info.lod_info.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "World tile LOD index is out of range or absent");
            }
            const libuasset::WorldTileLodInfo& lod = section.info.lod_info[index];
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_world_tile_lod_info));
            out_info->relative_streaming_distance = lod.relative_streaming_distance;
            out_info->reserved0 = lod.reserved0;
            out_info->reserved1 = lod.reserved1;
            out_info->reserved2 = lod.reserved2;
            out_info->reserved3 = lod.reserved3;
            return LU_OK;
        });
}

lu_status lu_package_get_trailer_info(lu_package* package, lu_trailer_info* out_info,
                                      lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected trailer info failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_trailer_info));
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
            return LU_OK;
        });
}

lu_status lu_package_get_trailer_entry(lu_package* package, uint32_t index,
                                       lu_trailer_entry_info* out_info,
                                       lu_string* out_access_mode_name, lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected trailer entry failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_access_mode_name == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            if (!trailer.present || index >= trailer.entries.size()) {
                return make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Trailer entry index is out of range or trailer is absent");
            }
            const libuasset::TrailerLookupEntry& entry = trailer.entries[index];
            const std::string mode_name = trailer_access_mode_name(entry.access_mode);
            lu_trailer_entry_info staged_info{};
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(lu_trailer_entry_info));
            staged_info.flags = entry.flags;
            staged_info.filter_flags = entry.filter_flags;
            staged_info.access_mode = entry.access_mode;
            staged_info.offset_in_file = entry.offset_in_file;
            staged_info.compressed_size = entry.compressed_size;
            staged_info.raw_size = entry.raw_size;
            std::memcpy(staged_info.identifier, entry.identifier.data(), entry.identifier.size());
            const lu_status status = make_lu_string(mode_name, out_access_mode_name, error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = staged_info;
            return LU_OK;
        });
}

lu_status lu_package_get_export_metadata(lu_package* package, uint32_t export_index,
                                         lu_export_metadata* out_metadata,
                                         lu_string* out_parent_class,
                                         lu_string* out_generated_class, lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected export metadata failure", [&]() -> lu_status {
            if (package == nullptr || out_metadata == nullptr || out_parent_class == nullptr ||
                out_generated_class == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            if (export_index >= p.exports.entries().size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export index is out of range");
            }
            lu_export_metadata staged{};
            staged.struct_size = static_cast<std::uint32_t>(sizeof(lu_export_metadata));
            set_export_class_state(staged, static_cast<std::uint8_t>(LU_METADATA_ABSENT));
            std::string parent_path;
            std::string generated_path;

            const libuasset::ExportEntry& entry = p.exports.entries()[export_index];
            if (!entry.has_script_offsets) {
                set_export_class_state(staged, static_cast<std::uint8_t>(LU_METADATA_UNSUPPORTED));
            } else if (entry.script_serialization_start_offset == 0 &&
                       entry.script_serialization_end_offset == 0) {
                set_export_class_state(staged, static_cast<std::uint8_t>(LU_METADATA_ABSENT));
            } else if (entry.script_serialization_start_offset < 0 ||
                       entry.script_serialization_end_offset < 0 ||
                       entry.script_serialization_start_offset >
                           entry.script_serialization_end_offset) {
                set_export_class_state(staged, static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE));
            } else {
                std::span<const std::uint8_t> payload;
                if (!p.get_export_payload(export_index, payload) ||
                    static_cast<std::uint64_t>(entry.script_serialization_end_offset) >
                        payload.size()) {
                    set_export_class_state(staged,
                                           static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE));
                } else {
                    const std::span<const std::uint8_t> stream_bytes = payload.subspan(
                        static_cast<std::size_t>(entry.script_serialization_start_offset),
                        static_cast<std::size_t>(entry.script_serialization_end_offset -
                                                 entry.script_serialization_start_offset));
                    const libuasset::VersionView versions(p.summary.versions,
                                                          p.summary.custom_versions);
                    libuasset::ParseLimits limits = p.limits;
                    libuasset::Diagnostics diagnostics;
                    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                        libuasset::parse_tagged_property_stream(stream_bytes, true, versions,
                                                                p.names, limits, diagnostics,
                                                                p.byte_swapped);
                    if (!parsed || parsed->consumed_size != stream_bytes.size()) {
                        set_export_class_state(staged,
                                               static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE));
                    } else {
                        extract_reference_property(p, *parsed, stream_bytes, "ParentClass",
                                                   staged.parent_class_state, parent_path);
                        extract_reference_property(p, *parsed, stream_bytes, "GeneratedClass",
                                                   staged.generated_class_state, generated_path);
                    }
                }
            }
            const lu_status status = make_lu_strings(
                {{&parent_path, out_parent_class}, {&generated_path, out_generated_class}}, error);
            if (status != LU_OK) {
                return status;
            }
            *out_metadata = staged;
            return LU_OK;
        });
}

lu_status lu_package_get_diagnostic_detail(lu_package* package, uint32_t index,
                                           lu_diagnostic_info* out_info, lu_string* out_category,
                                           lu_string* out_section, lu_string* out_message,
                                           lu_error* error) {
    return guard_c_api_operation(
        error, "metadata-sections", "Unexpected diagnostic detail failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_category == nullptr ||
                out_section == nullptr || out_message == nullptr || out_category == out_section ||
                out_category == out_message || out_section == out_message) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Output pointers must be non-NULL and distinct");
            }
            const std::vector<libuasset::Diagnostic>& diagnostics =
                package->package.diagnostics.items();
            if (index >= diagnostics.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Diagnostic index is out of range");
            }
            const libuasset::Diagnostic& diagnostic = diagnostics[index];
            const lu_diagnostic_info staged_info = make_diagnostic_info(diagnostic);
            const std::string category(libuasset::error_category_name(diagnostic.category));
            const std::string message = diagnostic.message;
            lu_string staged_category{};
            lu_string staged_section{};
            lu_string staged_message{};
            const lu_status status = make_lu_strings({{&category, &staged_category},
                                                      {&diagnostic.section, &staged_section},
                                                      {&message, &staged_message}},
                                                     error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = staged_info;
            *out_category = staged_category;
            *out_section = staged_section;
            *out_message = staged_message;
            return LU_OK;
        });
}

} // extern "C"

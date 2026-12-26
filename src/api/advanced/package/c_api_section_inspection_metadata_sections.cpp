#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "api/advanced/package/c_api_section_inspection_internal.h"
#include "api/common/c_api_internal.h"
#include "package/package_section_inspection.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::SectionInspectionSnapshot;
using libuasset::c_api_detail::make_error_status;
using namespace libuasset::inspection_api;

/** Serialized size of an offset-table FourCC field. */
constexpr std::size_t kFourCCSize = 4U;

/**
 * Returns the human-readable trailer access-mode label.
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
 * Selects a decoded asset registry dependency bitset by public selector.
 *
 * @param snapshot Decoded inspection snapshot.
 * @param kind Bitset selector.
 * @return Selected bitset, or nullptr for an invalid selector.
 */
const libuasset::BitArray*
select_inspection_bitset(const SectionInspectionSnapshot& snapshot,
                         std::underlying_type_t<uasset_asset_registry_bitset> kind_bits) {
    using BitsetUnderlying = std::underlying_type_t<uasset_asset_registry_bitset>;
    switch (kind_bits) {
    case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME):
        return &snapshot.asset_registry.dependency.import_used_in_game;
    case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME):
        return &snapshot.asset_registry.dependency.soft_package_used_in_game;
    default:
        return nullptr;
    }
}

} // namespace

extern "C" {

uint32_t uasset_package_inspection_thumbnail_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_THUMBNAILS)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.thumbnails.size());
}

uasset_status uasset_package_inspection_get_thumbnail(const uasset_package_inspection* inspection,
                                              uint32_t index, uasset_thumbnail_info* out_info,
                                              uasset_string* out_object_class_name,
                                              uasset_string* out_object_path, uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_THUMBNAILS, "Thumbnail table", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_object_class_name == nullptr || out_object_path == nullptr) {
        return invalid_get_argument(error, "Inspection and thumbnail outputs must be non-NULL");
    }
    if (index >= inspection->snapshot.thumbnails.size()) {
        return invalid_get_argument(error, "Thumbnail index is out of range");
    }
    const libuasset::ThumbnailTableEntry& entry = inspection->snapshot.thumbnails[index];
    uasset_thumbnail_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    info.width = entry.thumbnail.width;
    info.height = entry.thumbnail.height;
    info.is_jpeg = entry.thumbnail.is_jpeg ? 1U : 0U;
    info.original_file_offset = entry.original_file_offset;
    info.compressed_size = static_cast<uint64_t>(entry.thumbnail.compressed_data.size());
    info.payload_offset = entry.original_payload_offset;
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string class_name = entry.object_class_name.to_utf8();
            const std::string object_path = entry.object_path_without_package_name.to_utf8();
            const uasset_status status = inspection_strings(
                {{&class_name, out_object_class_name}, {&object_path, out_object_path}}, error,
                "Failed to allocate thumbnail strings");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected thumbnail string failure");
}

uasset_status uasset_package_inspection_world_tile_info(const uasset_package_inspection* inspection,
                                                uasset_world_tile_info* out_info,
                                                uasset_string* out_layer_name,
                                                uasset_string* out_parent_tile_package_name,
                                                uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_WORLD_TILE_INFO, "World tile info section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_layer_name == nullptr ||
        out_parent_tile_package_name == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and world tile info outputs must be non-NULL");
    }
    const libuasset::WorldTileInfoSection& section = inspection->snapshot.world_tile_info;
    uasset_world_tile_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    info.present = section.present ? 1U : 0U;
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            std::string layer_name;
            std::string parent_tile;
            if (section.present) {
                const libuasset::WorldTileInfo& source = section.info;
                info.position_x = source.position_x;
                info.position_y = source.position_y;
                info.position_z = source.position_z;
                for (std::size_t bound_index = 0; bound_index < source.bounds.size();
                     ++bound_index) {
                    info.bounds[bound_index] = source.bounds[bound_index];
                }
                info.layer_reserved0 = source.layer.reserved0;
                info.layer_reserved1_x = source.layer.reserved1_x;
                info.layer_reserved1_y = source.layer.reserved1_y;
                info.layer_streaming_distance = source.layer.streaming_distance;
                info.z_order = source.z_order;
                info.lod_count = static_cast<uint32_t>(source.lod_info.size());
                info.hide_in_tile_view = source.hide_in_tile_view ? 1U : 0U;
                info.layer_distance_streaming_enabled =
                    source.layer.distance_streaming_enabled ? 1U : 0U;
                layer_name = source.layer.name.to_utf8();
                parent_tile = source.parent_tile_package_name.to_utf8();
            }
            const uasset_status status = inspection_strings(
                {{&layer_name, out_layer_name}, {&parent_tile, out_parent_tile_package_name}},
                error, "Failed to allocate world tile strings");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected world tile string failure");
}

uint32_t uasset_package_inspection_world_tile_lod_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_WORLD_TILE_INFO)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.world_tile_info.info.lod_info.size());
}

uasset_status uasset_package_inspection_get_world_tile_lod(const uasset_package_inspection* inspection,
                                                   uint32_t index, uasset_world_tile_lod_info* out_info,
                                                   uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_WORLD_TILE_INFO,
                                                  "World tile info section", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            const libuasset::WorldTileInfoSection& section = inspection->snapshot.world_tile_info;
            if (!section.present || index >= section.info.lod_info.size()) {
                return invalid_get_argument(error,
                                            "World tile LOD index is out of range or absent");
            }
            const libuasset::WorldTileLodInfo& lod = section.info.lod_info[index];
            uasset_world_tile_lod_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.relative_streaming_distance = lod.relative_streaming_distance;
            info.reserved0 = lod.reserved0;
            info.reserved1 = lod.reserved1;
            info.reserved2 = lod.reserved2;
            info.reserved3 = lod.reserved3;
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected world tile LOD read failure");
}

uint32_t
uasset_package_inspection_asset_registry_object_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.asset_registry.objects.size());
}

uasset_status uasset_package_inspection_get_asset_registry_object(
    const uasset_package_inspection* inspection, uint32_t index, uasset_string* out_object_path,
    uasset_string* out_class_name, uint32_t* out_tag_count, uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_object_path == nullptr || out_class_name == nullptr || out_tag_count == nullptr) {
        return invalid_get_argument(
            error, "Inspection and asset registry object outputs must be non-NULL");
    }
    if (index >= inspection->snapshot.asset_registry.objects.size()) {
        return invalid_get_argument(error, "Asset registry object index is out of range");
    }
    const libuasset::RegistryObjectEntry& entry =
        inspection->snapshot.asset_registry.objects[index];
    const uint32_t tag_count = static_cast<uint32_t>(entry.tags.size());
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string object_path = entry.object_path.to_utf8();
            const std::string class_name = entry.object_class_name.to_utf8();
            const uasset_status status =
                inspection_strings({{&object_path, out_object_path}, {&class_name, out_class_name}},
                                   error, "Failed to allocate asset registry object strings");
            if (status != UASSET_OK) {
                return status;
            }
            *out_tag_count = tag_count;
            return UASSET_OK;
        },
        "Unexpected asset registry object string failure");
}

uasset_status uasset_package_inspection_get_asset_registry_tag(const uasset_package_inspection* inspection,
                                                       uint32_t object_index, uint32_t tag_index,
                                                       uasset_string* out_key, uasset_string* out_value,
                                                       uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_key == nullptr || out_value == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and asset registry tag outputs must be non-NULL");
    }
    if (object_index >= inspection->snapshot.asset_registry.objects.size()) {
        return invalid_get_argument(error, "Asset registry object index is out of range");
    }
    const std::vector<libuasset::RegistryTag>& tags =
        inspection->snapshot.asset_registry.objects[object_index].tags;
    if (tag_index >= tags.size()) {
        return invalid_get_argument(error, "Asset registry tag index is out of range");
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string key = tags[tag_index].key.to_utf8();
            const std::string value = tags[tag_index].value.to_utf8();
            return inspection_strings({{&key, out_key}, {&value, out_value}}, error,
                                      "Failed to allocate asset registry tag strings");
        },
        "Unexpected asset registry tag string failure");
}

uint32_t
uasset_package_inspection_asset_registry_bitset_word_count(const uasset_package_inspection* inspection,
                                                       uasset_asset_registry_bitset kind) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    const libuasset::BitArray* bits = select_inspection_bitset(
        inspection->snapshot, libuasset::c_api_detail::enum_storage_bits(kind));
    return bits == nullptr ? 0U : static_cast<uint32_t>(bits->words.size());
}

uasset_status uasset_package_inspection_get_asset_registry_bitset_word(
    const uasset_package_inspection* inspection, uasset_asset_registry_bitset kind, uint32_t word_index,
    uint32_t* out_word, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_ASSET_REGISTRY,
                                                  "Asset registry section", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_word == nullptr) {
                return invalid_get_argument(error,
                                            "Inspection and output pointer must be non-NULL");
            }
            const libuasset::BitArray* bits = select_inspection_bitset(
                inspection->snapshot, libuasset::c_api_detail::enum_storage_bits(kind));
            if (bits == nullptr) {
                return invalid_get_argument(error, "Asset registry bitset kind is invalid");
            }
            if (word_index >= bits->words.size()) {
                return invalid_get_argument(error,
                                            "Asset registry bitset word index is out of range");
            }
            *out_word = bits->words[word_index];
            return UASSET_OK;
        },
        "Unexpected asset registry bitset word read failure");
}

uint32_t uasset_package_inspection_asset_registry_extra_dependency_count(
    const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    return static_cast<uint32_t>(
        inspection->snapshot.asset_registry.dependency.extra_package_dependencies.size());
}

uasset_status
uasset_package_inspection_get_asset_registry_extra_dependency(const uasset_package_inspection* inspection,
                                                          uint32_t index, uasset_name_ref* out_name,
                                                          uint32_t* out_flags, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_ASSET_REGISTRY,
                                                  "Asset registry section", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_name == nullptr || out_flags == nullptr) {
                return invalid_get_argument(
                    error, "Inspection and extra dependency outputs must be non-NULL");
            }
            const std::vector<libuasset::ExtraPackageDependency>& dependencies =
                inspection->snapshot.asset_registry.dependency.extra_package_dependencies;
            if (index >= dependencies.size()) {
                return invalid_get_argument(error, "Extra dependency index is out of range");
            }
            const libuasset::ExtraPackageDependency& dependency = dependencies[index];
            out_name->index = dependency.name.index;
            out_name->number = dependency.name.number;
            *out_flags = dependency.flags;
            return UASSET_OK;
        },
        "Unexpected asset registry extra dependency read failure");
}

uint32_t uasset_package_inspection_offset_table_row_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.rows.size());
}

uasset_status uasset_package_inspection_get_offset_table_row(const uasset_package_inspection* inspection,
                                                     uint32_t index,
                                                     uasset_offset_table_row_info* out_info,
                                                     uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_OFFSET_TABLE, "Offset table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            const std::vector<libuasset::OffsetTableRow>& rows =
                inspection->snapshot.offset_table.rows;
            if (index >= rows.size()) {
                return invalid_get_argument(error, "Offset table row index is out of range");
            }
            const libuasset::OffsetTableRow& row = rows[index];
            uasset_offset_table_row_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            for (std::size_t byte_index = 0U; byte_index < kFourCCSize; ++byte_index) {
                info.fourcc[byte_index] = static_cast<uint8_t>(row.fourcc[byte_index]);
            }
            info.reserved_field = row.reserved;
            info.offset = row.offset;
            info.size = row.size;
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected offset table row read failure");
}

uint32_t uasset_package_inspection_offset_table_range_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.table_ranges.size());
}

uasset_status uasset_package_inspection_get_offset_table_range(const uasset_package_inspection* inspection,
                                                       uint32_t index,
                                                       uasset_offset_table_range_info* out_info,
                                                       uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_OFFSET_TABLE, "Offset table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            const std::vector<libuasset::OffsetTableRange>& ranges =
                inspection->snapshot.offset_table.table_ranges;
            if (index >= ranges.size()) {
                return invalid_get_argument(error, "Offset table range index is out of range");
            }
            uasset_offset_table_range_info range{};
            range.struct_size = static_cast<uint32_t>(sizeof(range));
            range.offset = ranges[index].offset;
            range.end = ranges[index].end;
            *out_info = range;
            return UASSET_OK;
        },
        "Unexpected offset table range read failure");
}

uint32_t
uasset_package_inspection_offset_table_nested_offset_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.table_offsets.size());
}

uasset_status
uasset_package_inspection_get_offset_table_nested_offset(const uasset_package_inspection* inspection,
                                                     uint32_t index, uint64_t* out_offset,
                                                     uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_OFFSET_TABLE, "Offset table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_offset == nullptr) {
                return invalid_get_argument(error, "Inspection and output offset must be non-NULL");
            }
            const std::vector<std::uint64_t>& offsets =
                inspection->snapshot.offset_table.table_offsets;
            if (index >= offsets.size()) {
                return invalid_get_argument(error,
                                            "Offset table nested offset index is out of range");
            }
            *out_offset = offsets[index];
            return UASSET_OK;
        },
        "Unexpected offset table nested offset read failure");
}

uasset_status uasset_package_inspection_trailer_info(const uasset_package_inspection* inspection,
                                             uasset_trailer_info* out_info, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_TRAILER, "Package trailer", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            const libuasset::PackageTrailerInfo& trailer = inspection->snapshot.trailer;
            uasset_trailer_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.present = trailer.present ? 1U : 0U;
            if (trailer.present) {
                info.version = trailer.version;
                info.num_payloads = trailer.num_payloads;
                info.header_length = trailer.header_length;
                info.entry_count = static_cast<uint32_t>(trailer.entries.size());
                info.payloads_data_length = trailer.payloads_data_length;
                info.trailer_length = trailer.trailer_length;
                info.offset = trailer.offset;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected trailer info read failure");
}

uint32_t uasset_package_inspection_trailer_entry_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_TRAILER)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.trailer.entries.size());
}

uasset_status uasset_package_inspection_get_trailer_entry(const uasset_package_inspection* inspection,
                                                  uint32_t index, uasset_trailer_entry_info* out_info,
                                                  uasset_string* out_access_mode_name,
                                                  uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_TRAILER, "Package trailer", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_access_mode_name == nullptr) {
        return invalid_get_argument(error, "Inspection and trailer entry outputs must be non-NULL");
    }
    const libuasset::PackageTrailerInfo& trailer = inspection->snapshot.trailer;
    if (!trailer.present || index >= trailer.entries.size()) {
        return invalid_get_argument(error,
                                    "Trailer entry index is out of range or trailer is absent");
    }
    const libuasset::TrailerLookupEntry& entry = trailer.entries[index];
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string mode_name = trailer_access_mode_name(entry.access_mode);
            const uasset_status string_status =
                inspection_strings({{&mode_name, out_access_mode_name}}, error,
                                   "Failed to allocate trailer access mode");
            if (string_status != UASSET_OK) {
                return string_status;
            }
            uasset_trailer_entry_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.flags = entry.flags;
            info.filter_flags = entry.filter_flags;
            info.access_mode = entry.access_mode;
            info.offset_in_file = entry.offset_in_file;
            info.compressed_size = entry.compressed_size;
            info.raw_size = entry.raw_size;
            std::memcpy(info.identifier, entry.identifier.data(), entry.identifier.size());
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected trailer entry string failure");
}

uint32_t
uasset_package_inspection_searchable_name_entry_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_SEARCHABLE_NAMES)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.searchable_names.size());
}

uasset_status uasset_package_inspection_get_searchable_name_entry(const uasset_package_inspection* inspection,
                                                          uint32_t entry_index,
                                                          int32_t* out_package_index,
                                                          uint32_t* out_name_count,
                                                          uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_SEARCHABLE_NAMES,
                                                  "Searchable names map", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_package_index == nullptr || out_name_count == nullptr) {
                return invalid_get_argument(
                    error, "Inspection and searchable-name entry outputs must be non-NULL");
            }
            if (entry_index >= inspection->snapshot.searchable_names.size()) {
                return invalid_get_argument(error, "Searchable name entry index is out of range");
            }
            const libuasset::SearchableNameEntry& entry =
                inspection->snapshot.searchable_names[entry_index];
            *out_package_index = entry.package_index;
            *out_name_count = static_cast<uint32_t>(entry.names.size());
            return UASSET_OK;
        },
        "Unexpected searchable name entry read failure");
}

uasset_status uasset_package_inspection_get_searchable_name(const uasset_package_inspection* inspection,
                                                    uint32_t entry_index, uint32_t name_index,
                                                    uasset_string* out_name, uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_SEARCHABLE_NAMES, "Searchable names map", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_name == nullptr) {
        return invalid_get_argument(error, "Inspection and name output must be non-NULL");
    }
    if (entry_index >= inspection->snapshot.searchable_names.size() ||
        name_index >= inspection->snapshot.searchable_names[entry_index].names.size()) {
        return invalid_get_argument(error, "Searchable name index is out of range");
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            std::string resolved;
            if (!libuasset::resolve_inspection_name(
                    inspection->snapshot,
                    inspection->snapshot.searchable_names[entry_index].names[name_index],
                    resolved)) {
                return make_error_status(
                    error, UASSET_ERROR_MALFORMED_STRUCTURE, ErrorCategory::malformed_structure,
                    "Searchable name reference is unavailable in the name table",
                    kInspectionSection);
            }
            return inspection_strings({{&resolved, out_name}}, error,
                                      "Failed to allocate searchable name");
        },
        "Unexpected searchable name failure");
}

uint32_t
uasset_package_inspection_import_type_hierarchy_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.import_type_hierarchies.size());
}

uasset_status uasset_package_inspection_get_import_type_hierarchy_entry(
    const uasset_package_inspection* inspection, uint32_t entry_index, int32_t* out_package_index,
    uint32_t* out_super_type_count, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES,
                                                  "Import type hierarchy table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_package_index == nullptr || out_super_type_count == nullptr) {
                return invalid_get_argument(
                    error, "Inspection and hierarchy entry outputs must be non-NULL");
            }
            if (entry_index >= inspection->snapshot.import_type_hierarchies.size()) {
                return invalid_get_argument(error,
                                            "Import type hierarchy entry index is out of range");
            }
            const libuasset::ImportTypeHierarchyEntry& entry =
                inspection->snapshot.import_type_hierarchies[entry_index];
            *out_package_index = entry.package_index;
            *out_super_type_count = static_cast<uint32_t>(entry.super_types.size());
            return UASSET_OK;
        },
        "Unexpected import type hierarchy entry read failure");
}

uasset_status uasset_package_inspection_get_import_type_resource(
    const uasset_package_inspection* inspection, uint32_t entry_index, uint32_t resource_index,
    uasset_inspection_import_type_resource_info* out_info, uasset_string* out_type_name,
    uasset_string* out_package_name, uasset_string* out_class_name, uasset_string* out_class_package_name,
    uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES,
                                          "Import type hierarchy table", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_type_name == nullptr || out_package_name == nullptr ||
        out_class_name == nullptr || out_class_package_name == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and all type-resource outputs must be non-NULL");
    }
    if (entry_index >= inspection->snapshot.import_type_hierarchies.size() ||
        resource_index >=
            inspection->snapshot.import_type_hierarchies[entry_index].super_types.size()) {
        return invalid_get_argument(error, "Import type resource index is out of range");
    }
    const libuasset::TypeResource& resource =
        inspection->snapshot.import_type_hierarchies[entry_index].super_types[resource_index];
    uasset_inspection_import_type_resource_info resource_info{};
    resource_info.struct_size = static_cast<uint32_t>(sizeof(resource_info));
    resource_info.type_name = uasset_name_ref{resource.type_name.index, resource.type_name.number};
    resource_info.package_name =
        uasset_name_ref{resource.package_name.index, resource.package_name.number};
    resource_info.class_name = uasset_name_ref{resource.class_name.index, resource.class_name.number};
    resource_info.class_package_name =
        uasset_name_ref{resource.class_package_name.index, resource.class_package_name.number};
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            std::string type_text;
            std::string package_text;
            std::string class_text;
            std::string class_package_text;
            if (!libuasset::resolve_inspection_name(inspection->snapshot, resource.type_name,
                                                    type_text) ||
                !libuasset::resolve_inspection_name(inspection->snapshot, resource.package_name,
                                                    package_text) ||
                !libuasset::resolve_inspection_name(inspection->snapshot, resource.class_name,
                                                    class_text) ||
                !libuasset::resolve_inspection_name(
                    inspection->snapshot, resource.class_package_name, class_package_text)) {
                return make_error_status(
                    error, UASSET_ERROR_MALFORMED_STRUCTURE, ErrorCategory::malformed_structure,
                    "Import type resource name is unavailable in the name table",
                    kInspectionSection);
            }
            const uasset_status status =
                inspection_strings({{&type_text, out_type_name},
                                    {&package_text, out_package_name},
                                    {&class_text, out_class_name},
                                    {&class_package_text, out_class_package_name}},
                                   error, "Failed to allocate import type resource text");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = resource_info;
            return UASSET_OK;
        },
        "Unexpected import type resource failure");
}

} // extern "C"

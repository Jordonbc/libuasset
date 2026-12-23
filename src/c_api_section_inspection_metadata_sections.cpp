#include <libuasset/libuasset_section_inspection.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "c_api_internal.h"
#include "c_api_section_inspection_internal.h"
#include "package_section_inspection.h"

namespace {

using libuasset::SectionInspectionSnapshot;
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
const libuasset::BitArray* select_inspection_bitset(const SectionInspectionSnapshot& snapshot,
                                                     lu_asset_registry_bitset kind) {
    switch (kind) {
    case LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME:
        return &snapshot.asset_registry.dependency.import_used_in_game;
    case LU_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME:
        return &snapshot.asset_registry.dependency.soft_package_used_in_game;
    default:
        return nullptr;
    }
}

} // namespace

extern "C" {

uint32_t lu_package_inspection_thumbnail_count(const lu_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, LU_INSPECTION_THUMBNAILS)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.thumbnails.size());
}

lu_status lu_package_inspection_get_thumbnail(const lu_package_inspection* inspection,
                                              uint32_t index, lu_thumbnail_info* out_info,
                                              lu_string* out_object_class_name,
                                              lu_string* out_object_path, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_THUMBNAILS, "Thumbnail table", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_info == nullptr || out_object_class_name == nullptr || out_object_path == nullptr) {
        return invalid_get_argument(
            error, "Inspection and thumbnail outputs must be non-NULL");
    }
    if (index >= inspection->snapshot.thumbnails.size()) {
        return invalid_get_argument(error, "Thumbnail index is out of range");
    }
    const libuasset::ThumbnailTableEntry& entry = inspection->snapshot.thumbnails[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<uint32_t>(sizeof(lu_thumbnail_info));
    out_info->width = entry.thumbnail.width;
    out_info->height = entry.thumbnail.height;
    out_info->is_jpeg = entry.thumbnail.is_jpeg ? 1U : 0U;
    out_info->original_file_offset = entry.original_file_offset;
    out_info->compressed_size =
        static_cast<uint64_t>(entry.thumbnail.compressed_data.size());
    out_info->payload_offset = entry.original_payload_offset;
    return guarded_inspection_operation(
        error,
        [&]() -> lu_status {
            const std::string class_name = entry.object_class_name.to_utf8();
            const std::string object_path = entry.object_path_without_package_name.to_utf8();
            return inspection_strings(
                {{&class_name, out_object_class_name}, {&object_path, out_object_path}}, error,
                "Failed to allocate thumbnail strings");
        },
        "Unexpected thumbnail string failure");
}

lu_status lu_package_inspection_world_tile_info(
    const lu_package_inspection* inspection, lu_world_tile_info* out_info,
    lu_string* out_layer_name, lu_string* out_parent_tile_package_name, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_WORLD_TILE_INFO, "World tile info section", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_info == nullptr || out_layer_name == nullptr ||
        out_parent_tile_package_name == nullptr) {
        return invalid_get_argument(
            error, "Inspection and world tile info outputs must be non-NULL");
    }
    const libuasset::WorldTileInfoSection& section = inspection->snapshot.world_tile_info;
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<uint32_t>(sizeof(lu_world_tile_info));
    out_info->present = section.present ? 1U : 0U;
    return guarded_inspection_operation(
        error,
        [&]() -> lu_status {
            std::string layer_name;
            std::string parent_tile;
            if (section.present) {
                const libuasset::WorldTileInfo& info = section.info;
                out_info->position_x = info.position_x;
                out_info->position_y = info.position_y;
                out_info->position_z = info.position_z;
                for (std::size_t bound_index = 0; bound_index < info.bounds.size();
                     ++bound_index) {
                    out_info->bounds[bound_index] = info.bounds[bound_index];
                }
                out_info->layer_reserved0 = info.layer.reserved0;
                out_info->layer_reserved1_x = info.layer.reserved1_x;
                out_info->layer_reserved1_y = info.layer.reserved1_y;
                out_info->layer_streaming_distance = info.layer.streaming_distance;
                out_info->z_order = info.z_order;
                out_info->lod_count = static_cast<uint32_t>(info.lod_info.size());
                out_info->hide_in_tile_view = info.hide_in_tile_view ? 1U : 0U;
                out_info->layer_distance_streaming_enabled =
                    info.layer.distance_streaming_enabled ? 1U : 0U;
                layer_name = info.layer.name.to_utf8();
                parent_tile = info.parent_tile_package_name.to_utf8();
            }
            return inspection_strings({{&layer_name, out_layer_name},
                                       {&parent_tile, out_parent_tile_package_name}},
                                      error, "Failed to allocate world tile strings");
        },
        "Unexpected world tile string failure");
}

uint32_t lu_package_inspection_world_tile_lod_count(const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_WORLD_TILE_INFO)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.world_tile_info.info.lod_info.size());
}

lu_status lu_package_inspection_get_world_tile_lod(const lu_package_inspection* inspection,
                                                   uint32_t index,
                                                   lu_world_tile_lod_info* out_info,
                                                   lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_WORLD_TILE_INFO, "World tile info section", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_info == nullptr) {
        return invalid_get_argument(error, "Inspection and output info must be non-NULL");
    }
    const libuasset::WorldTileInfoSection& section = inspection->snapshot.world_tile_info;
    if (!section.present || index >= section.info.lod_info.size()) {
        return invalid_get_argument(error, "World tile LOD index is out of range or absent");
    }
    const libuasset::WorldTileLodInfo& lod = section.info.lod_info[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<uint32_t>(sizeof(lu_world_tile_lod_info));
    out_info->relative_streaming_distance = lod.relative_streaming_distance;
    out_info->reserved0 = lod.reserved0;
    out_info->reserved1 = lod.reserved1;
    out_info->reserved2 = lod.reserved2;
    out_info->reserved3 = lod.reserved3;
    return LU_OK;
}

uint32_t
lu_package_inspection_asset_registry_object_count(const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.asset_registry.objects.size());
}

lu_status lu_package_inspection_get_asset_registry_object(
    const lu_package_inspection* inspection, uint32_t index, lu_string* out_object_path,
    lu_string* out_class_name, uint32_t* out_tag_count, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != LU_OK) {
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
    *out_tag_count = static_cast<uint32_t>(entry.tags.size());
    return guarded_inspection_operation(
        error,
        [&]() -> lu_status {
            const std::string object_path = entry.object_path.to_utf8();
            const std::string class_name = entry.object_class_name.to_utf8();
            return inspection_strings(
                {{&object_path, out_object_path}, {&class_name, out_class_name}}, error,
                "Failed to allocate asset registry object strings");
        },
        "Unexpected asset registry object string failure");
}

lu_status lu_package_inspection_get_asset_registry_tag(
    const lu_package_inspection* inspection, uint32_t object_index, uint32_t tag_index,
    lu_string* out_key, lu_string* out_value, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_key == nullptr || out_value == nullptr) {
        return invalid_get_argument(
            error, "Inspection and asset registry tag outputs must be non-NULL");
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
        [&]() -> lu_status {
            const std::string key = tags[tag_index].key.to_utf8();
            const std::string value = tags[tag_index].value.to_utf8();
            return inspection_strings({{&key, out_key}, {&value, out_value}}, error,
                                      "Failed to allocate asset registry tag strings");
        },
        "Unexpected asset registry tag string failure");
}

uint32_t lu_package_inspection_asset_registry_bitset_word_count(
    const lu_package_inspection* inspection, lu_asset_registry_bitset kind) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    const libuasset::BitArray* bits = select_inspection_bitset(inspection->snapshot, kind);
    return bits == nullptr ? 0U : static_cast<uint32_t>(bits->words.size());
}

lu_status lu_package_inspection_get_asset_registry_bitset_word(
    const lu_package_inspection* inspection, lu_asset_registry_bitset kind, uint32_t word_index,
    uint32_t* out_word, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_word == nullptr) {
        return invalid_get_argument(error, "Inspection and output pointer must be non-NULL");
    }
    const libuasset::BitArray* bits = select_inspection_bitset(inspection->snapshot, kind);
    if (bits == nullptr) {
        return invalid_get_argument(error, "Asset registry bitset kind is invalid");
    }
    if (word_index >= bits->words.size()) {
        return invalid_get_argument(error, "Asset registry bitset word index is out of range");
    }
    *out_word = bits->words[word_index];
    return LU_OK;
}

uint32_t lu_package_inspection_asset_registry_extra_dependency_count(
    const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_ASSET_REGISTRY)) {
        return 0U;
    }
    return static_cast<uint32_t>(
        inspection->snapshot.asset_registry.dependency.extra_package_dependencies.size());
}

lu_status lu_package_inspection_get_asset_registry_extra_dependency(
    const lu_package_inspection* inspection, uint32_t index, lu_name_ref* out_name,
    uint32_t* out_flags, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_ASSET_REGISTRY, "Asset registry section", error);
    if (ready != LU_OK) {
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
    return LU_OK;
}

uint32_t lu_package_inspection_offset_table_row_count(const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.rows.size());
}

lu_status lu_package_inspection_get_offset_table_row(const lu_package_inspection* inspection,
                                                     uint32_t index,
                                                     lu_offset_table_row_info* out_info,
                                                     lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_OFFSET_TABLE, "Offset table", error);
    if (ready != LU_OK) {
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
    lu_offset_table_row_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    for (std::size_t byte_index = 0U; byte_index < kFourCCSize; ++byte_index) {
        info.fourcc[byte_index] = static_cast<uint8_t>(row.fourcc[byte_index]);
    }
    info.reserved_field = row.reserved;
    info.offset = row.offset;
    info.size = row.size;
    *out_info = info;
    return LU_OK;
}

uint32_t lu_package_inspection_offset_table_range_count(
    const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.table_ranges.size());
}

lu_status lu_package_inspection_get_offset_table_range(
    const lu_package_inspection* inspection, uint32_t index,
    lu_offset_table_range_info* out_info, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_OFFSET_TABLE, "Offset table", error);
    if (ready != LU_OK) {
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
    lu_offset_table_range_info range{};
    range.struct_size = static_cast<uint32_t>(sizeof(range));
    range.offset = ranges[index].offset;
    range.end = ranges[index].end;
    *out_info = range;
    return LU_OK;
}

uint32_t lu_package_inspection_offset_table_nested_offset_count(
    const lu_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, LU_INSPECTION_OFFSET_TABLE)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.offset_table.table_offsets.size());
}

lu_status lu_package_inspection_get_offset_table_nested_offset(
    const lu_package_inspection* inspection, uint32_t index, uint64_t* out_offset,
    lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_OFFSET_TABLE, "Offset table", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_offset == nullptr) {
        return invalid_get_argument(error, "Inspection and output offset must be non-NULL");
    }
    const std::vector<std::uint64_t>& offsets =
        inspection->snapshot.offset_table.table_offsets;
    if (index >= offsets.size()) {
        return invalid_get_argument(error, "Offset table nested offset index is out of range");
    }
    *out_offset = offsets[index];
    return LU_OK;
}

lu_status lu_package_inspection_trailer_info(const lu_package_inspection* inspection,
                                             lu_trailer_info* out_info, lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_TRAILER, "Package trailer", error);
    if (ready != LU_OK) {
        return ready;
    }
    if (out_info == nullptr) {
        return invalid_get_argument(error, "Inspection and output info must be non-NULL");
    }
    const libuasset::PackageTrailerInfo& trailer = inspection->snapshot.trailer;
    lu_trailer_info info{};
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
    return LU_OK;
}

uint32_t lu_package_inspection_trailer_entry_count(const lu_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, LU_INSPECTION_TRAILER)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.trailer.entries.size());
}

lu_status lu_package_inspection_get_trailer_entry(const lu_package_inspection* inspection,
                                                  uint32_t index,
                                                  lu_trailer_entry_info* out_info,
                                                  lu_string* out_access_mode_name,
                                                  lu_error* error) {
    const lu_status ready =
        section_ready(inspection, LU_INSPECTION_TRAILER, "Package trailer", error);
    if (ready != LU_OK) {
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
        [&]() -> lu_status {
            const std::string mode_name = trailer_access_mode_name(entry.access_mode);
            const lu_status string_status =
                inspection_strings({{&mode_name, out_access_mode_name}}, error,
                                   "Failed to allocate trailer access mode");
            if (string_status != LU_OK) {
                return string_status;
            }
            lu_trailer_entry_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.flags = entry.flags;
            info.filter_flags = entry.filter_flags;
            info.access_mode = entry.access_mode;
            info.offset_in_file = entry.offset_in_file;
            info.compressed_size = entry.compressed_size;
            info.raw_size = entry.raw_size;
            std::memcpy(info.identifier, entry.identifier.data(), entry.identifier.size());
            *out_info = info;
            return LU_OK;
        },
        "Unexpected trailer entry string failure");
}

} // extern "C"

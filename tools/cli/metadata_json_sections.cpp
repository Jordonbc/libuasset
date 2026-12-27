// SPDX-License-Identifier: MPL-2.0

#include "metadata_json_sections.h"

#include <cstdint>
#include <string>

#include "metadata_values.h"

namespace cli {

namespace {

constexpr std::int32_t kLocMetadataTypeBool = 1;
constexpr std::int32_t kLocMetadataTypeString = 2;
constexpr std::int32_t kLocMetadataTypeArray = 3;
constexpr std::int32_t kLocMetadataTypeObject = 4;

/**
 * Writes one named package section range JSON object.
 *
 * @param writer Destination JSON writer.
 * @param section Section metadata.
 */
void write_section(JsonWriter& writer, const SectionMetadata& section) {
    writer.begin_object();
    writer.key("name");
    writer.string(section.name);
    writer.key("present");
    writer.boolean(section.present);
    writer.key("offset");
    writer.unsigned_number(section.offset);
    writer.key("end_offset");
    writer.unsigned_number(section.end_offset);
    writer.key("size");
    writer.unsigned_number(section.size);
    writer.end_object();
}

/**
 * Writes one diagnostic detail JSON object.
 *
 * @param writer Destination JSON writer.
 * @param diagnostic Diagnostic metadata.
 */
void write_diagnostic(JsonWriter& writer, const DiagnosticMetadata& diagnostic) {
    writer.begin_object();
    writer.key("severity");
    writer.string(severity_name(diagnostic.severity));
    writer.key("category");
    writer.string(diagnostic.category);
    writer.key("section");
    writer.string(diagnostic.section);
    writer.key("has_offset");
    writer.boolean(diagnostic.has_offset);
    writer.key("offset");
    writer.unsigned_number(diagnostic.offset);
    writer.key("message");
    writer.string(diagnostic.message);
    writer.end_object();
}

/**
 * Writes a localization metadata value tree recursively.
 *
 * @param writer Destination JSON writer.
 * @param value Localization metadata value.
 */
void write_loc_metadata_value(JsonWriter& writer, const LocMetadataValueMetadata& value) {
    writer.begin_object();
    switch (value.type) {
    case kLocMetadataTypeBool:
        writer.key("type");
        writer.string("bool");
        writer.key("value");
        writer.boolean(value.bool_value);
        break;
    case kLocMetadataTypeString:
        writer.key("type");
        writer.string("string");
        writer.key("value");
        writer.string(value.string_value);
        break;
    case kLocMetadataTypeArray:
        writer.key("type");
        writer.string("array");
        writer.key("values");
        writer.begin_array();
        for (const LocMetadataValueMetadata& child : value.array_values) {
            write_loc_metadata_value(writer, child);
        }
        writer.end_array();
        break;
    case kLocMetadataTypeObject:
        writer.key("type");
        writer.string("object");
        writer.key("entries");
        writer.begin_array();
        for (const LocMetadataEntryMetadata& entry : value.object_entries) {
            writer.begin_object();
            writer.key("key");
            writer.string(entry.key);
            writer.key("value");
            write_loc_metadata_value(writer, entry.value);
            writer.end_object();
        }
        writer.end_array();
        break;
    default:
        writer.key("type");
        writer.string("unknown");
        writer.key("type_id");
        writer.signed_number(value.type);
        break;
    }
    writer.end_object();
}

} // namespace

void write_json_world_tile(JsonWriter& writer, const WorldTileMetadata& world_tile) {
    writer.begin_object();
    writer.key("present");
    writer.boolean(world_tile.info.present != 0U);
    if (world_tile.info.present != 0U) {
        writer.key("position_x");
        writer.signed_number(world_tile.info.position_x);
        writer.key("position_y");
        writer.signed_number(world_tile.info.position_y);
        writer.key("position_z");
        writer.signed_number(world_tile.info.position_z);
        writer.key("bounds");
        writer.begin_array();
        for (float bound : world_tile.info.bounds) {
            writer.real_number(static_cast<double>(bound));
        }
        writer.end_array();
        writer.key("layer_name");
        writer.string(world_tile.layer_name);
        writer.key("layer_reserved0");
        writer.signed_number(world_tile.info.layer_reserved0);
        writer.key("layer_reserved1_x");
        writer.signed_number(world_tile.info.layer_reserved1_x);
        writer.key("layer_reserved1_y");
        writer.signed_number(world_tile.info.layer_reserved1_y);
        writer.key("layer_streaming_distance");
        writer.signed_number(world_tile.info.layer_streaming_distance);
        writer.key("layer_distance_streaming_enabled");
        writer.boolean(world_tile.info.layer_distance_streaming_enabled != 0U);
        writer.key("hide_in_tile_view");
        writer.boolean(world_tile.info.hide_in_tile_view != 0U);
        writer.key("parent_tile_package_name");
        writer.string(world_tile.parent_tile_package_name);
        writer.key("z_order");
        writer.signed_number(world_tile.info.z_order);
        writer.key("lod_count");
        writer.unsigned_number(world_tile.info.lod_count);
        writer.key("lods");
        writer.begin_array();
        for (const WorldTileLodMetadata& lod_entry : world_tile.lods) {
            const uasset_world_tile_lod_info& lod = lod_entry.info;
            writer.begin_object();
            writer.key("relative_streaming_distance");
            writer.signed_number(lod.relative_streaming_distance);
            writer.key("reserved0");
            writer.real_number(static_cast<double>(lod.reserved0));
            writer.key("reserved1");
            writer.real_number(static_cast<double>(lod.reserved1));
            writer.key("reserved2");
            writer.signed_number(lod.reserved2);
            writer.key("reserved3");
            writer.signed_number(lod.reserved3);
            writer.end_object();
        }
        writer.end_array();
    }
    writer.end_object();
}

void write_json_trailer(JsonWriter& writer, const TrailerMetadata& trailer) {
    writer.begin_object();
    writer.key("present");
    writer.boolean(trailer.info.present != 0U);
    writer.key("version");
    writer.signed_number(trailer.info.version);
    writer.key("num_payloads");
    writer.signed_number(trailer.info.num_payloads);
    writer.key("header_length");
    writer.unsigned_number(trailer.info.header_length);
    writer.key("payloads_data_length");
    writer.unsigned_number(trailer.info.payloads_data_length);
    writer.key("trailer_length");
    writer.unsigned_number(trailer.info.trailer_length);
    writer.key("offset");
    writer.unsigned_number(trailer.info.offset);
    writer.key("entries");
    writer.begin_array();
    for (const TrailerEntryMetadata& entry : trailer.entries) {
        writer.begin_object();
        writer.key("identifier");
        writer.string(entry.identifier_hex);
        writer.key("access_mode");
        writer.unsigned_number(entry.info.access_mode);
        writer.key("access_mode_name");
        writer.string(entry.access_mode_name);
        writer.key("offset_in_file");
        writer.signed_number(entry.info.offset_in_file);
        writer.key("compressed_size");
        writer.unsigned_number(entry.info.compressed_size);
        writer.key("raw_size");
        writer.unsigned_number(entry.info.raw_size);
        writer.key("flags");
        writer.unsigned_number(entry.info.flags);
        writer.key("filter_flags");
        writer.unsigned_number(entry.info.filter_flags);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
}

void write_json_structure(JsonWriter& writer, const PackageSnapshot& snapshot) {
    writer.begin_object();
    writer.key("total_header_size");
    writer.signed_number(snapshot.info.total_header_size);
    writer.key("total_header_size_bytes");
    writer.signed_number(snapshot.info.total_header_size);
    writer.key("summary_end_offset");
    writer.unsigned_number(snapshot.details.summary_end_offset);
    writer.key("end_tag_offset");
    writer.unsigned_number(snapshot.details.end_tag_offset);
    writer.key("cell_export_count");
    writer.signed_number(snapshot.details.cell_export_count);
    writer.key("cell_import_count");
    writer.signed_number(snapshot.details.cell_import_count);
    writer.key("cell_export_offset");
    writer.unsigned_number(snapshot.details.cell_export_offset);
    writer.key("cell_import_offset");
    writer.unsigned_number(snapshot.details.cell_import_offset);
    writer.key("name_count");
    writer.unsigned_number(snapshot.info.name_count);
    writer.key("import_count");
    writer.unsigned_number(snapshot.info.import_count);
    writer.key("export_count");
    writer.unsigned_number(snapshot.info.export_count);
    writer.key("depends_export_count");
    writer.unsigned_number(snapshot.info.depends_export_count);
    writer.key("dependency_entry_count");
    writer.unsigned_number(snapshot.details.depends_entry_count);
    writer.key("soft_package_reference_count");
    writer.unsigned_number(snapshot.info.soft_package_reference_count);
    writer.key("soft_object_path_count");
    writer.unsigned_number(snapshot.info.soft_object_path_count);
    writer.key("gatherable_text_count");
    writer.unsigned_number(snapshot.details.gatherable_text_count);
    writer.key("metadata_object_entry_count");
    writer.unsigned_number(snapshot.details.metadata_object_entry_count);
    writer.key("metadata_root_entry_count");
    writer.unsigned_number(snapshot.details.metadata_root_entry_count);
    writer.key("searchable_name_entry_count");
    writer.unsigned_number(snapshot.details.searchable_name_entry_count);
    writer.key("searchable_name_total_count");
    writer.unsigned_number(snapshot.details.searchable_name_total_count);
    writer.key("thumbnail_count");
    writer.unsigned_number(snapshot.details.thumbnail_count);
    writer.key("thumbnail_payload_bytes");
    writer.unsigned_number(snapshot.details.thumbnail_payload_bytes);
    writer.key("asset_registry_object_count");
    writer.unsigned_number(snapshot.details.asset_registry_object_count);
    writer.key("asset_registry_tag_count");
    writer.unsigned_number(snapshot.details.asset_registry_tag_total_count);
    writer.key("asset_registry_extra_dependency_count");
    writer.unsigned_number(snapshot.details.asset_registry_extra_dependency_count);
    writer.key("asset_registry_import_used_bits");
    writer.unsigned_number(snapshot.details.asset_registry_import_used_bits);
    writer.key("asset_registry_import_used_bit_count");
    writer.signed_number(snapshot.details.asset_registry_import_used_bit_count);
    writer.key("asset_registry_soft_package_used_bits");
    writer.unsigned_number(snapshot.details.asset_registry_soft_package_used_bits);
    writer.key("asset_registry_soft_package_used_bit_count");
    writer.signed_number(snapshot.details.asset_registry_soft_package_used_bit_count);
    writer.key("import_type_hierarchy_count");
    writer.unsigned_number(snapshot.details.import_type_hierarchy_count);
    writer.key("preload_dependency_count");
    writer.signed_number(snapshot.details.preload_dependency_count);
    writer.key("preload_dependency_loaded_count");
    writer.unsigned_number(snapshot.details.preload_dependency_loaded_count);
    writer.key("names_referenced_from_export_data_count");
    writer.signed_number(snapshot.details.names_referenced_from_export_data_count);
    writer.key("num_texture_allocations");
    writer.signed_number(snapshot.details.num_texture_allocations);
    writer.key("has_num_texture_allocations");
    writer.boolean(snapshot.details.has_num_texture_allocations != 0U);
    writer.key("offset_table_present");
    writer.boolean(snapshot.details.has_offset_table != 0U);
    writer.key("offset_table_version");
    writer.unsigned_number(snapshot.details.offset_table_version);
    writer.key("offset_table_entry_size");
    writer.unsigned_number(snapshot.details.offset_table_entry_size);
    writer.key("offset_table_row_count");
    writer.unsigned_number(snapshot.details.offset_table_row_count);
    writer.key("offset_table_nested_count");
    writer.unsigned_number(snapshot.details.offset_table_nested_count);
    writer.key("offset_table_overflow_offset");
    writer.unsigned_number(snapshot.details.offset_table_overflow_offset);
    writer.key("offset_table_end_offset");
    writer.unsigned_number(snapshot.details.offset_table_end_offset);
    writer.key("bulk_data_start_offset");
    writer.signed_number(snapshot.info.bulk_data_start_offset);
    writer.key("bulk_data_region_size");
    writer.unsigned_number(snapshot.details.bulk_data_region_size);
    writer.key("payload_toc_offset");
    writer.signed_number(snapshot.info.payload_toc_offset);
    writer.key("data_resource_offset");
    writer.signed_number(snapshot.info.data_resource_offset);
    writer.key("has_package_trailer");
    writer.boolean(snapshot.details.has_package_trailer != 0U);
    writer.key("world_tile_present");
    writer.boolean(snapshot.details.has_world_tile != 0U);
    writer.key("sections");
    writer.begin_array();
    for (const SectionMetadata& section : snapshot.sections) {
        write_section(writer, section);
    }
    writer.end_array();
    writer.end_object();
}

void write_json_validation(JsonWriter& writer, const PackageSnapshot& snapshot) {
    writer.begin_object();
    writer.key("status");
    writer.string(snapshot.validation_ok ? "ok" : "error");
    writer.key("structural_validation");
    writer.string(snapshot.validation_ok ? "ok" : "failed");
    writer.key("ok");
    writer.boolean(snapshot.validation_ok);
    writer.key("verify_hash_requested");
    writer.boolean(snapshot.verify_hash_requested);
    writer.key("warning_count");
    writer.unsigned_number(snapshot.warning_count);
    writer.key("error_count");
    writer.unsigned_number(snapshot.error_count);
    writer.key("info_count");
    writer.unsigned_number(snapshot.info_diagnostic_count);
    writer.key("diagnostic_count");
    writer.unsigned_number(snapshot.diagnostics.size());
    if (!snapshot.validation_ok) {
        writer.key("error");
        writer.begin_object();
        writer.key("category");
        writer.string(snapshot.validation_category);
        writer.key("section");
        writer.string(snapshot.validation_section);
        writer.key("message");
        writer.string(snapshot.validation_message);
        writer.key("has_offset");
        writer.boolean(snapshot.validation_has_offset);
        writer.key("offset");
        writer.unsigned_number(snapshot.validation_offset);
        writer.end_object();
    }
    writer.key("diagnostics");
    writer.begin_array();
    for (const DiagnosticMetadata& diagnostic : snapshot.diagnostics) {
        write_diagnostic(writer, diagnostic);
    }
    writer.end_array();
    writer.key("unsupported_features");
    writer.begin_array();
    for (const DiagnosticMetadata& diagnostic : snapshot.diagnostics) {
        if (diagnostic.category.rfind("unsupported", 0U) == 0U) {
            writer.string(diagnostic.message);
        }
    }
    writer.end_array();
    writer.end_object();
}

void write_json_extra_sections(JsonWriter& writer, const PackageSnapshot& snapshot) {
    writer.key("gatherable_text");
    writer.begin_array();
    for (const GatherableTextMetadata& entry : snapshot.gatherable_text) {
        writer.begin_object();
        writer.key("namespace");
        writer.string(entry.namespace_name);
        writer.key("source_string");
        writer.string(entry.source_string);
        writer.key("source_metadata");
        write_loc_metadata_value(writer, entry.source_metadata);
        writer.key("context_count");
        writer.unsigned_number(entry.info.context_count);
        writer.key("source_metadata_entry_count");
        writer.unsigned_number(entry.info.source_metadata_entry_count);
        writer.key("contexts");
        writer.begin_array();
        for (const GatherableTextContextMetadata& context : entry.contexts) {
            writer.begin_object();
            writer.key("key_name");
            writer.string(context.key_name);
            writer.key("site_description");
            writer.string(context.site_description);
            writer.key("is_editor_only");
            writer.boolean(context.info.is_editor_only != 0U);
            writer.key("is_optional");
            writer.boolean(context.info.is_optional != 0U);
            writer.key("dev_notes_present");
            writer.boolean(context.info.has_dev_notes != 0U);
            writer.key("dev_notes");
            writer.string(context.dev_notes);
            writer.key("info_metadata_entry_count");
            writer.unsigned_number(context.info.info_metadata_entry_count);
            writer.key("key_metadata_entry_count");
            writer.unsigned_number(context.info.key_metadata_entry_count);
            writer.key("info_metadata");
            write_loc_metadata_value(writer, context.info_metadata);
            writer.key("key_metadata");
            write_loc_metadata_value(writer, context.key_metadata);
            writer.end_object();
        }
        writer.end_array();
        writer.end_object();
    }
    writer.end_array();

    writer.key("import_type_hierarchies");
    writer.begin_array();
    for (const ImportTypeHierarchyMetadata& entry : snapshot.import_type_hierarchies) {
        writer.begin_object();
        writer.key("package_index");
        writer.signed_number(entry.package_index);
        writer.key("resolved_path");
        writer.string(entry.resolved_path);
        writer.key("super_type_count");
        writer.unsigned_number(entry.super_types.size());
        writer.key("super_types");
        writer.begin_array();
        for (const TypeResourceMetadata& resource : entry.super_types) {
            writer.begin_object();
            writer.key("type_name");
            writer.string(resource.type_name);
            writer.key("package_name");
            writer.string(resource.package_name);
            writer.key("class_name");
            writer.string(resource.class_name);
            writer.key("class_package_name");
            writer.string(resource.class_package_name);
            writer.end_object();
        }
        writer.end_array();
        writer.end_object();
    }
    writer.end_array();

    writer.key("offset_table");
    writer.begin_object();
    writer.key("row_count");
    writer.unsigned_number(snapshot.offset_table_rows.size());
    writer.key("rows");
    writer.begin_array();
    for (const OffsetTableRowMetadata& row : snapshot.offset_table_rows) {
        writer.begin_object();
        writer.key("fourcc");
        writer.string(row.fourcc);
        writer.key("reserved");
        writer.unsigned_number(row.info.reserved_field);
        writer.key("offset");
        writer.unsigned_number(row.info.offset);
        writer.key("size");
        writer.unsigned_number(row.info.size);
        writer.end_object();
    }
    writer.end_array();
    writer.key("nested_offset_count");
    writer.unsigned_number(snapshot.offset_table_nested_offsets.size());
    writer.key("nested_offsets");
    writer.begin_array();
    for (std::uint64_t offset : snapshot.offset_table_nested_offsets) {
        writer.unsigned_number(offset);
    }
    writer.end_array();
    writer.end_object();

    writer.key("preload_dependencies");
    writer.begin_array();
    for (std::int32_t dependency : snapshot.preload_dependencies) {
        writer.signed_number(dependency);
    }
    writer.end_array();
}

} // namespace cli

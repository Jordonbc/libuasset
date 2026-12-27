// SPDX-License-Identifier: MPL-2.0

#include "metadata_report.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "format.h"
#include "json_writer.h"
#include "metadata_json_sections.h"
#include "metadata_values.h"

namespace cli {

namespace {

void write_unsigned_array(JsonWriter& writer, const std::vector<std::uint32_t>& values) {
    writer.begin_array();
    for (std::uint32_t value : values) {
        writer.unsigned_number(value);
    }
    writer.end_array();
}

void write_string_array(JsonWriter& writer, const std::vector<std::string>& values) {
    writer.begin_array();
    for (const std::string& value : values) {
        writer.string(value);
    }
    writer.end_array();
}

void write_engine_version(JsonWriter& writer, const EngineVersionMetadata& version) {
    writer.begin_object();
    writer.key("present");
    writer.boolean(version.present);
    writer.key("major");
    writer.unsigned_number(version.major);
    writer.key("minor");
    writer.unsigned_number(version.minor);
    writer.key("patch");
    writer.unsigned_number(version.patch);
    writer.key("changelist");
    writer.unsigned_number(version.changelist_number);
    writer.key("changelist_raw");
    writer.unsigned_number(version.changelist);
    writer.key("licensee_build");
    writer.boolean(version.is_licensee_build);
    writer.key("branch");
    writer.string(version.branch);
    writer.end_object();
}

void write_guid(JsonWriter& writer, const GuidMetadata& guid) {
    if (guid.present) {
        writer.string(guid.formatted);
    } else {
        writer.null_value();
    }
}

void write_export(JsonWriter& writer, const ExportMetadata& export_meta) {
    writer.begin_object();
    writer.key("export_index");
    writer.unsigned_number(export_meta.index);
    writer.key("is_asset");
    writer.boolean(export_meta.is_asset);
    writer.key("name");
    writer.string(export_meta.object_name);
    writer.key("asset_name");
    writer.string(export_meta.object_name);
    writer.key("object_name");
    writer.string(export_meta.object_name);
    writer.key("object_path");
    writer.string(export_meta.object_path);
    writer.key("class_name");
    writer.string(export_meta.class_name);
    writer.key("asset_class");
    writer.string(export_meta.class_name);
    writer.key("class_path");
    writer.string(export_meta.class_path);
    writer.key("asset_class_path");
    writer.string(export_meta.class_path);
    writer.key("class_path_state");
    writer.string(metadata_state_name(export_meta.class_path_state));
    writer.key("super_class_path");
    writer.string(export_meta.super_class_path);
    writer.key("super_class_state");
    writer.string(metadata_state_name(export_meta.super_class_state));
    writer.key("parent_class");
    writer.string(export_meta.parent_class);
    writer.key("parent_class_state");
    writer.string(metadata_state_name(export_meta.parent_class_state));
    writer.key("generated_class");
    writer.string(export_meta.generated_class);
    writer.key("generated_class_state");
    writer.string(metadata_state_name(export_meta.generated_class_state));
    writer.key("class_index");
    writer.signed_number(export_meta.class_index);
    writer.key("super_index");
    writer.signed_number(export_meta.super_index);
    writer.key("template_index");
    writer.signed_number(export_meta.template_index);
    writer.key("outer_index");
    writer.signed_number(export_meta.outer_index);
    writer.key("object_flags");
    writer.unsigned_number(export_meta.object_flags);
    writer.key("object_flags_hex");
    writer.string(format_hex32(export_meta.object_flags));
    writer.key("package_flags");
    writer.unsigned_number(export_meta.package_flags);
    writer.key("package_flags_hex");
    writer.string(format_hex32(export_meta.package_flags));
    writer.key("serial_offset");
    writer.signed_number(export_meta.serial_offset);
    writer.key("serial_size");
    writer.signed_number(export_meta.serial_size);
    writer.key("script_start");
    writer.signed_number(export_meta.script_start);
    writer.key("script_end");
    writer.signed_number(export_meta.script_end);
    writer.key("has_script_offsets");
    writer.boolean(export_meta.has_script_offsets);
    writer.key("forced_export");
    writer.boolean(export_meta.forced_export);
    writer.key("not_for_client");
    writer.boolean(export_meta.not_for_client);
    writer.key("not_for_server");
    writer.boolean(export_meta.not_for_server);
    writer.key("is_inherited_instance");
    writer.boolean(export_meta.is_inherited_instance);
    writer.key("not_always_loaded_for_editor_game");
    writer.boolean(export_meta.not_always_loaded_for_editor_game);
    writer.key("dependencies");
    writer.begin_array();
    for (const DependencyMetadata& dependency : export_meta.dependencies) {
        writer.begin_object();
        writer.key("raw_index");
        writer.signed_number(dependency.raw_index);
        writer.key("resolved_path");
        writer.string(dependency.resolved_path);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
}

void write_registry_object(JsonWriter& writer, const RegistryObjectMetadata& object) {
    writer.begin_object();
    writer.key("object_path");
    writer.string(object.object_path);
    writer.key("class_name");
    writer.string(object.class_name);
    writer.key("tags");
    writer.begin_array();
    for (const StringPair& tag : object.tags) {
        writer.begin_object();
        writer.key("key");
        writer.string(tag.first);
        writer.key("value");
        writer.string(tag.second);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
}

void write_metadata_object(JsonWriter& writer, const MetadataObjectMetadata& object) {
    writer.begin_object();
    writer.key("object_path");
    writer.string(object.object_path);
    writer.key("tags");
    writer.begin_array();
    for (const StringPair& tag : object.tags) {
        writer.begin_object();
        writer.key("key");
        writer.string(tag.first);
        writer.key("value");
        writer.string(tag.second);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
}

} // namespace

void render_json(const PackageSnapshot& snapshot, std::ostream& out) {
    JsonWriter writer(out);
    writer.key("file");
    writer.begin_object();
    writer.key("filename");
    writer.string(snapshot.file.filename);
    writer.key("path");
    writer.string(snapshot.file.path);
    writer.key("size_bytes");
    writer.unsigned_number(snapshot.file.size_bytes);
    writer.key("size_human");
    writer.string(format_size_human(snapshot.file.size_bytes));
    writer.key("package_type");
    writer.string(package_type_label(snapshot));
    writer.key("extension");
    writer.string(snapshot.file.extension);
    writer.key("signature");
    writer.string(format_hex32(snapshot.file.package_tag));
    writer.key("tag");
    writer.unsigned_number(snapshot.file.package_tag);
    writer.key("byte_order");
    writer.string(snapshot.file.byte_swapped ? "big-endian" : "little-endian");
    writer.key("byte_swapped");
    writer.boolean(snapshot.file.byte_swapped);
    writer.end_object();

    writer.key("package");
    writer.begin_object();
    writer.key("name");
    writer.string(snapshot.package_name);
    writer.key("localization_id");
    writer.string(snapshot.localization_id);
    writer.key("legacy_guid");
    write_guid(writer, snapshot.legacy_guid);
    writer.key("persistent_guid");
    write_guid(writer, snapshot.persistent_guid);
    writer.key("owner_persistent_guid");
    write_guid(writer, snapshot.owner_guid);
    writer.key("saved_hash");
    if (snapshot.info.has_saved_hash != 0U) {
        writer.string(saved_hash_hex(snapshot.info));
    } else {
        writer.null_value();
    }
    writer.key("has_saved_hash");
    writer.boolean(snapshot.info.has_saved_hash != 0U);
    writer.key("saved_hash_verified");
    writer.boolean(snapshot.info.saved_hash_verified != 0U);
    writer.key("package_flags");
    writer.unsigned_number(snapshot.info.package_flags);
    writer.key("package_flags_hex");
    writer.string(format_hex32(snapshot.info.package_flags));
    writer.key("package_flags_decoded");
    writer.string(snapshot.flags_decoded);
    writer.key("effective_package_flags");
    writer.unsigned_number(snapshot.info.effective_package_flags);
    writer.key("effective_package_flags_hex");
    writer.string(format_hex32(snapshot.info.effective_package_flags));
    writer.key("effective_package_flags_decoded");
    writer.string(snapshot.effective_flags_decoded);
    writer.key("cooked");
    writer.boolean(snapshot.details.is_cooked != 0U);
    writer.key("editor_only");
    writer.boolean(snapshot.details.is_editor_only != 0U);
    writer.key("filter_editor_only");
    writer.boolean(snapshot.details.is_filter_editor_only != 0U);
    writer.key("unversioned_properties");
    writer.boolean(snapshot.details.is_unversioned != 0U);
    writer.key("contains_map");
    writer.boolean(snapshot.details.contains_map != 0U);
    writer.key("contains_map_data");
    writer.boolean(snapshot.details.contains_map_data != 0U);
    writer.key("contains_script");
    writer.boolean(snapshot.details.contains_script != 0U);
    writer.key("contains_no_asset");
    writer.boolean(snapshot.details.contains_no_asset != 0U);
    writer.key("package_source");
    writer.unsigned_number(snapshot.details.package_source);
    writer.key("package_source_hex");
    writer.string(format_hex32(snapshot.details.package_source));
    writer.key("compression_flags");
    writer.unsigned_number(snapshot.details.compression_flags);
    writer.key("compressed_chunk_count");
    writer.unsigned_number(snapshot.details.compressed_chunk_count);
    writer.key("generation_count");
    writer.unsigned_number(snapshot.details.generation_count);
    writer.key("generations");
    writer.begin_array();
    for (const GenerationMetadata& generation : snapshot.generations) {
        writer.begin_object();
        writer.key("export_count");
        writer.signed_number(generation.export_count);
        writer.key("name_count");
        writer.signed_number(generation.name_count);
        writer.end_object();
    }
    writer.end_array();
    writer.key("additional_packages_to_cook");
    write_string_array(writer, snapshot.additional_packages);
    writer.key("chunk_ids");
    writer.begin_array();
    for (std::int32_t chunk_id : snapshot.chunk_ids) {
        writer.signed_number(chunk_id);
    }
    writer.end_array();
    writer.key("has_legacy_chunk_id");
    writer.boolean(snapshot.details.has_legacy_chunk_id != 0U);
    writer.key("legacy_chunk_id");
    writer.signed_number(snapshot.details.legacy_chunk_id);
    writer.end_object();

    writer.key("version");
    writer.begin_object();
    writer.key("legacy_file_version");
    writer.signed_number(snapshot.info.legacy_file_version);
    writer.key("raw_legacy_file_version");
    writer.signed_number(snapshot.details.raw_legacy_file_version);
    writer.key("raw_legacy_file_version_hex");
    writer.string(
        format_hex32(static_cast<std::uint32_t>(snapshot.details.raw_legacy_file_version)));
    writer.key("packed_offset_table_offset");
    if (snapshot.details.has_packed_offset_table != 0U) {
        writer.unsigned_number(snapshot.details.packed_offset_table_offset);
    } else {
        writer.null_value();
    }
    writer.key("legacy_ue3_version");
    writer.signed_number(snapshot.info.legacy_ue3_version);
    writer.key("file_version_ue4");
    writer.signed_number(snapshot.info.file_version_ue4);
    writer.key("file_version_ue5");
    writer.signed_number(snapshot.info.file_version_ue5);
    writer.key("file_version_licensee");
    writer.signed_number(snapshot.info.file_version_licensee);
    writer.key("custom_version_count");
    writer.unsigned_number(snapshot.info.custom_version_count);
    writer.key("saved_engine_version");
    write_engine_version(writer, snapshot.saved_engine);
    writer.key("compatible_engine_version");
    write_engine_version(writer, snapshot.compatible_engine);
    writer.key("engine_changelist");
    if (snapshot.has_legacy_engine_changelist) {
        writer.signed_number(snapshot.legacy_engine_changelist);
    } else {
        writer.null_value();
    }
    writer.key("custom_versions");
    writer.begin_array();
    for (const CustomVersionMetadata& custom : snapshot.custom_versions) {
        writer.begin_object();
        writer.key("key");
        writer.string(custom.key);
        writer.key("version");
        writer.signed_number(custom.version);
        writer.key("has_friendly_name");
        writer.boolean(custom.has_friendly_name);
        writer.key("friendly_name");
        writer.string(custom.friendly_name);
        writer.key("is_registered");
        writer.boolean(custom.is_registered);
        writer.key("registered_name");
        writer.string(custom.registered_name);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();

    writer.key("assets");
    writer.begin_array();
    for (const ExportMetadata& asset : snapshot.assets) {
        write_export(writer, asset);
    }
    writer.end_array();

    writer.key("exports");
    writer.begin_array();
    for (const ExportMetadata& export_meta : snapshot.exports) {
        write_export(writer, export_meta);
    }
    writer.end_array();

    writer.key("imports");
    writer.begin_array();
    for (const ImportMetadata& entry : snapshot.imports) {
        writer.begin_object();
        writer.key("index");
        writer.unsigned_number(entry.index);
        writer.key("class_package");
        writer.string(entry.class_package);
        writer.key("class_name");
        writer.string(entry.class_name);
        writer.key("object_name");
        writer.string(entry.object_name);
        writer.key("outer_index");
        writer.signed_number(entry.outer_index);
        writer.key("has_package_name");
        writer.boolean(entry.has_package_name);
        writer.key("package_name");
        writer.string(entry.package_name);
        writer.key("import_optional");
        writer.boolean(entry.import_optional);
        writer.end_object();
    }
    writer.end_array();

    writer.key("names");
    writer.begin_array();
    for (const NameEntryMetadata& entry : snapshot.names) {
        writer.begin_object();
        writer.key("index");
        writer.unsigned_number(entry.index);
        writer.key("name");
        writer.string(entry.name);
        writer.end_object();
    }
    writer.end_array();

    writer.key("asset_registry");
    writer.begin_object();
    writer.key("present");
    writer.boolean(snapshot.details.has_asset_registry != 0U);
    writer.key("object_count");
    writer.unsigned_number(snapshot.details.asset_registry_object_count);
    writer.key("tag_count");
    writer.unsigned_number(snapshot.details.asset_registry_tag_total_count);
    writer.key("dependency");
    writer.begin_object();
    writer.key("present");
    writer.boolean(snapshot.details.has_asset_registry_dependency != 0U);
    writer.key("dependency_data_offset");
    writer.signed_number(snapshot.details.asset_registry_dependency_data_offset);
    writer.key("import_used_in_game_bits");
    writer.unsigned_number(snapshot.details.asset_registry_import_used_bits);
    writer.key("import_used_in_game_bit_count");
    writer.signed_number(snapshot.details.asset_registry_import_used_bit_count);
    writer.key("soft_package_used_in_game_bits");
    writer.unsigned_number(snapshot.details.asset_registry_soft_package_used_bits);
    writer.key("soft_package_used_in_game_bit_count");
    writer.signed_number(snapshot.details.asset_registry_soft_package_used_bit_count);
    writer.key("import_used_in_game_words");
    write_unsigned_array(writer, snapshot.import_used_in_game_words);
    writer.key("soft_package_used_in_game_words");
    write_unsigned_array(writer, snapshot.soft_package_used_in_game_words);
    writer.key("extra_package_dependencies");
    writer.begin_array();
    for (const ExtraDependencyMetadata& dependency : snapshot.extra_dependencies) {
        writer.begin_object();
        writer.key("name");
        writer.string(dependency.name);
        writer.key("flags");
        writer.unsigned_number(dependency.flags);
        writer.key("flags_hex");
        writer.string(format_hex32(dependency.flags));
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
    writer.key("objects");
    writer.begin_array();
    for (const RegistryObjectMetadata& object : snapshot.registry_objects) {
        write_registry_object(writer, object);
    }
    writer.end_array();
    writer.end_object();

    writer.key("structure");
    write_json_structure(writer, snapshot);

    writer.key("metadata");
    writer.begin_object();
    writer.key("object_entries");
    writer.begin_array();
    for (const MetadataObjectMetadata& object : snapshot.metadata_objects) {
        write_metadata_object(writer, object);
    }
    writer.end_array();
    writer.key("root_entries");
    writer.begin_array();
    for (const MetadataRootMetadata& entry : snapshot.metadata_roots) {
        writer.begin_object();
        writer.key("key");
        writer.string(entry.key);
        writer.key("value");
        writer.string(entry.value);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();

    write_json_extra_sections(writer, snapshot);

    writer.key("searchable_names");
    writer.begin_array();
    for (const SearchableNameMetadata& entry : snapshot.searchable_names) {
        writer.begin_object();
        writer.key("package_index");
        writer.signed_number(entry.package_index);
        writer.key("resolved_path");
        writer.string(entry.resolved_path);
        writer.key("names");
        write_string_array(writer, entry.names);
        writer.end_object();
    }
    writer.end_array();

    writer.key("thumbnails");
    writer.begin_array();
    for (const ThumbnailMetadata& entry : snapshot.thumbnails) {
        writer.begin_object();
        writer.key("object_class_name");
        writer.string(entry.object_class_name);
        writer.key("object_path");
        writer.string(entry.object_path);
        writer.key("width");
        writer.signed_number(entry.info.width);
        writer.key("height");
        writer.signed_number(entry.info.height);
        writer.key("is_jpeg");
        writer.boolean(entry.info.is_jpeg != 0U);
        writer.key("compressed_size");
        writer.unsigned_number(entry.info.compressed_size);
        writer.key("original_file_offset");
        writer.signed_number(entry.info.original_file_offset);
        writer.key("payload_offset");
        writer.unsigned_number(entry.info.payload_offset);
        writer.end_object();
    }
    writer.end_array();

    writer.key("soft_package_references");
    write_string_array(writer, snapshot.soft_package_references);
    writer.key("soft_object_paths");
    write_string_array(writer, snapshot.soft_object_paths);
    writer.key("world_tile");
    write_json_world_tile(writer, snapshot.world_tile);
    writer.key("trailer");
    write_json_trailer(writer, snapshot.trailer);
    writer.key("validation");
    write_json_validation(writer, snapshot);

    writer.key("legacy_file_version");
    writer.signed_number(snapshot.info.legacy_file_version);
    writer.key("legacy_ue3_version");
    writer.signed_number(snapshot.info.legacy_ue3_version);
    writer.key("file_version_ue4");
    writer.signed_number(snapshot.info.file_version_ue4);
    writer.key("file_version_ue5");
    writer.signed_number(snapshot.info.file_version_ue5);
    writer.key("file_version_licensee");
    writer.signed_number(snapshot.info.file_version_licensee);
    writer.key("package_flags");
    writer.unsigned_number(snapshot.info.package_flags);
    writer.key("effective_package_flags");
    writer.unsigned_number(snapshot.info.effective_package_flags);
    writer.key("custom_version_count");
    writer.unsigned_number(snapshot.info.custom_version_count);
    writer.key("name_count");
    writer.unsigned_number(snapshot.info.name_count);
    writer.key("import_count");
    writer.unsigned_number(snapshot.info.import_count);
    writer.key("export_count");
    writer.unsigned_number(snapshot.info.export_count);
    writer.key("total_header_size");
    writer.signed_number(snapshot.info.total_header_size);
    writer.key("bulk_data_start_offset");
    writer.signed_number(snapshot.info.bulk_data_start_offset);
    writer.key("payload_toc_offset");
    writer.signed_number(snapshot.info.payload_toc_offset);
    writer.key("data_resource_offset");
    writer.signed_number(snapshot.info.data_resource_offset);
    writer.key("has_trailer");
    writer.boolean(snapshot.info.has_trailer != 0U);
    writer.key("byte_swapped");
    writer.boolean(snapshot.info.byte_swapped != 0U);
    writer.key("has_saved_hash");
    writer.boolean(snapshot.info.has_saved_hash != 0U);
    writer.key("saved_hash_verified");
    writer.boolean(snapshot.info.saved_hash_verified != 0U);
    writer.key("diagnostic_count");
    writer.unsigned_number(snapshot.info.diagnostic_count);
    writer.end_object();
    writer.finish();
}

} // namespace cli

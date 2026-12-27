// SPDX-License-Identifier: MPL-2.0

#include "metadata_report.h"

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "format.h"
#include "metadata_values.h"

namespace cli {

namespace {

constexpr std::size_t kVerboseLabelWidth = 36U;
constexpr std::int32_t kLocMetadataTypeBool = 1;
constexpr std::int32_t kLocMetadataTypeString = 2;
constexpr std::int32_t kLocMetadataTypeArray = 3;
constexpr std::int32_t kLocMetadataTypeObject = 4;

void write_heading(std::ostream& out, const TerminalStyle& style, const std::string& title) {
    out << apply_style(style, TextStyle::heading, title) << "\n";
}

void write_field(std::ostream& out, const TerminalStyle& style, const std::string& label,
                 const std::string& value, TextStyle value_role = TextStyle::value) {
    const std::string label_text = aligned_field(label, "", kVerboseLabelWidth);
    out << "  " << apply_style(style, TextStyle::label, label_text)
        << apply_style(style, value_role, value) << "\n";
}

void write_item(std::ostream& out, const TerminalStyle& style, const std::string& text,
                TextStyle role = TextStyle::value) {
    out << "  " << apply_style(style, role, text) << "\n";
}

std::string optional_text(bool present, const std::string& value) {
    return present ? (value.empty() ? std::string("(empty)") : value) : std::string("absent");
}

std::string guid_text(const GuidMetadata& guid) {
    return guid.present ? guid.formatted : std::string("absent");
}

std::string engine_branch_text(const EngineVersionMetadata& version) {
    if (!version.present) {
        return "absent";
    }
    return version.branch.empty() ? std::string("(empty)") : version.branch;
}

std::string engine_changelist_text(const EngineVersionMetadata& version) {
    if (!version.present) {
        return "absent";
    }
    return std::to_string(version.changelist_number);
}

std::string format_word_list(const std::vector<std::uint32_t>& words) {
    if (words.empty()) {
        return "none";
    }
    std::string text;
    for (std::size_t index = 0U; index < words.size(); ++index) {
        if (index > 0U) {
            text += ", ";
        }
        text += format_hex32(words[index]);
    }
    return text;
}

std::string loc_metadata_value_label(const LocMetadataValueMetadata& value) {
    switch (value.type) {
    case kLocMetadataTypeBool:
        return std::string("bool(") + yes_no(value.bool_value) + ")";
    case kLocMetadataTypeString:
        return "string(\"" + value.string_value + "\")";
    case kLocMetadataTypeArray:
        return "array(" + std::to_string(value.array_values.size()) + ")";
    case kLocMetadataTypeObject:
        return "object(" + std::to_string(value.object_entries.size()) + ")";
    default:
        return "type(" + std::to_string(value.type) + ")";
    }
}

void render_loc_metadata_value(const LocMetadataValueMetadata& value, std::size_t indent,
                               const TerminalStyle& style, std::ostream& out) {
    const std::string prefix(indent, ' ');
    if (value.type == kLocMetadataTypeArray) {
        for (std::size_t index = 0U; index < value.array_values.size(); ++index) {
            const LocMetadataValueMetadata& child = value.array_values[index];
            write_item(out, style,
                       prefix + "[" + std::to_string(index) + "] " +
                           loc_metadata_value_label(child));
            render_loc_metadata_value(child, indent + 2U, style, out);
        }
        return;
    }
    if (value.type == kLocMetadataTypeObject) {
        for (const LocMetadataEntryMetadata& entry : value.object_entries) {
            write_item(out, style,
                       prefix + entry.key + " = " + loc_metadata_value_label(entry.value));
            render_loc_metadata_value(entry.value, indent + 2U, style, out);
        }
    }
}

std::string legacy_file_version_text(const PackageSnapshot& snapshot) {
    return std::to_string(snapshot.info.legacy_file_version);
}

std::string raw_legacy_file_version_text(const PackageSnapshot& snapshot) {
    const std::uint32_t raw = static_cast<std::uint32_t>(snapshot.details.raw_legacy_file_version);
    return std::to_string(snapshot.details.raw_legacy_file_version) + " (" + format_hex32(raw) +
           ")";
}

void render_file_information(const PackageSnapshot& snapshot, const TerminalStyle& style,
                             std::ostream& out) {
    write_heading(out, style, "FILE INFORMATION");
    write_field(out, style, "Filename", snapshot.file.filename);
    write_field(out, style, "Path", snapshot.file.path);
    write_field(out, style, "File size", format_size_both(snapshot.file.size_bytes));
    write_field(out, style, "Package type", package_type_label(snapshot));
    write_field(out, style, "Package signature", format_hex32(snapshot.file.package_tag));
    write_field(out, style, "Byte order",
                snapshot.file.byte_swapped ? "Byte-swapped (big-endian)" : "Little-endian");
    write_field(out, style, "ByteSwapped", yes_no(snapshot.file.byte_swapped));
}

void render_package_information(const PackageSnapshot& snapshot, const TerminalStyle& style,
                                std::ostream& out) {
    write_heading(out, style, "PACKAGE INFORMATION");
    write_field(out, style, "Package name", optional_text(true, snapshot.package_name));
    write_field(out, style, "Localization ID", optional_text(true, snapshot.localization_id));
    write_field(out, style, "Legacy package GUID", guid_text(snapshot.legacy_guid));
    write_field(out, style, "Persistent package GUID", guid_text(snapshot.persistent_guid));
    write_field(out, style, "Owner persistent GUID", guid_text(snapshot.owner_guid));
    std::string hash_value = "absent";
    if (snapshot.info.has_saved_hash != 0U) {
        hash_value = saved_hash_hex(snapshot.info);
    }
    write_field(out, style, "Saved hash", hash_value);
    write_field(out, style, "Saved hash verified", yes_no(snapshot.info.saved_hash_verified != 0U));
    write_field(out, style, "Package flags",
                format_hex32(snapshot.info.package_flags) + " (" + snapshot.flags_decoded + ")");
    write_field(out, style, "Effective package flags",
                format_hex32(snapshot.info.effective_package_flags) + " (" +
                    snapshot.effective_flags_decoded + ")");
    write_field(out, style, "Cooked", yes_no(snapshot.details.is_cooked != 0U),
                snapshot.details.is_cooked != 0U ? TextStyle::warning : TextStyle::value);
    write_field(out, style, "Editor-only filtered",
                yes_no(snapshot.details.is_filter_editor_only != 0U));
    write_field(out, style, "Editor-only flag", yes_no(snapshot.details.is_editor_only != 0U));
    write_field(out, style, "Unversioned properties",
                yes_no(snapshot.details.is_unversioned != 0U));
    write_field(out, style, "Contains map", yes_no(snapshot.details.contains_map != 0U));
    write_field(out, style, "Contains map data", yes_no(snapshot.details.contains_map_data != 0U));
    write_field(out, style, "Contains script", yes_no(snapshot.details.contains_script != 0U));
    write_field(out, style, "Contains no asset", yes_no(snapshot.details.contains_no_asset != 0U));
    write_field(out, style, "Package source", format_hex32(snapshot.details.package_source));
    write_field(out, style, "Compression flags",
                format_hex32(snapshot.details.compression_flags) + " (" +
                    std::to_string(snapshot.details.compressed_chunk_count) + " chunks)");
    write_field(out, style, "Generations", std::to_string(snapshot.details.generation_count));
    for (std::size_t index = 0U; index < snapshot.generations.size(); ++index) {
        const GenerationMetadata& generation = snapshot.generations[index];
        write_item(out, style,
                   "[" + std::to_string(index) +
                       "] export_count=" + std::to_string(generation.export_count) +
                       ", name_count=" + std::to_string(generation.name_count));
    }
    write_field(out, style, "Additional packages to cook",
                std::to_string(snapshot.details.additional_package_count));
    for (std::size_t index = 0U; index < snapshot.additional_packages.size(); ++index) {
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + snapshot.additional_packages[index]);
    }
    write_field(out, style, "Chunk IDs", std::to_string(snapshot.details.chunk_id_count));
    for (std::size_t index = 0U; index < snapshot.chunk_ids.size(); ++index) {
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + std::to_string(snapshot.chunk_ids[index]));
    }
    write_field(out, style, "Legacy chunk id",
                snapshot.details.has_legacy_chunk_id != 0U
                    ? std::to_string(snapshot.details.legacy_chunk_id)
                    : std::string("absent"));
}

void render_version_information(const PackageSnapshot& snapshot, const TerminalStyle& style,
                                std::ostream& out) {
    write_heading(out, style, "VERSION INFORMATION");
    write_field(out, style, "Legacy file version", legacy_file_version_text(snapshot));
    write_field(out, style, "Raw legacy file version", raw_legacy_file_version_text(snapshot));
    if (snapshot.details.has_packed_offset_table != 0U) {
        write_field(out, style, "Packed offset table",
                    std::to_string(snapshot.details.packed_offset_table_offset));
    } else {
        write_field(out, style, "Packed offset table", "absent");
    }
    write_field(out, style, "Legacy UE3 version", std::to_string(snapshot.info.legacy_ue3_version));
    write_field(out, style, "UE4 package version", std::to_string(snapshot.info.file_version_ue4));
    write_field(out, style, "UE5 package version", std::to_string(snapshot.info.file_version_ue5));
    write_field(out, style, "Licensee version",
                std::to_string(snapshot.info.file_version_licensee));
    write_field(out, style, "Custom version count",
                std::to_string(snapshot.info.custom_version_count));
    write_field(out, style, "Saved engine version", format_engine_version(snapshot.saved_engine));
    write_field(out, style, "Saved engine changelist",
                engine_changelist_text(snapshot.saved_engine));
    write_field(out, style, "Saved engine branch", engine_branch_text(snapshot.saved_engine));
    write_field(out, style, "Compatible engine version",
                format_engine_version(snapshot.compatible_engine));
    write_field(out, style, "Compatible engine changelist",
                engine_changelist_text(snapshot.compatible_engine));
    write_field(out, style, "Compatible engine branch",
                engine_branch_text(snapshot.compatible_engine));
    write_field(out, style, "Engine changelist",
                snapshot.has_legacy_engine_changelist
                    ? std::to_string(snapshot.legacy_engine_changelist)
                    : std::string("absent"));
    write_field(out, style, "Engine branch",
                "saved=" + engine_branch_text(snapshot.saved_engine) +
                    " compatible=" + engine_branch_text(snapshot.compatible_engine));
    write_field(out, style, "Custom versions", std::to_string(snapshot.custom_versions.size()));
    for (std::size_t index = 0U; index < snapshot.custom_versions.size(); ++index) {
        const CustomVersionMetadata& custom = snapshot.custom_versions[index];
        std::string line = "[" + std::to_string(index) + "] " + custom.key + " = " +
                           std::to_string(custom.version);
        if (custom.has_friendly_name) {
            line += " friendly_name=\"" + custom.friendly_name + "\"";
        }
        if (custom.is_registered) {
            line += " registered=" + custom.registered_name;
        }
        write_item(out, style, line);
    }
}

void render_single_export(std::ostream& out, const TerminalStyle& style,
                          const ExportMetadata& export_meta, const std::string& indent,
                          bool include_dependencies) {
    const std::string prefix = indent;
    write_item(out, style, prefix + "Export index: " + std::to_string(export_meta.index));
    write_item(out, style, prefix + "Object name: " + export_meta.object_name);
    write_item(out, style, prefix + "Object path: " + export_meta.object_path);
    write_item(
        out, style,
        prefix + "Class name: " +
            (export_meta.class_name.empty() ? std::string("unknown") : export_meta.class_name));
    write_item(out, style,
               prefix + "Class path: " +
                   format_state_value(export_meta.class_path_state, export_meta.class_path));
    write_item(out, style,
               prefix + "Super class: " +
                   format_state_value(export_meta.super_class_state, export_meta.super_class_path));
    write_item(out, style,
               prefix + "Parent class: " +
                   format_state_value(export_meta.parent_class_state, export_meta.parent_class));
    write_item(
        out, style,
        prefix + "Generated class: " +
            format_state_value(export_meta.generated_class_state, export_meta.generated_class));
    write_item(out, style,
               prefix + "ClassIndex: " + std::to_string(export_meta.class_index) +
                   " SuperIndex: " + std::to_string(export_meta.super_index) +
                   " TemplateIndex: " + std::to_string(export_meta.template_index) +
                   " OuterIndex: " + std::to_string(export_meta.outer_index));
    write_item(out, style,
               prefix + "Object flags: " + format_hex32(export_meta.object_flags) +
                   " Package flags: " + format_hex32(export_meta.package_flags));
    write_item(out, style,
               prefix + "Serial offset: " + std::to_string(export_meta.serial_offset) +
                   " Serial size: " + std::to_string(export_meta.serial_size));
    write_item(out, style,
               prefix + "Script offsets: [" + std::to_string(export_meta.script_start) + ", " +
                   std::to_string(export_meta.script_end) + ")" +
                   (export_meta.has_script_offsets ? "" : " (not serialized)"));
    write_item(out, style,
               prefix + "Flags: is_asset=" + yes_no(export_meta.is_asset) +
                   " forced=" + yes_no(export_meta.forced_export) +
                   " not_for_client=" + yes_no(export_meta.not_for_client) +
                   " not_for_server=" + yes_no(export_meta.not_for_server) +
                   " inherited=" + yes_no(export_meta.is_inherited_instance));
    if (include_dependencies && !export_meta.dependencies.empty()) {
        write_item(out, style,
                   prefix + "Dependencies (" + std::to_string(export_meta.dependencies.size()) +
                       "):");
        for (const DependencyMetadata& dependency : export_meta.dependencies) {
            std::string line = prefix + "  raw=" + std::to_string(dependency.raw_index);
            if (!dependency.resolved_path.empty()) {
                line += " path=" + dependency.resolved_path;
            }
            write_item(out, style, line);
        }
    }
}

void render_asset_information(const PackageSnapshot& snapshot, const TerminalStyle& style,
                              std::ostream& out) {
    write_heading(out, style, "ASSET INFORMATION");
    write_field(out, style, "Asset exports (bIsAsset)", std::to_string(snapshot.assets.size()));
    if (snapshot.assets.empty()) {
        write_item(out, style, "(no exports marked bIsAsset)");
    } else {
        for (std::size_t index = 0U; index < snapshot.assets.size(); ++index) {
            const ExportMetadata& asset = snapshot.assets[index];
            write_item(out, style,
                       "Asset[" + std::to_string(index) + "] export " +
                           std::to_string(asset.index) + ":");
            write_item(out, style, "  Asset name: " + asset.object_name);
            write_item(out, style,
                       "  Asset class: " +
                           (asset.class_name.empty() ? std::string("unknown") : asset.class_name));
            write_item(out, style,
                       "  Asset class path: " +
                           format_state_value(asset.class_path_state, asset.class_path));
            write_item(out, style, "  Object path: " + asset.object_path);
            write_item(out, style,
                       "  Super class: " +
                           format_state_value(asset.super_class_state, asset.super_class_path));
            write_item(out, style,
                       "  Parent class: " +
                           format_state_value(asset.parent_class_state, asset.parent_class));
            write_item(out, style,
                       "  Generated class: " +
                           format_state_value(asset.generated_class_state, asset.generated_class));
            write_item(out, style, "  Object flags: " + format_hex32(asset.object_flags));
            write_item(out, style,
                       "  Serial offset: " + std::to_string(asset.serial_offset) +
                           " Serial size: " + std::to_string(asset.serial_size));
        }
    }
    write_field(out, style, "Asset Registry objects",
                std::to_string(snapshot.registry_objects.size()));
    for (std::size_t index = 0U; index < snapshot.registry_objects.size(); ++index) {
        const RegistryObjectMetadata& object = snapshot.registry_objects[index];
        write_item(out, style,
                   "Registry object[" + std::to_string(index) + "]: " + object.object_path +
                       " class=" + object.class_name +
                       " tags=" + std::to_string(object.tags.size()));
        for (const StringPair& tag : object.tags) {
            write_item(out, style, "  " + tag.first + " = " + tag.second);
        }
    }
    write_field(out, style, "Asset Registry dependency",
                snapshot.details.has_asset_registry_dependency != 0U ? "present" : "absent");
    if (snapshot.details.has_asset_registry_dependency_offset_field != 0U) {
        write_field(out, style, "Registry dependency offset",
                    std::to_string(snapshot.details.asset_registry_dependency_data_offset));
    }
    write_field(out, style, "ImportUsedInGame bits",
                std::to_string(snapshot.details.asset_registry_import_used_bits) + " / " +
                    std::to_string(snapshot.details.asset_registry_import_used_bit_count));
    write_field(out, style, "SoftPackageUsedInGame bits",
                std::to_string(snapshot.details.asset_registry_soft_package_used_bits) + " / " +
                    std::to_string(snapshot.details.asset_registry_soft_package_used_bit_count));
    write_field(out, style, "ImportUsedInGame words",
                format_word_list(snapshot.import_used_in_game_words));
    write_field(out, style, "SoftPackageUsedInGame words",
                format_word_list(snapshot.soft_package_used_in_game_words));
    write_field(out, style, "Extra package dependencies",
                std::to_string(snapshot.extra_dependencies.size()));
    for (std::size_t index = 0U; index < snapshot.extra_dependencies.size(); ++index) {
        const ExtraDependencyMetadata& dependency = snapshot.extra_dependencies[index];
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + dependency.name +
                       " flags=" + format_hex32(dependency.flags));
    }
}

void render_structure_information(const PackageSnapshot& snapshot, const TerminalStyle& style,
                                  std::ostream& out) {
    write_heading(out, style, "PACKAGE STRUCTURE");
    write_field(out, style, "Total header size",
                format_size_both(static_cast<std::uint64_t>(
                    snapshot.info.total_header_size > 0 ? snapshot.info.total_header_size : 0)));
    write_field(out, style, "Summary end offset",
                std::to_string(snapshot.details.summary_end_offset));
    write_field(out, style, "End tag offset", std::to_string(snapshot.details.end_tag_offset));
    write_field(out, style, "Name count", std::to_string(snapshot.info.name_count));
    write_field(out, style, "Import count", std::to_string(snapshot.info.import_count));
    write_field(out, style, "Export count", std::to_string(snapshot.info.export_count));
    write_field(out, style, "Cell tables",
                "exports=" + std::to_string(snapshot.details.cell_export_count) +
                    " offset=" + std::to_string(snapshot.details.cell_export_offset) +
                    ", imports=" + std::to_string(snapshot.details.cell_import_count) +
                    " offset=" + std::to_string(snapshot.details.cell_import_offset));
    write_field(out, style, "Depends export count",
                std::to_string(snapshot.info.depends_export_count));
    write_field(out, style, "Dependency entries",
                std::to_string(snapshot.details.depends_entry_count));
    write_field(out, style, "Soft package references",
                std::to_string(snapshot.info.soft_package_reference_count));
    write_field(out, style, "Soft object paths",
                std::to_string(snapshot.info.soft_object_path_count));
    write_field(out, style, "Gatherable text entries",
                std::to_string(snapshot.details.gatherable_text_count));
    write_field(out, style, "Package metadata entries",
                "objects=" + std::to_string(snapshot.details.metadata_object_entry_count) +
                    ", roots=" + std::to_string(snapshot.details.metadata_root_entry_count));
    write_field(out, style, "Searchable names",
                "maps=" + std::to_string(snapshot.details.searchable_name_entry_count) +
                    ", names=" + std::to_string(snapshot.details.searchable_name_total_count));
    write_field(out, style, "Thumbnails",
                std::to_string(snapshot.details.thumbnail_count) + " (" +
                    format_size_both(snapshot.details.thumbnail_payload_bytes) + ")");
    write_field(out, style, "Import type hierarchies",
                std::to_string(snapshot.details.import_type_hierarchy_count));
    write_field(out, style, "Preload dependencies",
                "summary=" + std::to_string(snapshot.details.preload_dependency_count) +
                    ", loaded=" + std::to_string(snapshot.details.preload_dependency_loaded_count));
    write_field(out, style, "Names referenced from export data",
                std::to_string(snapshot.details.names_referenced_from_export_data_count));
    write_field(
        out, style, "Offset table",
        snapshot.details.has_offset_table != 0U
            ? "present (version=" + std::to_string(snapshot.details.offset_table_version) +
                  ", entry_size=" + std::to_string(snapshot.details.offset_table_entry_size) +
                  ", rows=" + std::to_string(snapshot.details.offset_table_row_count) +
                  ", nested=" + std::to_string(snapshot.details.offset_table_nested_count) + ")"
            : std::string("absent"));
    write_field(out, style, "Bulk data start offset",
                std::to_string(snapshot.info.bulk_data_start_offset));
    write_field(out, style, "Bulk data region size",
                format_size_both(snapshot.details.bulk_data_region_size));
    write_field(out, style, "DataResourceOffset",
                std::to_string(snapshot.info.data_resource_offset));
    write_field(out, style, "Package trailer",
                snapshot.details.has_package_trailer != 0U
                    ? "present (version=" + std::to_string(snapshot.details.trailer_version) +
                          ", entries=" + std::to_string(snapshot.details.trailer_entry_count) + ")"
                    : std::string("absent"));
    write_field(out, style, "World tile info",
                snapshot.details.has_world_tile != 0U ? "present" : "absent");
    if (snapshot.details.has_num_texture_allocations != 0U) {
        write_field(out, style, "NumTextureAllocations",
                    std::to_string(snapshot.details.num_texture_allocations));
    }
    write_field(out, style, "Sections (" + std::to_string(snapshot.sections.size()) + ")", "");
    for (std::size_t index = 0U; index < snapshot.sections.size(); ++index) {
        const SectionMetadata& section = snapshot.sections[index];
        std::string line = "[" + std::to_string(index) + "] " + section.name + ": " +
                           (section.present ? "present" : "absent");
        if (section.present) {
            line += " offset=" + std::to_string(section.offset) +
                    " end=" + std::to_string(section.end_offset) +
                    " size=" + std::to_string(section.size);
        }
        write_item(out, style, line);
    }
}

void render_names_imports_exports(const PackageSnapshot& snapshot, const TerminalStyle& style,
                                  std::ostream& out) {
    write_heading(out, style, "NAMES (" + std::to_string(snapshot.names.size()) + ")");
    for (const NameEntryMetadata& entry : snapshot.names) {
        write_item(out, style, std::to_string(entry.index) + ": " + entry.name);
    }
    write_heading(out, style, "IMPORTS (" + std::to_string(snapshot.imports.size()) + ")");
    for (const ImportMetadata& entry : snapshot.imports) {
        std::string line = std::to_string(entry.index) + ": " + entry.class_package + "." +
                           entry.class_name + " " + entry.object_name +
                           " outer=" + std::to_string(entry.outer_index);
        if (entry.has_package_name) {
            line += " package=" + entry.package_name;
        }
        if (entry.import_optional) {
            line += " optional";
        }
        write_item(out, style, line);
    }
    write_heading(out, style, "EXPORTS (" + std::to_string(snapshot.exports.size()) + ")");
    for (const ExportMetadata& export_meta : snapshot.exports) {
        write_item(out, style, "Export[" + std::to_string(export_meta.index) + "]:");
        render_single_export(out, style, export_meta, "  ", true);
    }
    write_heading(out, style,
                  "SOFT PACKAGE REFERENCES (" +
                      std::to_string(snapshot.soft_package_references.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.soft_package_references.size(); ++index) {
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + snapshot.soft_package_references[index]);
    }
    write_heading(out, style,
                  "SOFT OBJECT PATHS (" + std::to_string(snapshot.soft_object_paths.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.soft_object_paths.size(); ++index) {
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + snapshot.soft_object_paths[index]);
    }
}

void render_metadata_entries(const PackageSnapshot& snapshot, const TerminalStyle& style,
                             std::ostream& out) {
    write_heading(out, style,
                  "PACKAGE METADATA (" + std::to_string(snapshot.metadata_objects.size()) +
                      " objects, " + std::to_string(snapshot.metadata_roots.size()) + " roots)");
    for (std::size_t index = 0U; index < snapshot.metadata_objects.size(); ++index) {
        const MetadataObjectMetadata& object = snapshot.metadata_objects[index];
        write_item(out, style, "Object[" + std::to_string(index) + "]: " + object.object_path);
        for (const StringPair& tag : object.tags) {
            write_item(out, style, "  " + tag.first + " = " + tag.second);
        }
    }
    for (std::size_t index = 0U; index < snapshot.metadata_roots.size(); ++index) {
        const MetadataRootMetadata& entry = snapshot.metadata_roots[index];
        write_item(out, style,
                   "Root[" + std::to_string(index) + "]: " + entry.key + " = " + entry.value);
    }
    write_heading(out, style,
                  "SEARCHABLE NAMES (" + std::to_string(snapshot.searchable_names.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.searchable_names.size(); ++index) {
        const SearchableNameMetadata& entry = snapshot.searchable_names[index];
        std::string line =
            "[" + std::to_string(index) + "] package_index=" + std::to_string(entry.package_index);
        if (!entry.resolved_path.empty()) {
            line += " path=" + entry.resolved_path;
        }
        line += " names=" + std::to_string(entry.names.size());
        write_item(out, style, line);
        for (const std::string& name : entry.names) {
            write_item(out, style, "  " + name);
        }
    }
}

void render_extra_sections(const PackageSnapshot& snapshot, const TerminalStyle& style,
                           std::ostream& out) {
    write_heading(out, style,
                  "GATHERABLE TEXT (" + std::to_string(snapshot.gatherable_text.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.gatherable_text.size(); ++index) {
        const GatherableTextMetadata& entry = snapshot.gatherable_text[index];
        write_item(out, style,
                   "[" + std::to_string(index) + "] namespace=\"" + entry.namespace_name +
                       "\" source=\"" + entry.source_string +
                       "\" contexts=" + std::to_string(entry.info.context_count) +
                       " metadata=" + std::to_string(entry.info.source_metadata_entry_count));
        write_item(out, style,
                   "  source_metadata = " + loc_metadata_value_label(entry.source_metadata));
        render_loc_metadata_value(entry.source_metadata, 4U, style, out);
        for (std::size_t context_index = 0U; context_index < entry.contexts.size();
             ++context_index) {
            const GatherableTextContextMetadata& context = entry.contexts[context_index];
            std::string line = "  [" + std::to_string(context_index) + "] key=\"" +
                               context.key_name + "\" site=\"" + context.site_description +
                               "\" editor_only=" + yes_no(context.info.is_editor_only != 0U) +
                               " optional=" + yes_no(context.info.is_optional != 0U) +
                               " info_metadata=" + loc_metadata_value_label(context.info_metadata) +
                               " key_metadata=" + loc_metadata_value_label(context.key_metadata);
            if (context.info.has_dev_notes != 0U) {
                line += " dev_notes=\"" + context.dev_notes + "\"";
            }
            write_item(out, style, line);
            render_loc_metadata_value(context.info_metadata, 4U, style, out);
            render_loc_metadata_value(context.key_metadata, 4U, style, out);
        }
    }
    write_heading(out, style,
                  "IMPORT TYPE HIERARCHIES (" +
                      std::to_string(snapshot.import_type_hierarchies.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.import_type_hierarchies.size(); ++index) {
        const ImportTypeHierarchyMetadata& entry = snapshot.import_type_hierarchies[index];
        write_item(out, style,
                   "[" + std::to_string(index) + "] package_index=" +
                       std::to_string(entry.package_index) + " path=" + entry.resolved_path +
                       " super_types=" + std::to_string(entry.super_types.size()));
        for (const TypeResourceMetadata& resource : entry.super_types) {
            write_item(out, style,
                       "  type=" + resource.type_name + " package=" + resource.package_name +
                           " class=" + resource.class_name +
                           " class_package=" + resource.class_package_name);
        }
    }
    write_heading(out, style,
                  "OFFSET TABLE ROWS (" + std::to_string(snapshot.offset_table_rows.size()) +
                      ", nested=" + std::to_string(snapshot.offset_table_nested_offsets.size()) +
                      ")");
    for (std::size_t index = 0U; index < snapshot.offset_table_rows.size(); ++index) {
        const OffsetTableRowMetadata& row = snapshot.offset_table_rows[index];
        write_item(out, style,
                   "[" + std::to_string(index) + "] fourcc=" + row.fourcc +
                       " reserved=" + std::to_string(row.info.reserved_field) + " offset=" +
                       std::to_string(row.info.offset) + " size=" + std::to_string(row.info.size));
    }
    for (std::size_t index = 0U; index < snapshot.offset_table_nested_offsets.size(); ++index) {
        write_item(out, style,
                   "nested[" + std::to_string(index) +
                       "] offset=" + std::to_string(snapshot.offset_table_nested_offsets[index]));
    }
    write_heading(out, style,
                  "PRELOAD DEPENDENCIES (" + std::to_string(snapshot.preload_dependencies.size()) +
                      ")");
    for (std::size_t index = 0U; index < snapshot.preload_dependencies.size(); ++index) {
        write_item(out, style,
                   "[" + std::to_string(index) +
                       "] raw=" + std::to_string(snapshot.preload_dependencies[index]));
    }
}

void render_thumbnail_world_trailer(const PackageSnapshot& snapshot, const TerminalStyle& style,
                                    std::ostream& out) {
    write_heading(out, style, "THUMBNAILS (" + std::to_string(snapshot.thumbnails.size()) + ")");
    for (std::size_t index = 0U; index < snapshot.thumbnails.size(); ++index) {
        const ThumbnailMetadata& entry = snapshot.thumbnails[index];
        write_item(out, style,
                   "[" + std::to_string(index) + "] " + entry.object_class_name + " " +
                       entry.object_path + " " + std::to_string(entry.info.width) + "x" +
                       std::to_string(entry.info.height) +
                       (entry.info.is_jpeg != 0U ? " JPEG" : " PNG") +
                       " bytes=" + std::to_string(entry.info.compressed_size) +
                       " offset=" + std::to_string(entry.info.payload_offset));
    }
    write_heading(out, style, "WORLD TILE INFO");
    if (snapshot.world_tile.info.present == 0U) {
        write_item(out, style, "absent");
    } else {
        const uasset_world_tile_info& info = snapshot.world_tile.info;
        write_field(out, style, "Position",
                    "(" + std::to_string(info.position_x) + ", " + std::to_string(info.position_y) +
                        ", " + std::to_string(info.position_z) + ")");
        char bounds[160];
        std::snprintf(bounds, sizeof(bounds), "(%.6g, %.6g, %.6g) - (%.6g, %.6g, %.6g)",
                      static_cast<double>(info.bounds[0]), static_cast<double>(info.bounds[1]),
                      static_cast<double>(info.bounds[2]), static_cast<double>(info.bounds[3]),
                      static_cast<double>(info.bounds[4]), static_cast<double>(info.bounds[5]));
        write_field(out, style, "Bounds", bounds);
        write_field(out, style, "Layer name", snapshot.world_tile.layer_name);
        write_field(out, style, "Layer reserved",
                    std::to_string(info.layer_reserved0) + ", (" +
                        std::to_string(info.layer_reserved1_x) + ", " +
                        std::to_string(info.layer_reserved1_y) + ")");
        write_field(out, style, "Layer streaming distance",
                    std::to_string(info.layer_streaming_distance));
        write_field(out, style, "Layer distance streaming",
                    yes_no(info.layer_distance_streaming_enabled != 0U));
        write_field(out, style, "Hide in tile view", yes_no(info.hide_in_tile_view != 0U));
        write_field(out, style, "Parent tile package",
                    snapshot.world_tile.parent_tile_package_name);
        write_field(out, style, "Z order", std::to_string(info.z_order));
        write_field(out, style, "LOD count", std::to_string(info.lod_count));
        for (std::size_t index = 0U; index < snapshot.world_tile.lods.size(); ++index) {
            const uasset_world_tile_lod_info& lod = snapshot.world_tile.lods[index].info;
            char lod_text[192];
            std::snprintf(lod_text, sizeof(lod_text), "distance=%d reserved=(%.6g, %.6g, %d, %d)",
                          lod.relative_streaming_distance, static_cast<double>(lod.reserved0),
                          static_cast<double>(lod.reserved1), lod.reserved2, lod.reserved3);
            write_item(out, style, "[" + std::to_string(index) + "] " + lod_text);
        }
    }
    write_heading(out, style, "PACKAGE TRAILER");
    if (snapshot.trailer.info.present == 0U) {
        write_item(out, style, "absent");
    } else {
        const uasset_trailer_info& info = snapshot.trailer.info;
        write_field(out, style, "Version", std::to_string(info.version));
        write_field(out, style, "Offset", std::to_string(info.offset));
        write_field(out, style, "Trailer length", std::to_string(info.trailer_length));
        write_field(out, style, "Header length", std::to_string(info.header_length));
        write_field(out, style, "Payloads data length", std::to_string(info.payloads_data_length));
        write_field(out, style, "NumPayloads",
                    std::to_string(info.num_payloads) +
                        " (parsed=" + std::to_string(info.entry_count) + ")");
        for (std::size_t index = 0U; index < snapshot.trailer.entries.size(); ++index) {
            const TrailerEntryMetadata& entry = snapshot.trailer.entries[index];
            write_item(out, style,
                       "[" + std::to_string(index) + "] id=" + entry.identifier_hex + " mode=" +
                           entry.access_mode_name + " (" + std::to_string(entry.info.access_mode) +
                           ") offset=" + std::to_string(entry.info.offset_in_file) +
                           " compressed=" + std::to_string(entry.info.compressed_size) +
                           " raw=" + std::to_string(entry.info.raw_size) +
                           " flags=" + format_hex32(entry.info.flags) +
                           " filter=" + format_hex32(entry.info.filter_flags));
        }
    }
}

void render_validation(const PackageSnapshot& snapshot, const TerminalStyle& style,
                       std::ostream& out) {
    write_heading(out, style, "VALIDATION");
    write_field(out, style, "Structural validation", snapshot.validation_ok ? "OK" : "FAILED",
                snapshot.validation_ok ? TextStyle::success : TextStyle::error);
    write_field(out, style, "SavedHash verification requested",
                yes_no(snapshot.verify_hash_requested));
    if (!snapshot.validation_ok) {
        write_field(out, style, "Validation category", snapshot.validation_category);
        write_field(out, style, "Validation section", snapshot.validation_section);
        if (snapshot.validation_has_offset) {
            write_field(out, style, "Validation offset",
                        std::to_string(snapshot.validation_offset));
        }
        write_field(out, style, "Validation message", snapshot.validation_message);
    }
    write_field(out, style, "Warnings", std::to_string(snapshot.warning_count),
                snapshot.warning_count > 0U ? TextStyle::warning : TextStyle::value);
    write_field(out, style, "Errors", std::to_string(snapshot.error_count),
                snapshot.error_count > 0U ? TextStyle::error : TextStyle::value);
    write_field(out, style, "Info diagnostics", std::to_string(snapshot.info_diagnostic_count));
    write_field(out, style, "Diagnostics", std::to_string(snapshot.diagnostics.size()));
    for (std::size_t index = 0U; index < snapshot.diagnostics.size(); ++index) {
        const DiagnosticMetadata& diagnostic = snapshot.diagnostics[index];
        std::string line = "[" + std::to_string(index) + "] " + severity_name(diagnostic.severity) +
                           " [" + diagnostic.category + "]";
        if (!diagnostic.section.empty()) {
            line += " (" + diagnostic.section + ")";
        }
        if (diagnostic.has_offset) {
            line += " offset=" + std::to_string(diagnostic.offset);
        }
        line += ": " + diagnostic.message;
        const TextStyle role =
            diagnostic.severity == UASSET_SEVERITY_ERROR
                ? TextStyle::error
                : (diagnostic.severity == UASSET_SEVERITY_WARNING ? TextStyle::warning
                                                                  : TextStyle::value);
        write_item(out, style, line, role);
    }
    std::vector<std::string> unsupported;
    for (const DiagnosticMetadata& diagnostic : snapshot.diagnostics) {
        if (diagnostic.category.rfind("unsupported", 0U) == 0U) {
            unsupported.push_back(diagnostic.message);
        }
    }
    if (unsupported.empty()) {
        write_field(out, style, "Unsupported features", "none reported");
    } else {
        for (std::size_t index = 0U; index < unsupported.size(); ++index) {
            write_item(out, style,
                       "[" + std::to_string(index) + "] unsupported: " + unsupported[index]);
        }
    }
}

} // namespace

void render_verbose_text(const PackageSnapshot& snapshot, const TerminalStyle& style,
                         std::ostream& out) {
    render_file_information(snapshot, style, out);
    render_package_information(snapshot, style, out);
    render_version_information(snapshot, style, out);
    render_asset_information(snapshot, style, out);
    render_structure_information(snapshot, style, out);
    render_names_imports_exports(snapshot, style, out);
    render_metadata_entries(snapshot, style, out);
    render_extra_sections(snapshot, style, out);
    render_thumbnail_world_trailer(snapshot, style, out);
    render_validation(snapshot, style, out);
}

} // namespace cli

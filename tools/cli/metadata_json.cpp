#include "metadata_report.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "format.h"
#include "metadata_values.h"

namespace cli {

namespace {

class JsonWriter {
public:
    explicit JsonWriter(std::ostream& out) : out_(out) {
        out_ << "{";
        scopes_.push_back(Scope{true, true});
    }

    void key(std::string_view name) {
        Scope& scope = scopes_.back();
        if (!scope.first) {
            out_ << ",";
        }
        scope.first = false;
        newline_indent(scopes_.size());
        write_quoted(name);
        out_ << ": ";
        after_key_ = true;
    }

    void string(std::string_view value) {
        before_value();
        write_quoted(value);
    }

    void boolean(bool value) {
        before_value();
        out_ << (value ? "true" : "false");
    }

    void null_value() {
        before_value();
        out_ << "null";
    }

    void signed_number(std::int64_t value) {
        before_value();
        out_ << value;
    }

    void unsigned_number(std::uint64_t value) {
        before_value();
        out_ << value;
    }

    void real_number(double value) {
        if (!std::isfinite(value)) {
            null_value();
            return;
        }
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.9g", value);
        before_value();
        out_ << buffer;
    }

    void begin_object() {
        before_value();
        out_ << "{";
        scopes_.push_back(Scope{true, true});
    }

    void end_object() {
        const Scope scope = scopes_.back();
        scopes_.pop_back();
        if (!scope.first) {
            newline_indent(scopes_.size());
        }
        out_ << "}";
        after_key_ = false;
    }

    void begin_array() {
        before_value();
        out_ << "[";
        scopes_.push_back(Scope{false, true});
    }

    void end_array() {
        const Scope scope = scopes_.back();
        scopes_.pop_back();
        if (!scope.first) {
            newline_indent(scopes_.size());
        }
        out_ << "]";
        after_key_ = false;
    }

    void finish() { out_ << "\n"; }

private:
    struct Scope {
        bool object = true;
        bool first = true;
    };

    void newline_indent(std::size_t depth) {
        out_ << "\n";
        for (std::size_t index = 0U; index < depth; ++index) {
            out_ << "  ";
        }
    }

    void write_quoted(std::string_view value) {
        out_ << "\"" << json_escape(value) << "\"";
    }

    void before_value() {
        if (after_key_) {
            after_key_ = false;
            return;
        }
        Scope& scope = scopes_.back();
        if (!scope.first) {
            out_ << ",";
        }
        scope.first = false;
        newline_indent(scopes_.size());
    }

    std::ostream& out_;
    std::vector<Scope> scopes_;
    bool after_key_ = false;
};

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

void write_world_tile(JsonWriter& writer, const WorldTileMetadata& world_tile) {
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
            const lu_world_tile_lod_info& lod = lod_entry.info;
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

void write_trailer(JsonWriter& writer, const TrailerMetadata& trailer) {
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

void write_structure(JsonWriter& writer, const PackageSnapshot& snapshot) {
    writer.begin_object();
    writer.key("total_header_size");
    writer.signed_number(snapshot.info.total_header_size);
    writer.key("total_header_size_bytes");
    writer.signed_number(snapshot.info.total_header_size);
    writer.key("summary_end_offset");
    writer.unsigned_number(snapshot.details.summary_end_offset);
    writer.key("end_tag_offset");
    writer.unsigned_number(snapshot.details.end_tag_offset);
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

void write_validation(JsonWriter& writer, const PackageSnapshot& snapshot) {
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
    writer.end_object();

    writer.key("version");
    writer.begin_object();
    writer.key("legacy_file_version");
    writer.signed_number(snapshot.info.legacy_file_version);
    writer.key("raw_legacy_file_version");
    writer.signed_number(snapshot.details.raw_legacy_file_version);
    writer.key("raw_legacy_file_version_hex");
    writer.string(format_hex32(static_cast<std::uint32_t>(snapshot.details.raw_legacy_file_version)));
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
    write_structure(writer, snapshot);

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
    write_world_tile(writer, snapshot.world_tile);
    writer.key("trailer");
    write_trailer(writer, snapshot.trailer);
    writer.key("validation");
    write_validation(writer, snapshot);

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

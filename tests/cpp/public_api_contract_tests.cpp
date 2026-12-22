#include <libuasset/libuasset.h>

#include <libuasset/libuasset_asset_animation.h>
#include <libuasset/libuasset_asset_registry.h>
#include <libuasset/libuasset_asset_types.h>
#include <libuasset/libuasset_audio_assets.h>
#include <libuasset/libuasset_compact_string.h>
#include <libuasset/libuasset_compressed_buffer.h>
#include <libuasset/libuasset_container_values.h>
#include <libuasset/libuasset_data_layers.h>
#include <libuasset/libuasset_data_table.h>
#include <libuasset/libuasset_dependency_validation.h>
#include <libuasset/libuasset_enum_property.h>
#include <libuasset/libuasset_material_asset_readers.h>
#include <libuasset/libuasset_metadata_views.h>
#include <libuasset/libuasset_property_types.h>
#include <libuasset/libuasset_section_inspection.h>
#include <libuasset/libuasset_semantic_validation.h>
#include <libuasset/libuasset_static_mesh_reader.h>
#include <libuasset/libuasset_string_validation.h>
#include <libuasset/libuasset_struct_serialization.h>
#include <libuasset/libuasset_tagged_bounds.h>
#include <libuasset/libuasset_texture_readers.h>
#include <libuasset/libuasset_umg.h>
#include <libuasset/libuasset_world_partition_validation.h>
#include <libuasset/libuasset_world_semantics.h>

#include <cstddef>

namespace {

using PublicFunction = void (*)();

/** Every public function declared by the audited headers must resolve at link time. */
const PublicFunction GPublicFunctions[] = {
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_header_decode),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_decode),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_track_count),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_get_track),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_curve_count),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_curve_name_storage),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_get_curve_string),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_get_curve_name_ref),
    reinterpret_cast<PublicFunction>(&lu_anim_compressed_data_release),
    reinterpret_cast<PublicFunction>(&lu_package_decode_anim_sequence_compressed),
    reinterpret_cast<PublicFunction>(&lu_package_get_asset_registry_effective_used_in_game),
    reinterpret_cast<PublicFunction>(&lu_asset_classify_class_path),
    reinterpret_cast<PublicFunction>(&lu_asset_import_data_decode),
    reinterpret_cast<PublicFunction>(&lu_material_shader_maps_decode),
    reinterpret_cast<PublicFunction>(&lu_expression_input_decode),
    reinterpret_cast<PublicFunction>(&lu_texture2d_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_texture2d_validate_uncooked),
    reinterpret_cast<PublicFunction>(&lu_sound_wave_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_material_interface_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_static_mesh_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_sound_cue_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_package_decode_data_table_header),
    reinterpret_cast<PublicFunction>(&lu_material_instance_prefix_decode),
    reinterpret_cast<PublicFunction>(&lu_package_decode_material_interface_cached_stream),
    reinterpret_cast<PublicFunction>(&lu_package_decode_material_instance_cached_stream),
    reinterpret_cast<PublicFunction>(&lu_package_find_material_editor_only_data_export),
    reinterpret_cast<PublicFunction>(&lu_package_find_asset_tagged_property),
    reinterpret_cast<PublicFunction>(&lu_package_decode_data_table_rows),
    reinterpret_cast<PublicFunction>(&lu_data_table_rows_count),
    reinterpret_cast<PublicFunction>(&lu_data_table_rows_get),
    reinterpret_cast<PublicFunction>(&lu_data_table_rows_release),
    reinterpret_cast<PublicFunction>(&lu_data_table_rows_get_row_struct),
    reinterpret_cast<PublicFunction>(&lu_package_inspect_asset_export),
    reinterpret_cast<PublicFunction>(&lu_asset_export_validate_layout),
    reinterpret_cast<PublicFunction>(&lu_asset_export_validate_uncooked),
    reinterpret_cast<PublicFunction>(&lu_sound_wave_native_decode),
    reinterpret_cast<PublicFunction>(&lu_sound_wave_validate_uncooked),
    reinterpret_cast<PublicFunction>(&lu_sound_cue_native_decode),
    reinterpret_cast<PublicFunction>(&lu_audio_asset_classify),
    reinterpret_cast<PublicFunction>(&lu_package_inspect_audio_export),
    reinterpret_cast<PublicFunction>(&lu_package_get_compact_string_property),
    reinterpret_cast<PublicFunction>(&lu_package_set_compact_string_property),
    reinterpret_cast<PublicFunction>(&lu_compressed_buffer_decode),
    reinterpret_cast<PublicFunction>(&lu_crc32_mpeg),
    reinterpret_cast<PublicFunction>(&lu_package_decode_trailer_compressed_buffer),
    reinterpret_cast<PublicFunction>(&lu_compressed_buffer_get_block),
    reinterpret_cast<PublicFunction>(&lu_compressed_buffer_verify_raw_hash),
    reinterpret_cast<PublicFunction>(&lu_package_decode_container_value_with_schema),
    reinterpret_cast<PublicFunction>(&lu_data_layer_runtime_state_from_cvar),
    reinterpret_cast<PublicFunction>(&lu_package_validate_world_data_layers_membership),
    reinterpret_cast<PublicFunction>(&lu_package_decode_data_table_row_values),
    reinterpret_cast<PublicFunction>(&lu_data_table_row_values_count),
    reinterpret_cast<PublicFunction>(&lu_data_table_row_values_get),
    reinterpret_cast<PublicFunction>(&lu_data_table_row_values_release),
    reinterpret_cast<PublicFunction>(&lu_package_validate_soft_dependencies),
    reinterpret_cast<PublicFunction>(&lu_soft_dependency_report_count),
    reinterpret_cast<PublicFunction>(&lu_soft_dependency_report_get),
    reinterpret_cast<PublicFunction>(&lu_soft_dependency_report_release),
    reinterpret_cast<PublicFunction>(&lu_enum_resolve_name),
    reinterpret_cast<PublicFunction>(&lu_package_get_enum_property_resolved),
    reinterpret_cast<PublicFunction>(&lu_package_get_numeric_enum_property_converted),
    reinterpret_cast<PublicFunction>(&lu_package_get_byte_property),
    reinterpret_cast<PublicFunction>(&lu_package_set_byte_property),
    reinterpret_cast<PublicFunction>(&lu_package_get_enum_property),
    reinterpret_cast<PublicFunction>(&lu_package_set_enum_property),
    reinterpret_cast<PublicFunction>(&lu_material_force_nanite_usage_decode),
    reinterpret_cast<PublicFunction>(&lu_material_expression_legacy_color_decode),
    reinterpret_cast<PublicFunction>(&lu_package_decode_material_shader_maps),
    reinterpret_cast<PublicFunction>(&lu_asset_import_data_record_decode),
    reinterpret_cast<PublicFunction>(&lu_package_decode_asset_import_data_export),
    reinterpret_cast<PublicFunction>(&lu_asset_user_data_classify),
    reinterpret_cast<PublicFunction>(&lu_package_decode_material_interface_cached_stream_export),
    reinterpret_cast<PublicFunction>(&lu_package_decode_material_instance_cached_stream_export),
    reinterpret_cast<PublicFunction>(&lu_package_get_material_interface_subobjects_info),
    reinterpret_cast<PublicFunction>(&lu_package_get_material_interface_subobject),
    reinterpret_cast<PublicFunction>(&lu_package_get_name_view),
    reinterpret_cast<PublicFunction>(&lu_package_get_package_name_view),
    reinterpret_cast<PublicFunction>(&lu_package_get_localization_id_view),
    reinterpret_cast<PublicFunction>(&lu_package_get_additional_package_view),
    reinterpret_cast<PublicFunction>(&lu_package_get_searchable_name_view),
    reinterpret_cast<PublicFunction>(&lu_package_get_asset_registry_object_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_asset_registry_tag_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_metadata_object_tag_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_metadata_root_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_gatherable_text_entry_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_gatherable_text_context_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_thumbnail_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_world_tile_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_import_type_resource_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_asset_registry_extra_dependency_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_gatherable_text_metadata_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_custom_version_views),
    reinterpret_cast<PublicFunction>(&lu_package_get_engine_version_branch_view),
    reinterpret_cast<PublicFunction>(&lu_property_type_classify_name),
    reinterpret_cast<PublicFunction>(&lu_property_type_validate_descriptor),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_open_memory),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_release),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_summary),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_package_name),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_name_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_name),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_import_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_import),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_export_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_export),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_depends_export_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_depends_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_depends),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_preload_dependency_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_preload_dependency),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_soft_package_reference_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_soft_package_reference),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_soft_object_path_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_soft_object_path),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_searchable_name_entry_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_searchable_name_entry),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_searchable_name),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_import_type_hierarchy_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_import_type_hierarchy_entry),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_import_type_resource),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_gatherable_text_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_gatherable_text),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_gatherable_text_context),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_metadata_object_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_metadata_object),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_metadata_object_tag),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_metadata_root_count),
    reinterpret_cast<PublicFunction>(&lu_package_inspection_get_metadata_root),
    reinterpret_cast<PublicFunction>(&lu_package_validate_semantic_consistency),
    reinterpret_cast<PublicFunction>(&lu_semantic_validation_report_count),
    reinterpret_cast<PublicFunction>(&lu_semantic_validation_report_get),
    reinterpret_cast<PublicFunction>(&lu_semantic_validation_report_release),
    reinterpret_cast<PublicFunction>(&lu_static_mesh_native_decode),
    reinterpret_cast<PublicFunction>(&lu_static_mesh_native_validate_uncooked),
    reinterpret_cast<PublicFunction>(&lu_fstring_validate_wire),
    reinterpret_cast<PublicFunction>(&lu_utf8_string_validate_wire),
    reinterpret_cast<PublicFunction>(&lu_package_classify_struct_property),
    reinterpret_cast<PublicFunction>(&lu_package_get_tagged_box2d_property),
    reinterpret_cast<PublicFunction>(&lu_package_get_tagged_box_sphere_bounds_property),
    reinterpret_cast<PublicFunction>(&lu_texture_native_decode),
    reinterpret_cast<PublicFunction>(&lu_texture2d_native_decode),
    reinterpret_cast<PublicFunction>(&lu_texture2d_native_validate_uncooked),
    reinterpret_cast<PublicFunction>(&lu_package_inspect_texture_export),
    reinterpret_cast<PublicFunction>(&lu_umg_widget_tree_get_info),
    reinterpret_cast<PublicFunction>(&lu_umg_widget_tree_release),
    reinterpret_cast<PublicFunction>(&lu_package_decode_umg_widget_tree_ref),
    reinterpret_cast<PublicFunction>(&lu_package_decode_umg_widget_tree),
    reinterpret_cast<PublicFunction>(&lu_umg_widget_tree_get_all_widget),
    reinterpret_cast<PublicFunction>(&lu_package_validate_ofpa_package_metadata),
    reinterpret_cast<PublicFunction>(&lu_package_classify_world_partition),
};

constexpr std::size_t GPublicFunctionCount =
    sizeof(GPublicFunctions) / sizeof(GPublicFunctions[0]);

} // namespace

int main() {
    std::size_t resolved = 0U;
    for (std::size_t index = 0U; index < GPublicFunctionCount; ++index) {
        if (GPublicFunctions[index] != nullptr) {
            ++resolved;
        }
    }
    return resolved == GPublicFunctionCount ? 0 : 1;
}

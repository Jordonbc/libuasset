#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::string take_string(lu_string& value) {
    if (value.data == nullptr) {
        return {};
    }
    std::string text(value.data, value.length);
    lu_string_release(&value);
    return text;
}

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

void test_rich_package_metadata() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    lu_error error;
    lu_error_clear(&error);
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "open failed: " << error.message << "\n";
        return;
    }

    lu_package_info info{};
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(info.name_count == 24U);
    CHECK(info.import_count == 6U);
    CHECK(info.export_count == 2U);
    CHECK(info.custom_version_count == 3U);
    CHECK(info.soft_package_reference_count == 1U);
    CHECK(info.soft_object_path_count == 1U);
    CHECK(info.has_saved_hash != 0U);
    CHECK(info.has_trailer != 0U);

    lu_package_details details{};
    CHECK(lu_package_get_details(package, &details, &error) == LU_OK);
    CHECK(details.struct_size == static_cast<std::uint32_t>(sizeof(lu_package_details)));
    CHECK(details.file_size == bytes.size());
    CHECK(details.package_tag == 0x9E2A83C1U);
    CHECK(details.package_source == 0x12345678U);
    CHECK(details.is_cooked == 0U);
    CHECK(details.is_filter_editor_only == 0U);
    CHECK(details.contains_map != 0U);
    CHECK(details.contains_script != 0U);
    CHECK(details.contains_map_data == 0U);
    CHECK(details.has_persistent_guid != 0U);
    CHECK(details.has_legacy_guid == 0U);
    CHECK(details.has_owner_persistent_guid == 0U);
    CHECK(details.generation_count == 2U);
    CHECK(details.depends_entry_count == 1U);
    CHECK(details.asset_registry_object_count == 1U);
    CHECK(details.asset_registry_tag_total_count == 2U);
    CHECK(details.asset_registry_extra_dependency_count == 1U);
    CHECK(details.asset_registry_import_used_bits == 3U);
    CHECK(details.asset_registry_import_used_bit_count == 6);
    CHECK(details.asset_registry_soft_package_used_bits == 1U);
    CHECK(details.asset_registry_soft_package_used_bit_count == 1);
    CHECK(details.metadata_object_entry_count == 1U);
    CHECK(details.metadata_root_entry_count == 1U);
    CHECK(details.searchable_name_entry_count == 1U);
    CHECK(details.searchable_name_total_count == 1U);
    CHECK(details.thumbnail_count == 1U);
    CHECK(details.thumbnail_payload_bytes == 4U);
    CHECK(details.chunk_id_count == 1U);
    CHECK(details.gatherable_text_count == 1U);
    CHECK(details.import_type_hierarchy_count == 1U);
    CHECK(details.preload_dependency_loaded_count == 1U);
    CHECK(details.has_world_tile != 0U);
    CHECK(details.has_package_trailer != 0U);
    CHECK(details.trailer_version == 2);
    CHECK(details.trailer_header_length == 28U);
    CHECK(details.trailer_num_payloads == 0);
    CHECK(details.trailer_length == 48U);
    CHECK(details.diagnostic_warning_count == 0U);
    CHECK(details.diagnostic_error_count == 0U);

    CHECK(lu_package_section_count(package) == 19U);
    bool found_summary = false;
    bool found_thumbnail = false;
    bool found_trailer = false;
    bool found_end_tag = false;
    for (std::uint32_t index = 0U; index < lu_package_section_count(package); ++index) {
        lu_string name{};
        lu_section_info section{};
        CHECK(lu_package_get_section(package, index, &name, &section, &error) == LU_OK);
        const std::string section_name = take_string(name);
        if (section_name == "summary") {
            found_summary = section.present != 0U && section.offset == 0U &&
                            section.size == details.summary_end_offset;
        } else if (section_name == "thumbnail table") {
            found_thumbnail = section.present != 0U && section.size > 0U;
        } else if (section_name == "package trailer") {
            found_trailer = section.present != 0U && section.size == 48U;
        } else if (section_name == "end tag") {
            found_end_tag = section.present != 0U && section.size == 4U;
        }
    }
    CHECK(found_summary);
    CHECK(found_thumbnail);
    CHECK(found_trailer);
    CHECK(found_end_tag);

    lu_string text{};
    CHECK(lu_package_get_package_name(package, &text, &error) == LU_OK);
    CHECK(take_string(text) == "/Game/Test");
    CHECK(lu_package_get_localization_id(package, &text, &error) == LU_OK);
    CHECK(take_string(text) == "TestLoc");
    CHECK(lu_package_describe_flags(package, info.package_flags, &text, &error) == LU_OK);
    const std::string flag_names = take_string(text);
    CHECK(contains(flag_names, "PKG_ContainsMap"));
    CHECK(contains(flag_names, "PKG_ContainsScript"));
    CHECK(contains(flag_names, "PKG_RequiresLocalizationGather"));
    CHECK(lu_package_describe_flags(package, 0U, &text, &error) == LU_OK);
    CHECK(take_string(text) == "PKG_None");
    CHECK(lu_package_describe_flags(package, 0x00400000U, &text, &error) == LU_OK);
    CHECK(take_string(text) == "PKG_DisallowExport");

    lu_engine_version_info saved{};
    lu_string branch{};
    CHECK(lu_package_get_engine_version(package, LU_ENGINE_VERSION_SAVED, &saved, &branch,
                                        &error) == LU_OK);
    CHECK(saved.present != 0U && saved.major == 5U && saved.minor == 9U && saved.patch == 0U);
    CHECK(saved.changelist == 381232U && saved.changelist_number == 381232U);
    CHECK(take_string(branch) == "+++UE5+Release-5.9");
    lu_engine_version_info compatible{};
    CHECK(lu_package_get_engine_version(package, LU_ENGINE_VERSION_COMPATIBLE, &compatible, &branch,
                                        &error) == LU_OK);
    CHECK(compatible.present != 0U && compatible.major == 5U && compatible.minor == 8U &&
          compatible.patch == 1U);
    CHECK(compatible.changelist_number == 360000U);
    CHECK(take_string(branch) == "+++UE5+Release-5.8");
    CHECK(lu_package_get_engine_version(package, static_cast<lu_engine_version_kind>(7), &saved,
                                        &branch, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&branch);

    lu_guid_info guid{};
    lu_string formatted{};
    CHECK(lu_package_get_guid(package, LU_GUID_LEGACY, &guid, &formatted, &error) == LU_OK);
    CHECK(guid.present == 0U && take_string(formatted).empty());
    CHECK(lu_package_get_guid(package, LU_GUID_PERSISTENT, &guid, &formatted, &error) == LU_OK);
    CHECK(guid.present != 0U);
    CHECK(take_string(formatted) == "AABBCCDD-1122-3344-5566-778899AABBCC");
    CHECK(lu_package_get_guid(package, LU_GUID_OWNER, &guid, &formatted, &error) == LU_OK);
    CHECK(guid.present == 0U);
    lu_string_release(&formatted);

    CHECK(lu_package_generation_count(package) == 2U);
    lu_generation_info generation{};
    CHECK(lu_package_get_generation(package, 1U, &generation, &error) == LU_OK);
    CHECK(generation.export_count == 2 && generation.name_count == 24);
    CHECK(lu_package_get_generation(package, 2U, &generation, &error) == LU_ERROR_INVALID_ARGUMENT);

    CHECK(lu_package_custom_version_count(package) == 3U);
    lu_custom_version_info custom{};
    lu_string key{};
    lu_string friendly{};
    lu_string registered{};
    CHECK(lu_package_get_custom_version(package, 2U, &custom, &key, &friendly, &registered,
                                        &error) == LU_OK);
    CHECK(custom.version == 192);
    CHECK(custom.has_friendly_name == 0U);
    CHECK(custom.is_registered != 0U);
    CHECK(take_string(key) == "601D1886-AC64-4F84-AA16-D3DE0DEAC7D6");
    CHECK(take_string(friendly).empty());
    CHECK(take_string(registered) == "FFortniteMainBranchObjectVersion");
    lu_string_release(&key);
    lu_string_release(&friendly);
    lu_string_release(&registered);

    std::int32_t chunk_id = 0;
    CHECK(lu_package_get_chunk_id(package, 0U, &chunk_id, &error) == LU_OK);
    CHECK(chunk_id == 101);
    CHECK(lu_package_get_chunk_id(package, 1U, &chunk_id, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string additional{};
    CHECK(lu_package_get_additional_package(package, 0U, &additional, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&additional);

    CHECK(lu_package_asset_registry_object_count(package) == 1U);
    lu_string object_path{};
    lu_string class_name{};
    std::uint32_t tag_count = 0U;
    CHECK(lu_package_get_asset_registry_object(package, 0U, &object_path, &class_name, &tag_count,
                                               &error) == LU_OK);
    CHECK(take_string(object_path) == "/Game/Test/TestAsset");
    CHECK(take_string(class_name) == "Blueprint");
    CHECK(tag_count == 2U);
    lu_string tag_key{};
    lu_string tag_value{};
    CHECK(lu_package_get_asset_registry_tag(package, 0U, 0U, &tag_key, &tag_value, &error) ==
          LU_OK);
    CHECK(take_string(tag_key) == "TagA");
    CHECK(take_string(tag_value) == "ValA");
    CHECK(lu_package_get_asset_registry_tag(package, 0U, 1U, &tag_key, &tag_value, &error) ==
          LU_OK);
    CHECK(take_string(tag_key) == "TagB");
    CHECK(take_string(tag_value) == "ValB");
    lu_string_release(&tag_key);
    lu_string_release(&tag_value);

    CHECK(lu_package_asset_registry_extra_dependency_count(package) == 1U);
    lu_name_ref extra_name{};
    std::uint32_t extra_flags = 0U;
    CHECK(lu_package_get_asset_registry_extra_dependency(package, 0U, &extra_name, &extra_flags,
                                                         &error) == LU_OK);
    CHECK(extra_flags == 3U);
    CHECK(lu_package_resolve_name(package, extra_name, &text, &error) == LU_OK);
    CHECK(take_string(text) == "DepPkg");
    lu_string_release(&text);

    CHECK(lu_package_metadata_object_count(package) == 1U);
    CHECK(lu_package_get_metadata_object(package, 0U, &object_path, &tag_count, &error) == LU_OK);
    CHECK(take_string(object_path) == "/Game/Test.TestAsset:Sub/Path");
    CHECK(tag_count == 1U);
    CHECK(lu_package_get_metadata_object_tag(package, 0U, 0U, &tag_key, &tag_value, &error) ==
          LU_OK);
    CHECK(take_string(tag_key) == "MetaTagKey");
    CHECK(take_string(tag_value) == "MetaVal");
    lu_string_release(&tag_key);
    lu_string_release(&tag_value);
    CHECK(lu_package_metadata_root_count(package) == 1U);
    CHECK(lu_package_get_metadata_root(package, 0U, &tag_key, &tag_value, &error) == LU_OK);
    CHECK(take_string(tag_key) == "RootKey");
    CHECK(take_string(tag_value) == "RootVal");
    lu_string_release(&tag_key);
    lu_string_release(&tag_value);

    CHECK(lu_package_searchable_name_entry_count(package) == 1U);
    std::int32_t package_index = 0;
    std::uint32_t name_count = 0U;
    CHECK(lu_package_get_searchable_name_entry(package, 0U, &package_index, &name_count, &error) ==
          LU_OK);
    CHECK(package_index == 2 && name_count == 1U);
    CHECK(lu_package_get_searchable_name(package, 0U, 0U, &text, &error) == LU_OK);
    CHECK(take_string(text) == "SearchableName");

    CHECK(lu_package_thumbnail_count(package) == 1U);
    lu_thumbnail_info thumbnail{};
    lu_string thumbnail_class{};
    lu_string thumbnail_path{};
    CHECK(lu_package_get_thumbnail(package, 0U, &thumbnail, &thumbnail_class, &thumbnail_path,
                                   &error) == LU_OK);
    CHECK(thumbnail.width == 64 && thumbnail.height == 32 && thumbnail.is_jpeg != 0U);
    CHECK(thumbnail.compressed_size == 4U);
    CHECK(take_string(thumbnail_class) == "Blueprint");
    CHECK(take_string(thumbnail_path) == "TestAsset");
    lu_string_release(&thumbnail_class);
    lu_string_release(&thumbnail_path);

    lu_world_tile_info tile{};
    lu_string layer_name{};
    lu_string parent_tile{};
    CHECK(lu_package_get_world_tile_info(package, &tile, &layer_name, &parent_tile, &error) ==
          LU_OK);
    CHECK(tile.present != 0U && tile.position_x == 1 && tile.position_y == 2 &&
          tile.position_z == 3);
    CHECK(tile.bounds[0] == -1.0F && tile.bounds[2] == -3.5F && tile.bounds[5] == 6.5F);
    CHECK(take_string(layer_name) == "LayerA");
    CHECK(take_string(parent_tile) == "ParentTile");
    CHECK(tile.lod_count == 1U && tile.z_order == 88);
    lu_world_tile_lod_info lod{};
    CHECK(lu_package_get_world_tile_lod(package, 0U, &lod, &error) == LU_OK);
    CHECK(lod.relative_streaming_distance == 55 && lod.reserved0 == 0.5F &&
          lod.reserved1 == -0.25F && lod.reserved2 == 66 && lod.reserved3 == 77);

    lu_trailer_info trailer{};
    CHECK(lu_package_get_trailer_info(package, &trailer, &error) == LU_OK);
    CHECK(trailer.present != 0U && trailer.version == 2 && trailer.num_payloads == 0 &&
          trailer.header_length == 28U && trailer.trailer_length == 48U);
    lu_trailer_entry_info trailer_entry{};
    lu_string access_mode{};
    CHECK(lu_package_get_trailer_entry(package, 0U, &trailer_entry, &access_mode, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&access_mode);

    lu_export_metadata metadata{};
    lu_string parent_class{};
    lu_string generated_class{};
    CHECK(lu_package_get_export_metadata(package, 0U, &metadata, &parent_class, &generated_class,
                                         &error) == LU_OK);
    CHECK(metadata.parent_class_state == static_cast<std::uint8_t>(LU_METADATA_PRESENT));
    CHECK(metadata.generated_class_state == static_cast<std::uint8_t>(LU_METADATA_PRESENT));
    CHECK(take_string(parent_class) == "/Script/Engine.Actor");
    CHECK(take_string(generated_class) == "/Game/Test.TestAsset_C");
    CHECK(lu_package_get_export_metadata(package, 1U, &metadata, &parent_class, &generated_class,
                                         &error) == LU_OK);
    CHECK(metadata.parent_class_state == static_cast<std::uint8_t>(LU_METADATA_ABSENT));
    CHECK(metadata.generated_class_state == static_cast<std::uint8_t>(LU_METADATA_ABSENT));
    lu_string_release(&parent_class);
    lu_string_release(&generated_class);
    CHECK(lu_package_get_export_metadata(package, 2U, &metadata, &parent_class, &generated_class,
                                         &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&parent_class);
    lu_string_release(&generated_class);

    lu_diagnostic_info diagnostic_info{};
    lu_string category{};
    lu_string section{};
    lu_string message{};
    CHECK(lu_package_get_diagnostic_detail(package, 0U, &diagnostic_info, &category, &section,
                                           &message, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&category);
    lu_string_release(&section);
    lu_string_release(&message);

    CHECK(lu_package_get_details(nullptr, &details, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_details(package, nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_section_info section_info{};
    CHECK(lu_package_get_section(package, 999U, &text, &section_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_section(package, 0U, nullptr, &section_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_section(package, 0U, &text, nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&text);
    lu_package_release(package);
}

/** A reflected stream's advertised end must match its None terminator. */
void test_export_metadata_requires_exact_script_end() {
    constexpr std::uint32_t kExportIndex = 0;
    constexpr std::int64_t kOneBytePastTerminator = 1;
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    lu_error error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    lu_export_info info{};
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    CHECK(lu_package_get_export(package, kExportIndex, &info, &error) == LU_OK);
    CHECK(lu_package_get_export_payload(package, kExportIndex, &payload, &payload_size, &error) ==
          LU_OK);
    const std::int64_t end = info.script_serialization_end_offset;
    const bool has_byte_after_script =
        payload != nullptr && end > 0 && static_cast<std::uint64_t>(end) < payload_size;
    CHECK(has_byte_after_script);
    if (has_byte_after_script) {
        const std::vector<std::uint8_t> unchanged_payload(payload, payload + payload_size);
        CHECK(lu_package_set_export_payload(package, kExportIndex, unchanged_payload.data(),
                                            unchanged_payload.size(),
                                            info.script_serialization_start_offset,
                                            end + kOneBytePastTerminator, &error) == LU_OK);
        lu_export_metadata metadata{};
        lu_string parent_class{};
        lu_string generated_class{};
        CHECK(lu_package_get_export_metadata(package, kExportIndex, &metadata, &parent_class,
                                             &generated_class, &error) == LU_OK);
        CHECK(metadata.parent_class_state == static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE));
        CHECK(metadata.generated_class_state == static_cast<std::uint8_t>(LU_METADATA_UNAVAILABLE));
        CHECK(take_string(parent_class).empty());
        CHECK(take_string(generated_class).empty());
    }
    lu_package_release(package);
}

void test_gatherable_and_extra_metadata() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    lu_error error;
    lu_error_clear(&error);
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(lu_package_gatherable_text_count(package) == 1U);
    lu_gatherable_text_info text_info{};
    lu_string namespace_name{};
    lu_string source_string{};
    CHECK(lu_package_get_gatherable_text_entry(package, 0U, &text_info, &namespace_name,
                                               &source_string, &error) == LU_OK);
    CHECK(text_info.struct_size == static_cast<std::uint32_t>(sizeof(lu_gatherable_text_info)));
    CHECK(text_info.context_count == 1U && text_info.source_metadata_entry_count == 4U);
    CHECK(take_string(namespace_name) == "TestNS");
    CHECK(take_string(source_string) == "Hello %s");
    CHECK(lu_package_get_gatherable_text_entry(package, 1U, &text_info, &namespace_name,
                                               &source_string,
                                               &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&namespace_name);
    lu_string_release(&source_string);

    lu_gatherable_text_context_info context_info{};
    lu_string key_name{};
    lu_string site_description{};
    lu_string dev_notes{};
    CHECK(lu_package_get_gatherable_text_context(package, 0U, 0U, &context_info, &key_name,
                                                 &site_description, &dev_notes, &error) == LU_OK);
    CHECK(context_info.is_editor_only == 0U && context_info.is_optional != 0U &&
          context_info.has_dev_notes == 0U);
    CHECK(context_info.info_metadata_entry_count == 1U &&
          context_info.key_metadata_entry_count == 1U);
    CHECK(take_string(key_name) == "KeyA" && take_string(site_description) == "SiteA");
    CHECK(take_string(dev_notes).empty());
    CHECK(lu_package_get_gatherable_text_context(package, 0U, 1U, &context_info, &key_name,
                                                 &site_description, &dev_notes,
                                                 &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&key_name);
    lu_string_release(&site_description);
    lu_string_release(&dev_notes);

    lu_loc_metadata_value_info meta_info{};
    lu_string meta_key{};
    lu_string meta_string{};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE, nullptr,
                                                  0U, &meta_info, &meta_key, &meta_string,
                                                  &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_OBJECT));
    CHECK(meta_info.entry_count == 4U && meta_info.element_count == 0U);
    CHECK(take_string(meta_key).empty() && take_string(meta_string).empty());

    const std::uint32_t flag_path[1] = {0U};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE,
                                                  flag_path, 1U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_BOOL));
    CHECK(meta_info.bool_value != 0U);
    CHECK(take_string(meta_key) == "Flag" && take_string(meta_string).empty());

    const std::uint32_t list_path[1] = {2U};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE,
                                                  list_path, 1U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_ARRAY));
    CHECK(meta_info.element_count == 2U && meta_info.entry_count == 0U);
    CHECK(take_string(meta_key) == "List" && take_string(meta_string).empty());

    const std::uint32_t nested_path[3] = {2U, 1U, 0U};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE,
                                                  nested_path, 3U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_BOOL));
    CHECK(meta_info.bool_value == 0U);
    CHECK(take_string(meta_key) == "Nested" && take_string(meta_string).empty());

    const std::uint32_t number_path[2] = {3U, 0U};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE,
                                                  number_path, 2U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_STRING));
    CHECK(take_string(meta_key) == "Number" && take_string(meta_string) == "42");

    const std::uint32_t entry_path[1] = {0U};
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_CONTEXT_INFO,
                                                  entry_path, 1U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(take_string(meta_key) == "Info" && take_string(meta_string) == "InfoVal");
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_CONTEXT_KEY,
                                                  entry_path, 1U, &meta_info, &meta_key,
                                                  &meta_string, &error) == LU_OK);
    CHECK(meta_info.type == static_cast<std::int32_t>(LU_LOC_METADATA_KIND_BOOL));
    CHECK(meta_info.bool_value != 0U && take_string(meta_key) == "KeyMeta");
    CHECK(lu_package_get_gatherable_text_metadata(
              package, 0U, 0U, static_cast<lu_loc_metadata_slot>(9), nullptr, 0U, &meta_info,
              &meta_key, &meta_string, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 1U, LU_LOC_METADATA_CONTEXT_INFO,
                                                  nullptr, 0U, &meta_info, &meta_key, &meta_string,
                                                  &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_gatherable_text_metadata(package, 0U, 0U, LU_LOC_METADATA_SOURCE, nullptr,
                                                  1U, &meta_info, &meta_key, &meta_string,
                                                  &error) == LU_ERROR_INVALID_ARGUMENT);
    const std::uint32_t invalid_path[2] = {0U, 0U};
    CHECK(lu_package_get_gatherable_text_metadata(
              package, 0U, 0U, LU_LOC_METADATA_SOURCE, invalid_path, 2U, &meta_info, &meta_key,
              &meta_string, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&meta_key);
    lu_string_release(&meta_string);

    CHECK(lu_package_import_type_hierarchy_count(package) == 1U);
    std::int32_t package_index = 0;
    std::uint32_t super_count = 0U;
    CHECK(lu_package_get_import_type_hierarchy_entry(package, 0U, &package_index, &super_count,
                                                     &error) == LU_OK);
    CHECK(package_index == 2 && super_count == 1U);
    lu_string type_name{};
    lu_string package_name{};
    lu_string class_name{};
    lu_string class_package_name{};
    CHECK(lu_package_get_import_type_resource(package, 0U, 0U, &type_name, &package_name,
                                              &class_name, &class_package_name, &error) == LU_OK);
    CHECK(take_string(type_name) == "TestAsset_C");
    CHECK(take_string(package_name) == "/Game/Test");
    CHECK(take_string(class_name) == "Blueprint");
    CHECK(take_string(class_package_name) == "/Script/Engine");
    CHECK(lu_package_get_import_type_resource(package, 0U, 1U, &type_name, &package_name,
                                              &class_name, &class_package_name,
                                              &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&type_name);
    lu_string_release(&package_name);
    lu_string_release(&class_name);
    lu_string_release(&class_package_name);

    CHECK(lu_package_offset_table_row_count(package) == 0U);
    CHECK(lu_package_offset_table_nested_offset_count(package) == 0U);
    lu_offset_table_row_info row{};
    CHECK(lu_package_get_offset_table_row(package, 0U, &row, &error) == LU_ERROR_INVALID_ARGUMENT);
    std::uint64_t nested_offset = 0U;
    CHECK(lu_package_get_offset_table_nested_offset(package, 0U, &nested_offset, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    CHECK(lu_package_preload_dependency_count(package) == 1U);
    std::int32_t dependency = 0;
    CHECK(lu_package_get_preload_dependency(package, 0U, &dependency, &error) == LU_OK);
    CHECK(dependency == 2);
    CHECK(lu_package_get_preload_dependency(package, 1U, &dependency, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    CHECK(lu_package_asset_registry_bitset_word_count(
              package, LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME) == 1U);
    std::uint32_t word = 0U;
    CHECK(lu_package_get_asset_registry_bitset_word(
              package, LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &word, &error) == LU_OK);
    CHECK(word == 0x2AU);
    CHECK(lu_package_get_asset_registry_bitset_word(
              package, LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 1U, &word, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_asset_registry_bitset_word_count(
              package, LU_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME) == 1U);
    CHECK(lu_package_get_asset_registry_bitset_word(
              package, LU_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 0U, &word, &error) ==
          LU_OK);
    CHECK(word == 1U);
    CHECK(lu_package_get_asset_registry_bitset_word(package,
                                                    static_cast<lu_asset_registry_bitset>(7), 0U,
                                                    &word, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_package_release(package);
}

void test_warning_diagnostic_detail() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    lu_error error;
    lu_error_clear(&error);
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_package_details details{};
    CHECK(lu_package_get_details(package, &details, &error) == LU_OK);
    CHECK(details.diagnostic_warning_count == 1U);
    lu_diagnostic_info diagnostic{};
    lu_string category{};
    lu_string section{};
    lu_string message{};
    CHECK(lu_package_get_diagnostic_detail(package, 0U, &diagnostic, &category, &section, &message,
                                           &error) == LU_OK);
    CHECK(diagnostic.severity == LU_SEVERITY_WARNING);
    CHECK(diagnostic.has_offset != 0U && diagnostic.offset == 24U);
    CHECK(take_string(category) == "hash-mismatch");
    CHECK(take_string(section) == "saved-hash");
    CHECK(!take_string(message).empty());
    lu_string_release(&message);
    lu_package_release(package);
}

} // namespace

int main() {
    test_rich_package_metadata();
    test_export_metadata_requires_exact_script_end();
    test_gatherable_and_extra_metadata();
    test_warning_diagnostic_detail();
    if (GFailures == 0) {
        std::cout << "[PASS] integration.cpp.abi_metadata\n";
        return 0;
    }
    std::cerr << GFailures << " metadata ABI check(s) failed\n";
    return 1;
}

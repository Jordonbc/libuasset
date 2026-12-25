#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/blueprint/animation_blueprint.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/metadata_views.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/advanced/world/verse_cells.h>
#include <libuasset/advanced/world/world_ownership_validation.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

void set_stale_error(lu_error& error) {
    lu_error_clear(&error);
    error.code = LU_ERROR_IO;
    error.severity = LU_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale error");
    std::strcpy(error.section, "stale-section");
    error.no_output = 0U;
}

void check_error_cleared(const lu_error& error) {
    CHECK(error.code == LU_OK && error.severity == LU_SEVERITY_INFO && error.category[0] == '\0' &&
          error.message[0] == '\0' && error.section[0] == '\0' && error.no_output == 0U);
}

void check_structured_failure(const lu_error& error, lu_status expected) {
    CHECK(error.code == expected && error.severity == LU_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
}

void test_summary_and_verse_cells() {
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_error error{};
    lu_package_summary_metadata metadata{};
    set_stale_error(error);
    CHECK(lu_package_get_summary_metadata(package.get(), &metadata, &error) == LU_OK);
    check_error_cleared(error);
    CHECK(metadata.struct_size == sizeof(metadata));

    lu_verse_cell_summary_info cells{};
    set_stale_error(error);
    CHECK(lu_package_get_verse_cell_summary(package.get(), &cells, &error) == LU_OK);
    check_error_cleared(error);
    CHECK(cells.struct_size == sizeof(cells));

    set_stale_error(error);
    CHECK(lu_package_get_summary_metadata(nullptr, &metadata, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_package_get_verse_cell_summary(nullptr, &cells, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
}

void test_metadata_and_section_inspection(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(lu_package_metadata_object_count(package.get()) > 0U);
    CHECK(lu_package_metadata_root_count(package.get()) > 0U);

    lu_soft_path_decoded key{};
    set_stale_error(error);
    CHECK(lu_package_get_metadata_object_key(package.get(), 0U, &key, &error) == LU_OK);
    check_error_cleared(error);
    lu_soft_path_decoded_release(&key);

    lu_string path{};
    uint32_t tag_count = 0U;
    set_stale_error(error);
    CHECK(lu_package_get_metadata_object(package.get(), 0U, &path, &tag_count, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&path);

    lu_string tag_key{};
    lu_string tag_value{};
    set_stale_error(error);
    CHECK(lu_package_get_metadata_object_tag(package.get(), 0U, 0U, &tag_key, &tag_value, &error) ==
          LU_OK);
    check_error_cleared(error);
    lu_string_release(&tag_key);
    lu_string_release(&tag_value);

    set_stale_error(error);
    CHECK(lu_package_get_metadata_root(package.get(), 0U, &tag_key, &tag_value, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&tag_key);
    lu_string_release(&tag_value);

    lu_soft_path_decoded sentinel_key;
    std::memset(&sentinel_key, 0x5A, sizeof(sentinel_key));
    const lu_soft_path_decoded before_key = sentinel_key;
    set_stale_error(error);
    CHECK(lu_package_get_metadata_object_key(package.get(), 99U, &sentinel_key, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel_key, &before_key, sizeof(sentinel_key)) == 0);

    lu_package_inspection* inspection = lu_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(LU_INSPECTION_ALL), nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        lu_string name{};
        set_stale_error(error);
        CHECK(lu_package_inspection_get_package_name(inspection, &name, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&name);

        set_stale_error(error);
        CHECK(lu_package_inspection_get_metadata_object(inspection, 0U, &path, &tag_count,
                                                        &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&path);

        set_stale_error(error);
        CHECK(lu_package_inspection_get_metadata_object_tag(inspection, 0U, 0U, &tag_key,
                                                            &tag_value, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&tag_key);
        lu_string_release(&tag_value);

        set_stale_error(error);
        CHECK(lu_package_inspection_get_metadata_root(inspection, 0U, &tag_key, &tag_value,
                                                      &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&tag_key);
        lu_string_release(&tag_value);

        lu_thumbnail_info thumbnail{};
        lu_string thumbnail_class{};
        lu_string thumbnail_path{};
        set_stale_error(error);
        CHECK(lu_package_inspection_get_thumbnail(inspection, 0U, &thumbnail, &thumbnail_class,
                                                  &thumbnail_path, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&thumbnail_class);
        lu_string_release(&thumbnail_path);

        lu_world_tile_info tile{};
        lu_string tile_layer{};
        lu_string tile_parent{};
        set_stale_error(error);
        CHECK(lu_package_inspection_world_tile_info(inspection, &tile, &tile_layer, &tile_parent,
                                                    &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&tile_layer);
        lu_string_release(&tile_parent);

        lu_string registry_path{};
        lu_string registry_class{};
        uint32_t registry_tags = 0U;
        set_stale_error(error);
        CHECK(lu_package_inspection_get_asset_registry_object(inspection, 0U, &registry_path,
                                                              &registry_class, &registry_tags,
                                                              &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&registry_path);
        lu_string_release(&registry_class);

        lu_string registry_key{};
        lu_string registry_value{};
        set_stale_error(error);
        CHECK(lu_package_inspection_get_asset_registry_tag(inspection, 0U, 0U, &registry_key,
                                                           &registry_value, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&registry_key);
        lu_string_release(&registry_value);

        set_stale_error(error);
        CHECK(lu_package_inspection_get_metadata_object(inspection, 99U, &path, &tag_count,
                                                        &error) == LU_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
        lu_package_inspection_release(inspection);
    }

    lu_package_inspection* names_only = lu_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(LU_INSPECTION_NAMES), nullptr,
        &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        set_stale_error(error);
        CHECK(lu_package_inspection_get_metadata_object(names_only, 0U, &path, &tag_count,
                                                        &error) == LU_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
        lu_package_inspection_release(names_only);
    }
}

void test_ownership_and_validation_reports(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_world_ownership_report* ownership = nullptr;
    set_stale_error(error);
    CHECK(lu_package_validate_world_ownership(package.get(), &ownership, &error) == LU_OK);
    check_error_cleared(error);
    CHECK(ownership != nullptr);
    if (ownership != nullptr) {
        lu_world_ownership_summary summary{};
        set_stale_error(error);
        CHECK(lu_world_ownership_report_get_summary(ownership, &summary, &error) == LU_OK);
        check_error_cleared(error);
        lu_string detail{};
        lu_world_ownership_finding_info finding{};
        set_stale_error(error);
        CHECK(lu_world_ownership_report_get_finding(ownership, UINT32_MAX, &finding, &detail,
                                                    &error) == LU_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
        lu_world_ownership_report_release(ownership);
    }
    set_stale_error(error);
    CHECK(lu_package_validate_world_ownership(nullptr, &ownership, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);

    lu_validation_report* validation = nullptr;
    set_stale_error(error);
    CHECK(lu_package_validate_layers(package.get(), &validation, &error) == LU_OK);
    check_error_cleared(error);
    CHECK(validation != nullptr);
    if (validation != nullptr) {
        lu_validation_layer_info layer{};
        set_stale_error(error);
        CHECK(lu_validation_report_layer_info(validation, LU_VALIDATION_LAYER_STRUCTURAL, &layer,
                                              &error) == LU_OK);
        check_error_cleared(error);
        set_stale_error(error);
        CHECK(lu_validation_report_layer_info(validation, 99U, &layer, &error) ==
              LU_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
        lu_validation_report_release(validation);
    }
}

void test_data_asset_and_animation_failure_paths() {
    lu_error error{};
    lu_data_asset_info asset_info{};
    set_stale_error(error);
    CHECK(lu_data_asset_get_info(nullptr, &asset_info, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);

    lu_string path{};
    set_stale_error(error);
    CHECK(lu_data_asset_get_class_path(nullptr, &path, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);

    lu_animation_blueprint_info animation{};
    set_stale_error(error);
    CHECK(lu_animation_blueprint_get_info(nullptr, &animation, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_animation_blueprint_read(nullptr, 0U, nullptr, nullptr, &animation, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
}

void test_metadata_summary_getters(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_package_details details{};
    set_stale_error(error);
    CHECK(lu_package_get_details(package.get(), &details, &error) == LU_OK);
    check_error_cleared(error);

    CHECK(lu_package_section_count(package.get()) > 0U);
    lu_string section_name{};
    lu_section_info section{};
    set_stale_error(error);
    CHECK(lu_package_get_section(package.get(), 0U, &section_name, &section, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&section_name);

    lu_string text{};
    set_stale_error(error);
    CHECK(lu_package_get_package_name(package.get(), &text, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&text);

    set_stale_error(error);
    CHECK(lu_package_get_localization_id(package.get(), &text, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&text);

    set_stale_error(error);
    CHECK(lu_package_describe_flags(package.get(), 0U, &text, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&text);

    lu_engine_version_info version{};
    set_stale_error(error);
    CHECK(lu_package_get_engine_version(package.get(), LU_ENGINE_VERSION_SAVED, &version, &text,
                                        &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&text);
    uint8_t compatible = 0U;
    set_stale_error(error);
    CHECK(lu_engine_version_is_compatible(&version, &version, &compatible, &error) == LU_OK);
    check_error_cleared(error);

    lu_guid_info guid{};
    set_stale_error(error);
    CHECK(lu_package_get_guid(package.get(), LU_GUID_PERSISTENT, &guid, &text, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&text);

    if (lu_package_generation_count(package.get()) > 0U) {
        lu_generation_info generation{};
        set_stale_error(error);
        CHECK(lu_package_get_generation(package.get(), 0U, &generation, &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_custom_version_count(package.get()) > 0U) {
        lu_custom_version_info custom{};
        lu_string key{};
        lu_string friendly{};
        lu_string registered{};
        set_stale_error(error);
        CHECK(lu_package_get_custom_version(package.get(), 0U, &custom, &key, &friendly,
                                            &registered, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&key);
        lu_string_release(&friendly);
        lu_string_release(&registered);
    }
    if (details.chunk_id_count > 0U) {
        int32_t chunk_id = 0;
        set_stale_error(error);
        CHECK(lu_package_get_chunk_id(package.get(), 0U, &chunk_id, &error) == LU_OK);
        check_error_cleared(error);
    }
    if (details.additional_package_count > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_additional_package(package.get(), 0U, &text, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&text);
    }

    set_stale_error(error);
    CHECK(lu_package_get_details(nullptr, &details, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(lu_package_get_package_name(nullptr, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(lu_package_get_engine_version(package.get(), static_cast<lu_engine_version_kind>(99),
                                        &version, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(lu_package_get_guid(package.get(), static_cast<lu_guid_kind>(99), &guid, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    lu_custom_version_info custom_info{};
    lu_string custom_key{};
    lu_string custom_friendly{};
    lu_string custom_registered{};
    CHECK(lu_package_get_custom_version(package.get(), 99U, &custom_info, &custom_key,
                                        &custom_friendly, &custom_registered,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
}

void test_metadata_section_getters(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_string first{};
    lu_string second{};
    uint32_t count = 0U;
    lu_package_details details{};
    CHECK(lu_package_get_details(package.get(), &details, &error) == LU_OK);
    if (lu_package_asset_registry_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_asset_registry_object(package.get(), 0U, &first, &second, &count,
                                                   &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&first);
        lu_string_release(&second);
        if (count > 0U) {
            set_stale_error(error);
            CHECK(lu_package_get_asset_registry_tag(package.get(), 0U, 0U, &first, &second,
                                                    &error) == LU_OK);
            check_error_cleared(error);
            lu_string_release(&first);
            lu_string_release(&second);
        }
    }
    if (lu_package_asset_registry_extra_dependency_count(package.get()) > 0U) {
        lu_name_ref name{};
        uint32_t flags = 0U;
        set_stale_error(error);
        CHECK(lu_package_get_asset_registry_extra_dependency(package.get(), 0U, &name, &flags,
                                                             &error) == LU_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(lu_asset_registry_describe_extra_dependency_flags(0U, &first, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&first);

    if (lu_package_searchable_name_entry_count(package.get()) > 0U) {
        int32_t package_index = 0;
        set_stale_error(error);
        CHECK(lu_package_get_searchable_name_entry(package.get(), 0U, &package_index, &count,
                                                   &error) == LU_OK);
        check_error_cleared(error);
        if (count > 0U) {
            set_stale_error(error);
            CHECK(lu_package_get_searchable_name(package.get(), 0U, 0U, &first, &error) == LU_OK);
            check_error_cleared(error);
            lu_string_release(&first);
        }
    }
    if (lu_package_thumbnail_count(package.get()) > 0U) {
        lu_thumbnail_info thumbnail{};
        set_stale_error(error);
        CHECK(lu_package_get_thumbnail(package.get(), 0U, &thumbnail, &first, &second, &error) ==
              LU_OK);
        check_error_cleared(error);
        lu_string_release(&first);
        lu_string_release(&second);
    }
    lu_world_tile_info tile{};
    set_stale_error(error);
    CHECK(lu_package_get_world_tile_info(package.get(), &tile, &first, &second, &error) == LU_OK);
    check_error_cleared(error);
    lu_string_release(&first);
    lu_string_release(&second);
    if (details.world_tile_lod_count > 0U) {
        lu_world_tile_lod_info lod{};
        set_stale_error(error);
        CHECK(lu_package_get_world_tile_lod(package.get(), 0U, &lod, &error) == LU_OK);
        check_error_cleared(error);
    }
    lu_trailer_info trailer{};
    set_stale_error(error);
    CHECK(lu_package_get_trailer_info(package.get(), &trailer, &error) == LU_OK);
    check_error_cleared(error);
    if (trailer.entry_count > 0U) {
        lu_trailer_entry_info entry{};
        set_stale_error(error);
        CHECK(lu_package_get_trailer_entry(package.get(), 0U, &entry, &first, &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&first);
    }
    if (lu_package_export_count(package.get()) > 0U) {
        lu_export_metadata metadata{};
        set_stale_error(error);
        CHECK(lu_package_get_export_metadata(package.get(), 0U, &metadata, &first, &second,
                                             &error) == LU_OK);
        check_error_cleared(error);
        lu_string_release(&first);
        lu_string_release(&second);
    }
    lu_diagnostic_info diagnostic;
    std::memset(&diagnostic, 0x5A, sizeof(diagnostic));
    const lu_diagnostic_info before_diagnostic = diagnostic;
    char category_text[] = "category-sentinel";
    char section_text[] = "section-sentinel";
    char message_text[] = "message-sentinel";
    lu_string category{category_text, sizeof(category_text) - 1U};
    lu_string section{section_text, sizeof(section_text) - 1U};
    lu_string message{message_text, sizeof(message_text) - 1U};
    const lu_string before_category = category;
    const lu_string before_section = section;
    const lu_string before_message = message;
    set_stale_error(error);
    CHECK(lu_package_get_diagnostic_detail(package.get(), UINT32_MAX, &diagnostic, &category,
                                           &section, &message,
                                           &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&diagnostic, &before_diagnostic, sizeof(diagnostic)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    set_stale_error(error);
    CHECK(lu_package_get_diagnostic_detail(package.get(), 0U, &diagnostic, &category, &section,
                                           nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&diagnostic, &before_diagnostic, sizeof(diagnostic)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    lu_thumbnail_info thumbnail_info{};
    set_stale_error(error);
    CHECK(lu_package_get_thumbnail(package.get(), UINT32_MAX, &thumbnail_info, nullptr, nullptr,
                                   &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
}

void test_metadata_views(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_fstring_view view{};
    lu_fstring_view second{};
    set_stale_error(error);
    CHECK(lu_package_get_name_view(package.get(), 0U, &view, &error) == LU_OK);
    check_error_cleared(error);
    set_stale_error(error);
    CHECK(lu_package_get_package_name_view(package.get(), &view, &error) == LU_OK);
    check_error_cleared(error);
    set_stale_error(error);
    CHECK(lu_package_get_localization_id_view(package.get(), &view, &error) == LU_OK);
    check_error_cleared(error);

    lu_package_details details{};
    CHECK(lu_package_get_details(package.get(), &details, &error) == LU_OK);
    if (details.additional_package_count > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_additional_package_view(package.get(), 0U, &view, &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_searchable_name_entry_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_searchable_name_view(package.get(), 0U, 0U, &view, &error) == LU_OK);
        check_error_cleared(error);
    }
    uint32_t tag_count = 0U;
    if (lu_package_asset_registry_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_asset_registry_object_views(package.get(), 0U, &view, &second,
                                                         &tag_count, &error) == LU_OK);
        check_error_cleared(error);
        if (tag_count > 0U) {
            set_stale_error(error);
            CHECK(lu_package_get_asset_registry_tag_views(package.get(), 0U, 0U, &view, &second,
                                                          &error) == LU_OK);
            check_error_cleared(error);
        }
    }
    if (lu_package_metadata_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_metadata_object_tag_views(package.get(), 0U, 0U, &view, &second,
                                                       &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_metadata_root_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_metadata_root_views(package.get(), 0U, &view, &second, &error) ==
              LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_gatherable_text_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_gatherable_text_entry_views(package.get(), 0U, &view, &second,
                                                         &error) == LU_OK);
        check_error_cleared(error);
        lu_fstring_view third{};
        set_stale_error(error);
        CHECK(lu_package_get_gatherable_text_context_views(package.get(), 0U, 0U, &view, &second,
                                                           &third, &error) == LU_OK);
        check_error_cleared(error);
        lu_loc_metadata_value_info metadata{};
        set_stale_error(error);
        CHECK(lu_package_get_gatherable_text_metadata_views(
                  package.get(), 0U, 0U, LU_LOC_METADATA_SOURCE, nullptr, 0U, &metadata, &view,
                  &second, &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_thumbnail_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(lu_package_get_thumbnail_views(package.get(), 0U, &view, &second, &error) == LU_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(lu_package_get_world_tile_views(package.get(), &view, &second, &error) == LU_OK);
    check_error_cleared(error);
    if (lu_package_import_type_hierarchy_count(package.get()) > 0U) {
        lu_fstring_view third{};
        lu_fstring_view fourth{};
        set_stale_error(error);
        CHECK(lu_package_get_import_type_resource_views(package.get(), 0U, 0U, &view, &second,
                                                        &third, &fourth, &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_asset_registry_extra_dependency_count(package.get()) > 0U) {
        uint32_t flags = 0U;
        set_stale_error(error);
        CHECK(lu_package_get_asset_registry_extra_dependency_views(package.get(), 0U, &view, &flags,
                                                                   &error) == LU_OK);
        check_error_cleared(error);
    }
    if (lu_package_custom_version_count(package.get()) > 0U) {
        lu_custom_version_info custom{};
        set_stale_error(error);
        CHECK(lu_package_get_custom_version_views(package.get(), 0U, &custom, &view, &second,
                                                  &error) == LU_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(lu_package_get_engine_version_branch_view(package.get(), LU_ENGINE_VERSION_SAVED, &view,
                                                    &error) == LU_OK);
    check_error_cleared(error);

    set_stale_error(error);
    CHECK(lu_package_get_name_view(nullptr, 0U, &view, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(lu_package_get_metadata_object_tag_views(package.get(), UINT32_MAX, 0U, &view, &second,
                                                   &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
    lu_loc_metadata_value_info metadata{};
    set_stale_error(error);
    CHECK(lu_package_get_gatherable_text_metadata_views(
              package.get(), 0U, 0U, LU_LOC_METADATA_SOURCE, nullptr, 1U, &metadata, &view, &second,
              &error) == LU_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, LU_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_summary_and_verse_cells();
    test_data_asset_and_animation_failure_paths();
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> bytes =
            swapped ? test_fixtures::build_metadata_rich_package_swapped()
                    : test_fixtures::build_metadata_rich_package();
        test_metadata_and_section_inspection(bytes);
        test_metadata_summary_getters(bytes);
        test_metadata_section_getters(bytes);
        test_metadata_views(bytes);
        test_ownership_and_validation_reports(bytes);
    }
    return GFailures == 0 ? 0 : 1;
}

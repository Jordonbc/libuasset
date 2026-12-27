// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/blueprint/animation_blueprint.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/metadata_views.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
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

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale error");
    std::strcpy(error.section, "stale-section");
    error.no_output = 0U;
}

void check_error_cleared(const uasset_error& error) {
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.category[0] == '\0' && error.message[0] == '\0' && error.section[0] == '\0' &&
          error.no_output == 0U);
}

void check_structured_failure(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
}

void test_summary_and_verse_cells() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_error error{};
    uasset_package_summary_metadata metadata{};
    set_stale_error(error);
    CHECK(uasset_package_get_summary_metadata(package.get(), &metadata, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(metadata.struct_size == sizeof(metadata));

    uasset_verse_cell_summary_info cells{};
    set_stale_error(error);
    CHECK(uasset_package_get_verse_cell_summary(package.get(), &cells, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(cells.struct_size == sizeof(cells));

    set_stale_error(error);
    CHECK(uasset_package_get_summary_metadata(nullptr, &metadata, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_get_verse_cell_summary(nullptr, &cells, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
}

void test_metadata_and_section_inspection(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(uasset_package_metadata_object_count(package.get()) > 0U);
    CHECK(uasset_package_metadata_root_count(package.get()) > 0U);

    uasset_soft_path_decoded key{};
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_key(package.get(), 0U, &key, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_soft_path_decoded_release(&key);

    uasset_string path{};
    uint32_t tag_count = 0U;
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object(package.get(), 0U, &path, &tag_count, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&path);

    uasset_string tag_key{};
    uasset_string tag_value{};
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_tag(package.get(), 0U, 0U, &tag_key, &tag_value,
                                                 &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&tag_key);
    uasset_string_release(&tag_value);

    set_stale_error(error);
    CHECK(uasset_package_get_metadata_root(package.get(), 0U, &tag_key, &tag_value, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&tag_key);
    uasset_string_release(&tag_value);

    uasset_soft_path_decoded sentinel_key;
    std::memset(&sentinel_key, 0x5A, sizeof(sentinel_key));
    const uasset_soft_path_decoded before_key = sentinel_key;
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_key(package.get(), 99U, &sentinel_key, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel_key, &before_key, sizeof(sentinel_key)) == 0);

    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        uasset_string name{};
        set_stale_error(error);
        CHECK(uasset_package_inspection_get_package_name(inspection, &name, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&name);

        set_stale_error(error);
        CHECK(uasset_package_inspection_get_metadata_object(inspection, 0U, &path, &tag_count,
                                                            &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&path);

        set_stale_error(error);
        CHECK(uasset_package_inspection_get_metadata_object_tag(inspection, 0U, 0U, &tag_key,
                                                                &tag_value, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&tag_key);
        uasset_string_release(&tag_value);

        set_stale_error(error);
        CHECK(uasset_package_inspection_get_metadata_root(inspection, 0U, &tag_key, &tag_value,
                                                          &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&tag_key);
        uasset_string_release(&tag_value);

        uasset_thumbnail_info thumbnail{};
        uasset_string thumbnail_class{};
        uasset_string thumbnail_path{};
        set_stale_error(error);
        CHECK(uasset_package_inspection_get_thumbnail(inspection, 0U, &thumbnail, &thumbnail_class,
                                                      &thumbnail_path, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&thumbnail_class);
        uasset_string_release(&thumbnail_path);

        uasset_world_tile_info tile{};
        uasset_string tile_layer{};
        uasset_string tile_parent{};
        set_stale_error(error);
        CHECK(uasset_package_inspection_world_tile_info(inspection, &tile, &tile_layer,
                                                        &tile_parent, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&tile_layer);
        uasset_string_release(&tile_parent);

        uasset_string registry_path{};
        uasset_string registry_class{};
        uint32_t registry_tags = 0U;
        set_stale_error(error);
        CHECK(uasset_package_inspection_get_asset_registry_object(inspection, 0U, &registry_path,
                                                                  &registry_class, &registry_tags,
                                                                  &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&registry_path);
        uasset_string_release(&registry_class);

        uasset_string registry_key{};
        uasset_string registry_value{};
        set_stale_error(error);
        CHECK(uasset_package_inspection_get_asset_registry_tag(
                  inspection, 0U, 0U, &registry_key, &registry_value, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&registry_key);
        uasset_string_release(&registry_value);

        set_stale_error(error);
        CHECK(uasset_package_inspection_get_metadata_object(
                  inspection, 99U, &path, &tag_count, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_inspection_release(inspection);
    }

    uasset_package_inspection* names_only = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES), nullptr,
        &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        set_stale_error(error);
        CHECK(uasset_package_inspection_get_metadata_object(
                  names_only, 0U, &path, &tag_count, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_inspection_release(names_only);
    }
}

void test_ownership_and_validation_reports(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_ownership_report* ownership = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_validate_world_ownership(package.get(), &ownership, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(ownership != nullptr);
    if (ownership != nullptr) {
        uasset_world_ownership_summary summary{};
        set_stale_error(error);
        CHECK(uasset_world_ownership_report_get_summary(ownership, &summary, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string detail{};
        uasset_world_ownership_finding_info finding{};
        set_stale_error(error);
        CHECK(uasset_world_ownership_report_get_finding(ownership, UINT32_MAX, &finding, &detail,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_ownership_report_release(ownership);
    }
    set_stale_error(error);
    CHECK(uasset_package_validate_world_ownership(nullptr, &ownership, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_validation_report* validation = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_validate_layers(package.get(), &validation, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(validation != nullptr);
    if (validation != nullptr) {
        uasset_validation_layer_info layer{};
        set_stale_error(error);
        CHECK(uasset_validation_report_layer_info(validation, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                                  &layer, &error) == UASSET_OK);
        check_error_cleared(error);
        set_stale_error(error);
        CHECK(uasset_validation_report_layer_info(validation, 99U, &layer, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        uasset_validation_report_release(validation);
    }
}

void test_data_asset_and_animation_failure_paths() {
    uasset_error error{};
    uasset_data_asset_info asset_info{};
    set_stale_error(error);
    CHECK(uasset_data_asset_get_info(nullptr, &asset_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_string path{};
    set_stale_error(error);
    CHECK(uasset_data_asset_get_class_path(nullptr, &path, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_animation_blueprint_info animation{};
    set_stale_error(error);
    CHECK(uasset_animation_blueprint_get_info(nullptr, &animation, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_animation_blueprint_read(nullptr, 0U, nullptr, nullptr, &animation, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
}

void test_metadata_summary_getters(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_details details{};
    set_stale_error(error);
    CHECK(uasset_package_get_details(package.get(), &details, &error) == UASSET_OK);
    check_error_cleared(error);

    CHECK(uasset_package_section_count(package.get()) > 0U);
    uasset_string section_name{};
    uasset_section_info section{};
    set_stale_error(error);
    CHECK(uasset_package_get_section(package.get(), 0U, &section_name, &section, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&section_name);

    uasset_string text{};
    set_stale_error(error);
    CHECK(uasset_package_get_package_name(package.get(), &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    set_stale_error(error);
    CHECK(uasset_package_get_localization_id(package.get(), &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    set_stale_error(error);
    CHECK(uasset_package_describe_flags(package.get(), 0U, &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    uasset_engine_version_info version{};
    set_stale_error(error);
    CHECK(uasset_package_get_engine_version(package.get(), UASSET_ENGINE_VERSION_SAVED, &version,
                                            &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);
    uint8_t compatible = 0U;
    set_stale_error(error);
    CHECK(uasset_engine_version_is_compatible(&version, &version, &compatible, &error) ==
          UASSET_OK);
    check_error_cleared(error);

    uasset_guid_info guid{};
    set_stale_error(error);
    CHECK(uasset_package_get_guid(package.get(), UASSET_GUID_PERSISTENT, &guid, &text, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    if (uasset_package_generation_count(package.get()) > 0U) {
        uasset_generation_info generation{};
        set_stale_error(error);
        CHECK(uasset_package_get_generation(package.get(), 0U, &generation, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_custom_version_count(package.get()) > 0U) {
        uasset_custom_version_info custom{};
        uasset_string key{};
        uasset_string friendly{};
        uasset_string registered{};
        set_stale_error(error);
        CHECK(uasset_package_get_custom_version(package.get(), 0U, &custom, &key, &friendly,
                                                &registered, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&key);
        uasset_string_release(&friendly);
        uasset_string_release(&registered);
    }
    if (details.chunk_id_count > 0U) {
        int32_t chunk_id = 0;
        set_stale_error(error);
        CHECK(uasset_package_get_chunk_id(package.get(), 0U, &chunk_id, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (details.additional_package_count > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_additional_package(package.get(), 0U, &text, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&text);
    }

    set_stale_error(error);
    CHECK(uasset_package_get_details(nullptr, &details, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_get_package_name(nullptr, &text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_get_engine_version(package.get(),
                                            static_cast<uasset_engine_version_kind>(99), &version,
                                            &text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_get_guid(package.get(), static_cast<uasset_guid_kind>(99), &guid, &text,
                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    uasset_custom_version_info custom_info{};
    uasset_string custom_key{};
    uasset_string custom_friendly{};
    uasset_string custom_registered{};
    CHECK(uasset_package_get_custom_version(package.get(), 99U, &custom_info, &custom_key,
                                            &custom_friendly, &custom_registered,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
}

void test_metadata_section_getters(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_string first{};
    uasset_string second{};
    uint32_t count = 0U;
    uasset_package_details details{};
    CHECK(uasset_package_get_details(package.get(), &details, &error) == UASSET_OK);
    if (uasset_package_asset_registry_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object(package.get(), 0U, &first, &second, &count,
                                                       &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&first);
        uasset_string_release(&second);
        if (count > 0U) {
            set_stale_error(error);
            CHECK(uasset_package_get_asset_registry_tag(package.get(), 0U, 0U, &first, &second,
                                                        &error) == UASSET_OK);
            check_error_cleared(error);
            uasset_string_release(&first);
            uasset_string_release(&second);
        }
    }
    if (uasset_package_asset_registry_extra_dependency_count(package.get()) > 0U) {
        uasset_name_ref name{};
        uint32_t flags = 0U;
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_extra_dependency(package.get(), 0U, &name, &flags,
                                                                 &error) == UASSET_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(uasset_asset_registry_describe_extra_dependency_flags(0U, &first, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&first);

    if (uasset_package_searchable_name_entry_count(package.get()) > 0U) {
        int32_t package_index = 0;
        set_stale_error(error);
        CHECK(uasset_package_get_searchable_name_entry(package.get(), 0U, &package_index, &count,
                                                       &error) == UASSET_OK);
        check_error_cleared(error);
        if (count > 0U) {
            set_stale_error(error);
            CHECK(uasset_package_get_searchable_name(package.get(), 0U, 0U, &first, &error) ==
                  UASSET_OK);
            check_error_cleared(error);
            uasset_string_release(&first);
        }
    }
    if (uasset_package_thumbnail_count(package.get()) > 0U) {
        uasset_thumbnail_info thumbnail{};
        set_stale_error(error);
        CHECK(uasset_package_get_thumbnail(package.get(), 0U, &thumbnail, &first, &second,
                                           &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&first);
        uasset_string_release(&second);
    }
    uasset_world_tile_info tile{};
    set_stale_error(error);
    CHECK(uasset_package_get_world_tile_info(package.get(), &tile, &first, &second, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&first);
    uasset_string_release(&second);
    if (details.world_tile_lod_count > 0U) {
        uasset_world_tile_lod_info lod{};
        set_stale_error(error);
        CHECK(uasset_package_get_world_tile_lod(package.get(), 0U, &lod, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    uasset_trailer_info trailer{};
    set_stale_error(error);
    CHECK(uasset_package_get_trailer_info(package.get(), &trailer, &error) == UASSET_OK);
    check_error_cleared(error);
    if (trailer.entry_count > 0U) {
        uasset_trailer_entry_info entry{};
        set_stale_error(error);
        CHECK(uasset_package_get_trailer_entry(package.get(), 0U, &entry, &first, &error) ==
              UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&first);
    }
    if (uasset_package_export_count(package.get()) > 0U) {
        uasset_export_metadata metadata{};
        set_stale_error(error);
        CHECK(uasset_package_get_export_metadata(package.get(), 0U, &metadata, &first, &second,
                                                 &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_string_release(&first);
        uasset_string_release(&second);
    }
    uasset_diagnostic_info diagnostic;
    std::memset(&diagnostic, 0x5A, sizeof(diagnostic));
    const uasset_diagnostic_info before_diagnostic = diagnostic;
    char category_text[] = "category-sentinel";
    char section_text[] = "section-sentinel";
    char message_text[] = "message-sentinel";
    uasset_string category{category_text, sizeof(category_text) - 1U};
    uasset_string section{section_text, sizeof(section_text) - 1U};
    uasset_string message{message_text, sizeof(message_text) - 1U};
    const uasset_string before_category = category;
    const uasset_string before_section = section;
    const uasset_string before_message = message;
    set_stale_error(error);
    CHECK(uasset_package_get_diagnostic_detail(package.get(), UINT32_MAX, &diagnostic, &category,
                                               &section, &message,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&diagnostic, &before_diagnostic, sizeof(diagnostic)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    set_stale_error(error);
    CHECK(uasset_package_get_diagnostic_detail(package.get(), 0U, &diagnostic, &category, &section,
                                               nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&diagnostic, &before_diagnostic, sizeof(diagnostic)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    uasset_thumbnail_info thumbnail_info{};
    set_stale_error(error);
    CHECK(uasset_package_get_thumbnail(package.get(), UINT32_MAX, &thumbnail_info, nullptr, nullptr,
                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
}

void test_metadata_views(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_fstring_view view{};
    uasset_fstring_view second{};
    set_stale_error(error);
    CHECK(uasset_package_get_name_view(package.get(), 0U, &view, &error) == UASSET_OK);
    check_error_cleared(error);
    set_stale_error(error);
    CHECK(uasset_package_get_package_name_view(package.get(), &view, &error) == UASSET_OK);
    check_error_cleared(error);
    set_stale_error(error);
    CHECK(uasset_package_get_localization_id_view(package.get(), &view, &error) == UASSET_OK);
    check_error_cleared(error);

    uasset_package_details details{};
    CHECK(uasset_package_get_details(package.get(), &details, &error) == UASSET_OK);
    if (details.additional_package_count > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_additional_package_view(package.get(), 0U, &view, &error) ==
              UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_searchable_name_entry_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_searchable_name_view(package.get(), 0U, 0U, &view, &error) ==
              UASSET_OK);
        check_error_cleared(error);
    }
    uint32_t tag_count = 0U;
    if (uasset_package_asset_registry_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_object_views(package.get(), 0U, &view, &second,
                                                             &tag_count, &error) == UASSET_OK);
        check_error_cleared(error);
        if (tag_count > 0U) {
            set_stale_error(error);
            CHECK(uasset_package_get_asset_registry_tag_views(package.get(), 0U, 0U, &view, &second,
                                                              &error) == UASSET_OK);
            check_error_cleared(error);
        }
    }
    if (uasset_package_metadata_object_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_metadata_object_tag_views(package.get(), 0U, 0U, &view, &second,
                                                           &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_metadata_root_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_metadata_root_views(package.get(), 0U, &view, &second, &error) ==
              UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_gatherable_text_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_gatherable_text_entry_views(package.get(), 0U, &view, &second,
                                                             &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_fstring_view third{};
        set_stale_error(error);
        CHECK(uasset_package_get_gatherable_text_context_views(
                  package.get(), 0U, 0U, &view, &second, &third, &error) == UASSET_OK);
        check_error_cleared(error);
        uasset_loc_metadata_value_info metadata{};
        set_stale_error(error);
        CHECK(uasset_package_get_gatherable_text_metadata_views(
                  package.get(), 0U, 0U, UASSET_LOC_METADATA_SOURCE, nullptr, 0U, &metadata, &view,
                  &second, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_thumbnail_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_thumbnail_views(package.get(), 0U, &view, &second, &error) ==
              UASSET_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(uasset_package_get_world_tile_views(package.get(), &view, &second, &error) == UASSET_OK);
    check_error_cleared(error);
    if (uasset_package_import_type_hierarchy_count(package.get()) > 0U) {
        uasset_fstring_view third{};
        uasset_fstring_view fourth{};
        set_stale_error(error);
        CHECK(uasset_package_get_import_type_resource_views(package.get(), 0U, 0U, &view, &second,
                                                            &third, &fourth, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_asset_registry_extra_dependency_count(package.get()) > 0U) {
        uint32_t flags = 0U;
        set_stale_error(error);
        CHECK(uasset_package_get_asset_registry_extra_dependency_views(
                  package.get(), 0U, &view, &flags, &error) == UASSET_OK);
        check_error_cleared(error);
    }
    if (uasset_package_custom_version_count(package.get()) > 0U) {
        uasset_custom_version_info custom{};
        set_stale_error(error);
        CHECK(uasset_package_get_custom_version_views(package.get(), 0U, &custom, &view, &second,
                                                      &error) == UASSET_OK);
        check_error_cleared(error);
    }
    set_stale_error(error);
    CHECK(uasset_package_get_engine_version_branch_view(package.get(), UASSET_ENGINE_VERSION_SAVED,
                                                        &view, &error) == UASSET_OK);
    check_error_cleared(error);

    set_stale_error(error);
    CHECK(uasset_package_get_name_view(nullptr, 0U, &view, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_get_metadata_object_tag_views(package.get(), UINT32_MAX, 0U, &view,
                                                       &second,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    uasset_loc_metadata_value_info metadata{};
    set_stale_error(error);
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package.get(), 0U, 0U, UASSET_LOC_METADATA_SOURCE, nullptr, 1U, &metadata, &view,
              &second, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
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

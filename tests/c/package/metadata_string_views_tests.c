// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_views.h>
#include <libuasset/advanced/package/name_table.h>

#include <stdio.h>
#include <string.h>

static unsigned Failures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (0)

static int view_is_ansi(const uasset_fstring_view* view, const char* text) {
    const size_t length = strlen(text);
    return view->form == UASSET_FSTRING_ANSI && view->units == length && view->ansi != NULL &&
           view->utf16 == NULL && memcmp(view->ansi, text, length) == 0;
}

static int view_is_empty(const uasset_fstring_view* view) {
    return view->form == UASSET_FSTRING_EMPTY && view->units == 0U && view->ansi == NULL &&
           view->utf16 == NULL;
}

static void test_identity_and_empty(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint32_t index = 0U;
    CHECK(uasset_package_add_name(package, "Alpha", &index, &error) == UASSET_OK && index == 1U);
    CHECK(uasset_package_add_name(package, "Caf\xC3\xA9", &index, &error) == UASSET_OK &&
          index == 2U);

    uasset_fstring_view view = {0};
    CHECK(uasset_package_get_name_view(package, 1U, &view, &error) == UASSET_OK);
    CHECK(view_is_ansi(&view, "Alpha"));
    const uint8_t* alpha_pointer = view.ansi;
    uasset_fstring_view second = {0};
    CHECK(uasset_package_get_name_view(package, 1U, &second, &error) == UASSET_OK);
    CHECK(second.form == UASSET_FSTRING_ANSI && second.units == 5U &&
          second.ansi == alpha_pointer && second.utf16 == NULL);

    CHECK(uasset_package_get_name_view(package, 2U, &view, &error) == UASSET_OK);
    CHECK(view.form == UASSET_FSTRING_UTF16 && view.units == 4U && view.ansi == NULL &&
          view.utf16 != NULL && view.utf16[0] == 'C' && view.utf16[1] == 'a' &&
          view.utf16[2] == 'f' && view.utf16[3] == 0x00E9U);
    const uint16_t* wide_pointer = view.utf16;
    CHECK(uasset_package_get_name_view(package, 2U, &second, &error) == UASSET_OK);
    CHECK(second.form == UASSET_FSTRING_UTF16 && second.utf16 == wide_pointer &&
          second.ansi == NULL);

    CHECK(uasset_package_get_package_name_view(package, &view, &error) == UASSET_OK);
    CHECK(view_is_empty(&view));
    CHECK(uasset_package_get_package_name_view(package, &second, &error) == UASSET_OK);
    CHECK(view_is_empty(&second));
    CHECK(uasset_package_get_localization_id_view(package, &view, &error) == UASSET_OK);
    CHECK(view_is_empty(&view));

    CHECK(uasset_package_get_world_tile_views(package, &view, &second, &error) == UASSET_OK);
    CHECK(view_is_empty(&view) && view_is_empty(&second));
    uasset_package_release(package);
}

static void test_failures_preserve_outputs(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_fstring_view sentinel = {77U, 88U, (const uint8_t*)0x1234U, (const uint16_t*)0x5678U};
    uasset_fstring_view out = sentinel;
    CHECK(uasset_package_get_name_view(NULL, 0U, &out, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
    CHECK(uasset_package_get_name_view(package, 0U, NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_name_view(package, 99U, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 && error.code == UASSET_ERROR_INVALID_ARGUMENT);

    out = sentinel;
    CHECK(uasset_package_get_package_name_view(NULL, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
    CHECK(uasset_package_get_localization_id_view(package, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_additional_package_view(package, 0U, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);

    out = sentinel;
    CHECK(uasset_package_get_searchable_name_view(package, 0U, 0U, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);

    uasset_fstring_view second = sentinel;
    uint32_t tag_count = 123U;
    CHECK(uasset_package_get_asset_registry_object_views(package, 0U, &out, &second, &tag_count,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0 && tag_count == 123U);
    CHECK(uasset_package_get_asset_registry_tag_views(package, 0U, 0U, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    CHECK(uasset_package_get_metadata_object_tag_views(package, 0U, 0U, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
    CHECK(uasset_package_get_metadata_root_views(package, 0U, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);

    out = sentinel;
    second = sentinel;
    CHECK(uasset_package_get_gatherable_text_entry_views(package, 0U, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    uasset_fstring_view third = sentinel;
    CHECK(uasset_package_get_gatherable_text_context_views(
              package, 0U, 0U, &out, &second, &third, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0 &&
          memcmp(&third, &sentinel, sizeof(third)) == 0);

    out = sentinel;
    second = sentinel;
    CHECK(uasset_package_get_thumbnail_views(package, 0U, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    CHECK(uasset_package_get_world_tile_views(NULL, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    uasset_package_release(package);
}

static void test_extended_view_failures(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    const uasset_fstring_view sentinel = {77U, 88U, (const uint8_t*)0x1234U,
                                          (const uint16_t*)0x5678U};
    uasset_fstring_view out = sentinel;
    uasset_fstring_view second = sentinel;
    uasset_fstring_view third = sentinel;
    uasset_fstring_view fourth = sentinel;
    CHECK(uasset_package_get_import_type_resource_views(NULL, 0U, 0U, &out, &second, &third,
                                                        &fourth,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0 &&
          memcmp(&third, &sentinel, sizeof(third)) == 0 &&
          memcmp(&fourth, &sentinel, sizeof(fourth)) == 0);
    CHECK(uasset_package_get_import_type_resource_views(package, 0U, 0U, &out, &second, &third,
                                                        &fourth,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_import_type_resource_views(package, 0U, 0U, &out, &second, &third,
                                                        NULL,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);

    uint32_t flags = 123U;
    out = sentinel;
    CHECK(uasset_package_get_asset_registry_extra_dependency_views(
              NULL, 0U, &out, &flags, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 && flags == 123U);
    CHECK(uasset_package_get_asset_registry_extra_dependency_views(
              package, 0U, &out, &flags, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 && flags == 123U);
    CHECK(uasset_package_get_asset_registry_extra_dependency_views(
              package, 0U, &out, NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);

    uasset_loc_metadata_value_info info = {0};
    memset(&info, 0xAA, sizeof(info));
    uasset_loc_metadata_value_info info_sentinel = info;
    out = sentinel;
    second = sentinel;
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              NULL, 0U, 0U, UASSET_LOC_METADATA_SOURCE, NULL, 0U, &info, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&info, &info_sentinel, sizeof(info)) == 0 &&
          memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    const uint32_t path[1] = {0U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, 0U, 0U, UASSET_LOC_METADATA_SOURCE, NULL, 1U, &info, &out, &second,
              &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&info, &info_sentinel, sizeof(info)) == 0 &&
          memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, 0U, 0U, UASSET_LOC_METADATA_SOURCE, path, 1U, &info, &out, &second,
              &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&info, &info_sentinel, sizeof(info)) == 0 &&
          memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, 0U, 0U, UASSET_LOC_METADATA_SOURCE, NULL, 0U, &info, &out, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_custom_version_info version_info = {0};
    memset(&version_info, 0xAA, sizeof(version_info));
    uasset_custom_version_info version_sentinel = version_info;
    out = sentinel;
    second = sentinel;
    CHECK(uasset_package_get_custom_version_views(package, 0U, &version_info, &out, &second,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&version_info, &version_sentinel, sizeof(version_info)) == 0 &&
          memcmp(&out, &sentinel, sizeof(out)) == 0 &&
          memcmp(&second, &sentinel, sizeof(second)) == 0);
    CHECK(uasset_package_get_custom_version_views(NULL, 0U, &version_info, &out, &second, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_package_get_engine_version_branch_view(package, UASSET_ENGINE_VERSION_SAVED, &out,
                                                        &error) == UASSET_OK);
    CHECK(view_is_empty(&out));
    out = sentinel;
    CHECK(uasset_package_get_engine_version_branch_view(package, (uasset_engine_version_kind)99,
                                                        &out,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
    CHECK(uasset_package_get_engine_version_branch_view(NULL, UASSET_ENGINE_VERSION_SAVED, &out,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
    uasset_package_release(package);
}

int main(void) {
    test_identity_and_empty();
    test_failures_preserve_outputs();
    test_extended_view_failures();
    return Failures == 0U ? 0 : 1;
}

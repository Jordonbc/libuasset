// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include "support/blueprint/blueprint_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int string_is(uasset_string* value, const char* expected) {
    const int equal = value->data != NULL && value->length == strlen(expected) &&
                      memcmp(value->data, expected, value->length) == 0;
    uasset_string_release(value);
    return equal;
}

static int guid_is(const uint8_t actual[16], uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uint32_t words[4] = {a, b, c, d};
    for (size_t i = 0; i < 4U; ++i) {
        for (size_t j = 0; j < 4U; ++j) {
            if (actual[i * 4U + j] != (uint8_t)(words[i] >> (8U * j))) {
                return 0;
            }
        }
    }
    return 1;
}

static uasset_blueprint_format make_format(void) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void test_bgc_cdo_property_guids(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));

    const uint32_t n_property_guids = blueprint_fixture_tag_name(&pkg, "PropertyGuids");
    const uint32_t n_cooked_guids = blueprint_fixture_tag_name(&pkg, "CookedPropertyGuids");
    const uint32_t n_display_name = blueprint_fixture_tag_name(&pkg, "BlueprintDisplayName");
    const uint32_t n_legacy_display = blueprint_fixture_tag_name(&pkg, "LegacyDisplayName");
    const uint32_t n_num_replicated = blueprint_fixture_tag_name(&pkg, "NumReplicatedProperties");
    const uint32_t n_sparse_flag =
        blueprint_fixture_tag_name(&pkg, "bIsSparseClassDataSerializable");
    const uint32_t n_system_version = blueprint_fixture_tag_name(&pkg, "BlueprintSystemVersion");
    const uint32_t n_health = blueprint_fixture_tag_name(&pkg, "Health");
    const uint32_t n_map_property = blueprint_fixture_tag_name(&pkg, "MapProperty");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");

    uint8_t guid1[16];
    uint8_t guid2[16];
    uint8_t guid3[16];
    uint8_t guid_unknown[16];
    {
        blueprint_fixture_buf bytes = {0};
        blueprint_fixture_put_guid(&bytes, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
        memcpy(guid1, bytes.data, 16U);
        bytes.size = 0U;
        blueprint_fixture_put_guid(&bytes, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
        memcpy(guid2, bytes.data, 16U);
        bytes.size = 0U;
        blueprint_fixture_put_guid(&bytes, 0xC1U, 0xC2U, 0xC3U, 0xC4U);
        memcpy(guid3, bytes.data, 16U);
        bytes.size = 0U;
        blueprint_fixture_put_guid(&bytes, 0xD1U, 0xD2U, 0xD3U, 0xD4U);
        memcpy(guid_unknown, bytes.data, 16U);
    }

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);

    blueprint_fixture_buf map_value = {0};
    blueprint_fixture_put_i32(&map_value, 0);
    blueprint_fixture_put_i32(&map_value, 2);
    blueprint_fixture_put_name(&map_value, n_display_name);
    blueprint_fixture_put_bytes(&map_value, guid1, 16U);
    blueprint_fixture_put_name(&map_value, n_num_replicated);
    blueprint_fixture_put_bytes(&map_value, guid2, 16U);
    {
        const blueprint_fixture_type_node nodes[] = {{n_map_property, 2},
                                                     {n_name_property, 0},
                                                     {n_struct_property, 1},
                                                     {n_guid, 1},
                                                     {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_property_guids, nodes, 5U, 0U, NULL, map_value.data,
                                  map_value.size);
    }

    map_value.size = 0U;
    blueprint_fixture_put_i32(&map_value, 0);
    blueprint_fixture_put_i32(&map_value, 1);
    blueprint_fixture_put_name(&map_value, n_health);
    blueprint_fixture_put_bytes(&map_value, guid3, 16U);
    {
        const blueprint_fixture_type_node nodes[] = {{n_map_property, 2},
                                                     {n_name_property, 0},
                                                     {n_struct_property, 1},
                                                     {n_guid, 1},
                                                     {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_cooked_guids, nodes, 5U, 0U, NULL, map_value.data,
                                  map_value.size);
    }

    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_fstring(&value, "Redirected Display");
    {
        const blueprint_fixture_type_node nodes[] = {{n_str_property, 0}};
        blueprint_fixture_put_tag(&payload, n_legacy_display, nodes, 1U, 0x02U, guid1, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 5);
    {
        const blueprint_fixture_type_node nodes[] = {{n_int_property, 0}};
        blueprint_fixture_put_tag(&payload, n_num_replicated, nodes, 1U, 0x02U, guid2, value.data,
                                  value.size);
    }

    blueprint_fixture_put_tag_simple(&payload, n_sparse_flag, n_bool_property, 0x10U, NULL, 0U);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 11);
    {
        const blueprint_fixture_type_node nodes[] = {{n_int_property, 0}};
        blueprint_fixture_put_tag(&payload, n_system_version, nodes, 1U, 0x02U, guid_unknown,
                                  value.data, value.size);
    }

    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_i32(&payload, 0); /* null SparseClassDataStruct ref (UE5Main >= 33) */
    const uint8_t sparse_tail[2] = {0xAAU, 0xBBU};
    blueprint_fixture_put_bytes(&payload, sparse_tail, 2U);

    const uint32_t export_name = blueprint_fixture_tag_name(&pkg, "BGC_CDO");
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_bgc_ref, export_name, payload.data,
                                       payload.size, script_end,
                                       BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_object_context context = {0};
    context.struct_size = (uint32_t)sizeof(context);
    context.sparse_class_data_serializable = 1U;
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(object != NULL);

    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS);
    CHECK(info.is_class_default_object == 1U && info.has_lazy_guid_marker == 0U);
    CHECK(info.has_sparse_class_struct_ref == 1U && info.sparse_class_struct_ref == 0);
    /* Null SparseClassDataStruct reference skips the sparse data block (19.1 §4.1). */
    CHECK(info.has_sparse_class_data == 0U && info.sparse_class_data_skipped == 1U &&
          info.sparse_class_data_state == UASSET_BLUEPRINT_SPARSE_DATA_SKIPPED);
    CHECK(info.legacy_tail_consumed == 4U && info.trailing_size == 2U &&
          info.has_trailing_bytes == 1U && info.has_sparse_class_data_trailing == 1U);
    CHECK(info.property_guid_count == 2U && info.cooked_property_guid_count == 1U);
    CHECK(info.has_property_guids_map == 1U && info.has_cooked_property_guids_map == 1U);
    CHECK(info.has_num_replicated_properties == 1U && info.num_replicated_properties == 5);
    CHECK(info.has_blueprint_system_version == 1U && info.blueprint_system_version == 11);

    const uint8_t* trailing = NULL;
    size_t trailing_size = 0U;
    CHECK(uasset_blueprint_object_get_trailing_bytes(object, &trailing, &trailing_size, &error) ==
              UASSET_OK &&
          trailing_size == 2U && trailing != NULL && trailing[0] == 0xAAU && trailing[1] == 0xBBU);
    const uint8_t* sparse_data = NULL;
    size_t sparse_data_size = 0U;
    CHECK(uasset_blueprint_object_get_sparse_class_data_bytes(
              object, &sparse_data, &sparse_data_size, &error) == UASSET_OK);
    CHECK(sparse_data_size == 0U && sparse_data == NULL);

    uasset_string text = {0};
    CHECK(uasset_blueprint_object_get_string(object, UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME,
                                             &text, &error) == UASSET_OK);
    CHECK(string_is(&text, "Redirected Display"));

    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(uasset_blueprint_object_get_bool(
              object, UASSET_BLUEPRINT_FIELD_B_IS_SPARSE_CLASS_DATA_SERIALIZABLE, &bool_value,
              &present, &error) == UASSET_OK);
    CHECK(present == 1U && bool_value == 1U);

    int saw_redirect = 0;
    for (uint32_t index = 0U; index < uasset_blueprint_object_tag_count(object); ++index) {
        uasset_blueprint_tag_info tag;
        memset(&tag, 0, sizeof(tag));
        CHECK(uasset_blueprint_object_get_tag(object, index, &tag, &error) == UASSET_OK);
        if (tag.property_name.data != NULL &&
            strcmp(tag.property_name.data, "LegacyDisplayName") == 0) {
            saw_redirect = 1;
            CHECK(tag.matched_field == UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME);
            CHECK(tag.has_property_guid == 1U &&
                  guid_is(tag.property_guid, 0xA1U, 0xA2U, 0xA3U, 0xA4U));
            CHECK(tag.has_guid_mapped_name == 1U && tag.guid_redirected == 1U);
            CHECK(tag.guid_mapped_name.data != NULL &&
                  strcmp(tag.guid_mapped_name.data, "BlueprintDisplayName") == 0);
            CHECK(tag.effective_name.data != NULL &&
                  strcmp(tag.effective_name.data, "BlueprintDisplayName") == 0);
        }
        uasset_blueprint_tag_info_release(&tag);
    }
    CHECK(saw_redirect == 1);

    CHECK(uasset_blueprint_object_guid_map_count(object,
                                                 UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS) == 2U);
    CHECK(uasset_blueprint_object_guid_map_count(
              object, UASSET_BLUEPRINT_GUID_MAP_COOKED_PROPERTY_GUIDS) == 1U);
    uasset_blueprint_guid_entry entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(uasset_blueprint_object_get_guid_map_entry(
              object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, 0U, &entry, &error) == UASSET_OK);
    CHECK(entry.struct_size == (uint32_t)sizeof(entry));
    CHECK(entry.name.index == (int32_t)n_display_name &&
          guid_is(entry.guid, 0xA1U, 0xA2U, 0xA3U, 0xA4U));
    CHECK(string_is(&entry.name_text, "BlueprintDisplayName"));
    uasset_blueprint_guid_entry_release(&entry);

    uint8_t found = 0U;
    uint8_t lookup_guid[16];
    CHECK(uasset_blueprint_object_find_name_by_guid(object,
                                                    UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, guid1,
                                                    &text, &found, &error) == UASSET_OK);
    CHECK(found == 1U && string_is(&text, "BlueprintDisplayName"));
    found = 0U;
    CHECK(uasset_blueprint_object_find_name_by_guid(
              object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, guid_unknown, &text, &found,
              &error) == UASSET_OK);
    CHECK(found == 0U);
    CHECK(uasset_blueprint_object_find_guid_by_name(
              object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, "NumReplicatedProperties",
              lookup_guid, &found, &error) == UASSET_OK);
    CHECK(found == 1U && guid_is(lookup_guid, 0xB1U, 0xB2U, 0xB3U, 0xB4U));
    found = 1U;
    CHECK(uasset_blueprint_object_find_guid_by_name(
              object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, "Missing", lookup_guid, &found,
              &error) == UASSET_OK);
    CHECK(found == 0U);

    uasset_blueprint_guid_validation validation;
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_blueprint_object_validate_property_guids(object, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.struct_size == (uint32_t)sizeof(validation));
    CHECK(validation.map_entry_count == 2U && validation.duplicate_map_name_count == 0U &&
          validation.duplicate_map_guid_count == 0U);
    CHECK(validation.tag_guid_count == 3U && validation.matched_tag_guid_count == 2U &&
          validation.unknown_tag_guid_count == 1U && validation.redirected_tag_count == 1U);
    CHECK(validation.name_guid_mismatch_count == 0U);

    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_bgc_cdo_property_guids();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

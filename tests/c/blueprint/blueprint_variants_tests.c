// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_variants.h>

#include "support/blueprint/blueprint_fixture.h"

#include <math.h>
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

static void put_float(blueprint_fixture_buf* buf, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    blueprint_fixture_put_u32(buf, bits);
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

static void finish_export_payload(blueprint_fixture_buf* payload, int64_t* script_end) {
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
}

static void test_anim_blueprint(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_target = blueprint_fixture_tag_name(&pkg, "TargetSkeleton");
    const uint32_t n_groups = blueprint_fixture_tag_name(&pkg, "Groups");
    const uint32_t n_is_template = blueprint_fixture_tag_name(&pkg, "bIsTemplate");
    const uint32_t n_multithread =
        blueprint_fixture_tag_name(&pkg, "bUseMultiThreadedAnimationUpdate");
    const uint32_t n_warn = blueprint_fixture_tag_name(&pkg, "bWarnAboutBlueprintUsage");
    const uint32_t n_linked =
        blueprint_fixture_tag_name(&pkg, "bEnableLinkedAnimLayerInstanceSharing");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");
    const uint32_t n_group = blueprint_fixture_tag_name(&pkg, "BlueprintGroup");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_color = blueprint_fixture_tag_name(&pkg, "Color");
    const uint32_t n_linear_color = blueprint_fixture_tag_name(&pkg, "LinearColor");
    const uint32_t n_name_field = blueprint_fixture_tag_name(&pkg, "Name");
    const uint32_t n_group_a = blueprint_fixture_tag_name(&pkg, "GroupA");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    blueprint_fixture_put_tag_simple(&payload, n_target, n_object_property, 0U, value.data,
                                     value.size);

    blueprint_fixture_buf group = {0};
    value.size = 0U;
    blueprint_fixture_put_name(&value, n_group_a);
    blueprint_fixture_put_tag_simple(&group, n_name_field, n_name_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    put_float(&value, 1.0F);
    put_float(&value, 0.5F);
    put_float(&value, 0.25F);
    put_float(&value, 1.0F);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_linear_color, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&group, n_color, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&group);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_bytes(&value, group.data, group.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_array_property, 1}, {n_struct_property, 1}, {n_group, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_groups, nodes, 4U, 0U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_tag_simple(&payload, n_is_template, n_bool_property, 0x10U, NULL, 0U);
    blueprint_fixture_put_tag_simple(&payload, n_multithread, n_bool_property, 0U, NULL, 0U);
    blueprint_fixture_put_tag_simple(&payload, n_warn, n_bool_property, 0U, NULL, 0U);
    blueprint_fixture_put_tag_simple(&payload, n_linked, n_bool_property, 0U, NULL, 0U);
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_anim_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "AnimBP"), payload.data,
                                       payload.size, script_end, 0U) == 0);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT);
    CHECK(info.has_target_skeleton == 1U &&
          info.target_skeleton_ref == pkg.obj_ed_graph_schema_ref);
    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(uasset_blueprint_object_get_bool(object, UASSET_BLUEPRINT_FIELD_B_IS_TEMPLATE,
                                           &bool_value, &present, &error) == UASSET_OK);
    CHECK(present == 1U && bool_value == 1U);
    CHECK(uasset_blueprint_object_get_bool(object,
                                           UASSET_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
                                           &bool_value, &present, &error) == UASSET_OK);
    CHECK(present == 1U && bool_value == 0U);
    CHECK(uasset_blueprint_object_anim_group_count(object) == 1U);
    uasset_blueprint_anim_group group_out;
    memset(&group_out, 0, sizeof(group_out));
    CHECK(uasset_blueprint_object_get_anim_group(object, 0U, &group_out, &error) == UASSET_OK);
    CHECK(group_out.struct_size == (uint32_t)sizeof(group_out));
    CHECK(group_out.has_name == 1U && group_out.has_color == 1U);
    CHECK(string_is(&group_out.name_text, "GroupA"));
    CHECK(group_out.rgba[0] == 1.0F && group_out.rgba[1] == 0.5F && group_out.rgba[2] == 0.25F &&
          group_out.rgba[3] == 1.0F);
    uasset_blueprint_anim_group_release(&group_out);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

static void test_widget_blueprint(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_tree = blueprint_fixture_tag_name(&pkg, "WidgetTree");
    const uint32_t n_generated = blueprint_fixture_tag_name(&pkg, "WidgetGeneratedClass");
    const uint32_t n_palette = blueprint_fixture_tag_name(&pkg, "PaletteCategory");
    const uint32_t n_can_call =
        blueprint_fixture_tag_name(&pkg, "bCanCallInitializedWithoutPlayerContext");
    const uint32_t n_animations = blueprint_fixture_tag_name(&pkg, "Animations");
    const uint32_t n_bindings = blueprint_fixture_tag_name(&pkg, "Bindings");
    const uint32_t n_widget_map = blueprint_fixture_tag_name(&pkg, "WidgetVariableNameToGuidMap");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_map_property = blueprint_fixture_tag_name(&pkg, "MapProperty");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_binding = blueprint_fixture_tag_name(&pkg, "DelegateEditorBinding");
    const uint32_t n_widget_name = blueprint_fixture_tag_name(&pkg, "WidgetName");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, pkg.class_user_enum_ref);
    blueprint_fixture_put_tag_simple(&payload, n_tree, n_object_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, pkg.class_extension_ref);
    blueprint_fixture_put_tag_simple(&payload, n_generated, n_object_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "Palette");
    blueprint_fixture_put_tag_simple(&payload, n_palette, n_str_property, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_tag_simple(&payload, n_can_call, n_bool_property, 0x10U, NULL, 0U);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, pkg.class_ed_graph_ref);
    {
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_animations, nodes, 2U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_terminator(&value);
    blueprint_fixture_put_terminator(&value);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_array_property, 1}, {n_struct_property, 1}, {n_binding, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_bindings, nodes, 4U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_name(&value, n_widget_name);
    blueprint_fixture_put_guid(&value, 0x71U, 0x72U, 0x73U, 0x74U);
    {
        const blueprint_fixture_type_node nodes[] = {{n_map_property, 2},
                                                     {n_name_property, 0},
                                                     {n_struct_property, 1},
                                                     {n_guid, 1},
                                                     {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_widget_map, nodes, 5U, 0U, NULL, value.data,
                                  value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_widget_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "WidgetBP"), payload.data,
                                       payload.size, script_end, 0U) == 0);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_WIDGET_BLUEPRINT);
    CHECK(info.has_widget_tree == 1U && info.widget_tree_ref == pkg.class_user_enum_ref);
    CHECK(info.has_widget_generated_class == 1U &&
          info.widget_generated_class_ref == pkg.class_extension_ref);
    uasset_string text = {0};
    CHECK(uasset_blueprint_object_get_string(object, UASSET_BLUEPRINT_FIELD_PALETTE_CATEGORY, &text,
                                             &error) == UASSET_OK);
    CHECK(string_is(&text, "Palette"));
    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(uasset_blueprint_object_get_bool(
              object, UASSET_BLUEPRINT_FIELD_B_CAN_CALL_INITIALIZED_WITHOUT_PLAYER_CONTEXT,
              &bool_value, &present, &error) == UASSET_OK);
    CHECK(present == 1U && bool_value == 1U);
    uint32_t count = 0U;
    CHECK(uasset_blueprint_object_field_array_count(object, UASSET_BLUEPRINT_FIELD_ANIMATIONS,
                                                    &count, &error) == UASSET_OK &&
          count == 1U);
    CHECK(uasset_blueprint_object_field_array_count(object, UASSET_BLUEPRINT_FIELD_BINDINGS, &count,
                                                    &error) == UASSET_OK &&
          count == 2U);
    CHECK(uasset_blueprint_object_guid_map_count(
              object, UASSET_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES) == 1U);
    uint8_t guid[16] = {0};
    uint8_t found = 0U;
    CHECK(uasset_blueprint_object_find_guid_by_name(
              object, UASSET_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES, "WidgetName", guid, &found,
              &error) == UASSET_OK);
    CHECK(found == 1U && guid_is(guid, 0x71U, 0x72U, 0x73U, 0x74U));
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

static void test_interface_function_library_and_extension(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_parent = blueprint_fixture_tag_name(&pkg, "ParentClass");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_unknown = blueprint_fixture_tag_name(&pkg, "ExtensionData");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, pkg.obj_interface_ref);
    blueprint_fixture_put_tag_simple(&payload, n_parent, n_object_property, 0U, value.data,
                                     value.size);
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "IntfBP"), payload.data,
                                       payload.size, script_end, 0U) == 0);

    payload.size = 0U;
    blueprint_fixture_put_u8(&payload, 0U);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, pkg.obj_function_library_ref);
    blueprint_fixture_put_tag_simple(&payload, n_parent, n_object_property, 0U, value.data,
                                     value.size);
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "FuncLibBP"), payload.data,
                                       payload.size, script_end, 0U) == 1);

    payload.size = 0U;
    blueprint_fixture_put_u8(&payload, 0U);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1234);
    blueprint_fixture_put_tag_simple(&payload, n_unknown, n_int_property, 0U, value.data,
                                     value.size);
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_extension_ref,
                                       blueprint_fixture_tag_name(&pkg, "Extension"), payload.data,
                                       payload.size, script_end, 0U) == 2);

    uasset_blueprint_format format = make_format();
    uasset_error error = {0};
    uasset_blueprint_object* object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_INTERFACE_BLUEPRINT);
    uasset_blueprint_object_release(object);

    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 1U, &format, NULL, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_FUNCTION_LIBRARY);
    uasset_blueprint_object_release(object);

    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 2U, &format, NULL, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_EXTENSION);
    CHECK(info.tag_count == 1U && info.unknown_field_count == 1U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

static void test_user_defined_enum(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_display_map = blueprint_fixture_tag_name(&pkg, "DisplayNameMap");
    const uint32_t n_map_property = blueprint_fixture_tag_name(&pkg, "MapProperty");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_text_property = blueprint_fixture_tag_name(&pkg, "TextProperty");
    const uint32_t n_evalue = blueprint_fixture_tag_name(&pkg, "EValue");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_name(&value, n_evalue);
    blueprint_fixture_put_ftext_base(&value, "EnumNS", "EnumKey", "EnumDisplayA");
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_map_property, 2}, {n_name_property, 0}, {n_text_property, 0}};
        blueprint_fixture_put_tag(&payload, n_display_map, nodes, 3U, 0U, NULL, value.data,
                                  value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_user_enum_ref,
                                       blueprint_fixture_tag_name(&pkg, "EnumAsset"), payload.data,
                                       payload.size, script_end, 0U) == 0);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_USER_DEFINED_ENUM);
    CHECK(uasset_blueprint_object_display_name_count(object) == 1U);
    uasset_blueprint_display_name_entry entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(uasset_blueprint_object_get_display_name(object, 0U, &entry, &error) == UASSET_OK);
    CHECK(entry.has_value == 1U && entry.has_display_text == 1U);
    CHECK(string_is(&entry.name_text, "EValue"));
    CHECK(string_is(&entry.display_text, "EnumDisplayA"));
    uasset_blueprint_display_name_entry_release(&entry);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

static void test_user_defined_struct(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_status = blueprint_fixture_tag_name(&pkg, "Status");
    const uint32_t n_guid = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_property_ids = blueprint_fixture_tag_name(&pkg, "PropertyIDs");
    const uint32_t n_editor_data = blueprint_fixture_tag_name(&pkg, "EditorData");
    const uint32_t n_byte_property = blueprint_fixture_tag_name(&pkg, "ByteProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid_type = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_property_id = blueprint_fixture_tag_name(&pkg, "UserPropertyId");
    const uint32_t n_name_field = blueprint_fixture_tag_name(&pkg, "Name");
    const uint32_t n_prop_a = blueprint_fixture_tag_name(&pkg, "PropA");
    const uint32_t n_prop_b = blueprint_fixture_tag_name(&pkg, "PropB");
    const uint32_t n_data = blueprint_fixture_tag_name(&pkg, "Data");
    const uint32_t n_health = blueprint_fixture_tag_name(&pkg, "Health");
    const uint32_t n_data_struct = blueprint_fixture_tag_name(&pkg, "UserStructDefault");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_u8(&value, 3U);
    blueprint_fixture_put_tag_simple(&payload, n_status, n_byte_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x31U, 0x32U, 0x33U, 0x34U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    blueprint_fixture_put_tag_simple(&payload, n_editor_data, n_object_property, 0U, value.data,
                                     value.size);

    blueprint_fixture_buf element_a = {0};
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x41U, 0x42U, 0x43U, 0x44U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&element_a, n_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_name(&value, n_prop_a);
    blueprint_fixture_put_tag_simple(&element_a, n_name_field, n_name_property, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_terminator(&element_a);

    blueprint_fixture_buf element_b = {0};
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x51U, 0x52U, 0x53U, 0x54U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&element_b, n_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_name(&value, n_prop_b);
    blueprint_fixture_put_tag_simple(&element_b, n_name_field, n_name_property, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_terminator(&element_b);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_bytes(&value, element_a.data, element_a.size);
    blueprint_fixture_put_bytes(&value, element_b.data, element_b.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_array_property, 1}, {n_struct_property, 1}, {n_property_id, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_property_ids, nodes, 4U, 0U, NULL, value.data,
                                  value.size);
    }

    blueprint_fixture_buf data_stream = {0};
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 11);
    blueprint_fixture_put_tag_simple(&data_stream, n_health, n_int_property, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_terminator(&data_stream);
    value.size = 0U;
    blueprint_fixture_put_bytes(&value, data_stream.data, data_stream.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_data_struct, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_data, nodes, 3U, 0U, NULL, value.data, value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_user_struct_ref,
                                       blueprint_fixture_tag_name(&pkg, "StructAsset"),
                                       payload.data, payload.size, script_end, 0U) == 0);

    /* Malformed Data tag type when gate is satisfied. */
    blueprint_fixture_buf bad_payload = {0};
    blueprint_fixture_put_u8(&bad_payload, 0U);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 5);
    blueprint_fixture_put_tag_simple(&bad_payload, n_data, n_int_property, 0U, value.data,
                                     value.size);
    int64_t bad_script_end = 0;
    finish_export_payload(&bad_payload, &bad_script_end);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_user_struct_ref, blueprint_fixture_tag_name(&pkg, "BadStructAsset"),
              bad_payload.data, bad_payload.size, bad_script_end, 0U) == 1);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_object_context context = {0};
    context.struct_size = (uint32_t)sizeof(context);
    context.user_defined_struct_status_up_to_date = 1U;
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_USER_DEFINED_STRUCT);
    CHECK(info.has_editor_data == 1U && info.editor_data_ref == pkg.obj_ed_graph_schema_ref);
    uint8_t byte_value = 0U;
    uint8_t present = 0U;
    CHECK(uasset_blueprint_object_get_u8(object, UASSET_BLUEPRINT_FIELD_USER_STRUCT_STATUS,
                                         &byte_value, &present, &error) == UASSET_OK);
    CHECK(present == 1U && byte_value == 3U);
    uint8_t guid_bytes[16] = {0};
    CHECK(uasset_blueprint_object_get_guid(object, UASSET_BLUEPRINT_FIELD_USER_STRUCT_GUID,
                                           guid_bytes, &present, &error) == UASSET_OK);
    CHECK(present == 1U && guid_is(guid_bytes, 0x31U, 0x32U, 0x33U, 0x34U));
    CHECK(uasset_blueprint_object_property_id_count(object) == 2U);
    uasset_blueprint_property_id_entry entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(uasset_blueprint_object_get_property_id(object, 0U, &entry, &error) == UASSET_OK);
    CHECK(entry.has_guid == 1U && entry.has_name == 1U &&
          guid_is(entry.guid, 0x41U, 0x42U, 0x43U, 0x44U));
    CHECK(string_is(&entry.name_text, "PropA"));
    uasset_blueprint_property_id_entry_release(&entry);
    memset(&entry, 0, sizeof(entry));
    CHECK(uasset_blueprint_object_get_property_id(object, 1U, &entry, &error) == UASSET_OK);
    CHECK(entry.has_guid == 1U && entry.has_name == 1U &&
          guid_is(entry.guid, 0x51U, 0x52U, 0x53U, 0x54U));
    CHECK(string_is(&entry.name_text, "PropB"));
    uasset_blueprint_property_id_entry_release(&entry);
    CHECK(info.has_user_struct_data == 1U && info.user_struct_data_gate_satisfied == 1U &&
          info.user_struct_data_skipped == 0U && info.user_struct_data_decoded == 1U &&
          info.user_struct_data_size > 8U);
    const uint8_t* data_bytes = NULL;
    size_t data_size = 0U;
    CHECK(uasset_blueprint_object_get_user_struct_data_value(object, &data_bytes, &data_size,
                                                             &error) == UASSET_OK &&
          data_size == info.user_struct_data_size && data_bytes != NULL);
    uasset_blueprint_object_release(object);

    /* Missing caller gate context preserves/skips Data instead of decoding it. */
    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_user_struct_data == 1U && info.user_struct_data_gate_satisfied == 0U &&
          info.user_struct_data_skipped == 1U && info.user_struct_data_decoded == 0U);
    int saw_data = 0;
    for (uint32_t index = 0U; index < uasset_blueprint_object_tag_count(object); ++index) {
        uasset_blueprint_tag_info tag;
        memset(&tag, 0, sizeof(tag));
        CHECK(uasset_blueprint_object_get_tag(object, index, &tag, &error) == UASSET_OK);
        if (tag.matched_field == UASSET_BLUEPRINT_FIELD_USER_STRUCT_DATA) {
            saw_data = 1;
            CHECK(tag.decode_state == UASSET_BLUEPRINT_TAG_SKIPPED);
        }
        uasset_blueprint_tag_info_release(&tag);
    }
    CHECK(saw_data == 1);
    CHECK(uasset_blueprint_object_get_user_struct_data_value(object, &data_bytes, &data_size,
                                                             &error) == UASSET_OK &&
          data_size == info.user_struct_data_size);
    uasset_blueprint_object_release(object);

    /* CDO/duplicate gate also skips Data. */
    context.user_defined_struct_cdo_or_duplicate = 1U;
    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.user_struct_data_gate_satisfied == 0U && info.user_struct_data_skipped == 1U);
    uasset_blueprint_object_release(object);

    /* StructProperty type violation under an active gate is malformed. */
    uasset_blueprint_object* sentinel = (uasset_blueprint_object*)(uintptr_t)0x1234U;
    uasset_blueprint_object* unchanged = sentinel;
    context.user_defined_struct_cdo_or_duplicate = 0U;
    CHECK(uasset_blueprint_decode_object(pkg.package, 1U, &format, &context, &unchanged, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel);
    blueprint_fixture_release_package(&pkg);
}

static void build_pin_body(blueprint_fixture_buf* wire, uint32_t n_pin_name, uint32_t n_category,
                           uint32_t n_sub_category, uint32_t n_member, uint8_t ftext_kind) {
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_guid(wire, 0x11U, 0x22U, 0x33U, 0x44U);
    blueprint_fixture_put_name(wire, n_pin_name);
    if (ftext_kind == 0U) {
        blueprint_fixture_put_ftext_base(wire, "PinNS", "PinKey", "FriendlyText");
    } else {
        blueprint_fixture_put_ftext_none(wire, "InvariantFriendly");
    }
    blueprint_fixture_put_i32(wire, 7);
    blueprint_fixture_put_fstring(wire, "Tip");
    blueprint_fixture_put_u8(wire, 1U);
    blueprint_fixture_put_name(wire, n_category);
    blueprint_fixture_put_name(wire, n_sub_category);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_u8(wire, 0U);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_name(wire, n_member);
    blueprint_fixture_put_guid(wire, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_fstring(wire, "Default");
    blueprint_fixture_put_fstring(wire, "Auto");
    blueprint_fixture_put_i32(wire, 0);
    if (ftext_kind == 0U) {
        blueprint_fixture_put_ftext_base(wire, "DefNS", "DefKey", "DefaultText");
    } else {
        blueprint_fixture_put_ftext_none(wire, "InvariantDefault");
    }
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_bool32(wire, 1);
    blueprint_fixture_put_bool32(wire, 1);
    blueprint_fixture_put_guid(wire, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(wire, 0xA5U);
}

static void build_pin_body_ftext(blueprint_fixture_buf* wire, uint32_t n_pin_name,
                                 uint32_t n_category, uint32_t n_sub_category, uint32_t n_member,
                                 const blueprint_fixture_buf* friendly,
                                 const blueprint_fixture_buf* default_text) {
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_guid(wire, 0x11U, 0x22U, 0x33U, 0x44U);
    blueprint_fixture_put_name(wire, n_pin_name);
    blueprint_fixture_put_bytes(wire, friendly->data, friendly->size);
    blueprint_fixture_put_i32(wire, 7);
    blueprint_fixture_put_fstring(wire, "Tip");
    blueprint_fixture_put_u8(wire, 1U);
    blueprint_fixture_put_name(wire, n_category);
    blueprint_fixture_put_name(wire, n_sub_category);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_u8(wire, 0U);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_name(wire, n_member);
    blueprint_fixture_put_guid(wire, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_bool32(wire, 0);
    blueprint_fixture_put_fstring(wire, "Default");
    blueprint_fixture_put_fstring(wire, "Auto");
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_bytes(wire, default_text->data, default_text->size);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_i32(wire, 0);
    blueprint_fixture_put_bool32(wire, 1);
    blueprint_fixture_put_bool32(wire, 1);
    blueprint_fixture_put_guid(wire, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(wire, 0xA5U);
}

static void test_pin_ftext_materialization(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_pin_name = blueprint_fixture_tag_name(&pkg, "PinNameValue");
    const uint32_t n_category = blueprint_fixture_tag_name(&pkg, "PinCategory");
    const uint32_t n_sub_category = blueprint_fixture_tag_name(&pkg, "PinSubCategory");
    const uint32_t n_member = blueprint_fixture_tag_name(&pkg, "MemberName");
    for (uint8_t kind = 0U; kind < 2U; ++kind) {
        blueprint_fixture_buf wire = {0};
        build_pin_body(&wire, n_pin_name, n_category, n_sub_category, n_member, kind);
        uasset_blueprint_format format = make_format();
        uasset_blueprint_pin pin;
        memset(&pin, 0, sizeof(pin));
        size_t consumed = 0U;
        uasset_error error = {0};
        CHECK(uasset_blueprint_decode_pin(pkg.package, wire.data, wire.size, &format, &pin,
                                          &consumed, &error) == UASSET_OK);
        CHECK(consumed == wire.size && pin.has_friendly_name == 1U);
        uasset_string text = {0};
        CHECK(uasset_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                    &pin.friendly_name, NULL, &text,
                                                    &error) == UASSET_OK);
        CHECK(string_is(&text, kind == 0U ? "FriendlyText" : "InvariantFriendly"));
        text.data = NULL;
        text.length = 0;
        CHECK(uasset_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                    &pin.default_text_value, NULL, &text,
                                                    &error) == UASSET_OK);
        CHECK(string_is(&text, kind == 0U ? "DefaultText" : "InvariantDefault"));
        uasset_blueprint_pin_release(&pin);
    }

    /* Transform history with ASCII ToUpper. */
    blueprint_fixture_buf transform_text = {0};
    blueprint_fixture_put_u32(&transform_text, 0U);
    blueprint_fixture_put_u8(&transform_text, 10U);
    blueprint_fixture_put_ftext_base(&transform_text, "TNS", "TKey", "MixedCase");
    blueprint_fixture_put_u8(&transform_text, 1U);
    blueprint_fixture_buf plain_default = {0};
    blueprint_fixture_put_ftext_none(&plain_default, "Default");
    blueprint_fixture_buf wire = {0};
    build_pin_body_ftext(&wire, n_pin_name, n_category, n_sub_category, n_member, &transform_text,
                         &plain_default);
    uasset_blueprint_format format = make_format();
    uasset_blueprint_pin pin;
    memset(&pin, 0, sizeof(pin));
    size_t consumed = 0U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin(pkg.package, wire.data, wire.size, &format, &pin, &consumed,
                                      &error) == UASSET_OK);
    uasset_ftext_decode_gates gates = {0};
    gates.struct_size = (uint32_t)sizeof(gates);
    uasset_string text = {0};
    CHECK(uasset_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                &pin.friendly_name, &gates, &text,
                                                &error) == UASSET_OK);
    CHECK(string_is(&text, "MIXEDCASE"));
    uasset_blueprint_pin_release(&pin);

    /* OrderedFormat history with zero arguments yields the format template. */
    blueprint_fixture_buf format_text = {0};
    blueprint_fixture_put_u32(&format_text, 0U);
    blueprint_fixture_put_u8(&format_text, 2U);
    blueprint_fixture_put_ftext_base(&format_text, "FNS", "FKey", "Template");
    blueprint_fixture_put_i32(&format_text, 0);
    wire.size = 0U;
    build_pin_body_ftext(&wire, n_pin_name, n_category, n_sub_category, n_member, &format_text,
                         &plain_default);
    memset(&pin, 0, sizeof(pin));
    CHECK(uasset_blueprint_decode_pin(pkg.package, wire.data, wire.size, &format, &pin, &consumed,
                                      &error) == UASSET_OK);
    CHECK(uasset_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                &pin.friendly_name, NULL, &text,
                                                &error) == UASSET_OK);
    CHECK(string_is(&text, "Template"));
    uasset_blueprint_pin_release(&pin);

    /* Decodable AsNumber history needs runtime formatting: explicit unsupported. */
    blueprint_fixture_buf number_text = {0};
    blueprint_fixture_put_u32(&number_text, 0U);
    blueprint_fixture_put_u8(&number_text, 4U);
    blueprint_fixture_put_u8(&number_text, 0U);
    blueprint_fixture_put_u64(&number_text, 42U);
    blueprint_fixture_put_bool32(&number_text, 0);
    blueprint_fixture_put_fstring(&number_text, "");
    wire.size = 0U;
    build_pin_body_ftext(&wire, n_pin_name, n_category, n_sub_category, n_member, &number_text,
                         &plain_default);
    memset(&pin, 0, sizeof(pin));
    CHECK(uasset_blueprint_decode_pin(pkg.package, wire.data, wire.size, &format, &pin, &consumed,
                                      &error) == UASSET_OK);
    text.data = NULL;
    text.length = 0;
    CHECK(uasset_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                &pin.friendly_name, NULL, &text,
                                                &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(text.data == NULL);
    uasset_blueprint_pin_release(&pin);

    /* Unknown history remains rejected by the public FText decoder. */
    blueprint_fixture_buf unknown_text = {0};
    blueprint_fixture_put_u32(&unknown_text, 0U);
    blueprint_fixture_put_u8(&unknown_text, 13U);
    uasset_blueprint_text_span unknown_span = {0};
    unknown_span.offset = 0U;
    unknown_span.size = (uint64_t)unknown_text.size;
    unknown_span.present = 1U;
    uasset_string sentinel = {NULL, 777U};
    uasset_string unknown_out = sentinel;
    const uasset_status unknown_status =
        uasset_blueprint_pin_text_materialize(pkg.package, unknown_text.data, unknown_text.size,
                                              &format, &unknown_span, NULL, &unknown_out, &error);
    CHECK(unknown_status == UASSET_ERROR_SCHEMA_UNRESOLVED ||
          unknown_status == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unknown_out.data == sentinel.data && unknown_out.length == sentinel.length);

    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_anim_blueprint();
    test_widget_blueprint();
    test_interface_function_library_and_extension();
    test_user_defined_enum();
    test_user_defined_struct();
    test_pin_ftext_materialization();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

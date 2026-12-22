#include <libuasset/libuasset_blueprint.h>
#include <libuasset/libuasset_blueprint_graph.h>
#include <libuasset/libuasset_blueprint_objects.h>
#include <libuasset/libuasset_blueprint_variants.h>

#include "support/agent5_blueprint_fixture.h"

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

static int string_is(lu_string* value, const char* expected) {
    const int equal = value->data != NULL && value->length == strlen(expected) &&
                      memcmp(value->data, expected, value->length) == 0;
    lu_string_release(value);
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

static void put_float(a5_buf* buf, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    a5_put_u32(buf, bits);
}

static lu_blueprint_format make_format(void) {
    lu_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 31;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void finish_export_payload(a5_buf* payload, int64_t* script_end) {
    a5_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    a5_put_bool32(payload, 0);
}

static void test_anim_blueprint(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_target = a5_tag_name(&pkg, "TargetSkeleton");
    const uint32_t n_groups = a5_tag_name(&pkg, "Groups");
    const uint32_t n_is_template = a5_tag_name(&pkg, "bIsTemplate");
    const uint32_t n_multithread = a5_tag_name(&pkg, "bUseMultiThreadedAnimationUpdate");
    const uint32_t n_warn = a5_tag_name(&pkg, "bWarnAboutBlueprintUsage");
    const uint32_t n_linked = a5_tag_name(&pkg, "bEnableLinkedAnimLayerInstanceSharing");
    const uint32_t n_object_property = a5_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_array_property = a5_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_struct_property = a5_tag_name(&pkg, "StructProperty");
    const uint32_t n_bool_property = a5_tag_name(&pkg, "BoolProperty");
    const uint32_t n_group = a5_tag_name(&pkg, "BlueprintGroup");
    const uint32_t n_name_property = a5_tag_name(&pkg, "NameProperty");
    const uint32_t n_color = a5_tag_name(&pkg, "Color");
    const uint32_t n_linear_color = a5_tag_name(&pkg, "LinearColor");
    const uint32_t n_name_field = a5_tag_name(&pkg, "Name");
    const uint32_t n_group_a = a5_tag_name(&pkg, "GroupA");

    a5_buf payload = {0};
    a5_put_u8(&payload, 0U);
    a5_buf value = {0};
    a5_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    a5_put_tag_simple(&payload, n_target, n_object_property, 0U, value.data, value.size);

    a5_buf group = {0};
    value.size = 0U;
    a5_put_name(&value, n_group_a);
    a5_put_tag_simple(&group, n_name_field, n_name_property, 0U, value.data, value.size);
    value.size = 0U;
    put_float(&value, 1.0F);
    put_float(&value, 0.5F);
    put_float(&value, 0.25F);
    put_float(&value, 1.0F);
    {
        const a5_type_node nodes[] = {
            {n_struct_property, 1}, {n_linear_color, 1}, {pkg.n_core, 0}};
        a5_put_tag(&group, n_color, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }
    a5_put_terminator(&group);

    value.size = 0U;
    a5_put_i32(&value, 1);
    a5_put_bytes(&value, group.data, group.size);
    {
        const a5_type_node nodes[] = {{n_array_property, 1},
                                      {n_struct_property, 1},
                                      {n_group, 1},
                                      {pkg.n_core, 0}};
        a5_put_tag(&payload, n_groups, nodes, 4U, 0U, NULL, value.data, value.size);
    }
    a5_put_tag_simple(&payload, n_is_template, n_bool_property, 0x10U, NULL, 0U);
    a5_put_tag_simple(&payload, n_multithread, n_bool_property, 0U, NULL, 0U);
    a5_put_tag_simple(&payload, n_warn, n_bool_property, 0U, NULL, 0U);
    a5_put_tag_simple(&payload, n_linked, n_bool_property, 0U, NULL, 0U);
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_anim_blueprint_ref, a5_tag_name(&pkg, "AnimBP"),
                        payload.data, payload.size, script_end, 0U) == 0);

    lu_blueprint_format format = make_format();
    lu_blueprint_object* object = NULL;
    lu_error error = {0};
    CHECK(lu_blueprint_decode_object(pkg.package, 0U, &format, &object, &error) == LU_OK);
    lu_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_ANIM_BLUEPRINT);
    CHECK(info.has_target_skeleton == 1U &&
          info.target_skeleton_ref == pkg.obj_ed_graph_schema_ref);
    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(lu_blueprint_object_get_bool(object, LU_BLUEPRINT_FIELD_B_IS_TEMPLATE, &bool_value,
                                       &present, &error) == LU_OK);
    CHECK(present == 1U && bool_value == 1U);
    CHECK(lu_blueprint_object_get_bool(object, LU_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
                                       &bool_value, &present, &error) == LU_OK);
    CHECK(present == 1U && bool_value == 0U);
    CHECK(lu_blueprint_object_anim_group_count(object) == 1U);
    lu_blueprint_anim_group group_out;
    memset(&group_out, 0, sizeof(group_out));
    CHECK(lu_blueprint_object_get_anim_group(object, 0U, &group_out, &error) == LU_OK);
    CHECK(group_out.struct_size == (uint32_t)sizeof(group_out));
    CHECK(group_out.has_name == 1U && group_out.has_color == 1U);
    CHECK(string_is(&group_out.name_text, "GroupA"));
    CHECK(group_out.rgba[0] == 1.0F && group_out.rgba[1] == 0.5F &&
          group_out.rgba[2] == 0.25F && group_out.rgba[3] == 1.0F);
    lu_blueprint_anim_group_release(&group_out);
    lu_blueprint_object_release(object);
    a5_release_package(&pkg);
}

static void test_widget_blueprint(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_tree = a5_tag_name(&pkg, "WidgetTree");
    const uint32_t n_generated = a5_tag_name(&pkg, "WidgetGeneratedClass");
    const uint32_t n_palette = a5_tag_name(&pkg, "PaletteCategory");
    const uint32_t n_can_call = a5_tag_name(&pkg, "bCanCallInitializedWithoutPlayerContext");
    const uint32_t n_animations = a5_tag_name(&pkg, "Animations");
    const uint32_t n_bindings = a5_tag_name(&pkg, "Bindings");
    const uint32_t n_widget_map = a5_tag_name(&pkg, "WidgetVariableNameToGuidMap");
    const uint32_t n_object_property = a5_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_str_property = a5_tag_name(&pkg, "StrProperty");
    const uint32_t n_bool_property = a5_tag_name(&pkg, "BoolProperty");
    const uint32_t n_array_property = a5_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_struct_property = a5_tag_name(&pkg, "StructProperty");
    const uint32_t n_map_property = a5_tag_name(&pkg, "MapProperty");
    const uint32_t n_name_property = a5_tag_name(&pkg, "NameProperty");
    const uint32_t n_guid = a5_tag_name(&pkg, "Guid");
    const uint32_t n_binding = a5_tag_name(&pkg, "DelegateEditorBinding");
    const uint32_t n_widget_name = a5_tag_name(&pkg, "WidgetName");

    a5_buf payload = {0};
    a5_put_u8(&payload, 0U);
    a5_buf value = {0};
    a5_put_i32(&value, pkg.class_user_enum_ref);
    a5_put_tag_simple(&payload, n_tree, n_object_property, 0U, value.data, value.size);
    value.size = 0U;
    a5_put_i32(&value, pkg.class_extension_ref);
    a5_put_tag_simple(&payload, n_generated, n_object_property, 0U, value.data, value.size);
    value.size = 0U;
    a5_put_fstring(&value, "Palette");
    a5_put_tag_simple(&payload, n_palette, n_str_property, 0U, value.data, value.size);
    a5_put_tag_simple(&payload, n_can_call, n_bool_property, 0x10U, NULL, 0U);

    value.size = 0U;
    a5_put_i32(&value, 1);
    a5_put_i32(&value, pkg.class_ed_graph_ref);
    {
        const a5_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        a5_put_tag(&payload, n_animations, nodes, 2U, 0U, NULL, value.data, value.size);
    }

    value.size = 0U;
    a5_put_i32(&value, 2);
    a5_put_terminator(&value);
    a5_put_terminator(&value);
    {
        const a5_type_node nodes[] = {{n_array_property, 1},
                                      {n_struct_property, 1},
                                      {n_binding, 1},
                                      {pkg.n_core, 0}};
        a5_put_tag(&payload, n_bindings, nodes, 4U, 0U, NULL, value.data, value.size);
    }

    value.size = 0U;
    a5_put_i32(&value, 0);
    a5_put_i32(&value, 1);
    a5_put_name(&value, n_widget_name);
    a5_put_guid(&value, 0x71U, 0x72U, 0x73U, 0x74U);
    {
        const a5_type_node nodes[] = {{n_map_property, 2},
                                      {n_name_property, 0},
                                      {n_struct_property, 1},
                                      {n_guid, 1},
                                      {pkg.n_core, 0}};
        a5_put_tag(&payload, n_widget_map, nodes, 5U, 0U, NULL, value.data, value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_widget_blueprint_ref, a5_tag_name(&pkg, "WidgetBP"),
                        payload.data, payload.size, script_end, 0U) == 0);

    lu_blueprint_format format = make_format();
    lu_blueprint_object* object = NULL;
    lu_error error = {0};
    CHECK(lu_blueprint_decode_object(pkg.package, 0U, &format, &object, &error) == LU_OK);
    lu_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_WIDGET_BLUEPRINT);
    CHECK(info.has_widget_tree == 1U && info.widget_tree_ref == pkg.class_user_enum_ref);
    CHECK(info.has_widget_generated_class == 1U &&
          info.widget_generated_class_ref == pkg.class_extension_ref);
    lu_string text = {0};
    CHECK(lu_blueprint_object_get_string(object, LU_BLUEPRINT_FIELD_PALETTE_CATEGORY, &text,
                                         &error) == LU_OK);
    CHECK(string_is(&text, "Palette"));
    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(lu_blueprint_object_get_bool(
              object, LU_BLUEPRINT_FIELD_B_CAN_CALL_INITIALIZED_WITHOUT_PLAYER_CONTEXT,
              &bool_value, &present, &error) == LU_OK);
    CHECK(present == 1U && bool_value == 1U);
    uint32_t count = 0U;
    CHECK(lu_blueprint_object_field_array_count(object, LU_BLUEPRINT_FIELD_ANIMATIONS, &count,
                                                &error) == LU_OK &&
          count == 1U);
    CHECK(lu_blueprint_object_field_array_count(object, LU_BLUEPRINT_FIELD_BINDINGS, &count,
                                                &error) == LU_OK &&
          count == 2U);
    CHECK(lu_blueprint_object_guid_map_count(object, LU_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES) ==
          1U);
    uint8_t guid[16] = {0};
    uint8_t found = 0U;
    CHECK(lu_blueprint_object_find_guid_by_name(object,
                                               LU_BLUEPRINT_GUID_MAP_WIDGET_VARIABLE_NAMES,
                                               "WidgetName", guid, &found, &error) == LU_OK);
    CHECK(found == 1U && guid_is(guid, 0x71U, 0x72U, 0x73U, 0x74U));
    lu_blueprint_object_release(object);
    a5_release_package(&pkg);
}

static void test_interface_function_library_and_extension(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_parent = a5_tag_name(&pkg, "ParentClass");
    const uint32_t n_object_property = a5_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_int_property = a5_tag_name(&pkg, "IntProperty");
    const uint32_t n_unknown = a5_tag_name(&pkg, "ExtensionData");

    a5_buf payload = {0};
    a5_put_u8(&payload, 0U);
    a5_buf value = {0};
    a5_put_i32(&value, pkg.obj_interface_ref);
    a5_put_tag_simple(&payload, n_parent, n_object_property, 0U, value.data, value.size);
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_blueprint_ref, a5_tag_name(&pkg, "IntfBP"), payload.data,
                        payload.size, script_end, 0U) == 0);

    payload.size = 0U;
    a5_put_u8(&payload, 0U);
    value.size = 0U;
    a5_put_i32(&value, pkg.obj_function_library_ref);
    a5_put_tag_simple(&payload, n_parent, n_object_property, 0U, value.data, value.size);
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_blueprint_ref, a5_tag_name(&pkg, "FuncLibBP"),
                        payload.data, payload.size, script_end, 0U) == 1);

    payload.size = 0U;
    a5_put_u8(&payload, 0U);
    value.size = 0U;
    a5_put_i32(&value, 1234);
    a5_put_tag_simple(&payload, n_unknown, n_int_property, 0U, value.data, value.size);
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_extension_ref, a5_tag_name(&pkg, "Extension"),
                        payload.data, payload.size, script_end, 0U) == 2);

    lu_blueprint_format format = make_format();
    lu_error error = {0};
    lu_blueprint_object* object = NULL;
    CHECK(lu_blueprint_decode_object(pkg.package, 0U, &format, &object, &error) == LU_OK);
    lu_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_INTERFACE_BLUEPRINT);
    lu_blueprint_object_release(object);

    object = NULL;
    CHECK(lu_blueprint_decode_object(pkg.package, 1U, &format, &object, &error) == LU_OK);
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_FUNCTION_LIBRARY);
    lu_blueprint_object_release(object);

    object = NULL;
    CHECK(lu_blueprint_decode_object(pkg.package, 2U, &format, &object, &error) == LU_OK);
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_EXTENSION);
    CHECK(info.tag_count == 1U && info.unknown_field_count == 1U);
    lu_blueprint_object_release(object);
    a5_release_package(&pkg);
}

static void test_user_defined_enum(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_display_map = a5_tag_name(&pkg, "DisplayNameMap");
    const uint32_t n_map_property = a5_tag_name(&pkg, "MapProperty");
    const uint32_t n_name_property = a5_tag_name(&pkg, "NameProperty");
    const uint32_t n_text_property = a5_tag_name(&pkg, "TextProperty");
    const uint32_t n_evalue = a5_tag_name(&pkg, "EValue");

    a5_buf payload = {0};
    a5_put_u8(&payload, 0U);
    a5_buf value = {0};
    a5_put_i32(&value, 0);
    a5_put_i32(&value, 1);
    a5_put_name(&value, n_evalue);
    a5_put_ftext_base(&value, "EnumNS", "EnumKey", "EnumDisplayA");
    {
        const a5_type_node nodes[] = {
            {n_map_property, 2}, {n_name_property, 0}, {n_text_property, 0}};
        a5_put_tag(&payload, n_display_map, nodes, 3U, 0U, NULL, value.data, value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_user_enum_ref, a5_tag_name(&pkg, "EnumAsset"),
                        payload.data, payload.size, script_end, 0U) == 0);

    lu_blueprint_format format = make_format();
    lu_blueprint_object* object = NULL;
    lu_error error = {0};
    CHECK(lu_blueprint_decode_object(pkg.package, 0U, &format, &object, &error) == LU_OK);
    lu_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_USER_DEFINED_ENUM);
    CHECK(lu_blueprint_object_display_name_count(object) == 1U);
    lu_blueprint_display_name_entry entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(lu_blueprint_object_get_display_name(object, 0U, &entry, &error) == LU_OK);
    CHECK(entry.has_value == 1U && entry.has_display_text == 1U);
    CHECK(string_is(&entry.name_text, "EValue"));
    CHECK(string_is(&entry.display_text, "EnumDisplayA"));
    lu_blueprint_display_name_entry_release(&entry);
    lu_blueprint_object_release(object);
    a5_release_package(&pkg);
}

static void test_user_defined_struct(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_status = a5_tag_name(&pkg, "Status");
    const uint32_t n_guid = a5_tag_name(&pkg, "Guid");
    const uint32_t n_property_ids = a5_tag_name(&pkg, "PropertyIDs");
    const uint32_t n_editor_data = a5_tag_name(&pkg, "EditorData");
    const uint32_t n_byte_property = a5_tag_name(&pkg, "ByteProperty");
    const uint32_t n_struct_property = a5_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid_type = a5_tag_name(&pkg, "Guid");
    const uint32_t n_array_property = a5_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_name_property = a5_tag_name(&pkg, "NameProperty");
    const uint32_t n_object_property = a5_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_property_id = a5_tag_name(&pkg, "UserPropertyId");
    const uint32_t n_name_field = a5_tag_name(&pkg, "Name");
    const uint32_t n_prop_a = a5_tag_name(&pkg, "PropA");
    const uint32_t n_prop_b = a5_tag_name(&pkg, "PropB");

    a5_buf payload = {0};
    a5_put_u8(&payload, 0U);
    a5_buf value = {0};
    a5_put_u8(&value, 3U);
    a5_put_tag_simple(&payload, n_status, n_byte_property, 0U, value.data, value.size);

    value.size = 0U;
    a5_put_guid(&value, 0x31U, 0x32U, 0x33U, 0x34U);
    {
        const a5_type_node nodes[] = {{n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        a5_put_tag(&payload, n_guid, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }

    value.size = 0U;
    a5_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    a5_put_tag_simple(&payload, n_editor_data, n_object_property, 0U, value.data, value.size);

    a5_buf element_a = {0};
    value.size = 0U;
    a5_put_guid(&value, 0x41U, 0x42U, 0x43U, 0x44U);
    {
        const a5_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        a5_put_tag(&element_a, n_guid, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }
    value.size = 0U;
    a5_put_name(&value, n_prop_a);
    a5_put_tag_simple(&element_a, n_name_field, n_name_property, 0U, value.data, value.size);
    a5_put_terminator(&element_a);

    a5_buf element_b = {0};
    value.size = 0U;
    a5_put_guid(&value, 0x51U, 0x52U, 0x53U, 0x54U);
    {
        const a5_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        a5_put_tag(&element_b, n_guid, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }
    value.size = 0U;
    a5_put_name(&value, n_prop_b);
    a5_put_tag_simple(&element_b, n_name_field, n_name_property, 0U, value.data, value.size);
    a5_put_terminator(&element_b);

    value.size = 0U;
    a5_put_i32(&value, 2);
    a5_put_bytes(&value, element_a.data, element_a.size);
    a5_put_bytes(&value, element_b.data, element_b.size);
    {
        const a5_type_node nodes[] = {{n_array_property, 1},
                                      {n_struct_property, 1},
                                      {n_property_id, 1},
                                      {pkg.n_core, 0}};
        a5_put_tag(&payload, n_property_ids, nodes, 4U, 0U, NULL, value.data, value.size);
    }
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(a5_add_export(&pkg, pkg.class_user_struct_ref, a5_tag_name(&pkg, "StructAsset"),
                        payload.data, payload.size, script_end, 0U) == 0);

    lu_blueprint_format format = make_format();
    lu_blueprint_object* object = NULL;
    lu_error error = {0};
    CHECK(lu_blueprint_decode_object(pkg.package, 0U, &format, &object, &error) == LU_OK);
    lu_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_blueprint_object_get_info(object, &info, &error) == LU_OK);
    CHECK(info.kind == LU_BLUEPRINT_OBJECT_USER_DEFINED_STRUCT);
    CHECK(info.has_editor_data == 1U &&
          info.editor_data_ref == pkg.obj_ed_graph_schema_ref);
    uint8_t byte_value = 0U;
    uint8_t present = 0U;
    CHECK(lu_blueprint_object_get_u8(object, LU_BLUEPRINT_FIELD_USER_STRUCT_STATUS, &byte_value,
                                     &present, &error) == LU_OK);
    CHECK(present == 1U && byte_value == 3U);
    uint8_t guid_bytes[16] = {0};
    CHECK(lu_blueprint_object_get_guid(object, LU_BLUEPRINT_FIELD_USER_STRUCT_GUID, guid_bytes,
                                       &present, &error) == LU_OK);
    CHECK(present == 1U && guid_is(guid_bytes, 0x31U, 0x32U, 0x33U, 0x34U));
    CHECK(lu_blueprint_object_property_id_count(object) == 2U);
    lu_blueprint_property_id_entry entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(lu_blueprint_object_get_property_id(object, 0U, &entry, &error) == LU_OK);
    CHECK(entry.has_guid == 1U && entry.has_name == 1U &&
          guid_is(entry.guid, 0x41U, 0x42U, 0x43U, 0x44U));
    CHECK(string_is(&entry.name_text, "PropA"));
    lu_blueprint_property_id_entry_release(&entry);
    memset(&entry, 0, sizeof(entry));
    CHECK(lu_blueprint_object_get_property_id(object, 1U, &entry, &error) == LU_OK);
    CHECK(entry.has_guid == 1U && entry.has_name == 1U &&
          guid_is(entry.guid, 0x51U, 0x52U, 0x53U, 0x54U));
    CHECK(string_is(&entry.name_text, "PropB"));
    lu_blueprint_property_id_entry_release(&entry);
    lu_blueprint_object_release(object);
    a5_release_package(&pkg);
}

static void build_pin_body(a5_buf* wire, uint32_t n_pin_name, uint32_t n_category,
                           uint32_t n_sub_category, uint32_t n_member, uint8_t ftext_kind) {
    a5_put_i32(wire, 0);
    a5_put_guid(wire, 0x11U, 0x22U, 0x33U, 0x44U);
    a5_put_name(wire, n_pin_name);
    if (ftext_kind == 0U) {
        a5_put_ftext_base(wire, "PinNS", "PinKey", "FriendlyText");
    } else {
        a5_put_ftext_none(wire, "InvariantFriendly");
    }
    a5_put_i32(wire, 7);
    a5_put_fstring(wire, "Tip");
    a5_put_u8(wire, 1U);
    a5_put_name(wire, n_category);
    a5_put_name(wire, n_sub_category);
    a5_put_i32(wire, 0);
    a5_put_u8(wire, 0U);
    a5_put_bool32(wire, 0);
    a5_put_bool32(wire, 0);
    a5_put_i32(wire, 0);
    a5_put_name(wire, n_member);
    a5_put_guid(wire, 1U, 2U, 3U, 4U);
    a5_put_bool32(wire, 0);
    a5_put_bool32(wire, 0);
    a5_put_bool32(wire, 0);
    a5_put_fstring(wire, "Default");
    a5_put_fstring(wire, "Auto");
    a5_put_i32(wire, 0);
    if (ftext_kind == 0U) {
        a5_put_ftext_base(wire, "DefNS", "DefKey", "DefaultText");
    } else {
        a5_put_ftext_none(wire, "InvariantDefault");
    }
    a5_put_i32(wire, 0);
    a5_put_i32(wire, 0);
    a5_put_bool32(wire, 1);
    a5_put_bool32(wire, 1);
    a5_put_guid(wire, 0x91U, 0x92U, 0x93U, 0x94U);
    a5_put_u32(wire, 0xA5U);
}

static void test_pin_ftext_materialization(void) {
    a5_pkg pkg;
    CHECK(a5_setup_package(&pkg));
    const uint32_t n_pin_name = a5_tag_name(&pkg, "PinNameValue");
    const uint32_t n_category = a5_tag_name(&pkg, "PinCategory");
    const uint32_t n_sub_category = a5_tag_name(&pkg, "PinSubCategory");
    const uint32_t n_member = a5_tag_name(&pkg, "MemberName");
    for (uint8_t kind = 0U; kind < 2U; ++kind) {
        a5_buf wire = {0};
        build_pin_body(&wire, n_pin_name, n_category, n_sub_category, n_member, kind);
        lu_blueprint_format format = make_format();
        lu_blueprint_pin pin;
        memset(&pin, 0, sizeof(pin));
        size_t consumed = 0U;
        lu_error error = {0};
        CHECK(lu_blueprint_decode_pin(pkg.package, wire.data, wire.size, &format, &pin,
                                      &consumed, &error) == LU_OK);
        CHECK(consumed == wire.size && pin.has_friendly_name == 1U);
        lu_string text = {0};
        CHECK(lu_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                &pin.friendly_name, &text, &error) == LU_OK);
        CHECK(string_is(&text, kind == 0U ? "FriendlyText" : "InvariantFriendly"));
        text.data = NULL;
        text.length = 0;
        CHECK(lu_blueprint_pin_text_materialize(pkg.package, wire.data, wire.size, &format,
                                                &pin.default_text_value, &text, &error) == LU_OK);
        CHECK(string_is(&text, kind == 0U ? "DefaultText" : "InvariantDefault"));
        lu_blueprint_pin_release(&pin);
    }
    a5_release_package(&pkg);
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

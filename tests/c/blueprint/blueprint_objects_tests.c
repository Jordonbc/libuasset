// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_variants.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/property/values.h>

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

static int string_is(const uasset_string* value, const char* expected) {
    const int equal = value->data != NULL && value->length == strlen(expected) &&
                      memcmp(value->data, expected, value->length) == 0;
    uasset_string_release((uasset_string*)value);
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

static uasset_blueprint_format make_format(uint8_t swapped, int32_t ue4, int32_t blueprints) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof(format);
    format.swapped = swapped;
    format.file_version_ue4 = ue4;
    format.blueprints_object_version = blueprints;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void put_name_value(blueprint_fixture_buf* out, uint32_t name_index) {
    blueprint_fixture_put_name(out, name_index);
}

static void build_pin_type_value(blueprint_fixture_buf* value, uint32_t cat, uint32_t sub,
                                 uint32_t member) {
    blueprint_fixture_put_name(value, cat);
    blueprint_fixture_put_name(value, sub);
    blueprint_fixture_put_i32(value, 0);
    blueprint_fixture_put_u8(value, 0U);
    blueprint_fixture_put_bool32(value, 0);
    blueprint_fixture_put_bool32(value, 0);
    blueprint_fixture_put_i32(value, 0);
    blueprint_fixture_put_name(value, member);
    blueprint_fixture_put_guid(value, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U);
    blueprint_fixture_put_bool32(value, 1);
    blueprint_fixture_put_bool32(value, 1);
    blueprint_fixture_put_bool32(value, 0);
}

static void build_variable_stream(
    blueprint_fixture_buf* var, uint32_t n_var_name, uint32_t n_var_guid, uint32_t n_var_type,
    uint32_t n_friendly, uint32_t n_category, uint32_t n_property_flags, uint32_t n_rep_notify,
    uint32_t n_replication_condition, uint32_t n_metadata_array, uint32_t n_default_value,
    uint32_t n_unknown_field, uint32_t n_name_property, uint32_t n_struct_property,
    uint32_t n_text_property, uint32_t n_str_property, uint32_t n_uint64_property,
    uint32_t n_int_property, uint32_t n_byte_property, uint32_t n_array_property, uint32_t n_guid,
    uint32_t n_pin_type, uint32_t n_metadata_struct, uint32_t n_core, uint32_t n_meta_data_key,
    uint32_t n_meta_data_value, uint32_t n_var_value_name, uint32_t n_member_name) {
    blueprint_fixture_buf value = {0};
    put_name_value(&value, n_var_value_name);
    blueprint_fixture_put_tag_simple(var, n_var_name, n_name_property, 0U, value.data, value.size);

    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0xA1A2A3A4U, 0xB1B2B3B4U, 0xC1C2C3C4U, 0xD1D2D3D4U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {n_core, 0}};
        blueprint_fixture_put_tag(var, n_var_guid, nodes, 3U, 0x08U, NULL, value.data, value.size);
    }

    value.size = 0U;
    build_pin_type_value(&value, n_var_value_name, n_meta_data_key, n_member_name);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_pin_type, 1}, {n_core, 0}};
        blueprint_fixture_put_tag(var, n_var_type, nodes, 3U, 0U, NULL, value.data, value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "Friendly");
    blueprint_fixture_put_tag_simple(var, n_friendly, n_str_property, 0U, value.data, value.size);

    value.size = 0U;
    blueprint_fixture_put_ftext_base(&value, "NS", "Key", "CategoryText");
    blueprint_fixture_put_tag_simple(var, n_category, n_text_property, 0U, value.data, value.size);

    value.size = 0U;
    blueprint_fixture_put_u64(&value, 0x1122334455667788ULL);
    blueprint_fixture_put_tag_simple(var, n_property_flags, n_uint64_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_name(&value, n_meta_data_key);
    blueprint_fixture_put_tag_simple(var, n_rep_notify, n_name_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_u8(&value, 1U);
    blueprint_fixture_put_tag_simple(var, n_replication_condition, n_byte_property, 0U, value.data,
                                     value.size);

    {
        blueprint_fixture_buf entry_a = {0};
        blueprint_fixture_buf name_value = {0};
        blueprint_fixture_buf str_value = {0};
        put_name_value(&name_value, n_meta_data_key);
        blueprint_fixture_put_tag_simple(&entry_a, n_meta_data_key, n_name_property, 0U,
                                         name_value.data, name_value.size);
        blueprint_fixture_put_fstring(&str_value, "ValueA");
        blueprint_fixture_put_tag_simple(&entry_a, n_meta_data_value, n_str_property, 0U,
                                         str_value.data, str_value.size);
        blueprint_fixture_put_terminator(&entry_a);

        blueprint_fixture_buf entry_b = {0};
        name_value.size = 0U;
        str_value.size = 0U;
        put_name_value(&name_value, n_meta_data_value);
        blueprint_fixture_put_tag_simple(&entry_b, n_meta_data_key, n_name_property, 0U,
                                         name_value.data, name_value.size);
        blueprint_fixture_put_fstring(&str_value, "ValueB");
        blueprint_fixture_put_tag_simple(&entry_b, n_meta_data_value, n_str_property, 0U,
                                         str_value.data, str_value.size);
        blueprint_fixture_put_terminator(&entry_b);

        value.size = 0U;
        blueprint_fixture_put_i32(&value, 2);
        blueprint_fixture_put_bytes(&value, entry_a.data, entry_a.size);
        blueprint_fixture_put_bytes(&value, entry_b.data, entry_b.size);
        {
            const blueprint_fixture_type_node nodes[] = {
                {n_array_property, 1}, {n_struct_property, 1}, {n_metadata_struct, 1}, {n_core, 0}};
            blueprint_fixture_put_tag(var, n_metadata_array, nodes, 4U, 0U, NULL, value.data,
                                      value.size);
        }
    }

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "42");
    blueprint_fixture_put_tag_simple(var, n_default_value, n_str_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 7);
    blueprint_fixture_put_tag_simple(var, n_unknown_field, n_int_property, 0U, value.data,
                                     value.size);

    blueprint_fixture_put_terminator(var);
}

static void test_blueprint_object_and_variables(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));

    const uint32_t n_blueprint_guid = blueprint_fixture_tag_name(&pkg, "BlueprintGuid");
    const uint32_t n_parent_class = blueprint_fixture_tag_name(&pkg, "ParentClass");
    const uint32_t n_blueprint_type = blueprint_fixture_tag_name(&pkg, "BlueprintType");
    const uint32_t n_recompile = blueprint_fixture_tag_name(&pkg, "bRecompileOnLoad");
    const uint32_t n_system_version = blueprint_fixture_tag_name(&pkg, "BlueprintSystemVersion");
    const uint32_t n_scs = blueprint_fixture_tag_name(&pkg, "SimpleConstructionScript");
    const uint32_t n_uber_pages = blueprint_fixture_tag_name(&pkg, "UbergraphPages");
    const uint32_t n_extensions = blueprint_fixture_tag_name(&pkg, "Extensions");
    const uint32_t n_status = blueprint_fixture_tag_name(&pkg, "Status");
    const uint32_t n_display_name = blueprint_fixture_tag_name(&pkg, "BlueprintDisplayName");
    const uint32_t n_unknown = blueprint_fixture_tag_name(&pkg, "UnknownCustomProperty");
    const uint32_t n_new_variables = blueprint_fixture_tag_name(&pkg, "NewVariables");
    const uint32_t n_generated_variables = blueprint_fixture_tag_name(&pkg, "GeneratedVariables");

    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_class_property = blueprint_fixture_tag_name(&pkg, "ClassProperty");
    const uint32_t n_byte_property = blueprint_fixture_tag_name(&pkg, "ByteProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_text_property = blueprint_fixture_tag_name(&pkg, "TextProperty");
    const uint32_t n_uint64_property = blueprint_fixture_tag_name(&pkg, "UInt64Property");
    const uint32_t n_var_struct = blueprint_fixture_tag_name(&pkg, "BPVariableDescription");
    const uint32_t n_pin_type = blueprint_fixture_tag_name(&pkg, "EdGraphPinType");
    const uint32_t n_metadata_struct = blueprint_fixture_tag_name(&pkg, "BPVariableMetaDataEntry");

    const uint32_t n_var_name = blueprint_fixture_tag_name(&pkg, "VarName");
    const uint32_t n_var_guid = blueprint_fixture_tag_name(&pkg, "VarGuid");
    const uint32_t n_var_type = blueprint_fixture_tag_name(&pkg, "VarType");
    const uint32_t n_friendly = blueprint_fixture_tag_name(&pkg, "FriendlyName");
    const uint32_t n_category = blueprint_fixture_tag_name(&pkg, "Category");
    const uint32_t n_property_flags = blueprint_fixture_tag_name(&pkg, "PropertyFlags");
    const uint32_t n_rep_notify = blueprint_fixture_tag_name(&pkg, "RepNotifyFunc");
    const uint32_t n_replication = blueprint_fixture_tag_name(&pkg, "ReplicationCondition");
    const uint32_t n_metadata_array = blueprint_fixture_tag_name(&pkg, "MetaDataArray");
    const uint32_t n_default_value = blueprint_fixture_tag_name(&pkg, "DefaultValue");
    const uint32_t n_meta_key = blueprint_fixture_tag_name(&pkg, "DataKey");
    const uint32_t n_meta_value = blueprint_fixture_tag_name(&pkg, "DataValue");
    const uint32_t n_member = blueprint_fixture_tag_name(&pkg, "MemberName");
    const uint32_t n_var_value = blueprint_fixture_tag_name(&pkg, "MyVar");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U); /* root class control */

    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_guid(&value, 0x01020304U, 0x05060708U, 0x090A0B0CU, 0x0D0E0F10U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_blueprint_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, pkg.class_core_class_ref);
    blueprint_fixture_put_tag_simple(&payload, n_parent_class, n_object_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_u8(&value, 2U);
    blueprint_fixture_put_tag_simple(&payload, n_blueprint_type, n_byte_property, 0U, value.data,
                                     value.size);

    blueprint_fixture_put_tag_simple(&payload, n_recompile, n_bool_property, 0x10U, NULL, 0U);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 9);
    blueprint_fixture_put_tag_simple(&payload, n_system_version, n_int_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_tag_simple(&payload, n_scs, n_object_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_i32(&value, pkg.class_ed_graph_ref);
    blueprint_fixture_put_i32(&value, 0);
    {
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_uber_pages, nodes, 2U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, pkg.class_extension_ref);
    {
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_extensions, nodes, 2U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "OK");
    blueprint_fixture_put_tag_simple(&payload, n_status, n_str_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "My Display");
    blueprint_fixture_put_tag_simple(&payload, n_display_name, n_str_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 123);
    blueprint_fixture_put_tag_simple(&payload, n_unknown, n_int_property, 0U, value.data,
                                     value.size);

    blueprint_fixture_buf variable = {0};
    build_variable_stream(&variable, n_var_name, n_var_guid, n_var_type, n_friendly, n_category,
                          n_property_flags, n_rep_notify, n_replication, n_metadata_array,
                          n_default_value, n_unknown, n_name_property, n_struct_property,
                          n_text_property, n_str_property, n_uint64_property, n_int_property,
                          n_byte_property, n_array_property, n_guid, n_pin_type, n_metadata_struct,
                          pkg.n_core, n_meta_key, n_meta_value, n_var_value, n_member);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_bytes(&value, variable.data, variable.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_array_property, 1}, {n_struct_property, 1}, {n_var_struct, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_new_variables, nodes, 4U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_array_property, 1}, {n_struct_property, 1}, {n_var_struct, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_generated_variables, nodes, 4U, 0U, NULL, value.data,
                                  value.size);
    }

    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0); /* lazy GUID marker */

    const uint32_t export_name = blueprint_fixture_tag_name(&pkg, "BP_Test");
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref, export_name, payload.data,
                                       payload.size, script_end, 0U) == 0);

    uasset_blueprint_format format = make_format(0U, 522, 10);
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    const uasset_status decode_status =
        uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error);
    if (decode_status != UASSET_OK) {
        fprintf(stderr, "decode_object failed status=%d section=%s message=%s\n",
                (int)decode_status, error.section, error.message);
    }
    CHECK(decode_status == UASSET_OK);
    CHECK(object != NULL);

    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info));
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT);
    CHECK(info.tag_count == 13U);
    CHECK(info.variable_count == 1U && info.generated_variable_count == 0U);
    CHECK(info.has_blueprint_guid == 1U &&
          guid_is(info.blueprint_guid, 0x01020304U, 0x05060708U, 0x090A0B0CU, 0x0D0E0F10U));
    CHECK(info.has_parent_class == 1U && info.parent_class_ref == pkg.class_core_class_ref);
    CHECK(info.has_blueprint_type == 1U && info.blueprint_type == 2U);
    CHECK(info.has_blueprint_system_version == 1U && info.blueprint_system_version == 9);
    CHECK(info.has_simple_construction_script == 1U && info.simple_construction_script_ref == 0);
    CHECK(info.has_lazy_guid_marker == 1U && info.has_lazy_guid == 0U);
    CHECK(info.is_class_default_object == 0U && info.trailing_size == 0U);
    CHECK(info.unknown_field_count == 1U);

    uasset_string text = {0};
    CHECK(uasset_blueprint_object_get_string(object, UASSET_BLUEPRINT_FIELD_BLUEPRINT_STATUS, &text,
                                             &error) == UASSET_OK &&
          string_is(&text, "OK"));
    CHECK(uasset_blueprint_object_get_string(object, UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME,
                                             &text, &error) == UASSET_OK &&
          string_is(&text, "My Display"));

    uint8_t bool_value = 0U;
    uint8_t present = 0U;
    CHECK(uasset_blueprint_object_get_bool(object, UASSET_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD,
                                           &bool_value, &present, &error) == UASSET_OK);
    CHECK(present == 1U && bool_value == 1U);
    int64_t i64 = 0;
    CHECK(uasset_blueprint_object_get_i64(object, UASSET_BLUEPRINT_FIELD_BLUEPRINT_SYSTEM_VERSION,
                                          &i64, &present, &error) == UASSET_OK);
    CHECK(present == 1U && i64 == 9);

    uint32_t count = 0U;
    CHECK(uasset_blueprint_object_ref_array_count(object, UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES,
                                                  &count, &error) == UASSET_OK &&
          count == 2U);
    int32_t ref = 0;
    CHECK(uasset_blueprint_object_ref_array_get(object, UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES, 0U,
                                                &ref, &error) == UASSET_OK &&
          ref == pkg.class_ed_graph_ref);
    CHECK(uasset_blueprint_object_ref_array_get(object, UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES, 1U,
                                                &ref, &error) == UASSET_OK &&
          ref == 0);
    CHECK(uasset_blueprint_object_ref_array_count(object, UASSET_BLUEPRINT_FIELD_EXTENSIONS, &count,
                                                  &error) == UASSET_OK &&
          count == 1U);

    /* Tag identity is exposed in stored wire order and unknown tags preserved. */
    int saw_unknown = 0;
    int saw_pages = 0;
    for (uint32_t index = 0U; index < uasset_blueprint_object_tag_count(object); ++index) {
        uasset_blueprint_tag_info tag;
        memset(&tag, 0, sizeof(tag));
        CHECK(uasset_blueprint_object_get_tag(object, index, &tag, &error) == UASSET_OK);
        CHECK(tag.struct_size == (uint32_t)sizeof(tag));
        if (tag.matched_field == UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES) {
            saw_pages = 1;
            CHECK(tag.root_type_name.data != NULL &&
                  strcmp(tag.root_type_name.data, "ArrayProperty") == 0);
            CHECK(tag.type_tree_text.data != NULL &&
                  strstr(tag.type_tree_text.data, "ObjectProperty") != NULL);
        }
        if (tag.matched_field == UASSET_BLUEPRINT_FIELD_UNKNOWN) {
            saw_unknown = 1;
            const uint8_t* raw = NULL;
            size_t raw_size = 0U;
            CHECK(uasset_blueprint_object_get_tag_raw(object, index, &raw, &raw_size, &error) ==
                      UASSET_OK &&
                  raw != NULL && raw_size > 8U);
        }
        uasset_blueprint_tag_info_release(&tag);
    }
    CHECK(saw_unknown == 1 && saw_pages == 1);

    uasset_blueprint_variable* variable_out = NULL;
    CHECK(uasset_blueprint_object_get_variable(object, UASSET_BLUEPRINT_FIELD_NEW_VARIABLES, 0U,
                                               &variable_out, &error) == UASSET_OK);
    uasset_blueprint_variable_info var_info;
    memset(&var_info, 0, sizeof(var_info));
    CHECK(uasset_blueprint_variable_get_info(variable_out, &var_info, &error) == UASSET_OK);
    CHECK(var_info.struct_size == (uint32_t)sizeof(var_info));
    CHECK(var_info.metadata_count == 2U && var_info.unknown_property_count == 1U);
    CHECK(var_info.has_var_name == 1U && var_info.var_name_ref.index == (int32_t)n_var_value);
    CHECK(var_info.has_var_guid == 1U &&
          guid_is(var_info.var_guid, 0xA1A2A3A4U, 0xB1B2B3B4U, 0xC1C2C3C4U, 0xD1D2D3D4U));
    CHECK(var_info.has_var_type == 1U);
    CHECK(var_info.has_property_flags == 1U && var_info.property_flags == 0x1122334455667788ULL);
    CHECK(var_info.has_rep_notify == 1U && var_info.rep_notify_ref.index == (int32_t)n_meta_key);
    CHECK(var_info.has_replication_condition == 1U && var_info.replication_condition == 1U);
    CHECK(var_info.has_default_value == 1U && var_info.has_friendly_name == 1U &&
          var_info.has_category == 1U && var_info.has_category_text == 1U);

    CHECK(uasset_blueprint_variable_get_string(variable_out,
                                               UASSET_BLUEPRINT_VAR_STRING_FRIENDLY_NAME, &text,
                                               &error) == UASSET_OK &&
          string_is(&text, "Friendly"));
    CHECK(uasset_blueprint_variable_get_string(variable_out, UASSET_BLUEPRINT_VAR_STRING_CATEGORY,
                                               &text, &error) == UASSET_OK &&
          string_is(&text, "CategoryText"));
    CHECK(uasset_blueprint_variable_get_string(variable_out,
                                               UASSET_BLUEPRINT_VAR_STRING_REP_NOTIFY_FUNC, &text,
                                               &error) == UASSET_OK &&
          string_is(&text, "DataKey"));
    CHECK(uasset_blueprint_variable_get_string(variable_out,
                                               UASSET_BLUEPRINT_VAR_STRING_DEFAULT_VALUE, &text,
                                               &error) == UASSET_OK &&
          string_is(&text, "42"));

    uasset_blueprint_pin_type pin_type;
    memset(&pin_type, 0, sizeof(pin_type));
    CHECK(uasset_blueprint_variable_get_pin_type(variable_out, &pin_type, &error) == UASSET_OK);
    CHECK(pin_type.struct_size == (uint32_t)sizeof(pin_type));
    CHECK(pin_type.container_type == 0U && pin_type.pin_is_reference == 0U &&
          pin_type.pin_is_const == 1U && pin_type.pin_is_uobject_wrapper == 1U);
    CHECK(string_is(&pin_type.pin_category, "MyVar") &&
          string_is(&pin_type.pin_category_normalized, "MyVar") &&
          string_is(&pin_type.pin_sub_category, "DataKey"));
    CHECK(pin_type.has_member_reference == 1U && pin_type.member_name.index == (int32_t)n_member);
    CHECK(guid_is(pin_type.member_guid, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U));
    uasset_blueprint_pin_type_release(&pin_type);

    uasset_string key = {0};
    uasset_string val = {0};
    CHECK(uasset_blueprint_variable_get_metadata(variable_out, 0U, &key, &val, &error) ==
          UASSET_OK);
    CHECK(string_is(&key, "DataKey") && string_is(&val, "ValueA"));
    CHECK(uasset_blueprint_variable_get_metadata(variable_out, 1U, &key, &val, &error) ==
          UASSET_OK);
    CHECK(string_is(&key, "DataValue") && string_is(&val, "ValueB"));
    const uint8_t* raw_variable = NULL;
    size_t raw_variable_size = 0U;
    CHECK(uasset_blueprint_variable_get_raw(variable_out, &raw_variable, &raw_variable_size,
                                            &error) == UASSET_OK &&
          raw_variable != NULL && raw_variable_size > 16U);
    uasset_blueprint_variable_release(variable_out);

    /* Direct single-variable decode and truncated input failure. */
    size_t consumed = 0U;
    uasset_blueprint_variable* direct = NULL;
    CHECK(uasset_blueprint_decode_variable(pkg.package, variable.data, variable.size, &format,
                                           &direct, &consumed, &error) == UASSET_OK);
    CHECK(direct != NULL && consumed == variable.size);
    if (direct != NULL) {
        CHECK(uasset_blueprint_variable_get_info(direct, &var_info, &error) == UASSET_OK);
        CHECK(var_info.has_var_type == 1U && var_info.metadata_count == 2U);
    }
    uasset_blueprint_variable_release(direct);

    uasset_blueprint_variable* sentinel = (uasset_blueprint_variable*)(uintptr_t)0x1234U;
    uasset_blueprint_variable* unchanged = sentinel;
    size_t bad_consumed = 777U;
    const uasset_status trunc_status = uasset_blueprint_decode_variable(
        pkg.package, variable.data, 4U, &format, &unchanged, &bad_consumed, &error);
    if (trunc_status != UASSET_ERROR_MALFORMED_PROPERTY) {
        fprintf(stderr, "truncated variable status=%d message=%s\n", (int)trunc_status,
                error.message);
    }
    CHECK(trunc_status == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && bad_consumed == 777U);

    /* Pre-324 pin type inside VarType is unsupported. */
    uasset_blueprint_format old_format = make_format(0U, 323, 10);
    bad_consumed = 777U;
    unchanged = sentinel;
    CHECK(uasset_blueprint_decode_variable(pkg.package, variable.data, variable.size, &old_format,
                                           &unchanged, &bad_consumed,
                                           &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && bad_consumed == 777U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

static void test_blueprint_core_identity(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_guid_prop = blueprint_fixture_tag_name(&pkg, "BlueprintGuid");
    const uint32_t n_struct = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid_type = blueprint_fixture_tag_name(&pkg, "Guid");
    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_guid(&value, 0xCAFEU, 0xBABEU, 0x1234U, 0x5678U);
    const blueprint_fixture_type_node nodes[] = {{n_struct, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
    blueprint_fixture_put_tag(&payload, n_guid_prop, nodes, 3U, 0x08U, NULL, value.data,
                              value.size);
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_core_ref,
                                       blueprint_fixture_tag_name(&pkg, "CoreBP"), payload.data,
                                       payload.size, script_end, 0U) == 0);
    uasset_blueprint_format format = make_format(0U, 522, 10);
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT_CORE && info.has_blueprint_guid == 1U &&
          guid_is(info.blueprint_guid, 0xCAFEU, 0xBABEU, 0x1234U, 0x5678U));
    CHECK(info.trailing_size == 0U && info.tag_count == 1U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_blueprint_object_and_variables();
    test_blueprint_core_identity();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

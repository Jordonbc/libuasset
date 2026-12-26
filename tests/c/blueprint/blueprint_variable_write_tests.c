#include "support/blueprint/blueprint_fixture.h"
#include <libuasset/advanced/package/name_types.h>
#include "support/blueprint/blueprint_write_fixture.h"
#include <libuasset/advanced/blueprint/blueprint_object_write.h>

static void put_modern_tag(blueprint_fixture_buf* out, uint32_t prop_name,
                           const blueprint_fixture_type_node* types, size_t type_count,
                           const uint8_t* value, size_t value_size, uint8_t flags) {
    blueprint_fixture_put_tag(out, prop_name, types, type_count, flags, NULL, value, value_size);
}

static void test_variable_description(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_var_name = blueprint_fixture_tag_name(&pkg, "VarName");
    const uint32_t n_var_guid = blueprint_fixture_tag_name(&pkg, "VarGuid");
    const uint32_t n_var_type = blueprint_fixture_tag_name(&pkg, "VarType");
    const uint32_t n_friendly = blueprint_fixture_tag_name(&pkg, "FriendlyName");
    const uint32_t n_category = blueprint_fixture_tag_name(&pkg, "Category");
    const uint32_t n_property_flags = blueprint_fixture_tag_name(&pkg, "PropertyFlags");
    const uint32_t n_rep_notify = blueprint_fixture_tag_name(&pkg, "RepNotifyFunc");
    const uint32_t n_replication = blueprint_fixture_tag_name(&pkg, "ReplicationCondition");
    const uint32_t n_metadata = blueprint_fixture_tag_name(&pkg, "MetaDataArray");
    const uint32_t n_default = blueprint_fixture_tag_name(&pkg, "DefaultValue");
    const uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid_type = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_pin_type = blueprint_fixture_tag_name(&pkg, "EdGraphPinType");
    const uint32_t n_text_property = blueprint_fixture_tag_name(&pkg, "TextProperty");
    const uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_uint64_property = blueprint_fixture_tag_name(&pkg, "UInt64Property");
    const uint32_t n_byte_property = blueprint_fixture_tag_name(&pkg, "ByteProperty");
    const uint32_t n_enum_property = blueprint_fixture_tag_name(&pkg, "EnumProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_metadata_struct = blueprint_fixture_tag_name(&pkg, "BPVariableMetaDataEntry");
    const uint32_t n_meta_key = blueprint_fixture_tag_name(&pkg, "Key");
    const uint32_t n_meta_value = blueprint_fixture_tag_name(&pkg, "Value");
    const uint32_t n_my_var = blueprint_fixture_tag_name(&pkg, "MyVar");
    const uint32_t n_data_key = blueprint_fixture_tag_name(&pkg, "DataKey");
    const uint32_t n_member = blueprint_fixture_tag_name(&pkg, "MemberName");
    const uint32_t n_enum_type_path =
        blueprint_fixture_tag_name(&pkg, "BlueprintReplicationCondition");
    const uint32_t n_enum_value = blueprint_fixture_tag_name(&pkg, "ELifetimeCondition");
    const uint32_t n_core = pkg.n_core;

    blueprint_fixture_buf ftext = {0};
    blueprint_fixture_put_ftext_base(&ftext, "NS", "Key", "CategoryText");

    const uint8_t var_guid_bytes[16] = {0xA4U, 0xA3U, 0xA2U, 0xA1U, 0xB4U, 0xB3U, 0xB2U, 0xB1U,
                                        0xC4U, 0xC3U, 0xC2U, 0xC1U, 0xD4U, 0xD3U, 0xD2U, 0xD1U};
    uasset_blueprint_pin_type_desc pin_type;
    memset(&pin_type, 0, sizeof pin_type);
    pin_type.struct_size = (uint32_t)sizeof pin_type;
    pin_type.pin_category.index = (int32_t)n_my_var;
    pin_type.pin_sub_category.index = (int32_t)n_data_key;
    pin_type.container_type = 0U;
    pin_type.is_const = 1U;
    pin_type.is_uobject_wrapper = 1U;
    pin_type.member_name.index = (int32_t)n_member;
    const uint32_t member_words[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    for (uint32_t word = 0U; word < 4U; ++word)
        for (uint32_t byte = 0U; byte < 4U; ++byte)
            pin_type.member_guid[word * 4U + byte] = (uint8_t)(member_words[word] >> (8U * byte));

    const char* meta_value = "ValueA";
    const uasset_blueprint_variable_metadata_desc metadata = {{n_data_key, 0}, meta_value, 6U};
    uasset_blueprint_variable_desc desc;
    memset(&desc, 0, sizeof desc);
    desc.struct_size = (uint32_t)sizeof desc;
    desc.var_name.index = (int32_t)n_my_var;
    desc.var_guid[0] = var_guid_bytes[0];
    memcpy(desc.var_guid, var_guid_bytes, 16U);
    desc.var_type = pin_type;
    desc.friendly_name = "Friendly";
    desc.friendly_name_size = 8U;
    desc.category_ftext = ftext.data;
    desc.category_ftext_size = ftext.size;
    desc.property_flags = 0x1122334455667788ULL;
    desc.rep_notify_func.index = (int32_t)n_data_key;
    desc.replication_condition = 0U;
    desc.replication_condition_is_enum = 1U;
    desc.replication_condition_enum = (uasset_name_ref){n_enum_value, 0};
    desc.replication_condition_enum_type_path = (uasset_name_ref){n_enum_type_path, 0};
    desc.metadata = &metadata;
    desc.metadata_count = 1U;
    desc.default_value = "42";
    desc.default_value_size = 2U;

    bp_format format = modern_format(0U, 1U);
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    const uasset_status write_status = uasset_blueprint_encode_variable_description(
        pkg.package, &format, &desc, &out, &out_size, &error);
    if (write_status != UASSET_OK)
        fprintf(stderr, "var write failed: %d %s\n", (int)write_status, error.message);
    CHECK(write_status == UASSET_OK);

    blueprint_fixture_buf expected = {0};
    const blueprint_fixture_type_node simple_name[] = {{n_name_property, 0}};
    const blueprint_fixture_type_node guid_nodes[] = {
        {n_struct_property, 1}, {n_guid_type, 1}, {n_core, 0}};
    const blueprint_fixture_type_node pin_nodes[] = {
        {n_struct_property, 1}, {n_pin_type, 1}, {n_core, 0}};
    const blueprint_fixture_type_node simple_text[] = {{n_text_property, 0}};
    const blueprint_fixture_type_node simple_str[] = {{n_str_property, 0}};
    const blueprint_fixture_type_node simple_u64[] = {{n_uint64_property, 0}};
    const blueprint_fixture_type_node simple_byte[] = {{n_byte_property, 0}};
    const blueprint_fixture_type_node metadata_nodes[] = {
        {n_array_property, 1}, {n_struct_property, 1}, {n_metadata_struct, 1}, {n_core, 0}};

    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_name(&value, n_my_var);
    put_modern_tag(&expected, n_var_name, simple_name, 1U, value.data, value.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0xA1A2A3A4U, 0xB1B2B3B4U, 0xC1C2C3C4U, 0xD1D2D3D4U);
    put_modern_tag(&expected, n_var_guid, guid_nodes, 3U, value.data, value.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_name(&value, n_my_var);
    blueprint_fixture_put_name(&value, n_data_key);
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_u8(&value, 0U);
    blueprint_fixture_put_bool32(&value, 0);
    blueprint_fixture_put_bool32(&value, 0);
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_name(&value, n_member);
    blueprint_fixture_put_guid(&value, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U);
    blueprint_fixture_put_bool32(&value, 1);
    blueprint_fixture_put_bool32(&value, 1);
    blueprint_fixture_put_bool32(&value, 0);
    put_modern_tag(&expected, n_var_type, pin_nodes, 3U, value.data, value.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "Friendly");
    put_modern_tag(&expected, n_friendly, simple_str, 1U, value.data, value.size, 0U);

    put_modern_tag(&expected, n_category, simple_text, 1U, ftext.data, ftext.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_u64(&value, desc.property_flags);
    put_modern_tag(&expected, n_property_flags, simple_u64, 1U, value.data, value.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_name(&value, n_data_key);
    put_modern_tag(&expected, n_rep_notify, simple_name, 1U, value.data, value.size, 0U);

    value.size = 0U;
    blueprint_fixture_put_name(&value, n_enum_value);
    const blueprint_fixture_type_node enum_nodes[] = {
        {n_enum_property, 2}, {n_enum_type_path, 0}, {n_byte_property, 0}};
    put_modern_tag(&expected, n_replication, enum_nodes, 3U, value.data, value.size, 0U);

    {
        blueprint_fixture_buf elem = {0};
        blueprint_fixture_buf key_value = {0};
        blueprint_fixture_buf str_value = {0};
        blueprint_fixture_put_name(&key_value, n_data_key);
        put_modern_tag(&elem, n_meta_key, simple_name, 1U, key_value.data, key_value.size, 0U);
        blueprint_fixture_put_fstring(&str_value, meta_value);
        put_modern_tag(&elem, n_meta_value, simple_str, 1U, str_value.data, str_value.size, 0U);
        blueprint_fixture_put_terminator(&elem);
        value.size = 0U;
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_bytes(&value, elem.data, elem.size);
        put_modern_tag(&expected, n_metadata, metadata_nodes, 4U, value.data, value.size, 0U);
    }

    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "42");
    put_modern_tag(&expected, n_default, simple_str, 1U, value.data, value.size, 0U);
    blueprint_fixture_put_terminator(&expected);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);

    size_t consumed = 0U;
    uasset_blueprint_variable* variable = NULL;
    CHECK(uasset_blueprint_decode_variable(pkg.package, out, out_size, &format, &variable, &consumed,
                                       &error) == UASSET_OK);
    CHECK(variable != NULL && consumed == out_size);
    uasset_blueprint_variable_info info;
    memset(&info, 0, sizeof info);
    CHECK(uasset_blueprint_variable_get_info(variable, &info, &error) == UASSET_OK);
    CHECK(info.has_var_name && info.has_var_guid && info.has_var_type && info.has_property_flags &&
          info.has_rep_notify && info.has_replication_condition_name &&
          info.has_replication_condition == 0U && info.has_default_value &&
          info.has_friendly_name && info.has_category && info.metadata_count == 1U);
    {
        uasset_string condition = {0};
        CHECK(uasset_blueprint_variable_get_string(variable,
                                               UASSET_BLUEPRINT_VAR_STRING_REPLICATION_CONDITION,
                                               &condition, &error) == UASSET_OK &&
              condition.data != NULL && strcmp(condition.data, "ELifetimeCondition") == 0);
        uasset_string_release(&condition);
    }
    uasset_blueprint_pin_type decoded_type;
    memset(&decoded_type, 0, sizeof decoded_type);
    CHECK(uasset_blueprint_variable_get_pin_type(variable, &decoded_type, &error) == UASSET_OK);
    CHECK(decoded_type.pin_is_const == 1U && decoded_type.pin_is_uobject_wrapper == 1U);
    uasset_blueprint_pin_type_release(&decoded_type);
    uasset_blueprint_variable_release(variable);
    uasset_buffer_release(out);

    uint8_t sentinel = 0x7AU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 9U;

    /* Malformed category FText fails atomically. */
    uasset_blueprint_variable_desc bad_desc = desc;
    const uint8_t bad_text[2] = {0U, 0U};
    bad_desc.category_ftext = bad_text;
    bad_desc.category_ftext_size = sizeof bad_text;
    bad_out = &sentinel;
    bad_size = 9U;
    CHECK(uasset_blueprint_encode_variable_description(pkg.package, &format, &bad_desc, &bad_out,
                                                   &bad_size,
                                                   &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(bad_out == &sentinel && bad_size == 9U);
    uasset_package_release(pkg.package);
}

int main(void) {
    test_variable_description();
    return GFailures == 0 ? 0 : 1;
}

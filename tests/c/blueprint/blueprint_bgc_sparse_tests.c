// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/schema.h>

#include "support/blueprint/blueprint_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "bgc sparse line %d: %s\n", __LINE__, #expression);                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_blueprint_format make_format(int32_t ue5_main) {
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = ue5_main;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

/* Builds a one-field IntProperty schema named "SparseValue". */
static uasset_schema_list* build_int_schema(blueprint_fixture_pkg* pkg, uint32_t type_name,
                                            uint32_t field_name) {
    blueprint_fixture_buf wire = {0};
    blueprint_fixture_put_i32(&wire, 1);
    blueprint_fixture_put_name(&wire, type_name);
    blueprint_fixture_put_name(&wire, field_name);
    blueprint_fixture_put_u32(&wire, 0U);  /* dummy FField flags */
    blueprint_fixture_put_u32(&wire, 0U);  /* metadata presence bool */
    blueprint_fixture_put_i32(&wire, 1);   /* ArrayDim */
    blueprint_fixture_put_i32(&wire, 4);   /* ElementSize */
    blueprint_fixture_put_u32(&wire, 0U);  /* PropertyFlags low */
    blueprint_fixture_put_u32(&wire, 0U);  /* PropertyFlags high */
    blueprint_fixture_put_u8(&wire, 0U);   /* DefaultRepIndex low */
    blueprint_fixture_put_u8(&wire, 0U);   /* DefaultRepIndex high */
    blueprint_fixture_put_name(&wire, 0U); /* RepNotifyFunc */
    blueprint_fixture_put_u8(&wire, 0U);   /* BlueprintReplicationCondition */
    uasset_schema_list* list = NULL;
    size_t consumed = 0U;
    uasset_error error = {0};
    const uasset_status status = uasset_package_decode_schema_list(
        pkg->package, wire.data, wire.size, 1U, &list, &consumed, &error);
    if (status != UASSET_OK) {
        fprintf(stderr, "schema decode failed: %s\n", error.message);
    }
    CHECK(status == UASSET_OK && consumed == wire.size && list != NULL);
    return list;
}

static void append_sparse_header(blueprint_fixture_buf* payload) {
    blueprint_fixture_put_u8(payload, 0U);   /* root class control */
    blueprint_fixture_put_name(payload, 0U); /* None terminator */
}

static void test_sparse_decode_encode_and_states(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    uint32_t n_value = blueprint_fixture_tag_name(&pkg, "SparseValue");
    const uint32_t n_str = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_text = blueprint_fixture_tag_name(&pkg, "SparseText");

    blueprint_fixture_buf payload = {0};
    append_sparse_header(&payload);
    blueprint_fixture_put_i32(&payload, 1); /* SparseClassDataStruct ref */
    const int32_t sparse_value = 0x11223344;
    blueprint_fixture_put_i32(&payload, sparse_value);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "BGC_CDO_Sparse"),
              payload.data, payload.size, 9, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);

    uasset_blueprint_format format = make_format(50);
    uasset_blueprint_object_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.sparse_class_data_serializable = 1U;
    uasset_blueprint_object* object = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_sparse_class_struct_ref == 1U && info.sparse_class_struct_ref == 1);
    CHECK(info.has_sparse_class_data == 1U && info.sparse_class_data_size == 4U);
    CHECK(info.sparse_class_data_state == UASSET_BLUEPRINT_SPARSE_DATA_PRESENT_OPAQUE);

    /* Structured decode through a registered schema list. */
    uasset_schema_list* schema = build_int_schema(&pkg, n_int, n_value);
    uasset_property_value* value = NULL;
    CHECK(uasset_blueprint_decode_sparse_class_data_from_schema(pkg.package, object, schema, 0U,
                                                                &value, &error) == UASSET_OK);
    CHECK(value != NULL);
    uasset_value_node_info root;
    memset(&root, 0, sizeof(root));
    CHECK(uasset_property_value_get_node(value, 0U, &root, &error) == UASSET_OK);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 1U);
    uasset_value_node_info field;
    memset(&field, 0, sizeof(field));
    CHECK(uasset_property_value_get_node(value, root.first_child, &field, &error) == UASSET_OK);
    CHECK(field.kind == UASSET_VALUE_INT32 && field.numeric.value.i32 == sparse_value);
    uasset_property_value_release(value);

    /* Exact sparse data encode from the schema. */
    const uint8_t raw_value[4] = {0x44U, 0x33U, 0x22U, 0x11U};
    uasset_struct_field_value field_value;
    memset(&field_value, 0, sizeof(field_value));
    field_value.struct_size = (uint32_t)sizeof(field_value);
    field_value.data = raw_value;
    field_value.size = sizeof(raw_value);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_from_schema(
              pkg.package, schema, 0U, &field_value, 1U, &encoded, &encoded_size, &error) ==
          UASSET_OK);
    CHECK(encoded != NULL && encoded_size == 4U && memcmp(encoded, raw_value, 4U) == 0);
    uasset_buffer_release(encoded);

    /* Malformed sparse bytes (trailing byte) fail closed. */
    blueprint_fixture_buf bad = {0};
    append_sparse_header(&bad);
    blueprint_fixture_put_i32(&bad, 1);
    blueprint_fixture_put_i32(&bad, sparse_value);
    blueprint_fixture_put_u8(&bad, 0xAAU);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "BGC_CDO_BadSparse"),
              bad.data, bad.size, 9, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 1);
    uasset_blueprint_object* bad_object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 1U, &format, &context, &bad_object, &error) ==
          UASSET_OK);
    uasset_property_value* bad_value = NULL;
    CHECK(uasset_blueprint_decode_sparse_class_data_from_schema(pkg.package, bad_object, schema, 0U,
                                                                &bad_value, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(bad_value == NULL);
    uasset_blueprint_object_release(bad_object);
    uasset_schema_list_release(schema);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);

    /* Null struct ref on load: skip rather than decode following bytes. */
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    payload.size = 0U;
    append_sparse_header(&payload);
    blueprint_fixture_put_i32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 99);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "BGC_CDO_NullRef"),
              payload.data, payload.size, 9, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.sparse_class_data_serializable = 1U;
    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_sparse_class_data == 0U && info.sparse_class_data_skipped == 1U &&
          info.sparse_class_data_state == UASSET_BLUEPRINT_SPARSE_DATA_SKIPPED);
    CHECK(info.trailing_size == 4U);
    uasset_property_value* skipped_value = NULL;
    CHECK(uasset_blueprint_decode_sparse_class_data_from_schema(pkg.package, object, NULL, 0U,
                                                                &skipped_value, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);

    /* Struct unavailable state preserved. */
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    n_value = blueprint_fixture_tag_name(&pkg, "SparseValue");
    payload.size = 0U;
    append_sparse_header(&payload);
    blueprint_fixture_put_i32(&payload, 1);
    blueprint_fixture_put_i32(&payload, 7);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "BGC_CDO_Unavailable"),
              payload.data, payload.size, 9, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.sparse_class_data_serializable = 1U;
    context.sparse_class_data_struct_unavailable = 1U;
    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.sparse_class_data_state == UASSET_BLUEPRINT_SPARSE_DATA_STRUCT_UNAVAILABLE);
    schema = build_int_schema(&pkg, n_int, n_value);
    value = NULL;
    CHECK(uasset_blueprint_decode_sparse_class_data_from_schema(pkg.package, object, schema, 0U,
                                                                &value, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_schema_list_release(schema);
    uasset_blueprint_object_release(object);
    (void)n_str;
    (void)n_text;
    blueprint_fixture_release_package(&pkg);
}

static void test_sparse_tail_encode(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    const uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_value = blueprint_fixture_tag_name(&pkg, "SparseValue");
    uasset_schema_list* schema = build_int_schema(&pkg, n_int, n_value);
    const uint8_t raw_value[4] = {0x01U, 0x02U, 0x03U, 0x04U};
    uasset_struct_field_value field_value;
    memset(&field_value, 0, sizeof(field_value));
    field_value.struct_size = (uint32_t)sizeof(field_value);
    field_value.data = raw_value;
    field_value.size = sizeof(raw_value);
    uasset_error error = {0};

    /* Gate >= 33, no archetype override -> null struct ref, no data block. */
    uasset_blueprint_format format = make_format(50);
    uasset_blueprint_object_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.sparse_class_data_serializable = 1U;
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, schema, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_OK);
    CHECK(out != NULL && out_size == 4U);
    if (out != NULL && out_size == 4U) {
        CHECK(out[0] == 0U && out[1] == 0U && out[2] == 0U && out[3] == 0U);
    }
    uasset_buffer_release(out);

    /* Gate >= 33 override -> struct ref + sparse data. */
    context.sparse_class_data_overrides_archetype = 1U;
    context.sparse_class_data_struct_ref = pkg.obj_interface_ref;
    out = NULL;
    out_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, schema, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_OK);
    CHECK(out != NULL && out_size == 8U);
    if (out != NULL && out_size == 8U) {
        int32_t ref = 0;
        memcpy(&ref, out, 4U);
        CHECK(ref == pkg.obj_interface_ref && memcmp(out + 4U, raw_value, 4U) == 0);
    }
    uasset_buffer_release(out);

    /* Skipped block still writes the struct ref but no data. */
    context.sparse_class_data_skipped = 1U;
    out = NULL;
    out_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, schema, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_OK);
    CHECK(out != NULL && out_size == 4U);
    uasset_buffer_release(out);
    context.sparse_class_data_skipped = 0U;

    /* Missing schema when data block is written fails closed. */
    out = (uint8_t*)(uintptr_t)1U;
    out_size = 99U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, NULL, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(out == (uint8_t*)(uintptr_t)1U && out_size == 99U);

    /* Pre-33 gate writes direct sparse data without a struct reference. */
    format = make_format(32);
    context.sparse_class_data_overrides_archetype = 0U;
    context.sparse_class_data_struct_ref = 0;
    out = NULL;
    out_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, schema, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_OK);
    CHECK(out != NULL && out_size == 4U && memcmp(out, raw_value, 4U) == 0);
    uasset_buffer_release(out);

    /* Cooked block condition alone also permits serialization. */
    context.sparse_class_data_serializable = 0U;
    context.sparse_class_data_cooked = 1U;
    out = NULL;
    out_size = 0U;
    CHECK(uasset_blueprint_encode_sparse_class_data_tail(pkg.package, &format, &context, schema, 0U,
                                                         &field_value, 1U, &out, &out_size,
                                                         &error) == UASSET_OK);
    CHECK(out != NULL && out_size == 4U);
    uasset_buffer_release(out);

    uasset_schema_list_release(schema);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_sparse_decode_encode_and_states();
    test_sparse_tail_encode();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

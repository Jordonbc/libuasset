// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/cdo_properties.h>
#include <libuasset/advanced/property/property_delta.h>
#include <libuasset/advanced/schema/schema.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[2048];
    size_t pos;
} wire;

static void put_u8(wire* w, uint8_t value) {
    w->bytes[w->pos++] = value;
}
static void put_u16(wire* w, uint16_t value) {
    w->bytes[w->pos++] = (uint8_t)(value & 0xFFU);
    w->bytes[w->pos++] = (uint8_t)((value >> 8U) & 0xFFU);
}
static void put_u32(wire* w, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        w->bytes[w->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}
static void put_u64(wire* w, uint64_t value) {
    put_u32(w, (uint32_t)(value & 0xFFFFFFFFULL));
    put_u32(w, (uint32_t)(value >> 32U));
}
static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}
static void put_tag(wire* w, uint32_t name, uint32_t type, uint8_t flags, const uint8_t* value,
                    size_t value_size) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U);
    put_u32(w, (flags & 0x20U) != 0U ? 0U : (uint32_t)value_size);
    put_u8(w, flags);
    if ((flags & 0x20U) == 0U && value_size != 0U) {
        memcpy(w->bytes + w->pos, value, value_size);
        w->pos += value_size;
    }
}
static void put_i32_le(uint8_t* out, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        out[i] = (uint8_t)((raw >> (8U * i)) & 0xFFU);
    }
}

static int add_export_with_stream(uasset_package* package, uint32_t asset_name, int32_t class_index,
                                  uint32_t object_flags, const wire* stream, size_t script_end,
                                  const uint8_t* tail, size_t tail_size, uasset_error* error) {
    uint8_t payload[4096];
    size_t size = 0U;
    uasset_export_info entry;
    uint32_t index = 0U;
    if (stream->pos > sizeof(payload) || tail_size > sizeof(payload) - stream->pos) {
        return 0;
    }
    memcpy(payload, stream->bytes, stream->pos);
    size = stream->pos;
    if (tail_size != 0U) {
        memcpy(payload + size, tail, tail_size);
        size += tail_size;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = asset_name;
    entry.object_flags = object_flags;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    return uasset_package_add_export(package, &entry, payload, size, &index, error) == UASSET_OK;
}

static int test_cdo(void) {
    enum {
        N_NONE = 0,
        N_CORE,
        N_PACKAGE,
        N_CLASS,
        N_OBJECT,
        N_INT,
        N_STR,
        N_ASSET,
        N_FIELDA,
        N_FIELDB,
        N_FIELDSKIP,
        N_FIELDOMIT,
        N_FIELDMISSING,
        N_COUNT
    };
    const char* names[] = {"None",        "/Script/CoreUObject", "Package",     "Class",  "Object",
                           "IntProperty", "StrProperty",         "Asset",       "FieldA", "FieldB",
                           "FieldSkip",   "FieldOmit",           "FieldMissing"};
    uint32_t ni[32];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uasset_import_info import;
    uint32_t index = 0U;
    wire stream;
    wire schema_wire;
    size_t consumed = 0U;
    uasset_schema_list* schema = NULL;
    uint8_t str_value[8] = {4U, 0U, 0U, 0U, 'c', 'h', 'g', 0U};
    size_t str_size = 8U;
    uint8_t int_old[4];
    uint8_t int_d7[4];
    uint8_t int_d9[4];
    uint8_t int_d5[4];
    const uint8_t tail[3] = {0xDEU, 0xADU, 0xBEU};
    uasset_property_delta_field fields[6];
    uasset_property_delta_context context;
    uasset_property_delta_result* result = NULL;
    uasset_property_delta_summary summary;
    uasset_property_delta_field_result field_result;
    const uasset_property_value* value = NULL;
    uasset_value_node_info node;
    uasset_object_payload_info frame;
    const uint8_t* payload_before = NULL;
    size_t payload_size_before = 0U;
    uint8_t saved_payload[4096];
    const uint8_t* payload_after = NULL;
    size_t payload_size_after = 0U;
    (void)put_u64;
    (void)int_old;
    memset(&error, 0, sizeof(error));
    memset(ni, 0, sizeof(ni));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < N_COUNT; ++i) {
        if (uasset_package_add_name(package, names[i], &ni[i], &error) != UASSET_OK) {
            goto fail;
        }
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[N_CORE];
    import.class_name.index = ni[N_PACKAGE];
    import.object_name.index = ni[N_CORE];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 0U) {
        goto fail;
    }
    import.class_name.index = ni[N_CLASS];
    import.object_name.index = ni[N_OBJECT];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 1U) {
        goto fail;
    }
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 1U);
    put_name(&schema_wire, ni[N_INT]);
    put_name(&schema_wire, ni[N_FIELDOMIT]);
    put_u32(&schema_wire, 0U);
    put_u32(&schema_wire, 0U);
    put_u32(&schema_wire, 1U);
    put_u32(&schema_wire, 4U);
    put_u64(&schema_wire, 0U);
    put_u16(&schema_wire, 0U);
    put_name(&schema_wire, ni[N_NONE]);
    put_u8(&schema_wire, 0U);
    if (uasset_package_decode_schema_list(package, schema_wire.bytes, schema_wire.pos, 1U, &schema,
                                          &consumed, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    put_tag(&stream, ni[N_FIELDB], ni[N_STR], 0U, str_value, str_size);
    put_i32_le(int_d7, 7);
    put_tag(&stream, ni[N_FIELDSKIP], ni[N_INT], 0x20U, NULL, 0U);
    put_i32_le(int_d5, 5);
    put_i32_le(int_d9, 9);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        if (!add_export_with_stream(package, ni[N_ASSET], -2, 0x10U, &stream, script_end, tail,
                                    sizeof(tail), &error)) {
            goto fail;
        }
    }
    /* Export 1: non-CDO with the same framing. */
    if (!add_export_with_stream(package, ni[N_ASSET], -2, 0U, &stream, stream.pos, NULL, 0U,
                                &error)) {
        goto fail;
    }
    /* Export 2: CDO with truncated script framing. */
    {
        wire bad;
        memset(&bad, 0, sizeof(bad));
        put_u8(&bad, 0U);
        put_u32(&bad, 1U); /* Truncated name reference. */
        if (!add_export_with_stream(package, ni[N_ASSET], -2, 0x10U, &bad, bad.pos, NULL, 0U,
                                    &error)) {
            goto fail;
        }
    }
    if (uasset_package_get_export_payload(package, 0U, &payload_before, &payload_size_before,
                                          &error) != UASSET_OK) {
        goto fail;
    }
    memcpy(saved_payload, payload_before, payload_size_before);
    memset(&frame, 0, sizeof(frame));
    if (uasset_package_get_cdo_properties_frame(package, 0U, &frame, &error) != UASSET_OK ||
        frame.is_class_default_object != 1U || frame.has_script_block != 1U ||
        frame.marker_size != 0U || frame.native_tail_offset != stream.pos ||
        frame.native_tail_size != sizeof(tail)) {
        fprintf(stderr, "CDO frame mismatch: %s\n", error.message);
        goto fail;
    }
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 6U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
    }
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[0].name.index = ni[N_FIELDA];
    fields[0].root_type.index = ni[N_INT];
    fields[0].default_value = int_d5;
    fields[0].default_value_size = 4U;
    fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[1].name.index = ni[N_FIELDB];
    fields[1].root_type.index = ni[N_STR];
    fields[2].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[2].name.index = ni[N_FIELDSKIP];
    fields[2].root_type.index = ni[N_INT];
    fields[2].default_value = int_d7;
    fields[2].default_value_size = 4U;
    fields[3].flags =
        UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE | UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[3].schema_node_index = 1U;
    fields[3].default_value = int_d9;
    fields[3].default_value_size = 4U;
    fields[4].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[4].name.index = ni[N_FIELDMISSING];
    fields[4].root_type.index = ni[N_INT];
    memset(&context, 0, sizeof(context));
    context.struct_size = sizeof(context);
    context.field_count = 5U;
    context.fields = fields;
    if (uasset_package_resolve_cdo_properties(package, 0U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        fprintf(stderr, "CDO resolve failed: %s\n", error.message);
        goto fail;
    }
    memset(&summary, 0, sizeof(summary));
    if (uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        summary.field_count != 5U || summary.present_count != 1U ||
        summary.reconstructed_default_count != 3U || summary.skipped_tag_count != 1U ||
        summary.unresolved_count != 1U) {
        fprintf(stderr, "CDO summary mismatch: present=%u default=%u skip=%u unres=%u\n",
                summary.present_count, summary.reconstructed_default_count,
                summary.skipped_tag_count, summary.unresolved_count);
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) == 0U ||
        uasset_property_delta_result_get_value(result, 0U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 5) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 1U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U ||
        uasset_property_delta_result_get_value(result, 1U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_FSTRING) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 2U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) == 0U ||
        uasset_property_delta_result_get_value(result, 2U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 7) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 3U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) == 0U ||
        uasset_property_delta_result_get_value(result, 3U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 9) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 4U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) == 0U ||
        uasset_property_delta_result_get_value(result, 4U, &value, &error) != UASSET_OK ||
        value != NULL) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;

    /* Non-CDO export is rejected without writing output. */
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_cdo_properties(package, 1U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U ||
        uasset_package_get_cdo_properties_frame(package, 1U, &frame, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    /* Malformed CDO script framing is rejected without writing output. */
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_cdo_properties(package, 2U, schema, &context, &result, &error) ==
            UASSET_OK ||
        result != (uasset_property_delta_result*)(uintptr_t)1U ||
        (error.code != UASSET_ERROR_MALFORMED_PROPERTY &&
         error.code != UASSET_ERROR_MALFORMED_STRUCTURE)) {
        fprintf(stderr, "malformed CDO status mismatch: %d %s\n", error.code, error.message);
        goto fail;
    }
    /* Skipped tag without a usable default is rejected. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = ni[N_FIELDSKIP];
    fields[0].root_type.index = ni[N_INT];
    context.field_count = 1U;
    context.fields = fields;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_cdo_properties(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_SCHEMA_UNRESOLVED ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    if (uasset_package_get_export_payload(package, 0U, &payload_after, &payload_size_after,
                                          &error) != UASSET_OK ||
        payload_size_after != payload_size_before ||
        memcmp(payload_after, saved_payload, payload_size_before) != 0) {
        goto fail;
    }
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    if (result != (uasset_property_delta_result*)(uintptr_t)1U) {
        uasset_property_delta_result_release(result);
    }
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_cdo() ? 0 : 1;
}

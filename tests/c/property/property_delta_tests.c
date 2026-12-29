// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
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
static void put_le32(uint8_t* out, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        out[i] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}
static void put_fstring(wire* w, const char* text) {
    const size_t length = strlen(text);
    put_u32(w, (uint32_t)(length + 1U));
    memcpy(w->bytes + w->pos, text, length);
    w->pos += length;
    w->bytes[w->pos++] = 0U;
}

static const uint8_t GGuid2[16] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80,
                                   0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0, 0x01};

/* Modern tag header+value; flags may include 0x01 array index, 0x02 guid, 0x20 skipped. */
static void put_tag(wire* w, uint32_t name, uint32_t type, uint8_t flags, int32_t array_index,
                    const uint8_t* guid, const uint8_t* value, size_t value_size) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U);
    put_u32(w, (uint32_t)((flags & 0x20U) != 0U ? 0U : value_size));
    put_u8(w, flags);
    if ((flags & 1U) != 0U) {
        put_u32(w, (uint32_t)array_index);
    }
    if ((flags & 2U) != 0U) {
        memcpy(w->bytes + w->pos, guid, 16U);
        w->pos += 16U;
    }
    if ((flags & 0x20U) == 0U && value_size != 0U) {
        memcpy(w->bytes + w->pos, value, value_size);
        w->pos += value_size;
    }
}

static int test_delta(void) {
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
        N_OLD,
        N_NEW,
        N_FIELDC,
        N_FIELDD,
        N_FIELDE,
        N_FIELDS,
        N_FIELDF,
        N_COUNT
    };
    const char* names[N_COUNT] = {"None",        "/Script/CoreUObject",
                                  "Package",     "Class",
                                  "Object",      "IntProperty",
                                  "StrProperty", "Asset",
                                  "FieldA",      "FieldB",
                                  "OldName",     "NewName",
                                  "FieldC",      "FieldD",
                                  "FieldE",      "FieldS",
                                  "FieldF"};
    uint32_t ni[N_COUNT];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uint32_t index = 0U;
    uasset_import_info import;
    wire schema_wire;
    uasset_schema_list* schema = NULL;
    size_t consumed = 0U;
    wire stream;
    uasset_export_info entry;
    uasset_property_delta_field fields[9];
    uasset_property_delta_context context;
    uasset_property_delta_result* result = NULL;
    uasset_property_delta_summary summary;
    uasset_property_delta_field_result field_result;
    const uasset_property_value* value = NULL;
    uasset_value_node_info node;
    uint8_t value_changed[16];
    wire changed_wire;
    uint8_t value_old[4];
    uint8_t value_d10[4];
    uint8_t value_d11[4];
    uint8_t default_a[4];
    uint8_t default_d[4];
    uint8_t default_s[4];
    memset(&error, 0, sizeof(error));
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
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    import.class_name.index = ni[N_CLASS];
    import.object_name.index = ni[N_OBJECT];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    /* Schema list with one IntProperty field FieldS at node index 1. */
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 1U);
    put_name(&schema_wire, ni[N_INT]);
    put_name(&schema_wire, ni[N_FIELDS]);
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
        fprintf(stderr, "schema decode failed: %s\n", error.message);
        goto fail;
    }

    memset(&changed_wire, 0, sizeof(changed_wire));
    put_fstring(&changed_wire, "changed");
    memcpy(value_changed, changed_wire.bytes, changed_wire.pos);
    const size_t changed_size = changed_wire.pos;
    put_le32(value_old, 42U);
    put_le32(value_d10, 10U);
    put_le32(value_d11, 11U);
    put_le32(default_a, 5U);
    put_le32(default_d, 7U);
    put_le32(default_s, 77U);

    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    put_tag(&stream, ni[N_FIELDB], ni[N_STR], 0U, 0, NULL, value_changed, changed_size);
    put_tag(&stream, ni[N_OLD], ni[N_INT], 2U, 0, GGuid2, value_old, 4U);
    put_tag(&stream, ni[N_FIELDD], ni[N_INT], 0x20U, 0, NULL, NULL, 0U);
    put_tag(&stream, ni[N_FIELDE], ni[N_INT], 0U, 0, NULL, value_d10, 4U);
    put_tag(&stream, ni[N_FIELDE], ni[N_INT], 0U, 0, NULL, value_d11, 4U);
    put_tag(&stream, ni[N_FIELDF], ni[N_INT], 1U, 3, NULL, value_d11, 4U);
    put_name(&stream, ni[N_NONE]);
    const size_t script_end = stream.pos;
    put_u32(&stream, 0U); /* lazy marker */
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[N_ASSET];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &index, &error) !=
        UASSET_OK) {
        goto fail;
    }

    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 9U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
    }
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[0].name.index = ni[N_FIELDA];
    fields[0].root_type.index = ni[N_INT];
    fields[0].default_value = default_a;
    fields[0].default_value_size = 4U;
    fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[1].name.index = ni[N_FIELDB];
    fields[1].root_type.index = ni[N_STR];
    fields[1].default_value = default_a;
    fields[1].default_value_size = 4U;
    fields[2].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID;
    fields[2].name.index = ni[N_NEW];
    fields[2].root_type.index = ni[N_INT];
    memcpy(fields[2].property_guid, GGuid2, 16U);
    fields[3].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[3].name.index = ni[N_FIELDC];
    fields[3].root_type.index = ni[N_INT];
    fields[4].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[4].name.index = ni[N_FIELDD];
    fields[4].root_type.index = ni[N_INT];
    fields[4].default_value = default_d;
    fields[4].default_value_size = 4U;
    fields[5].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[5].name.index = ni[N_FIELDE];
    fields[5].root_type.index = ni[N_INT];
    fields[6].flags =
        UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE | UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[6].schema_node_index = 1U;
    fields[6].default_value = default_s;
    fields[6].default_value_size = 4U;
    fields[7].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX;
    fields[7].name.index = ni[N_FIELDF];
    fields[7].root_type.index = ni[N_INT];
    fields[7].array_index = 3;
    fields[8].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX;
    fields[8].name.index = ni[N_FIELDF];
    fields[8].root_type.index = ni[N_INT];
    fields[8].array_index = 4;
    memset(&context, 0, sizeof(context));
    context.struct_size = sizeof(context);
    context.field_count = 9U;
    context.fields = fields;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        fprintf(stderr, "delta resolve failed: %s\n", error.message);
        goto fail;
    }
    memset(&summary, 0, sizeof(summary));
    if (uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        summary.field_count != 9U || summary.present_count != 4U ||
        summary.reconstructed_default_count != 3U || summary.guid_redirected_count != 1U ||
        summary.duplicate_tag_count != 1U || summary.skipped_tag_count != 1U ||
        summary.unresolved_count != 2U || summary.ambiguous_count != 0U ||
        summary.unmatched_tag_count != 0U || !summary.has_script_block) {
        fprintf(stderr,
                "summary mismatch present=%u defaults=%u redirect=%u dup=%u skip=%u "
                "unres=%u ambiguous=%u unmatched=%u\n",
                summary.present_count, summary.reconstructed_default_count,
                summary.guid_redirected_count, summary.duplicate_tag_count,
                summary.skipped_tag_count, summary.unresolved_count, summary.ambiguous_count,
                summary.unmatched_tag_count);
        goto fail;
    }
    if (uasset_property_delta_result_field_count(result) != 9U) {
        goto fail;
    }
    /* Field 0: absent, default reconstructed int32 5. */
    memset(&field_result, 0, sizeof(field_result));
    if (uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) ||
        field_result.flags & UASSET_PROPERTY_DELTA_PRESENT || field_result.has_tag_identity ||
        uasset_property_delta_result_get_value(result, 0U, &value, &error) != UASSET_OK ||
        value == NULL) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 5) {
        fprintf(stderr, "default field A mismatch\n");
        goto fail;
    }
    /* Field 1: present string value. */
    if (uasset_property_delta_result_get_field(result, 1U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) || field_result.tag_ordinal != 0U ||
        uasset_property_delta_result_get_value(result, 1U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_FSTRING) {
        fprintf(stderr, "present field B mismatch\n");
        goto fail;
    }
    /* Field 2: GUID redirected tag OldName -> NewName, value 42. */
    if (uasset_property_delta_result_get_field(result, 2U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_GUID_REDIRECTED) ||
        field_result.tag_ordinal != 1U || !field_result.has_tag_identity ||
        field_result.tag_name.index != (int32_t)ni[N_OLD] ||
        field_result.tag_root_type.index != (int32_t)ni[N_INT] ||
        !field_result.tag_has_property_guid ||
        memcmp(field_result.tag_property_guid, GGuid2, 16U) != 0 ||
        field_result.tag_array_index != 0 || field_result.tag_has_array_index ||
        uasset_property_delta_result_get_value(result, 2U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 42) {
        fprintf(stderr, "guid redirect field mismatch flags=%u tag=%u\n", field_result.flags,
                field_result.tag_ordinal);
        goto fail;
    }
    /* Field 3: absent no default -> unresolved, no value. */
    if (uasset_property_delta_result_get_field(result, 3U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) ||
        uasset_property_delta_result_get_value(result, 3U, &value, &error) != UASSET_OK ||
        value != NULL) {
        goto fail;
    }
    /* Field 4: skipped tag + default 7. */
    if (uasset_property_delta_result_get_field(result, 4U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE) ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) ||
        !field_result.has_tag_identity || field_result.tag_name.index != (int32_t)ni[N_FIELDD] ||
        field_result.tag_root_type.index != (int32_t)ni[N_INT] ||
        field_result.tag_has_property_guid ||
        uasset_property_delta_result_get_value(result, 4U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 7) {
        goto fail;
    }
    /* Field 5: duplicate tags; first tag value 10 used. */
    if (uasset_property_delta_result_get_field(result, 5U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_DUPLICATE_TAGS) ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) ||
        field_result.matched_tag_count != 2U || field_result.tag_ordinal != 3U ||
        uasset_property_delta_result_get_value(result, 5U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 10) {
        goto fail;
    }
    /* Field 6: schema-node default reconstructed 77. */
    if (uasset_property_delta_result_get_field(result, 6U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) ||
        field_result.schema_node_index != 1U || field_result.has_tag_identity ||
        uasset_property_delta_result_get_value(result, 6U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 77) {
        fprintf(stderr, "schema default field mismatch\n");
        goto fail;
    }
    /* Field 7: ArrayIndex 3 matches only the tag with stored index 3. */
    if (uasset_property_delta_result_get_field(result, 7U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) || !field_result.has_tag_identity ||
        field_result.tag_name.index != (int32_t)ni[N_FIELDF] || field_result.tag_array_index != 3 ||
        !field_result.tag_has_array_index || field_result.array_index != 3 ||
        uasset_property_delta_result_get_value(result, 7U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 11) {
        fprintf(stderr, "array-index delta field mismatch\n");
        goto fail;
    }
    /* Field 8: same name but ArrayIndex 4 has no matching tag or default. */
    if (uasset_property_delta_result_get_field(result, 8U, &field_result, &error) != UASSET_OK ||
        !(field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) || field_result.has_tag_identity ||
        uasset_property_delta_result_get_value(result, 8U, &value, &error) != UASSET_OK ||
        value != NULL) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;

    /* Malformed context shapes are rejected without output. */
    context.struct_size = 0U;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    context.struct_size = sizeof(context);
    const uint8_t malformed_bytes[3] = {1U, 2U, 3U};
    fields[0].default_value = malformed_bytes;
    fields[0].default_value_size = 3U;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) ==
            UASSET_OK ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        fprintf(stderr, "malformed default did not fail cleanly\n");
        goto fail;
    }
    fields[0].default_value = NULL;
    fields[0].default_value_size = 4U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_delta_result_release(result);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_delta() ? 0 : 1;
}

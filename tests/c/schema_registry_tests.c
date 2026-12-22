#include <libuasset/libuasset_schema_registry.h>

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
static void put_f32(wire* w, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    put_u32(w, bits);
}
static void put_name(wire* w, uint32_t index, uint32_t number) {
    put_u32(w, index);
    put_u32(w, number);
}

static int decode(wire* w, const lu_package* package, const lu_schema_registry* registry,
                  lu_schema_list** out_list, size_t* out_consumed, lu_error* error) {
    lu_schema_list* sentinel = (lu_schema_list*)(uintptr_t)1U;
    *out_list = sentinel;
    *out_consumed = 0xDEADU;
    if (lu_package_decode_schema_list_with_registry(package, registry, w->bytes, w->pos, 1U,
                                                    out_list, out_consumed,
                                                    error) != LU_OK) {
        return *out_list == sentinel && *out_consumed == 0xDEADU;
    }
    return 1;
}

static int test_registered_field(void) {
    lu_error error;
    memset(&error, 0, sizeof(error));
    lu_package* package = lu_package_create(&error);
    const char* names[] = {"None", "MyPluginProperty", "FieldA", "SomeName", "IntProperty",
                           "NestedField", "Asset"};
    uint32_t name_indices[7];
    size_t i = 0U;
    lu_import_info import;
    lu_export_info export_entry;
    uint8_t tiny = 0U;
    uint32_t table_index = 0U;
    wire w;
    lu_schema_registry* registry = NULL;
    lu_schema_list* list = NULL;
    size_t consumed = 0U;
    lu_schema_node_info node;
    lu_schema_extra_info extra;
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (lu_package_add_name(package, names[i], &name_indices[i], &error) != LU_OK) {
            lu_package_release(package);
            return 0;
        }
    }
    memset(&import, 0, sizeof(import));
    import.object_name.index = name_indices[0];
    if (lu_package_add_import(package, &import, &table_index, &error) != LU_OK) {
        lu_package_release(package);
        return 0;
    }
    memset(&export_entry, 0, sizeof(export_entry));
    export_entry.object_name.index = name_indices[6];
    export_entry.first_export_dependency = -1;
    if (lu_package_add_export(package, &export_entry, &tiny, 1U, &table_index, &error) != LU_OK) {
        lu_package_release(package);
        return 0;
    }
    registry = lu_schema_registry_create(&error);
    if (registry == NULL) {
        lu_package_release(package);
        return 0;
    }
    {
        const lu_schema_extra_descriptor extras[] = {
            {LU_SCHEMA_EXTRA_UINT8, 0U, 0U},
            {LU_SCHEMA_EXTRA_UINT32, 0U, 0U},
            {LU_SCHEMA_EXTRA_INT16, 0U, 0U},
            {LU_SCHEMA_EXTRA_FLOAT32, 0U, 0U},
            {LU_SCHEMA_EXTRA_BOOL32, 0U, 0U},
            {LU_SCHEMA_EXTRA_FNAME, 0U, 0U},
            {LU_SCHEMA_EXTRA_PACKAGE_REF, 0U, LU_SCHEMA_PACKAGE_REF_GENERIC},
            {LU_SCHEMA_EXTRA_PACKAGE_REF, 0U, LU_SCHEMA_PACKAGE_REF_PRIMARY},
            {LU_SCHEMA_EXTRA_PACKAGE_REF, 0U, LU_SCHEMA_PACKAGE_REF_SECONDARY},
            {LU_SCHEMA_EXTRA_NESTED_FIELD, 3U, 0U},
        };
        lu_schema_field_registration registration;
        memset(&registration, 0, sizeof(registration));
        registration.struct_size = sizeof(registration);
        registration.extra_count = (uint32_t)(sizeof(extras) / sizeof(extras[0]));
        registration.field_type_name = "MyPluginProperty";
        registration.extras = extras;
        if (lu_schema_registry_register_field(registry, &registration, &error) != LU_OK) {
            fprintf(stderr, "register failed: %s\n", error.message);
            lu_schema_registry_release(registry);
            lu_package_release(package);
            return 0;
        }
        /* Duplicate registration and built-in collision are rejected. */
        if (lu_schema_registry_register_field(registry, &registration, &error) !=
            LU_ERROR_INVALID_ARGUMENT) {
            lu_schema_registry_release(registry);
            lu_package_release(package);
            return 0;
        }
        registration.field_type_name = "IntProperty";
        if (lu_schema_registry_register_field(registry, &registration, &error) !=
            LU_ERROR_INVALID_ARGUMENT) {
            lu_schema_registry_release(registry);
            lu_package_release(package);
            return 0;
        }
    }
    memset(&w, 0, sizeof(w));
    put_u32(&w, 1U); /* PropertyCount */
    put_name(&w, name_indices[1], 0U);
    put_name(&w, name_indices[2], 0U); /* NamePrivate */
    put_u32(&w, 0U);                   /* dummy field flags */
    put_u32(&w, 0U);                   /* metadata presence */
    put_u32(&w, 1U);                   /* ArrayDim */
    put_u32(&w, 4U);                   /* ElementSize */
    put_u64(&w, 0U);                   /* PropertyFlags */
    put_u16(&w, 0U);                   /* DefaultRepIndex */
    put_name(&w, name_indices[0], 0U); /* RepNotifyFunc None */
    put_u8(&w, 0U);                    /* ReplicationCondition */
    put_u8(&w, 7U);
    put_u32(&w, 0x12345678U);
    put_u16(&w, (uint16_t)(int16_t)-2);
    put_f32(&w, 1.5F);
    put_u32(&w, 1U);
    put_name(&w, name_indices[3], 0U);
    put_u32(&w, (uint32_t)-1);
    put_u32(&w, 1U);
    put_u32(&w, (uint32_t)-1);
    put_name(&w, name_indices[4], 0U); /* nested IntProperty */
    put_name(&w, name_indices[5], 0U); /* NestedField */
    put_u32(&w, 0U);
    put_u32(&w, 0U);
    put_u32(&w, 1U);
    put_u32(&w, 4U);
    put_u64(&w, 0U);
    put_u16(&w, 0U);
    put_name(&w, name_indices[0], 0U);
    put_u8(&w, 0U);

    if (!decode(&w, package, registry, &list, &consumed, &error) || list == NULL ||
        consumed != w.pos) {
        fprintf(stderr, "registered decode failed: %s\n", error.message);
        lu_schema_registry_release(registry);
        lu_package_release(package);
        return 0;
    }
    memset(&node, 0, sizeof(node));
    if (lu_schema_list_node_count(list) != 3U ||
        lu_schema_list_get_node(list, 1U, &node, &error) != LU_OK ||
        node.property_kind != LU_SCHEMA_PROPERTY_UNKNOWN || node.name.index != name_indices[2] ||
        node.type_name.index != name_indices[1] || node.has_object_ref != 1U ||
        node.object_ref != 1 || node.has_secondary_object_ref != 1U ||
        node.secondary_object_ref != -1 ||
        lu_schema_list_node_extra_count(list, 1U) != 10U) {
        fprintf(stderr,
                "registered field node mismatch: count=%u kind=%u name=%u type=%u obj=%d/%u "
                "sec=%d/%u extras=%u\n",
                lu_schema_list_node_count(list), node.property_kind, node.name.index,
                node.type_name.index, node.object_ref, node.has_object_ref,
                node.secondary_object_ref, node.has_secondary_object_ref,
                lu_schema_list_node_extra_count(list, 1U));
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 0U, &extra, &error) != LU_OK ||
        extra.kind != LU_SCHEMA_EXTRA_UINT8 || extra.unsigned_value != 7U) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 1U, &extra, &error) != LU_OK ||
        extra.unsigned_value != 0x12345678U) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 2U, &extra, &error) != LU_OK ||
        extra.signed_value != -2) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 3U, &extra, &error) != LU_OK ||
        extra.floating_value != 1.5) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 4U, &extra, &error) != LU_OK ||
        extra.bool_value != 1U) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 5U, &extra, &error) != LU_OK ||
        extra.has_name != 1U || extra.name.index != name_indices[3]) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 6U, &extra, &error) != LU_OK ||
        extra.has_package_ref != 1U || extra.package_ref != -1) {
        goto fail;
    }
    memset(&extra, 0, sizeof(extra));
    if (lu_schema_list_get_node_extra(list, 1U, 9U, &extra, &error) != LU_OK ||
        extra.kind != LU_SCHEMA_EXTRA_NESTED_FIELD || extra.role != 3U ||
        extra.child_node_index != 2U) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (lu_schema_list_get_node(list, 2U, &node, &error) != LU_OK ||
        node.kind != LU_SCHEMA_FIELD || node.role != 3U ||
        node.property_kind != LU_SCHEMA_PROPERTY_INT32 || node.name.index != name_indices[5]) {
        goto fail;
    }
    if (lu_schema_list_get_node_extra(list, 1U, 10U, &extra, &error) !=
        LU_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    lu_schema_list_release(list);
    list = (lu_schema_list*)(uintptr_t)1U;
    consumed = 0xDEADU;
    memset(&error, 0, sizeof(error));
    if (lu_package_decode_schema_list_with_registry(package, NULL, w.bytes, w.pos, 1U, &list,
                                                    &consumed, &error) !=
            LU_ERROR_MALFORMED_PROPERTY ||
        list != (lu_schema_list*)(uintptr_t)1U || consumed != 0xDEADU) {
        fprintf(stderr, "unregistered type did not fail cleanly\n");
        list = NULL;
        goto fail;
    }
    list = NULL;
    lu_schema_registry_release(registry);
    lu_package_release(package);
    return 1;
fail:
    lu_schema_list_release(list);
    lu_schema_registry_release(registry);
    lu_package_release(package);
    return 0;
}

static int test_bad_registration(void) {
    lu_error error;
    memset(&error, 0, sizeof(error));
    lu_schema_registry* registry = lu_schema_registry_create(&error);
    lu_schema_extra_descriptor bad[] = {{99U, 0U, 0U}};
    lu_schema_field_registration registration;
    if (registry == NULL) {
        return 0;
    }
    memset(&registration, 0, sizeof(registration));
    registration.struct_size = sizeof(registration);
    registration.extra_count = 1U;
    registration.field_type_name = "BadProperty";
    registration.extras = bad;
    if (lu_schema_registry_register_field(registry, &registration, &error) !=
        LU_ERROR_INVALID_ARGUMENT) {
        lu_schema_registry_release(registry);
        return 0;
    }
    registration.struct_size = 0U;
    if (lu_schema_registry_register_field(registry, &registration, &error) !=
        LU_ERROR_INVALID_ARGUMENT) {
        lu_schema_registry_release(registry);
        return 0;
    }
    lu_schema_registry_release(registry);
    lu_schema_registry_release(NULL);
    return 1;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_registered_field() && test_bad_registration() ? 0 : 1;
}

#include <libuasset/libuasset_enum_object.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[1024];
    size_t pos;
} wire;

static void put_u8(wire* w, uint8_t value) { w->bytes[w->pos++] = value; }
static void put_u32(wire* w, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        w->bytes[w->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}
static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}
static void put_fstring(wire* w, const char* text) {
    const size_t length = strlen(text);
    put_u32(w, (uint32_t)(length + 1U));
    memcpy(w->bytes + w->pos, text, length);
    w->pos += length;
    w->bytes[w->pos++] = 0U;
}

static int build_enum_package(lu_package** out_package, int user_defined, int include_map) {
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object",
                           "/Script/Engine", "UserDefinedEnum", "Asset", "DisplayNameMap",
                           "MapProperty", "ExtraProp", "IntProperty", "NameProperty",
                           "StrProperty", "KeyOne"};
    uint32_t ni[15];
    size_t i = 0U;
    lu_error error;
    lu_package* package = NULL;
    uint32_t index = 0U;
    lu_import_info import;
    lu_export_info entry;
    wire stream;
    memset(&error, 0, sizeof(error));
    package = lu_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (lu_package_add_name(package, names[i], &ni[i], &error) != LU_OK) {
            goto fail;
        }
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[1];
    import.class_name.index = ni[2];
    import.object_name.index = user_defined ? ni[5] : ni[1];
    if (lu_package_add_import(package, &import, &index, &error) != LU_OK) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = user_defined ? ni[6] : ni[4];
    import.outer_index = -1;
    if (lu_package_add_import(package, &import, &index, &error) != LU_OK) {
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    if (include_map) {
        put_name(&stream, ni[8]); /* DisplayNameMap */
        put_name(&stream, ni[9]); /* MapProperty */
        put_u32(&stream, 2U);     /* two inner type nodes */
        put_name(&stream, ni[12]); /* NameProperty */
        put_u32(&stream, 0U);
        put_name(&stream, ni[13]); /* StrProperty */
        put_u32(&stream, 0U);
        put_u32(&stream, 25U); /* Size: removeCount + entriesCount + key + string */
        put_u8(&stream, 0U);   /* Flags */
        put_u32(&stream, 0U);  /* KeysToRemoveCount */
        put_u32(&stream, 1U);  /* entries count */
        put_name(&stream, ni[14]); /* KeyOne */
        put_fstring(&stream, "Disp");
    }
    put_name(&stream, ni[10]); /* ExtraProp */
    put_name(&stream, ni[11]); /* IntProperty */
    put_u32(&stream, 0U);
    put_u32(&stream, 4U);
    put_u8(&stream, 0U);
    put_u32(&stream, 3U);
    put_name(&stream, ni[0]); /* None terminator */
    const size_t script_end = stream.pos;
    put_u32(&stream, 0U); /* lazy marker without GUID */
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[7];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (lu_package_add_export(package, &entry, stream.bytes, stream.pos, &index, &error) !=
        LU_OK) {
        goto fail;
    }
    *out_package = package;
    return 1;
fail:
    lu_package_release(package);
    return 0;
}

static int test_user_defined_enum(void) {
    lu_package* package = NULL;
    lu_error error;
    lu_enum_object* object = NULL;
    lu_enum_object_info info;
    lu_string path;
    lu_enum_object_property_info prop;
    lu_property_lookup_key key;
    lu_property_lookup_result* result = NULL;
    lu_property_value* value = NULL;
    lu_value_node_info node;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, 1, 1)) {
        return 0;
    }
    if (lu_package_decode_enum_object(package, 0U, &object, &error) != LU_OK ||
        object == NULL) {
        fprintf(stderr, "enum decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (lu_enum_object_get_info(object, &info, &error) != LU_OK ||
        info.class_kind != LU_ENUM_OBJECT_USER_DEFINED ||
        info.family != LU_OBJECT_PAYLOAD_ENUM || info.property_count != 2U ||
        !info.has_script_block || info.has_lazy_guid || info.payload_size == 0U) {
        fprintf(stderr, "enum info mismatch\n");
        goto fail;
    }
    memset(&path, 0, sizeof(path));
    if (lu_enum_object_get_class_path(object, &path, &error) != LU_OK ||
        path.length != strlen("/Script/Engine.UserDefinedEnum") ||
        memcmp(path.data, "/Script/Engine.UserDefinedEnum", path.length) != 0) {
        fprintf(stderr, "enum class path mismatch\n");
        lu_string_release(&path);
        goto fail;
    }
    lu_string_release(&path);
    memset(&prop, 0, sizeof(prop));
    const uint32_t name_indices[2] = {8U, 10U};
    if (lu_enum_object_get_property(object, 0U, &prop, &error) != LU_OK ||
        prop.property_ordinal != 0U || prop.name.index != name_indices[0] ||
        !prop.has_value_bytes || prop.value_size != 25U ||
        lu_enum_object_get_property(object, 1U, &prop, &error) != LU_OK ||
        prop.property_ordinal != 1U || prop.name.index != name_indices[1] ||
        prop.value_size != 4U) {
        fprintf(stderr, "enum property descriptors mismatch\n");
        goto fail;
    }
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = LU_PROPERTY_KEY_HAS_NAME;
    key.name.index = name_indices[0];
    if (lu_enum_object_lookup_properties(package, object, &key, &result, &error) != LU_OK ||
        lu_property_lookup_result_count(result) != 1U) {
        fprintf(stderr, "enum lookup failed: %s\n", error.message);
        goto fail;
    }
    if (lu_property_lookup_result_decode_value(package, result, 0U, &value, &error) != LU_OK ||
        value == NULL) {
        fprintf(stderr, "enum map decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (lu_property_value_get_node(value, 0U, &node, &error) != LU_OK ||
        node.kind != LU_VALUE_MAP || node.element_count != 1U ||
        lu_property_value_node_count(value) < 3U) {
        fprintf(stderr, "enum map value mismatch kind=%u count=%u\n", node.kind,
                lu_property_value_node_count(value));
        goto fail;
    }
    lu_property_value_release(value);
    value = NULL;
    if (lu_enum_object_decode_property_value(package, object, 1U, &value, &error) != LU_OK ||
        value == NULL) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (lu_property_value_get_node(value, 0U, &node, &error) != LU_OK ||
        node.kind != LU_VALUE_INT32 || node.numeric.value.i32 != 3) {
        goto fail;
    }
    lu_property_value_release(value);
    value = NULL;
    key.name.index = 14U; /* absent name */
    lu_property_lookup_result_release(result);
    result = NULL;
    if (lu_enum_object_lookup_properties(package, object, &key, &result, &error) != LU_OK ||
        lu_property_lookup_result_count(result) != 0U) {
        goto fail;
    }
    if (lu_enum_object_property_count(NULL) != 0U ||
        lu_enum_object_get_property(object, 2U, &prop, &error) != LU_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    lu_property_lookup_result_release(result);
    lu_enum_object_release(object);
    lu_package_release(package);
    return 1;
fail:
    lu_property_value_release(value);
    lu_property_lookup_result_release(result);
    lu_enum_object_release(object);
    lu_package_release(package);
    return 0;
}

static int test_non_enum_refusal(void) {
    lu_package* package = NULL;
    lu_error error;
    lu_enum_object* object = (lu_enum_object*)(uintptr_t)1U;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, 0, 0)) {
        return 0;
    }
    if (lu_package_decode_enum_object(package, 0U, &object, &error) !=
            LU_ERROR_UNSUPPORTED_OPERATION ||
        object != (lu_enum_object*)(uintptr_t)1U) {
        fprintf(stderr, "non-enum refusal mismatch\n");
        lu_package_release(package);
        return 0;
    }
    lu_package_release(package);
    return 1;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_user_defined_enum() && test_non_enum_refusal() ? 0 : 1;
}

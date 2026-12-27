// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/enum_object.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[1024];
    size_t pos;
} wire;

enum {
    ENUM_CLASS_OBJECT = 0,
    ENUM_CLASS_USER_DEFINED = 1,
    ENUM_CLASS_ENUM = 2,
    MARKER_NO_GUID = 4,
    MARKER_WITH_GUID = 20,
    EXTRA_NATIVE_TAIL = 6
};

static const uint32_t GLazyGuidWords[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};

static void put_u8(wire* w, uint8_t value) {
    w->bytes[w->pos++] = value;
}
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

static int build_enum_package(uasset_package** out_package, int enum_class, int include_map,
                              int with_lazy_guid, size_t native_tail_bytes) {
    const char* names[] = {
        "None",           "/Script/CoreUObject", "Package",         "Class",
        "Object",         "/Script/Engine",      "UserDefinedEnum", "Asset",
        "DisplayNameMap", "MapProperty",         "ExtraProp",       "IntProperty",
        "NameProperty",   "StrProperty",         "KeyOne",          "Enum"};
    uint32_t ni[16];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uint32_t index = 0U;
    uasset_import_info import;
    uasset_export_info entry;
    wire stream;
    memset(&error, 0, sizeof(error));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (uasset_package_add_name(package, names[i], &ni[i], &error) != UASSET_OK) {
            goto fail;
        }
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[1];
    import.class_name.index = ni[2];
    import.object_name.index = enum_class == ENUM_CLASS_USER_DEFINED ? ni[5] : ni[1];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    import.class_name.index = ni[3];
    if (enum_class == ENUM_CLASS_USER_DEFINED) {
        import.object_name.index = ni[6];
    } else if (enum_class == ENUM_CLASS_ENUM) {
        import.object_name.index = ni[15];
    } else {
        import.object_name.index = ni[4];
    }
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    if (include_map) {
        put_name(&stream, ni[8]);  /* DisplayNameMap */
        put_name(&stream, ni[9]);  /* MapProperty */
        put_u32(&stream, 2U);      /* two inner type nodes */
        put_name(&stream, ni[12]); /* NameProperty */
        put_u32(&stream, 0U);
        put_name(&stream, ni[13]); /* StrProperty */
        put_u32(&stream, 0U);
        put_u32(&stream, 25U);     /* Size: removeCount + entriesCount + key + string */
        put_u8(&stream, 0U);       /* Flags */
        put_u32(&stream, 0U);      /* KeysToRemoveCount */
        put_u32(&stream, 1U);      /* entries count */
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
    put_u32(&stream, with_lazy_guid ? 1U : 0U);
    if (with_lazy_guid) {
        for (i = 0U; i < 4U; ++i) {
            put_u32(&stream, GLazyGuidWords[i]);
        }
    }
    for (i = 0U; i < native_tail_bytes; ++i) {
        put_u8(&stream, (uint8_t)(0xA5U ^ i));
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[7];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &index, &error) !=
        UASSET_OK) {
        goto fail;
    }
    *out_package = package;
    return 1;
fail:
    uasset_package_release(package);
    return 0;
}

static int test_user_defined_enum(void) {
    uasset_package* package = NULL;
    uasset_error error;
    uasset_enum_object* object = NULL;
    uasset_enum_object_info info;
    uasset_string path;
    uasset_enum_object_property_info prop;
    uasset_property_lookup_key key;
    uasset_property_lookup_result* result = NULL;
    uasset_property_value* value = NULL;
    uasset_value_node_info node;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, ENUM_CLASS_USER_DEFINED, 1, 0, 0)) {
        return 0;
    }
    if (uasset_package_decode_enum_object(package, 0U, &object, &error) != UASSET_OK ||
        object == NULL) {
        fprintf(stderr, "enum decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_enum_object_get_info(object, &info, &error) != UASSET_OK ||
        info.class_kind != UASSET_ENUM_OBJECT_USER_DEFINED ||
        info.family != UASSET_OBJECT_PAYLOAD_ENUM || info.property_count != 2U ||
        !info.has_script_block || info.has_lazy_guid || info.payload_size == 0U) {
        fprintf(stderr, "enum info mismatch\n");
        goto fail;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_enum_object_get_class_path(object, &path, &error) != UASSET_OK ||
        path.length != strlen("/Script/Engine.UserDefinedEnum") ||
        memcmp(path.data, "/Script/Engine.UserDefinedEnum", path.length) != 0) {
        fprintf(stderr, "enum class path mismatch\n");
        uasset_string_release(&path);
        goto fail;
    }
    uasset_string_release(&path);
    memset(&prop, 0, sizeof(prop));
    const uint32_t name_indices[2] = {8U, 10U};
    if (uasset_enum_object_get_property(object, 0U, &prop, &error) != UASSET_OK ||
        prop.property_ordinal != 0U || prop.name.index != name_indices[0] ||
        !prop.has_value_bytes || prop.value_size != 25U ||
        uasset_enum_object_get_property(object, 1U, &prop, &error) != UASSET_OK ||
        prop.property_ordinal != 1U || prop.name.index != name_indices[1] ||
        prop.value_size != 4U) {
        fprintf(stderr, "enum property descriptors mismatch\n");
        goto fail;
    }
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name.index = name_indices[0];
    if (uasset_enum_object_lookup_properties(package, object, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 1U) {
        fprintf(stderr, "enum lookup failed: %s\n", error.message);
        goto fail;
    }
    if (uasset_property_lookup_result_decode_value(package, result, 0U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        fprintf(stderr, "enum map decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_MAP || node.element_count != 1U ||
        uasset_property_value_node_count(value) < 3U) {
        fprintf(stderr, "enum map value mismatch kind=%u count=%u\n", node.kind,
                uasset_property_value_node_count(value));
        goto fail;
    }
    uasset_property_value_release(value);
    value = NULL;
    if (uasset_enum_object_decode_property_value(package, object, 1U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 3) {
        goto fail;
    }
    uasset_property_value_release(value);
    value = NULL;
    key.name.index = 14U; /* absent name */
    uasset_property_lookup_result_release(result);
    result = NULL;
    if (uasset_enum_object_lookup_properties(package, object, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 0U) {
        goto fail;
    }
    if (uasset_enum_object_property_count(NULL) != 0U ||
        uasset_enum_object_get_property(object, 2U, &prop, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    uasset_property_lookup_result_release(result);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_value_release(value);
    uasset_property_lookup_result_release(result);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 0;
}

static int test_non_enum_refusal(void) {
    uasset_package* package = NULL;
    uasset_error error;
    uasset_enum_object* object = (uasset_enum_object*)(uintptr_t)1U;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, ENUM_CLASS_OBJECT, 0, 0, 0)) {
        return 0;
    }
    if (uasset_package_decode_enum_object(package, 0U, &object, &error) !=
            UASSET_ERROR_UNSUPPORTED_OPERATION ||
        object != (uasset_enum_object*)(uintptr_t)1U) {
        fprintf(stderr, "non-enum refusal mismatch\n");
        uasset_package_release(package);
        return 0;
    }
    uasset_package_release(package);
    return 1;
}

static int test_core_enum_and_opaque_tail(void) {
    uasset_package* package = NULL;
    uasset_error error;
    uasset_enum_object* object = NULL;
    uasset_enum_object_info info;
    uasset_enum_object_property_info prop;
    uasset_property_lookup_key key;
    uasset_property_lookup_result* result = NULL;
    uasset_property_value* value = NULL;
    uasset_value_node_info node;
    uasset_string path;
    uasset_string name_text;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, ENUM_CLASS_ENUM, 0, 0, EXTRA_NATIVE_TAIL)) {
        return 0;
    }
    if (uasset_package_decode_enum_object(package, 0U, &object, &error) != UASSET_OK ||
        object == NULL) {
        fprintf(stderr, "core enum decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_enum_object_get_info(object, &info, &error) != UASSET_OK ||
        info.class_kind != UASSET_ENUM_OBJECT_ENUM || info.family != UASSET_OBJECT_PAYLOAD_ENUM ||
        info.property_count != 1U || info.has_script_block == 0U || info.has_lazy_marker == 0U ||
        info.has_lazy_guid != 0U || info.script_offset != 0U ||
        info.native_tail_offset != info.script_offset + info.script_size + MARKER_NO_GUID ||
        info.native_tail_size != EXTRA_NATIVE_TAIL ||
        info.payload_size != info.native_tail_offset + info.native_tail_size) {
        fprintf(stderr, "core enum info mismatch\n");
        goto fail;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_enum_object_get_class_path(object, &path, &error) != UASSET_OK ||
        path.length != strlen("/Script/CoreUObject.Enum") ||
        memcmp(path.data, "/Script/CoreUObject.Enum", path.length) != 0) {
        fprintf(stderr, "core enum class path mismatch\n");
        uasset_string_release(&path);
        goto fail;
    }
    uasset_string_release(&path);
    memset(&prop, 0, sizeof(prop));
    if (uasset_enum_object_get_property(object, 0U, &prop, &error) != UASSET_OK ||
        prop.declared_size != 4 || prop.array_index != 0 || prop.has_array_index != 0U ||
        prop.has_value_bytes == 0U || prop.value_size != 4U ||
        prop.tag_offset < info.script_offset ||
        prop.tag_offset + prop.tag_size > info.script_offset + info.script_size ||
        prop.value_offset != prop.tag_offset + prop.tag_size ||
        prop.value_offset + prop.value_size > info.script_offset + info.script_size) {
        fprintf(stderr, "core enum property metadata mismatch\n");
        goto fail;
    }
    memset(&name_text, 0, sizeof(name_text));
    if (uasset_package_resolve_name(package, prop.name, &name_text, &error) != UASSET_OK ||
        name_text.length != strlen("ExtraProp") ||
        memcmp(name_text.data, "ExtraProp", name_text.length) != 0) {
        fprintf(stderr, "core enum property name mismatch\n");
        uasset_string_release(&name_text);
        goto fail;
    }
    uasset_string_release(&name_text);
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name = prop.name;
    if (uasset_enum_object_lookup_properties(package, object, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 1U) {
        fprintf(stderr, "core enum lookup failed: %s\n", error.message);
        goto fail;
    }
    uasset_property_lookup_result_release(result);
    result = NULL;
    if (uasset_enum_object_decode_property_value(package, object, 0U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        fprintf(stderr, "core enum value decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 3) {
        fprintf(stderr, "core enum value mismatch\n");
        goto fail;
    }
    uasset_property_value_release(value);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_lookup_result_release(result);
    uasset_property_value_release(value);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 0;
}

static int test_user_defined_lazy_guid_and_native_tail(void) {
    uasset_package* package = NULL;
    uasset_error error;
    uasset_enum_object* object = NULL;
    uasset_enum_object_info info;
    uasset_property_value* value = NULL;
    uasset_value_node_info node;
    size_t word = 0U;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, ENUM_CLASS_USER_DEFINED, 1, 1, EXTRA_NATIVE_TAIL)) {
        return 0;
    }
    if (uasset_package_decode_enum_object(package, 0U, &object, &error) != UASSET_OK ||
        object == NULL) {
        fprintf(stderr, "lazy enum decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_enum_object_get_info(object, &info, &error) != UASSET_OK ||
        info.class_kind != UASSET_ENUM_OBJECT_USER_DEFINED ||
        info.family != UASSET_OBJECT_PAYLOAD_ENUM || info.property_count != 2U ||
        info.has_lazy_marker == 0U || info.has_lazy_guid == 0U ||
        info.native_tail_offset != info.script_offset + info.script_size + MARKER_WITH_GUID ||
        info.native_tail_size != EXTRA_NATIVE_TAIL ||
        info.payload_size != info.native_tail_offset + info.native_tail_size) {
        fprintf(stderr, "lazy enum info mismatch\n");
        goto fail;
    }
    for (word = 0U; word < 4U; ++word) {
        if (info.lazy_guid_words[word] != GLazyGuidWords[word]) {
            fprintf(stderr, "lazy enum guid word mismatch\n");
            goto fail;
        }
    }
    if (uasset_enum_object_decode_property_value(package, object, 0U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        fprintf(stderr, "lazy enum map decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_MAP || node.element_count != 1U) {
        fprintf(stderr, "lazy enum map mismatch\n");
        goto fail;
    }
    uasset_property_value_release(value);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_value_release(value);
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 0;
}

static int test_argument_and_output_invariants(void) {
    uasset_package* package = NULL;
    uasset_error error;
    uasset_enum_object* object = NULL;
    uasset_enum_object* object_sentinel = (uasset_enum_object*)(uintptr_t)1U;
    uasset_enum_object_info info;
    uasset_enum_object_property_info prop;
    uasset_property_lookup_result* result_sentinel = (uasset_property_lookup_result*)(uintptr_t)1U;
    uasset_property_value* value_sentinel = (uasset_property_value*)(uintptr_t)1U;
    memset(&error, 0, sizeof(error));
    if (!build_enum_package(&package, ENUM_CLASS_USER_DEFINED, 0, 0, 0)) {
        return 0;
    }
    if (uasset_package_decode_enum_object(NULL, 0U, &object_sentinel, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        object_sentinel != (uasset_enum_object*)(uintptr_t)1U) {
        goto fail;
    }
    object_sentinel = (uasset_enum_object*)(uintptr_t)1U;
    if (uasset_package_decode_enum_object(package, 1U, &object_sentinel, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        object_sentinel != (uasset_enum_object*)(uintptr_t)1U) {
        goto fail;
    }
    if (uasset_package_decode_enum_object(package, 0U, &object, &error) != UASSET_OK ||
        object == NULL) {
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    info.struct_size = 0x1234U;
    if (uasset_enum_object_get_info(NULL, &info, &error) != UASSET_ERROR_INVALID_ARGUMENT ||
        info.struct_size != 0x1234U) {
        goto fail;
    }
    if (uasset_enum_object_get_info(object, NULL, &error) != UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    memset(&prop, 0, sizeof(prop));
    prop.property_ordinal = 77U;
    if (uasset_enum_object_get_property(object, 1U, &prop, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        prop.property_ordinal != 77U) {
        goto fail;
    }
    if (uasset_enum_object_get_property(object, 0U, NULL, &error) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    if (uasset_enum_object_get_class_path(object, NULL, &error) != UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    if (uasset_enum_object_lookup_properties(package, object, NULL, &result_sentinel, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result_sentinel != (uasset_property_lookup_result*)(uintptr_t)1U) {
        goto fail;
    }
    if (uasset_enum_object_decode_property_value(package, object, 1U, &value_sentinel, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        value_sentinel != (uasset_property_value*)(uintptr_t)1U) {
        goto fail;
    }
    if (uasset_enum_object_decode_property_value(NULL, object, 0U, &value_sentinel, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        value_sentinel != (uasset_property_value*)(uintptr_t)1U) {
        goto fail;
    }
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 1;
fail:
    uasset_enum_object_release(object);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_user_defined_enum() && test_non_enum_refusal() &&
                   test_core_enum_and_opaque_tail() &&
                   test_user_defined_lazy_guid_and_native_tail() &&
                   test_argument_and_output_invariants()
               ? 0
               : 1;
}

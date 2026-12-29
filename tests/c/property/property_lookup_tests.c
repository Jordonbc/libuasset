// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/property_lookup.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[1024];
    size_t pos;
} wire;

static void put_u32(wire* w, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        w->bytes[w->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}
static void put_u8(wire* w, uint8_t value) {
    w->bytes[w->pos++] = value;
}
static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}

static void put_fstring(wire* w, const char* text) {
    const size_t length = strlen(text);
    const uint32_t stored = (uint32_t)(length + 1U);
    put_u32(w, stored);
    memcpy(w->bytes + w->pos, text, length);
    w->pos += length;
    w->bytes[w->pos++] = 0U;
}

static const uint8_t GGuid[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                                  0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x00};

static void put_guid(wire* w, const uint8_t guid[16]) {
    memcpy(w->bytes + w->pos, guid, 16U);
    w->pos += 16U;
}

/* Modern tag helper with optional array index/property guid. */
static void tag_int(wire* w, uint32_t name, uint32_t type, int32_t value, uint8_t flags,
                    int32_t array_index, const uint8_t* guid) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U); /* type tree inner count */
    put_u32(w, 4U); /* Size */
    put_u8(w, flags);
    if ((flags & 1U) != 0U) {
        put_u32(w, (uint32_t)array_index);
    }
    if ((flags & 2U) != 0U) {
        put_guid(w, guid);
    }
    put_u32(w, (uint32_t)value);
}

static void tag_str(wire* w, uint32_t name, uint32_t type, const char* value, uint8_t flags,
                    const uint8_t* guid) {
    wire tmp;
    tmp.pos = 0U;
    put_fstring(&tmp, value);
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U);
    put_u32(w, (uint32_t)tmp.pos);
    put_u8(w, flags);
    if ((flags & 2U) != 0U) {
        put_guid(w, guid);
    }
    memcpy(w->bytes + w->pos, tmp.bytes, tmp.pos);
    w->pos += tmp.pos;
}

static int test_lookup(void) {
    const char* names[] = {"None",       "/Script/CoreUObject", "Package",     "Class", "Object",
                           "Asset",      "IntProperty",         "StrProperty", "PropA", "PropB",
                           "MissingProp"};
    uint32_t ni[11];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uasset_import_info import;
    uint32_t index = 0U;
    wire stream;
    uasset_export_info entry;
    uasset_property_lookup_key key;
    uasset_property_lookup_result* result = NULL;
    uasset_property_lookup_match match;
    uasset_property_value* value = NULL;
    uasset_value_node_info node;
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
    import.object_name.index = ni[1];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 0U) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = ni[4];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 1U) {
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U); /* root class control */
    tag_int(&stream, ni[8], ni[6], 7, 1U, 2, NULL);
    tag_str(&stream, ni[9], ni[7], "Hi", 2U, GGuid);
    tag_int(&stream, ni[8], ni[6], 9, 0U, 0, NULL);
    put_name(&stream, 0U); /* None */
    const size_t script_end = stream.pos;
    put_u32(&stream, 0U); /* lazy marker */
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[5];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &index, &error) !=
            UASSET_OK ||
        index != 0U) {
        goto fail;
    }
    /* Second export with empty script range (0/0) and opaque payload. */
    {
        uint8_t opaque = 0x5AU;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = ni[5];
        entry.first_export_dependency = -1;
        if (uasset_package_add_export(package, &entry, &opaque, 1U, &index, &error) != UASSET_OK ||
            index != 1U) {
            goto fail;
        }
    }

    /* Lookup by name: two PropA tags with differing array indices. */
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name.index = ni[8];
    if (uasset_package_lookup_export_properties(package, 0U, &key, &result, &error) != UASSET_OK) {
        fprintf(stderr, "lookup PropA failed: %s\n", error.message);
        goto fail;
    }
    if (uasset_property_lookup_result_count(result) != 2U) {
        goto fail;
    }
    memset(&match, 0, sizeof(match));
    if (uasset_property_lookup_result_get(result, 0U, &match, &error) != UASSET_OK ||
        match.property_ordinal != 0U || match.array_index != 2 || !match.has_array_index ||
        !match.ambiguous || match.duplicate_name || match.name.index != (int32_t)ni[8] ||
        match.root_type.index != (int32_t)ni[6] || !match.has_value_bytes ||
        match.value_size != 4U) {
        fprintf(stderr, "match0 mismatch\n");
        goto fail;
    }
    memset(&match, 0, sizeof(match));
    if (uasset_property_lookup_result_get(result, 1U, &match, &error) != UASSET_OK ||
        match.property_ordinal != 2U || match.array_index != 0 || match.has_array_index ||
        !match.ambiguous || match.duplicate_name) {
        fprintf(stderr, "match1 mismatch\n");
        goto fail;
    }
    /* Decode first matched PropA semantic value (int32 7). */
    if (uasset_property_lookup_result_decode_value(package, result, 0U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        fprintf(stderr, "decode value failed: %s\n", error.message);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 7) {
        fprintf(stderr, "decoded PropA value mismatch\n");
        goto fail;
    }
    uasset_property_value_release(value);
    value = NULL;
    uasset_property_lookup_result_release(result);
    result = NULL;

    /* Lookup by name + array_index selects one match. */
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME | UASSET_PROPERTY_KEY_HAS_ARRAY_INDEX;
    key.array_index = 2;
    if (uasset_package_lookup_export_properties(package, 0U, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 1U) {
        goto fail;
    }
    uasset_property_lookup_result_release(result);
    result = NULL;

    /* Lookup by PropertyGuid selects PropB and decodes its string value. */
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_PROPERTY_GUID;
    memcpy(key.property_guid, GGuid, 16U);
    if (uasset_package_lookup_export_properties(package, 0U, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 1U) {
        goto fail;
    }
    memset(&match, 0, sizeof(match));
    if (uasset_property_lookup_result_get(result, 0U, &match, &error) != UASSET_OK ||
        match.property_ordinal != 1U || !match.has_property_guid || match.ambiguous ||
        match.name.index != (int32_t)ni[9] || match.root_type.index != (int32_t)ni[7]) {
        goto fail;
    }
    if (uasset_property_lookup_result_decode_value(package, result, 0U, &value, &error) !=
            UASSET_OK ||
        value == NULL) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_FSTRING) {
        goto fail;
    }
    uasset_property_value_release(value);
    value = NULL;
    uasset_property_lookup_result_release(result);
    result = NULL;

    /* Absent property returns empty result. */
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name.index = ni[10];
    if (uasset_package_lookup_export_properties(package, 0U, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 0U) {
        goto fail;
    }
    uasset_property_lookup_result_release(result);
    result = NULL;

    /* Export with no script block returns empty result. */
    key.name.index = ni[8];
    if (uasset_package_lookup_export_properties(package, 1U, &key, &result, &error) != UASSET_OK ||
        uasset_property_lookup_result_count(result) != 0U) {
        goto fail;
    }
    uasset_property_lookup_result_release(result);
    result = NULL;

    /* Invalid key and malformed output checks. */
    key.flags = 0U;
    const uasset_property_lookup_result* sentinel = result;
    result = (uasset_property_lookup_result*)(uintptr_t)1U;
    if (uasset_package_lookup_export_properties(package, 0U, &key, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_lookup_result*)(uintptr_t)1U) {
        result = NULL;
        goto fail;
    }
    result = NULL;
    (void)sentinel;
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_value_release(value);
    uasset_property_lookup_result_release(result);
    uasset_package_release(package);
    return 0;
}

static int test_malformed_stream(void) {
    const char* names[] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object",
                           "Asset", "IntProperty",         "PropA"};
    uint32_t ni[8];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uasset_import_info import;
    uint32_t index = 0U;
    wire stream;
    uasset_export_info entry;
    uasset_property_lookup_key key;
    uasset_property_lookup_result* result = NULL;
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
    import.object_name.index = ni[1];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = ni[4];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    /* Tag claims size 4 but stream ends before value and terminator. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    put_name(&stream, ni[7]);
    put_name(&stream, ni[6]);
    put_u32(&stream, 0U);
    put_u32(&stream, 4U);
    put_u8(&stream, 0U);
    put_u32(&stream, 1U);
    const size_t script_end = stream.pos;
    put_u32(&stream, 0U);
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[5];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &index, &error) !=
        UASSET_OK) {
        goto fail;
    }
    memset(&key, 0, sizeof(key));
    key.struct_size = sizeof(key);
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name.index = ni[7];
    result = (uasset_property_lookup_result*)(uintptr_t)1U;
    const uasset_status malformed_status =
        uasset_package_lookup_export_properties(package, 0U, &key, &result, &error);
    if (malformed_status != UASSET_ERROR_MALFORMED_STRUCTURE ||
        result != (uasset_property_lookup_result*)(uintptr_t)1U) {
        fprintf(stderr, "malformed stream status=%d result=%p\n", (int)malformed_status,
                (void*)result);
        result = NULL;
        goto fail;
    }
    result = NULL;
    uasset_package_release(package);
    return 1;
fail:
    uasset_property_lookup_result_release(result);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_lookup() && test_malformed_stream() ? 0 : 1;
}

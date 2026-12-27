// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

enum test_name {
    N_NONE = 0,
    N_INT_PROPERTY,
    N_BOOL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_MAP_PROPERTY,
    N_ENUM_PROPERTY,
    N_FIELDPATH_PROPERTY,
    N_VERSE_CLASS_PROPERTY,
    N_SOFT_CLASS_PROPERTY,
    N_UNKNOWN_PROPERTY,
    N_FIELD_A,
    N_FIELD_B,
    N_KEY_ONE,
    N_KEY_TWO,
    N_REP_NOTIFY,
    N_FIELD_CLASS,
    N_INNER_FIELD,
    N_MAP_KEY_FIELD,
    N_MAP_VALUE_FIELD,
    N_UNDERLYING_FIELD,
    N_NAME_COUNT
};

static const char* const GNames[N_NAME_COUNT] = {
    [N_NONE] = "None",
    [N_INT_PROPERTY] = "IntProperty",
    [N_BOOL_PROPERTY] = "BoolProperty",
    [N_STRUCT_PROPERTY] = "StructProperty",
    [N_ARRAY_PROPERTY] = "ArrayProperty",
    [N_MAP_PROPERTY] = "MapProperty",
    [N_ENUM_PROPERTY] = "EnumProperty",
    [N_FIELDPATH_PROPERTY] = "FieldPathProperty",
    [N_VERSE_CLASS_PROPERTY] = "VerseClassProperty",
    [N_SOFT_CLASS_PROPERTY] = "SoftClassProperty",
    [N_UNKNOWN_PROPERTY] = "UnknownProperty",
    [N_FIELD_A] = "FieldA",
    [N_FIELD_B] = "FieldB",
    [N_KEY_ONE] = "KeyOne",
    [N_KEY_TWO] = "KeyTwo",
    [N_REP_NOTIFY] = "RepNotify",
    [N_FIELD_CLASS] = "FieldClass",
    [N_INNER_FIELD] = "InnerField",
    [N_MAP_KEY_FIELD] = "MapKeyField",
    [N_MAP_VALUE_FIELD] = "MapValueField",
    [N_UNDERLYING_FIELD] = "UnderlyingField",
};

enum wire_size {
    WIRE_BYTES = 8192,
    WIRE_U16_SIZE = 2,
    WIRE_U32_SIZE = 4,
    WIRE_U64_SIZE = 8,
    WIRE_NAME_SIZE = 8,
    WIRE_FIELD_PREFIX_SIZE = 16,
    WIRE_FPROPERTY_SIZE = 27,
    WIRE_MIN_FIELD_SIZE = 51,
    WIRE_BOOL_LAYOUT_SIZE = 6,
    WIRE_FIELD_FLAGS_DUMMY = 0x01020304U,
    WIRE_IMPORT_COUNT = 2,
    WIRE_CLASS_IMPORT_COUNT = 2,
    WIRE_EXPORT_COUNT = 1,
    WIRE_PAD_BYTES = 64,
    MAX_DEPTH_ACCEPTED = 64,
    MAX_DEPTH_REJECTED = 65
};

typedef struct test_wire {
    uint8_t bytes[WIRE_BYTES];
    size_t pos;
    int overflow;
} test_wire;

static int GFailures;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        if (!(value)) {                                                                            \
            fprintf(stderr, "schema list line %d: %s\n", __LINE__, #value);                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

/** Initializes one caller-owned hand-authored wire buffer. */
static inline void wire_init(test_wire* wire) {
    memset(wire, 0, sizeof(*wire));
}

/** Appends raw bytes, recording overflow instead of writing out of bounds. */
static inline void wire_bytes(test_wire* wire, const void* data, size_t size) {
    if (wire->overflow != 0 || size > sizeof(wire->bytes) - wire->pos) {
        wire->overflow = 1;
        return;
    }
    if (size != 0U) {
        memcpy(wire->bytes + wire->pos, data, size);
        wire->pos += size;
    }
}

/** Appends one byte. */
static inline void wire_u8(test_wire* wire, uint8_t value) {
    wire_bytes(wire, &value, 1U);
}

/** Appends zero padding so a negative test reaches the intended validation. */
static inline void wire_pad(test_wire* wire, size_t count) {
    for (size_t i = 0U; i < count; ++i) {
        wire_u8(wire, 0U);
    }
}

/** Appends one little-endian uint16 word. */
static inline void wire_u16(test_wire* wire, uint16_t value) {
    const uint8_t bytes[WIRE_U16_SIZE] = {(uint8_t)(value & 0xFFU),
                                          (uint8_t)((value >> 8U) & 0xFFU)};
    wire_bytes(wire, bytes, sizeof(bytes));
}

/** Appends one little-endian uint32 word. */
static inline void wire_u32(test_wire* wire, uint32_t value) {
    const uint8_t bytes[WIRE_U32_SIZE] = {
        (uint8_t)(value & 0xFFU), (uint8_t)((value >> 8U) & 0xFFU),
        (uint8_t)((value >> 16U) & 0xFFU), (uint8_t)((value >> 24U) & 0xFFU)};
    wire_bytes(wire, bytes, sizeof(bytes));
}

/** Appends one little-endian uint64 word. */
static inline void wire_u64(test_wire* wire, uint64_t value) {
    wire_u32(wire, (uint32_t)(value & 0xFFFFFFFFULL));
    wire_u32(wire, (uint32_t)(value >> 32U));
}

/** Appends one FName reference (index, number). */
static inline void wire_name(test_wire* wire, uint32_t index, int32_t number) {
    wire_u32(wire, index);
    wire_u32(wire, (uint32_t)number);
}

/** Appends a nonempty ANSI FString with its NUL terminator. */
static inline void wire_fstring_raw(test_wire* wire, const uint8_t* data, size_t length) {
    wire_u32(wire, (uint32_t)(length + 1U));
    wire_bytes(wire, data, length);
    wire_u8(wire, 0U);
}

/** Appends a NUL-terminated ASCII FString. */
static inline void wire_fstring(test_wire* wire, const char* text) {
    wire_fstring_raw(wire, (const uint8_t*)text, strlen(text));
}

/** Appends the FField base fields used by the synthetic fixtures. */
static inline void wire_ffield(test_wire* wire, uint32_t name, uint32_t metadata_present) {
    wire_name(wire, name, 0);
    wire_u32(wire, 0U);
    wire_u32(wire, metadata_present);
}

/** Appends the 27-byte FProperty base fields. */
static inline void wire_fproperty(test_wire* wire, int32_t array_dim, int32_t element_size,
                                  uint64_t property_flags, uint16_t default_rep_index,
                                  uint32_t rep_notify, uint8_t replication_condition) {
    wire_u32(wire, (uint32_t)array_dim);
    wire_u32(wire, (uint32_t)element_size);
    wire_u64(wire, property_flags);
    wire_u16(wire, default_rep_index);
    wire_name(wire, rep_notify, 0);
    wire_u8(wire, replication_condition);
}

/** Appends a minimal field body with no metadata and standard defaults. */
static inline void wire_minimal_body(test_wire* wire, uint32_t name, int32_t element_size) {
    wire_ffield(wire, name, 0U);
    wire_fproperty(wire, 1, element_size, 0U, 0U, N_NONE, 0U);
}

/** Appends one full minimal field entry (type FName plus body). */
static inline void wire_minimal_field(test_wire* wire, uint32_t type_name, uint32_t field_name,
                                      int32_t element_size) {
    wire_name(wire, type_name, 0);
    wire_minimal_body(wire, field_name, element_size);
}

/** Appends a metadata map pair (FName key plus FString value). */
static inline void wire_metadata_pair(test_wire* wire, uint32_t key, const char* value) {
    wire_name(wire, key, 0);
    wire_fstring(wire, value);
}

/** Creates the synthetic package with names, imports and one export. */
static inline uasset_package* make_package(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return NULL;
    }
    uint32_t index = 0U;
    for (uint32_t i = (uint32_t)N_INT_PROPERTY; i < (uint32_t)N_NAME_COUNT; ++i) {
        CHECK(uasset_package_add_name(package, GNames[i], &index, NULL) == UASSET_OK);
        CHECK(index == i);
    }
    for (uint32_t i = 0U; i < (uint32_t)WIRE_IMPORT_COUNT; ++i) {
        uasset_import_info import = {0};
        import.class_package.index = N_FIELD_A;
        import.class_name.index = N_FIELD_A;
        import.object_name.index = N_FIELD_A;
        import.outer_index = 0;
        CHECK(uasset_package_add_import(package, &import, &index, NULL) == UASSET_OK);
        CHECK(index == i);
    }
    int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(package, &class_index, NULL) == UASSET_OK);
    uasset_export_info info = {0};
    info.class_index = class_index;
    info.object_name.index = N_FIELD_A;
    info.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package, &info, NULL, 0U, &index, NULL) == UASSET_OK);
    CHECK(index == 0U);
    return package;
}

/** Decodes a golden wire buffer and checks success plus exact consumption. */
static inline uasset_schema_list* decode_ok(const uasset_package* package, const test_wire* wire) {
    uasset_schema_list* list = NULL;
    size_t consumed = 0U;
    uasset_error error = {0};
    CHECK(wire->overflow == 0);
    CHECK(uasset_package_decode_schema_list(package, wire->bytes, wire->pos, 1U, &list, &consumed,
                                            &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(consumed == wire->pos);
    CHECK(list != NULL);
    return list;
}

/** Verifies a decode failure leaves both caller outputs untouched. */
static inline void expect_decode_fail(const uasset_package* package, const test_wire* wire,
                                      uint8_t editor_metadata, uasset_status expected) {
    uasset_schema_list* sentinel = (uasset_schema_list*)(uintptr_t)1U;
    uasset_schema_list* out_list = sentinel;
    size_t out_consumed = SIZE_MAX;
    uasset_error error = {0};
    CHECK(wire->overflow == 0);
    const uasset_status status = uasset_package_decode_schema_list(
        package, wire->bytes, wire->pos, editor_metadata, &out_list, &out_consumed, &error);
    CHECK(status == expected);
    CHECK(error.code == expected);
    CHECK(out_list == sentinel);
    CHECK(out_consumed == SIZE_MAX);
}

/** Fetches one node and checks its struct size and error state. */
static inline uasset_schema_node_info get_node_checked(const uasset_schema_list* list,
                                                       uint32_t index) {
    uasset_schema_node_info info = {0};
    uasset_error error = {0};
    CHECK(uasset_schema_list_get_node(list, index, &info, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(info.struct_size == sizeof(uasset_schema_node_info));
    return info;
}

/** Checks a metadata node's owned string value and releases it. */
static inline void check_metadata_text(const uasset_schema_list* list, uint32_t index,
                                       const char* expected) {
    uasset_string value = {0};
    uasset_error error = {0};
    CHECK(uasset_schema_list_get_metadata_value(list, index, &value, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(value.data != NULL);
    CHECK(value.length == strlen(expected));
    if (value.data != NULL && value.length == strlen(expected)) {
        CHECK(memcmp(value.data, expected, value.length) == 0);
    }
    uasset_string_release(&value);
}

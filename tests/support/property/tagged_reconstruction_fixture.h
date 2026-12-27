// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TAGGED_RECONSTRUCTION_FIXTURE_H
#define LIBUASSET_TAGGED_RECONSTRUCTION_FIXTURE_H

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged_edit.h>

#include <string.h>

enum recon_name {
    RE_NONE,
    RE_CORE,
    RE_PACKAGE,
    RE_CLASS,
    RE_OBJECT,
    RE_ASSET,
    RE_TEXTS,
    RE_ARRAY,
    RE_OPTIONAL,
    RE_STRING,
    RE_SIBLING,
    RE_INT,
    RE_LATER,
    RE_UNKNOWN,
    RE_NAME
};

enum {
    RE_CAPACITY = 768,
    RE_WORD_BYTES = 4,
    RE_NAME_BYTES = 8,
    RE_ARITY_ONE = 1,
    RE_NO_CHILDREN = 0,
    RE_ROOT_CONTROL = 0,
    RE_FLAG_STANDARD = 0,
    RE_FLAG_EXTENSION = 0x04,
    RE_ARRAY_ITEMS = 2,
    RE_PRESENT = 1,
    RE_UNSET = 0,
    RE_SIBLING_BITS = 0x01234567,
    RE_GUID_WORDS = 4
};

typedef struct recon_bytes {
    uint8_t data[RE_CAPACITY];
    size_t size;
    size_t script_end;
} recon_bytes;

/** Independent unsigned-word fixture encoding in the requested byte order. */
static inline void re_word(recon_bytes* out, uint32_t word, int swapped) {
    for (uint32_t index = 0; index < RE_WORD_BYTES; ++index) {
        const uint32_t byte = swapped ? RE_WORD_BYTES - 1U - index : index;
        out->data[out->size++] = (uint8_t)(word >> (8U * byte));
    }
}

/** Independent wire FName with a zero instance number. */
static inline void re_name(recon_bytes* out, uint32_t name, int swapped) {
    re_word(out, name, swapped);
    re_word(out, 0U, swapped);
}

/** Modern complete-type-name node. */
static inline void re_type(recon_bytes* out, uint32_t name, uint32_t children, int swapped) {
    re_name(out, name, swapped);
    re_word(out, children, swapped);
}

/** Array<Optional<Array<FString>>> with one present element and one unset. */
static inline recon_bytes re_nested_value(const char* text, int swapped) {
    recon_bytes wire = {{0}, 0, 0};
    const size_t extent = strlen(text) + 1U;
    re_word(&wire, RE_ARRAY_ITEMS, swapped);
    re_word(&wire, RE_PRESENT, swapped);
    re_word(&wire, RE_ARITY_ONE, swapped);
    re_word(&wire, (uint32_t)extent, swapped);
    memcpy(wire.data + wire.size, text, extent);
    wire.size += extent;
    re_word(&wire, RE_UNSET, swapped);
    return wire;
}

/** Array<FName> with one named element. */
static inline recon_bytes re_name_value(uint32_t index, int swapped) {
    recon_bytes wire = {{0}, 0, 0};
    re_word(&wire, RE_ARITY_ONE, swapped);
    re_name(&wire, index, swapped);
    return wire;
}

/** Independent whole export: one target, one sibling, None and a nonzero lazy GUID. */
static inline recon_bytes re_export(const recon_bytes* value, int swapped, int names,
                                    uint32_t sibling_type, uint8_t flags, int opaque_tail) {
    static const uint32_t guid[RE_GUID_WORDS] = {0x01234567U, 0x12345678U, 0x23456789U,
                                                 0x34567890U};
    recon_bytes wire = {{0}, 0, 0};
    wire.data[wire.size++] = RE_ROOT_CONTROL;
    re_name(&wire, RE_TEXTS, swapped);
    re_type(&wire, RE_ARRAY, RE_ARITY_ONE, swapped);
    if (names) {
        re_type(&wire, RE_NAME, RE_NO_CHILDREN, swapped);
    } else {
        re_type(&wire, RE_OPTIONAL, RE_ARITY_ONE, swapped);
        re_type(&wire, RE_ARRAY, RE_ARITY_ONE, swapped);
        re_type(&wire, RE_STRING, RE_NO_CHILDREN, swapped);
    }
    re_word(&wire, (uint32_t)value->size, swapped);
    wire.data[wire.size++] = flags;
    if ((flags & RE_FLAG_EXTENSION) != 0) {
        wire.data[wire.size++] = 0; /* An inert extension is still outside this slice. */
    }
    memcpy(wire.data + wire.size, value->data, value->size);
    wire.size += value->size;
    re_name(&wire, RE_SIBLING, swapped);
    re_type(&wire, sibling_type, RE_NO_CHILDREN, swapped);
    re_word(&wire, RE_WORD_BYTES, swapped);
    wire.data[wire.size++] = RE_FLAG_STANDARD;
    re_word(&wire, RE_SIBLING_BITS, swapped);
    re_name(&wire, RE_NONE, swapped);
    wire.script_end = wire.size;
    re_word(&wire, RE_PRESENT, swapped);
    for (size_t index = 0; index < RE_GUID_WORDS; ++index) {
        re_word(&wire, guid[index], swapped);
    }
    if (opaque_tail) {
        wire.data[wire.size++] = 0x7d;
    }
    return wire;
}

/** Add stable public names, import chain and one or two exports to a fresh package. */
static inline uasset_status re_add_exports(uasset_package* package, const recon_bytes* first,
                                           const uint8_t* later, size_t later_size) {
    static const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package",          "Class",       "Object",  "Asset",
        "Texts", "ArrayProperty",       "OptionalProperty", "StrProperty", "Sibling", "IntProperty",
        "Later", "UnknownProperty",     "NameProperty"};
    uint32_t index = 0;
    for (uint32_t item = RE_CORE; item <= RE_NAME; ++item) {
        const uasset_status status = uasset_package_add_name(package, names[item], &index, NULL);
        if (status != UASSET_OK || index != item) {
            return status != UASSET_OK ? status : UASSET_ERROR_INTERNAL;
        }
    }
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = RE_CORE;
    import.class_name.index = RE_PACKAGE;
    import.object_name.index = RE_CORE;
    uasset_status status = uasset_package_add_import(package, &import, &index, NULL);
    if (status != UASSET_OK) {
        return status;
    }
    import.class_name.index = RE_CLASS;
    import.outer_index = -1;
    import.object_name.index = RE_OBJECT;
    status = uasset_package_add_import(package, &import, &index, NULL);
    if (status != UASSET_OK) {
        return status;
    }
    uasset_export_info item;
    memset(&item, 0, sizeof(item));
    item.class_index = -2;
    item.object_name.index = RE_ASSET;
    item.first_export_dependency = -1;
    item.script_serialization_end_offset = (int64_t)first->script_end;
    status = uasset_package_add_export(package, &item, first->data, first->size, &index, NULL);
    if (status != UASSET_OK || later == NULL) {
        return status;
    }
    item.object_name.index = RE_LATER;
    item.script_serialization_end_offset = 0;
    return uasset_package_add_export(package, &item, later, later_size, &index, NULL);
}

#endif

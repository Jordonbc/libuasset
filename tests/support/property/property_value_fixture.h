// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_PROPERTY_VALUE_FIXTURE_H
#define LIBUASSET_PROPERTY_VALUE_FIXTURE_H

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum pv_fixed_name {
    PV_NONE = 0,
    PV_CORE = 1,
    PV_PACKAGE = 2,
    PV_CLASS = 3,
    PV_OBJECT = 4,
    PV_ASSET = 5,
    PV_FIRST = 6
};

typedef struct pv_type_node {
    uint32_t name;
    uint32_t children;
} pv_type_node;

typedef struct pv_package {
    uasset_package* package;
    uint8_t* payload;
    size_t payload_size;
    uasset_tagged_stream_range range;
} pv_package;

static const uasset_custom_version_key pv_fortnite_key = {0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                          0x0deac7d6U};
static const uasset_custom_version_key pv_editor_key = {0xe4b068edU, 0xf49442e9U, 0xa231da0bU,
                                                        0x2e46bb41U};

static inline size_t pv_word(uint8_t* out, size_t pos, uint32_t word) {
    for (uint32_t index = 0; index < 4U; ++index) {
        out[pos + index] = (uint8_t)(word >> (8U * index));
    }
    return pos + 4U;
}

static inline size_t pv_u64(uint8_t* out, size_t pos, uint64_t value) {
    for (uint32_t index = 0; index < 8U; ++index) {
        out[pos + index] = (uint8_t)(value >> (8U * index));
    }
    return pos + 8U;
}

static inline size_t pv_double(uint8_t* out, size_t pos, double value) {
    uint64_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return pv_u64(out, pos, bits);
}

static inline size_t pv_float(uint8_t* out, size_t pos, float value) {
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return pv_word(out, pos, bits);
}

static inline size_t pv_name(uint8_t* out, size_t pos, uint32_t name) {
    pos = pv_word(out, pos, name);
    return pv_word(out, pos, 0U);
}

static inline size_t pv_fstring_ansi(uint8_t* out, size_t pos, const char* text) {
    const size_t length = strlen(text);
    pos = pv_word(out, pos, (uint32_t)(length + 1U));
    memcpy(out + pos, text, length + 1U);
    return pos + length + 1U;
}

static inline size_t pv_compact(uint8_t* out, size_t pos, const char* bytes, size_t length) {
    pos = pv_word(out, pos, (uint32_t)length);
    if (length != 0U) {
        memcpy(out + pos, bytes, length);
    }
    return pos + length;
}

static inline size_t pv_tag(uint8_t* out, size_t pos, uint32_t property_name,
                            const pv_type_node* nodes, size_t node_count, uint8_t flags,
                            const uint8_t* value, size_t value_size) {
    pos = pv_name(out, pos, property_name);
    for (size_t index = 0; index < node_count; ++index) {
        pos = pv_name(out, pos, nodes[index].name);
        pos = pv_word(out, pos, nodes[index].children);
    }
    pos = pv_word(out, pos, (uint32_t)value_size);
    out[pos++] = flags;
    if (value_size != 0U) {
        memcpy(out + pos, value, value_size);
    }
    return pos + value_size;
}

static inline size_t pv_terminator(uint8_t* out, size_t pos) {
    return pv_name(out, pos, PV_NONE);
}

static inline pv_package pv_make_package(const char* const* extra_names, size_t extra_count,
                                         const uint8_t* payload, size_t payload_size,
                                         size_t stream_length) {
    pv_package result;
    memset(&result, 0, sizeof(result));
    static const char* const fixed_names[] = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset"};
    uasset_package* package = uasset_package_create(NULL);
    result.package = package;
    if (package == NULL) {
        return result;
    }
    if (uasset_package_declare_custom_version(package, pv_fortnite_key, 273, NULL) != UASSET_OK ||
        uasset_package_declare_custom_version(package, pv_editor_key, 64, NULL) != UASSET_OK) {
        return result;
    }
    uint32_t index = 0U;
    for (size_t i = 0; i < sizeof(fixed_names) / sizeof(fixed_names[0]); ++i) {
        if (uasset_package_add_name(package, fixed_names[i], &index, NULL) != UASSET_OK) {
            return result;
        }
    }
    for (size_t i = 0; i < extra_count; ++i) {
        if (uasset_package_add_name(package, extra_names[i], &index, NULL) != UASSET_OK) {
            return result;
        }
    }
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = PV_CORE;
    import.class_name.index = PV_PACKAGE;
    import.object_name.index = PV_CORE;
    if (uasset_package_add_import(package, &import, &index, NULL) != UASSET_OK) {
        return result;
    }
    import.class_name.index = PV_CLASS;
    import.outer_index = -1;
    import.object_name.index = PV_OBJECT;
    if (uasset_package_add_import(package, &import, &index, NULL) != UASSET_OK) {
        return result;
    }
    uint8_t* copied = (uint8_t*)malloc(payload_size);
    if (copied == NULL) {
        return result;
    }
    memcpy(copied, payload, payload_size);
    result.payload = copied;
    result.payload_size = payload_size;
    uasset_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = PV_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)stream_length;
    if (uasset_package_add_export(package, &entry, copied, payload_size, &index, NULL) !=
        UASSET_OK) {
        return result;
    }
    result.range.offset = 0U;
    result.range.length = stream_length;
    result.range.export_index = 0U;
    result.range.class_stream = 0U;
    return result;
}

static inline pv_package pv_make_framed_package(const char* const* extra_names, size_t extra_count,
                                                const uint8_t* tag_stream, size_t stream_length) {
    uint8_t payload[2048] = {0};
    if (stream_length + 5U > sizeof(payload)) {
        pv_package empty;
        memset(&empty, 0, sizeof(empty));
        return empty;
    }
    payload[0] = 0U; /* UClass root class-control mask */
    memcpy(payload + 1U, tag_stream, stream_length);
    /* Trailing lazy GUID marker with bHasGuid = 0. */
    const size_t total = stream_length + 5U;
    pv_package result =
        pv_make_package(extra_names, extra_count, payload, total, stream_length + 1U);
    return result;
}

static inline void pv_release(pv_package* fixture) {
    uasset_package_release(fixture->package);
    free(fixture->payload);
    fixture->package = NULL;
    fixture->payload = NULL;
}

static inline uint32_t pv_child(const pv_package* fixture, uint32_t ordinal,
                                uasset_property_value** out) {
    *out = NULL;
    if (fixture->package == NULL) {
        return UASSET_ERROR_INTERNAL;
    }
    return uasset_package_decode_property_value(fixture->package, &fixture->range, ordinal, out,
                                                NULL);
}

static inline int pv_text_equals(uasset_string* text, const char* expected) {
    const int equal = text->data != NULL && text->length == strlen(expected) &&
                      memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

#endif

// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_PROPERTY_MUTATION_FIXTURE_H
#define LIBUASSET_TESTS_SUPPORT_PROPERTY_MUTATION_FIXTURE_H

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum pm_name {
    PM_N_NONE = 0,
    PM_N_CORE,
    PM_N_PACKAGE,
    PM_N_CLASS,
    PM_N_OBJECT,
    PM_N_ASSET,
    PM_N_INT_PROPERTY,
    PM_N_BOOL_PROPERTY,
    PM_N_STR_PROPERTY,
    PM_N_NAME_PROPERTY,
    PM_N_STRUCT_PROPERTY,
    PM_N_FLOAT_PROPERTY,
    PM_N_ARRAY_PROPERTY,
    PM_N_SET_PROPERTY,
    PM_N_MAP_PROPERTY,
    PM_N_OPTIONAL_PROPERTY,
    PM_N_BYTE_PROPERTY,
    PM_N_ENUM_PROPERTY,
    PM_N_OBJECT_PROPERTY,
    PM_N_TEXT_PROPERTY,
    PM_N_FIELD_PATH_PROPERTY,
    PM_N_DELEGATE_PROPERTY,
    PM_N_MULTICAST_DELEGATE_PROPERTY,
    PM_N_LAZY_OBJECT_PROPERTY,
    PM_N_UTF8_STR_PROPERTY,
    PM_N_ANSI_STR_PROPERTY,
    PM_N_SOFT_OBJECT_PROPERTY,
    PM_N_OUTER,
    PM_N_INNER,
    PM_N_LABEL,
    PM_N_FLAG,
    PM_N_COUNT,
    PM_N_NUMBERS,
    PM_N_SET_VALUES,
    PM_N_MAP_VALUE,
    PM_N_OPT,
    PM_N_PLAIN_BYTE,
    PM_N_ENUM_NAME,
    PM_N_ENUM_PATH,
    PM_N_TARGET,
    PM_N_OTHER,
    PM_N_MUNICH,
    PM_N_EXTRA,
    PM_N_IMMUTABLE_STRUCT,
    PM_N_IMMUTABLE_FIELD,
    PM_N_IMMUTABLE_TEXT,
    PM_N_DELEGATE_FUNC,
    PM_N_FIELD_PATH_SEG,
    PM_N_SOFT_PKG,
    PM_N_SOFT_ASSET,
    PM_N_VECTOR3F,
    PM_N_COUNT_TOTAL
};

static const char* const PM_NAMES[PM_N_COUNT_TOTAL] = {"None",
                                                       "/Script/CoreUObject",
                                                       "Package",
                                                       "Class",
                                                       "Object",
                                                       "Asset",
                                                       "IntProperty",
                                                       "BoolProperty",
                                                       "StrProperty",
                                                       "NameProperty",
                                                       "StructProperty",
                                                       "FloatProperty",
                                                       "ArrayProperty",
                                                       "SetProperty",
                                                       "MapProperty",
                                                       "OptionalProperty",
                                                       "ByteProperty",
                                                       "EnumProperty",
                                                       "ObjectProperty",
                                                       "TextProperty",
                                                       "FieldPathProperty",
                                                       "DelegateProperty",
                                                       "MulticastInlineDelegateProperty",
                                                       "LazyObjectProperty",
                                                       "Utf8StrProperty",
                                                       "AnsiStrProperty",
                                                       "SoftObjectProperty",
                                                       "Outer",
                                                       "Inner",
                                                       "Label",
                                                       "Flag",
                                                       "Count",
                                                       "Numbers",
                                                       "SetValues",
                                                       "MapValue",
                                                       "Opt",
                                                       "PlainByte",
                                                       "EnumName",
                                                       "EnumPath",
                                                       "Target",
                                                       "Other",
                                                       "Munich",
                                                       "Extra",
                                                       "ImmutableStruct",
                                                       "ImmutableField",
                                                       "ImmutableText",
                                                       "DelegateFunc",
                                                       "FieldPathSeg",
                                                       "/Game/SoftPkg",
                                                       "SoftAsset",
                                                       "Vector3f"};

typedef struct pm_wire {
    uint8_t bytes[32768];
    size_t pos;
} pm_wire;

static inline void pm_u8(pm_wire* wire, uint8_t value) {
    wire->bytes[wire->pos++] = value;
}

static inline void pm_u32(pm_wire* wire, uint32_t value, int swapped) {
    for (unsigned int index = 0U; index < 4U; ++index) {
        const unsigned int shift = (swapped != 0 ? 3U - index : index) * 8U;
        wire->bytes[wire->pos++] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static inline void pm_i32(pm_wire* wire, int32_t value, int swapped) {
    pm_u32(wire, (uint32_t)value, swapped);
}

static inline void pm_u64(pm_wire* wire, uint64_t value, int swapped) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        const unsigned int shift = (swapped != 0 ? 7U - index : index) * 8U;
        wire->bytes[wire->pos++] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static inline void pm_name(pm_wire* wire, uint32_t index, int32_t number, int swapped) {
    pm_u32(wire, index, swapped);
    pm_i32(wire, number, swapped);
}

static inline void pm_fname_value(pm_wire* wire, uint32_t index, int swapped) {
    pm_name(wire, index, 0, swapped);
}

static inline void pm_fstring(pm_wire* wire, const char* text, int swapped) {
    const size_t length = strlen(text) + 1U;
    pm_i32(wire, (int32_t)length, swapped);
    memcpy(wire->bytes + wire->pos, text, length);
    wire->pos += length;
}

static inline void pm_compact_string(pm_wire* wire, const char* text, int swapped) {
    const size_t length = strlen(text);
    pm_i32(wire, (int32_t)length, swapped);
    if (length != 0U) {
        memcpy(wire->bytes + wire->pos, text, length);
        wire->pos += length;
    }
}

static inline void pm_bytes(pm_wire* wire, const uint8_t* bytes, size_t size) {
    if (size != 0U) {
        memcpy(wire->bytes + wire->pos, bytes, size);
        wire->pos += size;
    }
}

typedef struct pm_type {
    uint32_t name;
    uint32_t children;
} pm_type;

static inline void pm_type_node(pm_wire* wire, uint32_t name, uint32_t children, int swapped) {
    pm_name(wire, name, 0, swapped);
    pm_u32(wire, children, swapped);
}

static inline void pm_tag(pm_wire* wire, uint32_t property_name, const pm_type* nodes,
                          size_t node_count, uint8_t flags, int32_t array_index,
                          const uint32_t* guid_words, const uint8_t* value, size_t value_size,
                          int swapped) {
    size_t index = 0U;
    pm_name(wire, property_name, 0, swapped);
    for (index = 0U; index < node_count; ++index) {
        pm_type_node(wire, nodes[index].name, nodes[index].children, swapped);
    }
    const int skipped = (flags & 0x20U) != 0U;
    pm_u32(wire, (uint32_t)(skipped ? 0U : value_size), swapped);
    pm_u8(wire, flags);
    if ((flags & 0x01U) != 0U) {
        pm_i32(wire, array_index, swapped);
    }
    if ((flags & 0x02U) != 0U && guid_words != NULL) {
        for (index = 0U; index < 4U; ++index) {
            pm_u32(wire, guid_words[index], swapped);
        }
    }
    if (!skipped) {
        pm_bytes(wire, value, value_size);
    }
}

static inline void pm_simple_tag(pm_wire* wire, uint32_t property_name, uint32_t type_name,
                                 const uint8_t* value, size_t value_size, int swapped) {
    const pm_type nodes[] = {{type_name, 0U}};
    pm_tag(wire, property_name, nodes, 1U, 0U, 0, NULL, value, value_size, swapped);
}

static inline void pm_terminator(pm_wire* wire, int swapped) {
    pm_name(wire, PM_N_NONE, 0, swapped);
}

static inline void pm_guid_bytes(const uint32_t words[4], uint8_t out[16]) {
    for (unsigned int word = 0U; word < 4U; ++word) {
        for (unsigned int byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = (uint8_t)((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

static inline uasset_package* pm_package_create(uasset_error* error) {
    static const uasset_custom_version_key fortnite_main = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                            0x0DEAC7D6U};
    uasset_package* package = uasset_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    if (uasset_package_declare_custom_version(package, fortnite_main, 273, error) != UASSET_OK) {
        uasset_package_release(package);
        return NULL;
    }
    uint32_t index = 0U;
    for (uint32_t item = 0U; item < (uint32_t)PM_N_COUNT_TOTAL; ++item) {
        if (uasset_package_add_name(package, PM_NAMES[item], &index, error) != UASSET_OK ||
            index != item) {
            uasset_package_release(package);
            return NULL;
        }
    }
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = PM_N_CORE;
    import.class_name.index = PM_N_PACKAGE;
    import.object_name.index = PM_N_CORE;
    if (uasset_package_add_import(package, &import, &index, error) != UASSET_OK || index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = PM_N_CORE;
    import.class_name.index = PM_N_CLASS;
    import.outer_index = -1;
    import.object_name.index = PM_N_OBJECT;
    if (uasset_package_add_import(package, &import, &index, error) != UASSET_OK || index != 1U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

/** Attaches one export whose class is the exact CoreUObject.Object class import. */
static inline uasset_status pm_attach_stream_export(uasset_package* package, const uint8_t* stream,
                                                    size_t stream_size, uint32_t* out_export_index,
                                                    uasset_error* error) {
    /* Import 1 is the exact /Script/CoreUObject.Object class import. */
    const uint32_t class_import_index = 1U;
    const size_t payload_size = 1U + stream_size + 4U;
    uint8_t* payload = (uint8_t*)calloc(payload_size, 1U);
    if (payload == NULL) {
        return UASSET_ERROR_INTERNAL;
    }
    payload[0] = 0U;
    memcpy(payload + 1U, stream, stream_size);
    uasset_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -(int32_t)class_import_index - 1;
    entry.object_name.index = PM_N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)(1U + stream_size);
    const uasset_status status =
        uasset_package_add_export(package, &entry, payload, payload_size, out_export_index, error);
    free(payload);
    return status;
}

static inline uasset_status pm_attach_proof_export(uasset_package* package, const uint8_t* stream,
                                                   size_t stream_size, uint32_t* out_export_index,
                                                   uasset_error* error) {
    return pm_attach_stream_export(package, stream, stream_size, out_export_index, error);
}

static inline uasset_package* pm_make_package_from_stream(const uint8_t* stream, size_t stream_size,
                                                          uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream, stream_size, &export_index, error) != UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static inline uasset_package*
pm_make_proof_package_from_stream(const uint8_t* stream, size_t stream_size, uasset_error* error) {
    uasset_package* package = uasset_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    uint32_t index = 0U;
    for (uint32_t item = 0U; item < (uint32_t)PM_N_COUNT_TOTAL; ++item) {
        if (uasset_package_add_name(package, PM_NAMES[item], &index, error) != UASSET_OK ||
            index != item) {
            uasset_package_release(package);
            return NULL;
        }
    }
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = PM_N_CORE;
    import.class_name.index = PM_N_PACKAGE;
    import.object_name.index = PM_N_CORE;
    if (uasset_package_add_import(package, &import, &index, error) != UASSET_OK || index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = PM_N_CORE;
    import.class_name.index = PM_N_CLASS;
    import.outer_index = -1;
    import.object_name.index = PM_N_OBJECT;
    if (uasset_package_add_import(package, &import, &index, error) != UASSET_OK || index != 1U) {
        uasset_package_release(package);
        return NULL;
    }
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream, stream_size, &export_index, error) != UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static inline uasset_package* pm_make_proof_package(const pm_wire* stream, uasset_error* error) {
    return pm_make_proof_package_from_stream(stream->bytes, stream->pos, error);
}

static inline uasset_package* pm_make_package(const pm_wire* stream, uasset_error* error) {
    return pm_make_package_from_stream(stream->bytes, stream->pos, error);
}

/** Captures the full current export payload for unchanged-on-error assertions. */
static inline int pm_copy_payload(uasset_package* package, uint32_t export_index, uint8_t* out,
                                  size_t capacity, size_t* out_size) {
    const uint8_t* data = NULL;
    size_t size = 0U;
    if (uasset_package_get_export_payload(package, export_index, &data, &size, NULL) != UASSET_OK ||
        size > capacity) {
        return 0;
    }
    if (size != 0U) {
        memcpy(out, data, size);
    }
    *out_size = size;
    return 1;
}

/** Builds a one-step FIELD mutation path segment. */
static inline uasset_property_path_segment pm_field_segment(const char* name) {
    uasset_property_path_segment segment;
    memset(&segment, 0, sizeof(segment));
    segment.struct_size = (uint32_t)sizeof(segment);
    segment.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    segment.field_name = name;
    return segment;
}

static inline uasset_property_path_segment pm_container_segment(uint32_t kind, uint32_t index) {
    uasset_property_path_segment segment;
    memset(&segment, 0, sizeof(segment));
    segment.struct_size = (uint32_t)sizeof(segment);
    segment.kind = kind;
    segment.index = index;
    return segment;
}

static inline uasset_property_mutation_value pm_value(uint32_t kind) {
    uasset_property_mutation_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = kind;
    return value;
}

static inline uasset_property_mutation pm_mutation(const uasset_property_path_segment* path,
                                                   size_t path_count, uint32_t operation,
                                                   const uasset_property_mutation_value* value) {
    uasset_property_mutation mutation;
    memset(&mutation, 0, sizeof(mutation));
    mutation.struct_size = (uint32_t)sizeof(mutation);
    mutation.operation = operation;
    mutation.path = path;
    mutation.path_count = path_count;
    mutation.value = value;
    return mutation;
}

static inline int pm_find_ordinal(uasset_package* package, uint32_t export_index, const char* name,
                                  uint32_t* out_ordinal) {
    uasset_object_property_frame frame;
    uasset_tagged_property_list* list = NULL;
    memset(&frame, 0, sizeof(frame));
    if (uasset_package_read_export_properties(package, export_index, &frame, &list, NULL) !=
        UASSET_OK) {
        return 0;
    }
    const uint32_t count = uasset_tagged_property_list_count(list);
    for (uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_tagged_property_info info;
        memset(&info, 0, sizeof(info));
        if (uasset_tagged_property_list_get(list, ordinal, &info, NULL) != UASSET_OK) {
            continue;
        }
        if (info.name.number != 0) {
            continue;
        }
        uasset_string text = {NULL, 0};
        if (uasset_package_resolve_name(package, info.name, &text, NULL) != UASSET_OK) {
            continue;
        }
        const int match = text.data != NULL && text.length == strlen(name) &&
                          memcmp(text.data, name, text.length) == 0;
        uasset_string_release(&text);
        if (match) {
            *out_ordinal = ordinal;
            uasset_tagged_property_list_release(list);
            return 1;
        }
    }
    uasset_tagged_property_list_release(list);
    return 0;
}

static inline int pm_decode_property_named(uasset_package* package, uint32_t export_index,
                                           const char* name, uasset_property_value** out_value,
                                           uint32_t* out_ordinal) {
    uint32_t ordinal = 0U;
    if (!pm_find_ordinal(package, export_index, name, &ordinal)) {
        return 0;
    }
    uasset_property_value* value = NULL;
    if (uasset_package_decode_export_property_value(package, export_index, ordinal, &value, NULL) !=
            UASSET_OK ||
        value == NULL) {
        return 0;
    }
    *out_value = value;
    if (out_ordinal != NULL) {
        *out_ordinal = ordinal;
    }
    return 1;
}

static inline int pm_find_child_named(const uasset_property_value* value, uint32_t parent,
                                      const char* name, uint32_t* out_node) {
    uasset_value_node_info parent_info;
    memset(&parent_info, 0, sizeof(parent_info));
    if (uasset_property_value_get_node(value, parent, &parent_info, NULL) != UASSET_OK) {
        return 0;
    }
    uint32_t child = parent_info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_string field_name = {NULL, 0};
        if (uasset_property_value_get_property_name(value, child, &field_name, NULL) == UASSET_OK) {
            const int match = field_name.data != NULL && field_name.length == strlen(name) &&
                              memcmp(field_name.data, name, field_name.length) == 0;
            uasset_string_release(&field_name);
            if (match) {
                *out_node = child;
                return 1;
            }
        }
        uasset_value_node_info info;
        memset(&info, 0, sizeof(info));
        if (uasset_property_value_get_node(value, child, &info, NULL) != UASSET_OK) {
            return 0;
        }
        child = info.next_sibling;
    }
    return 0;
}

static inline int pm_string_equals(uasset_string* text, const char* expected) {
    const int match = text->data != NULL && text->length == strlen(expected) &&
                      memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return match;
}

static inline int pm_node_int32(const uasset_property_value* value, uint32_t node,
                                int32_t expected) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    return uasset_property_value_get_node(value, node, &info, NULL) == UASSET_OK &&
           info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == expected;
}

static inline int pm_node_string(const uasset_property_value* value, uint32_t node,
                                 const char* expected) {
    uasset_string text = {NULL, 0};
    if (uasset_property_value_get_string(value, node, &text, NULL) != UASSET_OK) {
        return 0;
    }
    return pm_string_equals(&text, expected);
}

#endif

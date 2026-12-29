// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_match.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

typedef struct wire {
    uint8_t bytes[1024];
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
static void put_name(wire* w, uint32_t index, uint32_t number) {
    put_u32(w, index);
    put_u32(w, number);
}

static void schema_field(wire* w, uint32_t type_index, uint32_t name_index, int32_t array_dim) {
    put_name(w, type_index, 0U);
    put_name(w, name_index, 0U);
    put_u32(w, 0U);
    put_u32(w, 0U);
    put_u32(w, (uint32_t)array_dim);
    put_u32(w, 4U);
    put_u64(w, 0U);
    put_u16(w, 0U);
    put_name(w, 0U, 0U);
    put_u8(w, 0U);
}

static void tag_entry(wire* w, uint32_t name_index, uint32_t type_index, int32_t value) {
    put_name(w, name_index, 0U);
    put_name(w, type_index, 0U);
    put_u32(w, 0U);
    put_u32(w, 4U);
    put_u8(w, 0U);
    put_u32(w, (uint32_t)value);
}

static void schema_struct_field(wire* w, uint32_t type_index, uint32_t name_index,
                                int32_t array_dim, int32_t object_ref) {
    schema_field(w, type_index, name_index, array_dim);
    put_u32(w, (uint32_t)object_ref);
}

static int string_matches(uasset_string* text, const char* expected) {
    const int equal = text->data != NULL && text->length == strlen(expected) &&
                      memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

static int test_struct_mapping(void) {
    const char* names[] = {"None",   "/Script/CoreUObject", "Package", "Class",     "Object",
                           "Asset",  "StructProperty",      "FieldA",  "OldStruct", "NewStruct",
                           "MyGame", "/Script/MyGame",      "TypeGuid"};
    uint32_t ni[13];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    wire schema_wire;
    wire stream;
    uasset_schema_list* schema = NULL;
    size_t consumed = 0U;
    uasset_export_info entry;
    uint32_t table_index = 0U;
    uasset_tagged_stream_range range;
    uasset_schema_match_report* report = NULL;
    uasset_schema_match_tag_info tag;
    uasset_import_info import;
    const uint8_t value[4] = {0x0A, 0x00, 0x00, 0x00};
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
    import.object_name.index = ni[11];
    if (uasset_package_add_import(package, &import, &table_index, &error) != UASSET_OK) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = ni[9];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &table_index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 1U);
    schema_struct_field(&schema_wire, ni[6], ni[7], 1, -2);
    if (uasset_package_decode_schema_list(package, schema_wire.bytes, schema_wire.pos, 1U, &schema,
                                          &consumed, &error) != UASSET_OK ||
        consumed != schema_wire.pos) {
        fprintf(stderr, "struct schema decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U); /* root class control */
    put_name(&stream, ni[7], 0U);
    put_name(&stream, ni[6], 0U); /* StructProperty root */
    put_u32(&stream, 2U);         /* struct path + optional GUID child */
    put_name(&stream, ni[8], 0U); /* OldStruct */
    put_u32(&stream, 1U);
    put_name(&stream, ni[10], 0U); /* MyGame */
    put_u32(&stream, 0U);
    put_name(&stream, ni[12], 0U); /* TypeGuid */
    put_u32(&stream, 0U);
    put_u32(&stream, (uint32_t)sizeof(value));
    put_u8(&stream, 0U);
    memcpy(stream.bytes + stream.pos, value, sizeof(value));
    stream.pos += sizeof(value);
    put_name(&stream, 0U, 0U); /* None */
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = ni[5];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)stream.pos;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &table_index,
                                  &error) != UASSET_OK ||
        table_index != 0U) {
        goto fail;
    }
    range.offset = 0U;
    range.length = stream.pos;
    range.export_index = 0U;
    range.class_stream = 1U;

    /* No mapping: the mismatched struct path does not authorize a type-tree match. */
    if (uasset_package_match_schema_properties(package, schema, &range, &report, &error) !=
            UASSET_OK ||
        report == NULL) {
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
        tag.schema_node_index != 1U ||
        (tag.match_flags & (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_PATH |
                            UASSET_SCHEMA_MATCH_STRUCT_GUID)) != 0U ||
        tag.has_struct_identity != 1U || tag.tag_struct_name.index != (int32_t)ni[8] ||
        tag.has_struct_guid_name != 1U || tag.tag_struct_guid_name.index != (int32_t)ni[12] ||
        tag.has_legacy_struct_guid != 0U) {
        fprintf(stderr, "unmapped struct mismatch\n");
        goto fail;
    }
    {
        uasset_string path_text = {0};
        uasset_string guid_text = {0};
        if (uasset_schema_match_report_get_tag_struct_path(report, 0U, &path_text, &error) !=
                UASSET_OK ||
            !string_matches(&path_text, "OldStruct(MyGame)") ||
            uasset_schema_match_report_get_tag_struct_guid_name(report, 0U, &guid_text, &error) !=
                UASSET_OK ||
            !string_matches(&guid_text, "TypeGuid")) {
            fprintf(stderr, "unmapped original struct identity was not preserved\n");
            goto fail;
        }
    }
    uasset_schema_match_report_release(report);
    report = NULL;

    {
        uasset_schema_match_struct_map_entry mapping[1];
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
        mapping[0].stored_text = "oldstruct(mygame)";
        mapping[0].expected_path = "/script/mygame.newstruct";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 1U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            tag.schema_node_index != 1U ||
            (tag.match_flags & (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_PATH)) !=
                (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_PATH) ||
            (tag.match_flags & UASSET_SCHEMA_MATCH_STRUCT_GUID) != 0U ||
            tag.has_struct_identity != 1U || tag.tag_struct_name.index != (int32_t)ni[8] ||
            tag.has_struct_guid_name != 1U || tag.tag_struct_guid_name.index != (int32_t)ni[12] ||
            uasset_schema_match_report_omitted_count(report) != 0U) {
            fprintf(stderr, "path mapping mismatch flags=%u\n", tag.match_flags);
            goto fail;
        }
        {
            uasset_string path_text = {0};
            uasset_string guid_text = {0};
            if (uasset_schema_match_report_get_tag_struct_path(report, 0U, &path_text, &error) !=
                    UASSET_OK ||
                !string_matches(&path_text, "OldStruct(MyGame)") ||
                uasset_schema_match_report_get_tag_struct_guid_name(report, 0U, &guid_text,
                                                                    &error) != UASSET_OK ||
                !string_matches(&guid_text, "TypeGuid")) {
                fprintf(stderr, "path mapping replaced original struct identity\n");
                goto fail;
            }
        }
        uasset_schema_match_report_release(report);
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[1];
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID;
        mapping[0].stored_text = "typeguid";
        mapping[0].expected_path = "newstruct";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 1U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            tag.schema_node_index != 1U ||
            (tag.match_flags & (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_GUID)) !=
                (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_GUID) ||
            (tag.match_flags & UASSET_SCHEMA_MATCH_STRUCT_PATH) != 0U ||
            tag.has_struct_identity != 1U || tag.tag_struct_name.index != (int32_t)ni[8] ||
            tag.has_struct_guid_name != 1U || tag.tag_struct_guid_name.index != (int32_t)ni[12]) {
            fprintf(stderr, "GUID mapping mismatch flags=%u\n", tag.match_flags);
            goto fail;
        }
        {
            uasset_string path_text = {0};
            uasset_string guid_text = {0};
            if (uasset_schema_match_report_get_tag_struct_path(report, 0U, &path_text, &error) !=
                    UASSET_OK ||
                !string_matches(&path_text, "OldStruct(MyGame)") ||
                uasset_schema_match_report_get_tag_struct_guid_name(report, 0U, &guid_text,
                                                                    &error) != UASSET_OK ||
                !string_matches(&guid_text, "TypeGuid")) {
                fprintf(stderr, "GUID mapping replaced original struct identity\n");
                goto fail;
            }
        }
        uasset_schema_match_report_release(report);
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[1];
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID;
        mapping[0].stored_text = "TypeGuid";
        mapping[0].expected_path = "DifferentStruct";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 1U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            (tag.match_flags &
             (UASSET_SCHEMA_MATCH_STRUCT_PATH | UASSET_SCHEMA_MATCH_STRUCT_GUID)) != 0U) {
            fprintf(stderr, "wrong expected path mapping unexpectedly matched\n");
            goto fail;
        }
        uasset_schema_match_report_release(report);
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[1];
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID;
        mapping[0].expected_path = "newstruct";
        mapping[0].expected_modern_guid = "typeguid";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 1U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            tag.schema_node_index != 1U ||
            (tag.match_flags &
             (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID)) !=
                (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID) ||
            (tag.match_flags &
             (UASSET_SCHEMA_MATCH_STRUCT_PATH | UASSET_SCHEMA_MATCH_STRUCT_GUID)) != 0U ||
            tag.has_struct_identity != 1U || tag.tag_struct_name.index != (int32_t)ni[8] ||
            tag.has_struct_guid_name != 1U || tag.tag_struct_guid_name.index != (int32_t)ni[12]) {
            fprintf(stderr, "expected GUID identity match failed\n");
            goto fail;
        }
        {
            uasset_string path_text = {0};
            uasset_string guid_text = {0};
            if (uasset_schema_match_report_get_tag_struct_path(report, 0U, &path_text, &error) !=
                    UASSET_OK ||
                !string_matches(&path_text, "OldStruct(MyGame)") ||
                uasset_schema_match_report_get_tag_struct_guid_name(report, 0U, &guid_text,
                                                                    &error) != UASSET_OK ||
                !string_matches(&guid_text, "TypeGuid")) {
                fprintf(stderr, "expected GUID match replaced original identity\n");
                goto fail;
            }
        }
        uasset_schema_match_report_release(report);
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[1];
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID;
        mapping[0].expected_path = "newstruct";
        mapping[0].expected_modern_guid = "OtherGuid";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 1U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            (tag.match_flags &
             (UASSET_SCHEMA_MATCH_TYPE_TREE | UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID |
              UASSET_SCHEMA_MATCH_STRUCT_GUID)) != 0U ||
            tag.has_struct_guid_name != 1U || tag.tag_struct_guid_name.index != (int32_t)ni[12]) {
            fprintf(stderr, "expected GUID mismatch was not preserved\n");
            goto fail;
        }
        uasset_schema_match_report_release(report);
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[2];
        uasset_schema_match_report* sentinel = (uasset_schema_match_report*)(uintptr_t)1U;
        memset(mapping, 0, sizeof(mapping));
        for (i = 0U; i < 2U; ++i) {
            mapping[i].struct_size = sizeof(mapping[i]);
            mapping[i].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
        }
        mapping[0].stored_text = "OldStruct";
        mapping[0].expected_path = "NewStruct";
        mapping[1].stored_text = "oldstruct";
        mapping[1].expected_path = "DifferentStruct";
        report = sentinel;
        if (uasset_package_match_schema_properties_with_struct_map(package, schema, &range, mapping,
                                                                   2U, &report, &error) !=
                UASSET_ERROR_INVALID_ARGUMENT ||
            report != sentinel) {
            fprintf(stderr, "conflicting duplicate struct selector was not rejected\n");
            goto fail;
        }
        report = NULL;
        mapping[1].expected_path = "newstruct";
        if (uasset_package_match_schema_properties_with_struct_map(
                package, schema, &range, mapping, 2U, &report, &error) != UASSET_OK ||
            report == NULL) {
            goto fail;
        }
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            (tag.match_flags & UASSET_SCHEMA_MATCH_STRUCT_PATH) == 0U) {
            fprintf(stderr, "consistent duplicate struct selector was not accepted\n");
            goto fail;
        }
        uasset_schema_match_report_release(report);
        report = NULL;
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
        mapping[0].stored_text = "OldStruct";
        mapping[0].expected_path = "NewStruct";
        mapping[1].struct_size = sizeof(mapping[1]);
        mapping[1].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID;
        mapping[1].stored_text = "TypeGuid";
        mapping[1].expected_path = "DifferentStruct";
        report = sentinel;
        if (uasset_package_match_schema_properties_with_struct_map(package, schema, &range, mapping,
                                                                   2U, &report, &error) !=
                UASSET_ERROR_INVALID_ARGUMENT ||
            report != sentinel) {
            fprintf(stderr, "conflicting path/GUID mappings were not rejected\n");
            goto fail;
        }
        report = NULL;
    }

    {
        uasset_schema_match_struct_map_entry mapping[1];
        uasset_schema_match_report* sentinel = (uasset_schema_match_report*)(uintptr_t)1U;
        report = sentinel;
        memset(mapping, 0, sizeof(mapping));
        mapping[0].struct_size = sizeof(mapping[0]) - 1U;
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
        mapping[0].stored_text = "OldStruct";
        mapping[0].expected_path = "NewStruct";
        if (uasset_package_match_schema_properties_with_struct_map(package, schema, &range, mapping,
                                                                   1U, &report, &error) !=
                UASSET_ERROR_INVALID_ARGUMENT ||
            report != sentinel) {
            fprintf(stderr, "invalid struct map entry was not rejected\n");
            goto fail;
        }
        report = NULL;
        if (uasset_package_match_schema_properties_with_struct_map(package, schema, &range, NULL,
                                                                   1U, &report, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
            goto fail;
        }
        report = sentinel;
        mapping[0].struct_size =
            (uint32_t)offsetof(uasset_schema_match_struct_map_entry, expected_modern_guid);
        mapping[0].kind = UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH;
        mapping[0].stored_text = "OldStruct";
        mapping[0].expected_path = "NewStruct";
        if (uasset_package_match_schema_properties_with_struct_map(package, schema, &range, mapping,
                                                                   1U, &report, &error) !=
                UASSET_ERROR_INVALID_ARGUMENT ||
            report != sentinel) {
            fprintf(stderr, "legacy-sized struct map entry was not rejected\n");
            goto fail;
        }
        report = NULL;
    }

    uasset_schema_match_report_release(report);
    report = NULL;
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    uasset_schema_match_report_release(report);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

static int test_match(void) {
    const char* names[] = {"None",        "FieldA",      "FieldB", "IntProperty",
                           "StrProperty", "UnknownProp", "Asset"};
    uint32_t ni[7];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    wire schema_wire;
    wire stream;
    uasset_schema_list* schema = NULL;
    size_t consumed = 0U;
    uasset_export_info entry;
    uint32_t table_index = 0U;
    uasset_tagged_stream_range range;
    uasset_schema_match_report* report = NULL;
    uasset_schema_match_tag_info tag;
    uasset_schema_match_omitted_info omitted;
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
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 2U);
    schema_field(&schema_wire, ni[3], ni[1], 2);
    schema_field(&schema_wire, ni[4], ni[2], 1);
    if (uasset_package_decode_schema_list(package, schema_wire.bytes, schema_wire.pos, 1U, &schema,
                                          &consumed, &error) != UASSET_OK ||
        consumed != schema_wire.pos) {
        fprintf(stderr, "schema decode failed: %s\n", error.message);
        goto fail;
    }
    /* Stream: two FieldA tags (duplicate) and one unknown tag. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U); /* root class control */
    tag_entry(&stream, ni[1], ni[3], 7);
    tag_entry(&stream, ni[1], ni[3], 8);
    tag_entry(&stream, ni[5], ni[3], 9);
    put_name(&stream, 0U, 0U); /* None */
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = ni[6];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)stream.pos;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &table_index,
                                  &error) != UASSET_OK ||
        table_index != 0U) {
        goto fail;
    }
    range.offset = 0U;
    range.length = stream.pos;
    range.export_index = 0U;
    range.class_stream = 1U;
    if (uasset_package_match_schema_properties(package, schema, &range, &report, &error) !=
            UASSET_OK ||
        report == NULL) {
        fprintf(stderr, "match failed: %s\n", error.message);
        goto fail;
    }
    if (uasset_schema_match_report_tag_count(report) != 3U ||
        uasset_schema_match_report_omitted_count(report) != 1U) {
        fprintf(stderr, "counts mismatch\n");
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
        tag.schema_node_index != 1U || tag.tag_name.index != (int32_t)ni[1] ||
        tag.schema_name.index != (int32_t)ni[1] ||
        (tag.match_flags & (UASSET_SCHEMA_MATCH_NAME | UASSET_SCHEMA_MATCH_TYPE |
                            UASSET_SCHEMA_MATCH_ARRAY_INDEX | UASSET_SCHEMA_MATCH_TYPE_TREE)) !=
            (UASSET_SCHEMA_MATCH_NAME | UASSET_SCHEMA_MATCH_TYPE | UASSET_SCHEMA_MATCH_ARRAY_INDEX |
             UASSET_SCHEMA_MATCH_TYPE_TREE) ||
        tag.tag_root_type.index != (int32_t)ni[3] || tag.is_duplicate || tag.has_array_index) {
        fprintf(stderr, "tag0 match mismatch: node=%u flags=%u\n", tag.schema_node_index,
                tag.match_flags);
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (uasset_schema_match_report_get_tag(report, 1U, &tag, &error) != UASSET_OK ||
        tag.schema_node_index != 1U || !tag.is_duplicate) {
        fprintf(stderr, "tag1 duplicate mismatch\n");
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (uasset_schema_match_report_get_tag(report, 2U, &tag, &error) != UASSET_OK ||
        tag.schema_node_index != UASSET_SCHEMA_NO_INDEX || tag.match_flags != 0U ||
        tag.tag_name.index != (int32_t)ni[5] || tag.is_duplicate) {
        fprintf(stderr, "tag2 unknown mismatch\n");
        goto fail;
    }
    memset(&omitted, 0, sizeof(omitted));
    if (uasset_schema_match_report_get_omitted(report, 0U, &omitted, &error) != UASSET_OK ||
        omitted.schema_node_index != 2U || omitted.property_kind != UASSET_SCHEMA_PROPERTY_STR ||
        omitted.array_dim != 1 || omitted.name.index != (int32_t)ni[2] ||
        omitted.type_name.index != (int32_t)ni[4]) {
        fprintf(stderr, "omitted mismatch\n");
        goto fail;
    }
    if (uasset_schema_match_report_get_tag(report, 3U, &tag, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        uasset_schema_match_report_get_omitted(report, 1U, &omitted, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    uasset_schema_match_report_release(report);
    report = NULL;
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    uasset_schema_match_report_release(report);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

static void tag_entry_indexed(wire* w, uint32_t name_index, uint32_t type_index,
                              int32_t array_index, int has_array_index) {
    put_name(w, name_index, 0U);
    put_name(w, type_index, 0U);
    put_u32(w, 0U); /* InnerCount for a leaf type node. */
    put_u32(w, 4U); /* Size. */
    put_u8(w, (uint8_t)(has_array_index ? 0x01U : 0x00U));
    if (has_array_index) {
        put_u32(w, (uint32_t)array_index);
    }
    put_u32(w, 7U); /* Value. */
}

static int check_array_dim_case(uint32_t property_index, int has_index, int32_t array_index,
                                int expect_ok, uint32_t expected_flags, uint32_t expected_node) {
    const char* names[] = {"None", "FieldA", "IntProperty", "UnknownProp", "Asset"};
    uint32_t ni[5];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    wire schema_wire;
    wire stream;
    uasset_schema_list* schema = NULL;
    uasset_schema_match_report* report = NULL;
    size_t consumed = 0U;
    uasset_export_info entry;
    uint32_t table_index = 0U;
    uasset_tagged_stream_range range;
    uasset_status status;
    memset(&error, 0, sizeof(error));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < 5U; ++i) {
        if (uasset_package_add_name(package, names[i], &ni[i], &error) != UASSET_OK) {
            goto fail;
        }
    }
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 1U);
    schema_field(&schema_wire, ni[2], ni[1], 3);
    if (uasset_package_decode_schema_list(package, schema_wire.bytes, schema_wire.pos, 1U, &schema,
                                          &consumed, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    tag_entry_indexed(&stream, ni[property_index], ni[2], array_index, has_index);
    put_name(&stream, 0U, 0U);
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = ni[4];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)stream.pos;
    if (uasset_package_add_export(package, &entry, stream.bytes, stream.pos, &table_index,
                                  &error) != UASSET_OK) {
        goto fail;
    }
    range.offset = 0U;
    range.length = stream.pos;
    range.export_index = 0U;
    range.class_stream = 1U;
    if (expect_ok) {
        status = uasset_package_match_schema_properties(package, schema, &range, &report, &error);
        if (status != UASSET_OK || report == NULL) {
            goto fail;
        }
        uasset_schema_match_tag_info tag;
        memset(&tag, 0, sizeof(tag));
        if (uasset_schema_match_report_get_tag(report, 0U, &tag, &error) != UASSET_OK ||
            tag.schema_node_index != expected_node || tag.match_flags != expected_flags ||
            tag.has_array_index != (uint8_t)(has_index ? 1U : 0U) ||
            tag.array_index != (has_index ? array_index : 0)) {
            goto fail;
        }
    } else {
        uasset_schema_match_report* sentinel = (uasset_schema_match_report*)(uintptr_t)1U;
        report = sentinel;
        status = uasset_package_match_schema_properties(package, schema, &range, &report, &error);
        if (status != UASSET_ERROR_MALFORMED_PROPERTY || report != sentinel) {
            goto fail;
        }
        report = NULL;
    }
    uasset_schema_match_report_release(report);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    uasset_schema_match_report_release(report);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

static int test_array_dim_bounds(void) {
    const uint32_t full_flags = UASSET_SCHEMA_MATCH_NAME | UASSET_SCHEMA_MATCH_TYPE |
                                UASSET_SCHEMA_MATCH_ARRAY_INDEX | UASSET_SCHEMA_MATCH_TYPE_TREE;
    if (!check_array_dim_case(1U, 1, 0, 1, full_flags, 1U) ||
        !check_array_dim_case(1U, 0, 0, 1, full_flags, 1U) ||
        !check_array_dim_case(1U, 1, 1, 1, full_flags, 1U) ||
        !check_array_dim_case(1U, 1, 2, 1, full_flags, 1U) ||
        !check_array_dim_case(1U, 1, 3, 0, 0U, 0U) ||
        !check_array_dim_case(1U, 1, 1000000, 0, 0U, 0U) ||
        !check_array_dim_case(1U, 1, -1, 0, 0U, 0U) ||
        !check_array_dim_case(3U, 1, 5, 1, 0U, UASSET_SCHEMA_NO_INDEX) ||
        !check_array_dim_case(3U, 1, 1000000, 1, 0U, UASSET_SCHEMA_NO_INDEX)) {
        fprintf(stderr, "array dim boundary case failed\n");
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_match() && test_struct_mapping() && test_array_dim_bounds() ? 0 : 1;
}

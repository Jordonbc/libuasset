#include <libuasset/libuasset_schema.h>
#include <libuasset/libuasset_schema_match.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[1024];
    size_t pos;
} wire;

static void put_u8(wire* w, uint8_t value) { w->bytes[w->pos++] = value; }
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

static void schema_field(wire* w, uint32_t type_index, uint32_t name_index,
                         int32_t array_dim) {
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

static int test_match(void) {
    const char* names[] = {"None", "FieldA", "FieldB", "IntProperty", "StrProperty",
                           "UnknownProp", "Asset"};
    uint32_t ni[7];
    size_t i = 0U;
    lu_error error;
    lu_package* package = NULL;
    wire schema_wire;
    wire stream;
    lu_schema_list* schema = NULL;
    size_t consumed = 0U;
    lu_export_info entry;
    uint32_t table_index = 0U;
    lu_tagged_stream_range range;
    lu_schema_match_report* report = NULL;
    lu_schema_match_tag_info tag;
    lu_schema_match_omitted_info omitted;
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
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 2U);
    schema_field(&schema_wire, ni[3], ni[1], 2);
    schema_field(&schema_wire, ni[4], ni[2], 1);
    if (lu_package_decode_schema_list(package, schema_wire.bytes, schema_wire.pos, 1U, &schema,
                                      &consumed, &error) != LU_OK ||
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
    memset(&entry, 0, sizeof(entry));
    entry.class_index = 0;
    entry.object_name.index = ni[6];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)stream.pos;
    if (lu_package_add_export(package, &entry, stream.bytes, stream.pos, &table_index,
                              &error) != LU_OK ||
        table_index != 0U) {
        goto fail;
    }
    range.offset = 0U;
    range.length = stream.pos;
    range.export_index = 0U;
    range.class_stream = 1U;
    if (lu_package_match_schema_properties(package, schema, &range, &report, &error) != LU_OK ||
        report == NULL) {
        fprintf(stderr, "match failed: %s\n", error.message);
        goto fail;
    }
    if (lu_schema_match_report_tag_count(report) != 3U ||
        lu_schema_match_report_omitted_count(report) != 1U) {
        fprintf(stderr, "counts mismatch\n");
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (lu_schema_match_report_get_tag(report, 0U, &tag, &error) != LU_OK ||
        tag.schema_node_index != 1U || tag.tag_name.index != ni[1] ||
        tag.schema_name.index != ni[1] ||
        (tag.match_flags & (LU_SCHEMA_MATCH_NAME | LU_SCHEMA_MATCH_TYPE |
                            LU_SCHEMA_MATCH_ARRAY_INDEX | LU_SCHEMA_MATCH_TYPE_TREE)) !=
            (LU_SCHEMA_MATCH_NAME | LU_SCHEMA_MATCH_TYPE | LU_SCHEMA_MATCH_ARRAY_INDEX |
             LU_SCHEMA_MATCH_TYPE_TREE) ||
        tag.tag_root_type.index != ni[3] || tag.is_duplicate || tag.has_array_index) {
        fprintf(stderr, "tag0 match mismatch: node=%u flags=%u\n", tag.schema_node_index,
                tag.match_flags);
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (lu_schema_match_report_get_tag(report, 1U, &tag, &error) != LU_OK ||
        tag.schema_node_index != 1U || !tag.is_duplicate) {
        fprintf(stderr, "tag1 duplicate mismatch\n");
        goto fail;
    }
    memset(&tag, 0, sizeof(tag));
    if (lu_schema_match_report_get_tag(report, 2U, &tag, &error) != LU_OK ||
        tag.schema_node_index != LU_SCHEMA_NO_INDEX || tag.match_flags != 0U ||
        tag.tag_name.index != ni[5] || tag.is_duplicate) {
        fprintf(stderr, "tag2 unknown mismatch\n");
        goto fail;
    }
    memset(&omitted, 0, sizeof(omitted));
    if (lu_schema_match_report_get_omitted(report, 0U, &omitted, &error) != LU_OK ||
        omitted.schema_node_index != 2U || omitted.property_kind != LU_SCHEMA_PROPERTY_STR ||
        omitted.array_dim != 1 || omitted.name.index != ni[2] ||
        omitted.type_name.index != ni[4]) {
        fprintf(stderr, "omitted mismatch\n");
        goto fail;
    }
    if (lu_schema_match_report_get_tag(report, 3U, &tag, &error) != LU_ERROR_INVALID_ARGUMENT ||
        lu_schema_match_report_get_omitted(report, 1U, &omitted, &error) !=
            LU_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    lu_schema_match_report_release(report);
    report = NULL;
    lu_schema_list_release(schema);
    lu_package_release(package);
    return 1;
fail:
    lu_schema_match_report_release(report);
    lu_schema_list_release(schema);
    lu_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_match() ? 0 : 1;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/property_delta.h>
#include <libuasset/advanced/schema/schema.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[4096];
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
static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}
static void put_int_field(wire* w, uint32_t type_index, uint32_t name_index,
                          uint64_t property_flags) {
    put_name(w, type_index);
    put_name(w, name_index);
    put_u32(w, 0U); /* FlagsPrivateDummy. */
    put_u32(w, 0U); /* Metadata presence false. */
    put_u32(w, 1U); /* ArrayDim. */
    put_u32(w, 4U); /* ElementSize. */
    put_u64(w, property_flags);
    put_u16(w, 0U);  /* DefaultRepIndex. */
    put_name(w, 0U); /* RepNotifyFunc None. */
    put_u8(w, 0U);   /* BlueprintReplicationCondition. */
}
static void put_tag(wire* w, uint32_t name, uint32_t type, uint8_t flags, const uint8_t* value,
                    size_t value_size) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U); /* Type-tree inner count. */
    put_u32(w, (flags & 0x20U) != 0U ? 0U : (uint32_t)value_size);
    put_u8(w, flags);
    if ((flags & 0x20U) == 0U && value_size != 0U) {
        memcpy(w->bytes + w->pos, value, value_size);
        w->pos += value_size;
    }
}

static void put_tag_array(wire* w, uint32_t name, uint32_t type, int32_t array_index,
                          const uint8_t* value, size_t value_size) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U); /* Type-tree inner count. */
    put_u32(w, (uint32_t)value_size);
    put_u8(w, 0x01U); /* HasArrayIndex. */
    put_u32(w, (uint32_t)array_index);
    if (value_size != 0U) {
        memcpy(w->bytes + w->pos, value, value_size);
        w->pos += value_size;
    }
}

static void put_skipped_array_tag(wire* w, uint32_t name, uint32_t type, int32_t array_index) {
    put_name(w, name);
    put_name(w, type);
    put_u32(w, 0U);   /* Type-tree inner count. */
    put_u32(w, 0U);   /* Skipped tags have no value bytes. */
    put_u8(w, 0x21U); /* HasArrayIndex | SkippedSerialize. */
    put_u32(w, (uint32_t)array_index);
}

static int append_stream_export(uasset_package* package, uint32_t asset_name, wire* stream,
                                size_t script_end, uint32_t* out_index, uasset_error* error) {
    uasset_export_info entry;
    put_u32(stream, 0U); /* Lazy marker without GUID. */
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = asset_name;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)script_end;
    return uasset_package_add_export(package, &entry, stream->bytes, stream->pos, out_index,
                                     error) == UASSET_OK;
}

static int build_package(uasset_package** out_package, uint32_t ni[],
                         uasset_schema_list** out_schema, uasset_error* error) {
    const char* names[] = {"None",       "/Script/CoreUObject",
                           "Package",    "Class",
                           "Object",     "IntProperty",
                           "Asset",      "F_Trans",
                           "F_Dup",      "F_NonPie",
                           "F_Depr",     "F_NonTrans",
                           "F_Dev",      "F_Skip",
                           "F_Editor",   "F_Normal",
                           "F_PolTrans", "F_PolDep",
                           "F_NoDefault"};
    enum {
        N_NONE = 0,
        N_CORE,
        N_PACKAGE,
        N_CLASS,
        N_OBJECT,
        N_INT,
        N_ASSET,
        N_TRANS,
        N_DUP,
        N_NONPIE,
        N_DEPR,
        N_NONTRANS,
        N_DEV,
        N_SKIP,
        N_EDITOR,
        N_NORMAL,
        N_POLTRANS,
        N_POLDEP,
        N_NODEFAULT,
        N_COUNT
    };
    size_t i = 0U;
    uint32_t index = 0U;
    uasset_import_info import;
    wire schema_wire;
    size_t consumed = 0U;
    wire stream;
    uasset_export_info entry;
    uint8_t value[4];
    memset(error, 0, sizeof(*error));
    *out_package = uasset_package_create(error);
    if (*out_package == NULL) {
        return 0;
    }
    for (i = 0U; i < N_COUNT; ++i) {
        if (uasset_package_add_name(*out_package, names[i], &ni[i], error) != UASSET_OK) {
            return 0;
        }
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[N_CORE];
    import.class_name.index = ni[N_PACKAGE];
    import.object_name.index = ni[N_CORE];
    if (uasset_package_add_import(*out_package, &import, &index, error) != UASSET_OK ||
        index != 0U) {
        return 0;
    }
    import.class_name.index = ni[N_CLASS];
    import.object_name.index = ni[N_OBJECT];
    import.outer_index = -1;
    if (uasset_package_add_import(*out_package, &import, &index, error) != UASSET_OK ||
        index != 1U) {
        return 0;
    }
    /* Schema with raw caller-policy flags on two fields. */
    memset(&schema_wire, 0, sizeof(schema_wire));
    put_u32(&schema_wire, 2U);
    put_int_field(&schema_wire, ni[N_INT], ni[N_POLTRANS], 0x100ULL);
    put_int_field(&schema_wire, ni[N_INT], ni[N_POLDEP], 0x200ULL);
    if (uasset_package_decode_schema_list(*out_package, schema_wire.bytes, schema_wire.pos, 1U,
                                          out_schema, &consumed, error) != UASSET_OK) {
        fprintf(stderr, "schema decode failed: %s\n", error->message);
        return 0;
    }
    /* Export 0: present normal and deprecated-schema tag only. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    memset(value, 0, sizeof(value));
    value[0] = 123U;
    put_tag(&stream, ni[N_NORMAL], ni[N_INT], 0U, value, 4U);
    put_tag(&stream, ni[N_POLDEP], ni[N_INT], 0U, value, 4U);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        put_u32(&stream, 0U); /* Lazy marker without GUID. */
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = ni[N_ASSET];
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = (int64_t)script_end;
        if (uasset_package_add_export(*out_package, &entry, stream.bytes, stream.pos, &index,
                                      error) != UASSET_OK ||
            index != 0U) {
            return 0;
        }
    }
    /* Export 1: skipped tag for a field without caller default. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    put_tag(&stream, ni[N_NODEFAULT], ni[N_INT], 0x20U, NULL, 0U);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        put_u32(&stream, 0U);
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = ni[N_ASSET];
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = (int64_t)script_end;
        if (uasset_package_add_export(*out_package, &entry, stream.bytes, stream.pos, &index,
                                      error) != UASSET_OK ||
            index != 1U) {
            return 0;
        }
    }
    /* Export 2: one tag for F_Trans (used by filtered/present and ambiguity cases). */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    memset(value, 0, sizeof(value));
    value[0] = 44U;
    put_tag(&stream, ni[N_TRANS], ni[N_INT], 0U, value, 4U);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        if (!append_stream_export(*out_package, ni[N_ASSET], &stream, script_end, &index, error) ||
            index != 2U) {
            return 0;
        }
    }
    /* Export 3: duplicate tags for one eligible field. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    value[0] = 44U;
    put_tag(&stream, ni[N_TRANS], ni[N_INT], 0U, value, 4U);
    value[0] = 45U;
    put_tag(&stream, ni[N_TRANS], ni[N_INT], 0U, value, 4U);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        if (!append_stream_export(*out_package, ni[N_ASSET], &stream, script_end, &index, error) ||
            index != 3U) {
            return 0;
        }
    }
    /* Export 4: schema field tag with ArrayIndex outside ArrayDim (1). */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    value[0] = 44U;
    put_tag_array(&stream, ni[N_POLDEP], ni[N_INT], 1, value, 4U);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        if (!append_stream_export(*out_package, ni[N_ASSET], &stream, script_end, &index, error) ||
            index != 4U) {
            return 0;
        }
    }
    /* Export 5: skipped tag at ArrayIndex 1 matching an eligible explicit candidate while
     * a filtered schema candidate with the same identity has ArrayDim 1. */
    memset(&stream, 0, sizeof(stream));
    put_u8(&stream, 0U);
    put_skipped_array_tag(&stream, ni[N_POLDEP], ni[N_INT], 1);
    put_name(&stream, ni[N_NONE]);
    {
        const size_t script_end = stream.pos;
        if (!append_stream_export(*out_package, ni[N_ASSET], &stream, script_end, &index, error) ||
            index != 5U) {
            return 0;
        }
    }
    return 1;
}

static int check_filtered_skipped_result(uasset_property_delta_result* result,
                                         int32_t expected_value, uasset_error* error) {
    uasset_property_delta_summary summary;
    uasset_property_delta_filter_summary filter_summary;
    uasset_property_delta_field_result field_result;
    const uasset_property_value* value = NULL;
    uasset_value_node_info node;
    memset(&summary, 0, sizeof(summary));
    memset(&filter_summary, 0, sizeof(filter_summary));
    if (uasset_property_delta_result_get_summary(result, &summary, error) != UASSET_OK ||
        uasset_property_delta_result_get_filter_summary(result, &filter_summary, error) !=
            UASSET_OK ||
        summary.present_count != 0U || summary.skipped_tag_count != 1U ||
        summary.reconstructed_default_count != 1U || summary.unmatched_tag_count != 0U ||
        filter_summary.filtered_count != 1U || filter_summary.filtered_tag_present_count != 1U) {
        fprintf(stderr, "filtered skipped summary mismatch for value %d\n", (int)expected_value);
        return 0;
    }
    if (uasset_property_delta_result_get_field(result, 0U, &field_result, error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) == 0U ||
        (field_result.flags & (UASSET_PROPERTY_DELTA_PRESENT | UASSET_PROPERTY_DELTA_UNRESOLVED |
                               UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED)) != 0U ||
        uasset_property_delta_result_get_value(result, 0U, &value, error) != UASSET_OK ||
        value != NULL) {
        fprintf(stderr, "filtered skipped field mismatch for value %d\n", (int)expected_value);
        return 0;
    }
    if (uasset_property_delta_result_get_field(result, 1U, &field_result, error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) == 0U ||
        (field_result.flags &
         (UASSET_PROPERTY_DELTA_FILTERED | UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT)) != 0U ||
        uasset_property_delta_result_get_value(result, 1U, &value, error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != expected_value) {
        fprintf(stderr, "eligible skipped field mismatch for value %d\n", (int)expected_value);
        return 0;
    }
    return 1;
}

static int test_save_context(void) {
    uasset_package* package = NULL;
    uasset_schema_list* schema = NULL;
    uasset_error error;
    uint32_t ni[32];
    uasset_property_delta_field fields[11];
    uasset_property_delta_context context;
    uasset_property_delta_flag_policy policy;
    uasset_property_delta_result* result = NULL;
    uasset_property_delta_filter_summary filter_summary;
    uasset_property_delta_summary summary;
    uasset_property_delta_field_result field_result;
    const uasset_property_value* value = NULL;
    uasset_value_node_info node;
    uint8_t default_twelve[4] = {12U, 0U, 0U, 0U};
    uint8_t default_twenty_one[4] = {21U, 0U, 0U, 0U};
    size_t i = 0U;
    if (!build_package(&package, ni, &schema, &error)) {
        goto fail;
    }
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 11U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].root_type.index = ni[5];
    }
    /* Indices align with N_TRANS..N_NORMAL in the name table. */
    fields[0].name.index = 7U;
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    fields[1].name.index = 8U;
    fields[1].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT;
    fields[2].name.index = 9U;
    fields[2].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT;
    fields[3].name.index = 10U;
    fields[3].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED;
    fields[4].name.index = 11U;
    fields[4].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL;
    fields[5].name.index = 12U;
    fields[5].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET;
    fields[6].name.index = 13U;
    fields[6].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION;
    fields[7].name.index = 14U;
    fields[7].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY;
    fields[8].name.index = 15U;
    fields[9].flags = UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
    fields[9].schema_node_index = 1U;
    fields[10].flags = UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
    fields[10].schema_node_index = 2U;

    memset(&policy, 0, sizeof(policy));
    policy.struct_size = sizeof(policy);
    policy.transient_mask = 0x100ULL;
    policy.deprecated_mask = 0x200ULL;

    memset(&context, 0, sizeof(context));
    context.struct_size = sizeof(context);
    context.field_count = 11U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING;
    context.flag_policy = &policy;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        fprintf(stderr, "save-context resolve failed: %s\n", error.message);
        goto fail;
    }
    memset(&filter_summary, 0, sizeof(filter_summary));
    if (uasset_property_delta_result_get_filter_summary(result, &filter_summary, &error) !=
            UASSET_OK ||
        filter_summary.save_context_flags != context.save_context_flags ||
        filter_summary.classified_count != 10U || filter_summary.filtered_count != 5U ||
        filter_summary.filtered_tag_present_count != 0U || filter_summary.transient_count != 2U ||
        filter_summary.duplicate_transient_count != 1U ||
        filter_summary.non_pie_duplicate_transient_count != 1U ||
        filter_summary.deprecated_count != 2U || filter_summary.non_transactional_count != 1U ||
        filter_summary.development_asset_count != 1U ||
        filter_summary.skip_serialization_count != 1U || filter_summary.editor_only_count != 1U) {
        fprintf(stderr,
                "filter summary mismatch class=%u filt=%u trans=%u dup=%u nonpie=%u dep=%u "
                "nontrans=%u dev=%u skip=%u editor=%u\n",
                filter_summary.classified_count, filter_summary.filtered_count,
                filter_summary.transient_count, filter_summary.duplicate_transient_count,
                filter_summary.non_pie_duplicate_transient_count, filter_summary.deprecated_count,
                filter_summary.non_transactional_count, filter_summary.development_asset_count,
                filter_summary.skip_serialization_count, filter_summary.editor_only_count);
        goto fail;
    }
    /* Transient, duplicate-transient, non-PIE duplicate-transient and editor-only filtered. */
    for (i = 0U; i < 8U; ++i) {
        const int expect_filtered = (i == 0U || i == 1U || i == 2U || i == 7U);
        memset(&field_result, 0, sizeof(field_result));
        if (uasset_property_delta_result_get_field(result, (uint32_t)i, &field_result, &error) !=
            UASSET_OK) {
            goto fail;
        }
        if (((field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) != expect_filtered) {
            fprintf(stderr, "field %u filter mismatch flags=0x%x\n", (unsigned)i,
                    field_result.flags);
            goto fail;
        }
        if (expect_filtered &&
            ((field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) != 0U ||
             (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) != 0U ||
             (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U)) {
            fprintf(stderr, "filtered field %u state mismatch flags=0x%x\n", (unsigned)i,
                    field_result.flags);
            goto fail;
        }
    }
    /* Deprecated/non-transactional/development/skip remain classified but unfiltered. */
    for (i = 3U; i < 7U; ++i) {
        memset(&field_result, 0, sizeof(field_result));
        if (uasset_property_delta_result_get_field(result, (uint32_t)i, &field_result, &error) !=
                UASSET_OK ||
            (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U ||
            (field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) == 0U) {
            fprintf(stderr, "classified unfiltered field %u mismatch flags=0x%x\n", (unsigned)i,
                    field_result.flags);
            goto fail;
        }
    }
    if (uasset_property_delta_result_get_field(result, 8U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) {
        goto fail;
    }
    /* Policy-derived classifications: schema transient filtered, schema deprecated present. */
    if (uasset_property_delta_result_get_field(result, 9U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) != 0U) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 10U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_DEPRECATED) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* PIE duplication retains non-PIE duplicate-transient, but not duplicate-transient. */
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE;
    context.flag_policy = NULL;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 1U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U ||
        uasset_property_delta_result_get_field(result, 2U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Serializing defaults retains transient properties. */
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL ||
        uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* SkippedSerialize without usable defaults is rejected; output stays unchanged. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = ni[18];
    fields[0].root_type.index = ni[5];
    context.field_count = 1U;
    context.fields = fields;
    context.save_context_flags = 0U;
    context.flag_policy = NULL;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 1U, schema, &context, &result, &error) !=
            UASSET_ERROR_SCHEMA_UNRESOLVED ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        fprintf(stderr, "skipped tag without default was not rejected: status=%d\n", error.code);
        goto fail;
    }
    result = NULL;
    /* Filtered candidate conflict is observational; eligible skipped field reconstructs. */
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 2U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].name.index = ni[18];
        fields[i].root_type.index = ni[5];
    }
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    fields[1].flags |= UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[1].default_value = default_twelve;
    fields[1].default_value_size = 4U;
    context.field_count = 2U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER;
    context.flag_policy = NULL;
    if (uasset_package_resolve_property_delta(package, 1U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        fprintf(stderr, "filtered skipped conflict reproduction failed: %s\n", error.message);
        goto fail;
    }
    if (!check_filtered_skipped_result(result, 12, &error)) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Filtered schema candidate ArrayDim does not reject an eligible explicit candidate. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
    fields[0].schema_node_index = 2U;
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    fields[1].struct_size = sizeof(fields[1]);
    fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[1].name.index = ni[17];
    fields[1].root_type.index = ni[5];
    fields[1].array_index = 1;
    fields[1].default_value = default_twenty_one;
    fields[1].default_value_size = 4U;
    context.field_count = 2U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER;
    context.flag_policy = NULL;
    if (uasset_package_resolve_property_delta(package, 5U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        fprintf(stderr, "filtered schema ArrayDim reproduction failed: %s\n", error.message);
        goto fail;
    }
    if (!check_filtered_skipped_result(result, 21, &error)) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Tagged filtered property: omitted by policy, tag reported as conflict only. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = ni[7];
    fields[0].root_type.index = ni[5];
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    context.field_count = 1U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER;
    context.flag_policy = NULL;
    if (uasset_package_resolve_property_delta(package, 2U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        goto fail;
    }
    memset(&summary, 0, sizeof(summary));
    memset(&filter_summary, 0, sizeof(filter_summary));
    if (uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        uasset_property_delta_result_get_filter_summary(result, &filter_summary, &error) !=
            UASSET_OK ||
        summary.present_count != 0U || summary.unmatched_tag_count != 1U ||
        summary.ambiguous_count != 0U || summary.duplicate_tag_count != 0U ||
        summary.unresolved_count != 0U || filter_summary.filtered_count != 1U ||
        filter_summary.filtered_tag_present_count != 1U || filter_summary.transient_count != 1U) {
        fprintf(stderr, "tagged filtered summary mismatch\n");
        goto fail;
    }
    if (uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) == 0U ||
        (field_result.flags & (UASSET_PROPERTY_DELTA_PRESENT | UASSET_PROPERTY_DELTA_UNRESOLVED)) !=
            0U ||
        uasset_property_delta_result_get_value(result, 0U, &value, &error) != UASSET_OK ||
        value != NULL) {
        fprintf(stderr, "tagged filtered field mismatch flags=0x%x\n", field_result.flags);
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Filtered field and eligible field with same identity: no ambiguity. */
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 2U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].name.index = ni[7];
        fields[i].root_type.index = ni[5];
    }
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    context.field_count = 2U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER;
    if (uasset_package_resolve_property_delta(package, 2U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL) {
        goto fail;
    }
    if (uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        uasset_property_delta_result_get_filter_summary(result, &filter_summary, &error) !=
            UASSET_OK ||
        summary.present_count != 1U || summary.ambiguous_count != 0U ||
        filter_summary.filtered_count != 1U || filter_summary.filtered_tag_present_count != 1U ||
        uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U ||
        uasset_property_delta_result_get_field(result, 1U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U ||
        (field_result.flags & (UASSET_PROPERTY_DELTA_FILTERED | UASSET_PROPERTY_DELTA_AMBIGUOUS)) !=
            0U ||
        uasset_property_delta_result_get_value(result, 1U, &value, &error) != UASSET_OK ||
        value == NULL || uasset_property_value_get_node(value, 0U, &node, &error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32 || node.numeric.value.i32 != 44) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Duplicate tags on one eligible field: first wins and duplicate is reported. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = ni[7];
    fields[0].root_type.index = ni[5];
    context.field_count = 1U;
    context.fields = fields;
    context.save_context_flags = 0U;
    if (uasset_package_resolve_property_delta(package, 3U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL ||
        uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        summary.present_count != 1U || summary.duplicate_tag_count != 1U ||
        uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_DUPLICATE_TAGS) == 0U ||
        (field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U ||
        field_result.matched_tag_count != 2U) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* Ambiguity remains reported for two eligible fields with the same identity. */
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 2U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].name.index = ni[7];
        fields[i].root_type.index = ni[5];
    }
    context.field_count = 2U;
    context.fields = fields;
    context.save_context_flags = 0U;
    if (uasset_package_resolve_property_delta(package, 2U, schema, &context, &result, &error) !=
            UASSET_OK ||
        result == NULL ||
        uasset_property_delta_result_get_summary(result, &summary, &error) != UASSET_OK ||
        summary.present_count != 0U || summary.ambiguous_count != 2U ||
        uasset_property_delta_result_get_field(result, 0U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_AMBIGUOUS) == 0U ||
        uasset_property_delta_result_get_field(result, 1U, &field_result, &error) != UASSET_OK ||
        (field_result.flags & UASSET_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
        goto fail;
    }
    uasset_property_delta_result_release(result);
    result = NULL;
    /* ArrayIndex outside resolved schema ArrayDim is rejected before binding. */
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
    fields[0].schema_node_index = 2U;
    context.field_count = 1U;
    context.fields = fields;
    context.save_context_flags = 0U;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 4U, schema, &context, &result, &error) !=
            UASSET_ERROR_MALFORMED_PROPERTY ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        fprintf(stderr, "out-of-range ArrayIndex was not rejected: status=%d\n", error.code);
        goto fail;
    }
    result = NULL;
    /* Legacy-sized field/context records are rejected; current stride is required. */
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 2U; ++i) {
        fields[i].struct_size =
            (uint32_t)offsetof(uasset_property_delta_field, save_property_flags);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].name.index = ni[15];
        fields[i].root_type.index = ni[5];
    }
    context.struct_size = sizeof(context);
    context.field_count = 2U;
    context.fields = fields;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    memset(fields, 0, sizeof(fields));
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = ni[15];
    fields[0].root_type.index = ni[5];
    context.struct_size = (uint32_t)offsetof(uasset_property_delta_context, save_context_flags);
    context.field_count = 1U;
    context.fields = fields;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    context.struct_size = sizeof(context);
    result = NULL;
    /* Invalid classification/policy/context shapes are rejected without output. */
    memset(fields, 0, sizeof(fields));
    for (i = 0U; i < 11U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
        fields[i].name.index = ni[15];
        fields[i].root_type.index = ni[5];
    }
    context.field_count = 11U;
    context.fields = fields;
    context.save_context_flags = 0x80000000U;
    result = (uasset_property_delta_result*)(uintptr_t)1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    context.save_context_flags = 0U;
    context.reserved0 = 1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    context.reserved0 = 0U;
    fields[0].reserved0 = 1U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    fields[0].reserved0 = 0U;
    fields[0].save_property_flags = 0x100U;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }
    fields[0].save_property_flags = 0U;
    memset(&policy, 0, sizeof(policy));
    policy.struct_size = 0U;
    context.flag_policy = &policy;
    if (uasset_package_resolve_property_delta(package, 0U, schema, &context, &result, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        result != (uasset_property_delta_result*)(uintptr_t)1U) {
        goto fail;
    }

    uasset_property_delta_result_release(
        result != (uasset_property_delta_result*)(uintptr_t)1U ? result : NULL);
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 1;
fail:
    if (result != (uasset_property_delta_result*)(uintptr_t)1U) {
        uasset_property_delta_result_release(result);
    }
    uasset_schema_list_release(schema);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_save_context() ? 0 : 1;
}

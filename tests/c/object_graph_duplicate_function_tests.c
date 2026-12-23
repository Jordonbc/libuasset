#include <libuasset/libuasset_object_graph.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[512];
    size_t pos;
} wire;

static void put_u32(wire* w, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        w->bytes[w->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}

static void put_i32(wire* w, int32_t value) { put_u32(w, (uint32_t)value); }

static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}

static uint32_t count_native_field(const lu_object_graph* graph, uint32_t native_field,
                                   int32_t target) {
    uint32_t count = 0U;
    uint32_t index = 0U;
    for (index = 0U; index < lu_object_graph_edge_count(graph); ++index) {
        lu_object_graph_edge_info edge;
        memset(&edge, 0, sizeof(edge));
        if (lu_object_graph_get_edge(graph, index, &edge, NULL) == LU_OK &&
            edge.native_field == native_field && edge.target_package_index == target) {
            ++count;
        }
    }
    return count;
}

static int test_duplicate_function(void) {
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Function",
                           "Asset"};
    uint32_t ni[6];
    size_t i = 0U;
    lu_error error;
    lu_package* package = NULL;
    lu_import_info import;
    uint32_t index = 0U;
    wire payload;
    lu_export_info entry;
    lu_object_graph* ordinary = NULL;
    lu_object_graph* duplicate = NULL;
    lu_object_graph_build_options options;
    lu_object_graph* sentinel = (lu_object_graph*)(uintptr_t)1U;
    lu_object_graph* unchanged = sentinel;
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
    import.object_name.index = ni[1];
    if (lu_package_add_import(package, &import, &index, &error) != LU_OK || index != 0U) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = ni[4];
    import.outer_index = -1;
    if (lu_package_add_import(package, &import, &index, &error) != LU_OK || index != 1U) {
        goto fail;
    }
    memset(&payload, 0, sizeof(payload));
    payload.bytes[payload.pos++] = 0U; /* Root class-control mask. */
    put_name(&payload, ni[0]);         /* None terminator. */
    {
        const size_t script_end = payload.pos;
        put_u32(&payload, 0U); /* Lazy marker absent. */
        put_i32(&payload, 0);  /* SuperStruct. */
        put_i32(&payload, 0);  /* Children count. */
        put_i32(&payload, 0);  /* Schema property count. */
        put_i32(&payload, 0);  /* ScriptBytecodeSize. */
        put_i32(&payload, 0);  /* SerializedScriptSize. */
        put_i32(&payload, 0);  /* FunctionFlags. */
        put_i32(&payload, 0);  /* EventGraphFunction. */
        put_i32(&payload, 0);  /* EventGraphCallOffset. */
        put_i32(&payload, 2);  /* NumParms. */
        put_i32(&payload, 16); /* ParmsSize. */
        put_i32(&payload, 8);  /* ReturnValueOffset. */
        put_i32(&payload, -2); /* FirstPropertyToInit import reference. */
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = ni[5];
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = (int64_t)script_end;
        if (lu_package_add_export(package, &entry, payload.bytes, payload.pos, &index,
                                  &error) != LU_OK ||
            index != 0U) {
            goto fail;
        }
    }
    if (lu_package_build_object_graph(package, &ordinary, &error) != LU_OK || ordinary == NULL ||
        lu_object_graph_edge_count(ordinary) != 2U ||
        count_native_field(ordinary, LU_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT, -2) !=
            0U) {
        goto fail;
    }
    memset(&options, 0, sizeof(options));
    options.struct_size = sizeof(options);
    options.duplicate_archive = 1U;
    if (lu_package_build_object_graph_with_options(package, &options, &duplicate, &error) !=
            LU_OK ||
        duplicate == NULL || lu_object_graph_edge_count(duplicate) != 3U ||
        count_native_field(duplicate, LU_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT, -2) !=
            1U) {
        goto fail;
    }
    options.duplicate_archive = 3U;
    if (lu_package_build_object_graph_with_options(package, &options, &unchanged, &error) !=
            LU_ERROR_INVALID_ARGUMENT ||
        unchanged != sentinel) {
        goto fail;
    }
    lu_object_graph_release(duplicate);
    lu_object_graph_release(ordinary);
    lu_package_release(package);
    return 1;
fail:
    lu_object_graph_release(duplicate);
    lu_object_graph_release(ordinary);
    lu_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_duplicate_function() ? 0 : 1;
}

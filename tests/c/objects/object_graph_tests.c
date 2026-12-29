// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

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
static void put_name(wire* w, uint32_t index, uint32_t number) {
    put_u32(w, index);
    put_u32(w, number);
}

/* Root class-control stream with optional one ObjectProperty tag and marker. */
static size_t build_script(wire* w, uint32_t prop_name, uint32_t object_property_name, int with_tag,
                           int32_t target_ref, int with_guid) {
    size_t start = 0U;
    w->pos = 0U;
    w->bytes[w->pos++] = 0U;
    if (with_tag) {
        put_name(w, prop_name, 0U);
        put_name(w, object_property_name, 0U);
        put_u32(w, 0U);          /* type tree inner count */
        put_u32(w, 4U);          /* Size */
        w->bytes[w->pos++] = 0U; /* Flags */
        put_u32(w, (uint32_t)target_ref);
    }
    put_name(w, 0U, 0U); /* None */
    start = w->pos;
    if (with_guid) {
        put_u32(w, 1U);
        put_u32(w, 0x11111111U);
        put_u32(w, 0x22222222U);
        put_u32(w, 0x33333333U);
        put_u32(w, 0x44444444U);
    } else {
        put_u32(w, 0U);
    }
    return start;
}

static int add_export(uasset_package* package, int32_t class_index, int32_t outer,
                      uint32_t object_name, const wire* payload, int64_t script_end, uint32_t flags,
                      uint32_t* out_index, uasset_error* error) {
    uasset_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.outer_index = outer;
    entry.object_name.index = object_name;
    entry.first_export_dependency = -1;
    entry.object_flags = flags;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    return uasset_package_add_export(package, &entry, payload->bytes, payload->pos, out_index,
                                     error) == UASSET_OK;
}

static int test_graph(void) {
    const char* names[] = {"None",           "/Script/CoreUObject",
                           "Package",        "Class",
                           "Object",         "Asset",
                           "Root",           "SubA",
                           "SubB",           "PropName",
                           "ObjectProperty", "CDO"};
    uint32_t ni[12];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uasset_import_info import;
    uint32_t index = 0U;
    wire script0;
    wire script_empty;
    uasset_object_graph* graph = NULL;
    uasset_object_graph_node_info node;
    uasset_object_graph_edge_info edge;
    int32_t chain[4];
    uint32_t count = 0U;
    uint32_t child = 0U;
    uint32_t cdo = 0U;
    uint8_t found = 0U;
    int32_t cdo_class = 0;
    uasset_string path;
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
    /* Import 0: package /Script/CoreUObject; import 1: Class /Script/CoreUObject.Object. */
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

    size_t script_end = 0U;
    script_end = build_script(&script0, ni[9], ni[10], 1, -2, 1);
    /* Export 0: Root with one ObjectProperty reference to import 1 (-2). */
    if (!add_export(package, -2, 0, ni[6], &script0, (int64_t)script_end, 0U, &index, &error) ||
        index != 0U) {
        goto fail;
    }
    script_end = build_script(&script_empty, 0U, 0U, 0, 0, 0);
    /* Export 1: SubA owned by export 0 (+1). */
    if (!add_export(package, -2, 1, ni[7], &script_empty, (int64_t)script_end, 0U, &index,
                    &error) ||
        index != 1U) {
        goto fail;
    }
    /* Export 2: SubB owned by export 0 (+1). */
    if (!add_export(package, -2, 1, ni[8], &script_empty, (int64_t)script_end, 0U, &index,
                    &error) ||
        index != 2U) {
        goto fail;
    }
    /* Export 3: CDO flagged export whose class is import 1 (-2). */
    build_script(&script_empty, 0U, 0U, 0, 0, 0);
    {
        wire cdo_payload;
        cdo_payload.pos = 0U;
        cdo_payload.bytes[cdo_payload.pos++] = 0U; /* root control */
        put_name(&cdo_payload, 0U, 0U);            /* None */
        if (!add_export(package, -2, 0, ni[11], &cdo_payload, (int64_t)cdo_payload.pos, 0x10U,
                        &index, &error) ||
            index != 3U) {
            goto fail;
        }
    }
    if (uasset_package_build_object_graph(package, &graph, &error) != UASSET_OK || graph == NULL) {
        fprintf(stderr, "graph build failed: %s\n", error.message);
        goto fail;
    }
    if (uasset_object_graph_export_count(graph) != 4U ||
        uasset_object_graph_import_count(graph) != 2U) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_object_graph_get_export_node(graph, 0U, &node, &error) != UASSET_OK ||
        node.is_export != 1U || node.package_index != 1 || node.class_ref != -2 ||
        node.outer_ref != 0 || node.has_outer || node.is_subobject ||
        node.object_name.index != (int32_t)ni[6] || node.script_scanned != 1U ||
        node.is_class_default_object || !node.has_lazy_guid_marker || !node.has_lazy_guid ||
        node.lazy_guid_words[0] != 0x11111111U || node.lazy_guid_words[1] != 0x22222222U ||
        node.lazy_guid_words[2] != 0x33333333U || node.lazy_guid_words[3] != 0x44444444U) {
        fprintf(stderr,
                "export 0 node mismatch: export=%u pkg=%d class=%d outer=%d has_outer=%u sub=%u "
                "name=%u scan=%u cdo=%u\n",
                node.is_export, node.package_index, node.class_ref, node.outer_ref, node.has_outer,
                node.is_subobject, node.object_name.index, node.script_scanned,
                node.is_class_default_object);
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_object_graph_get_export_node(graph, 1U, &node, &error) != UASSET_OK ||
        node.package_index != 2 || node.outer_ref != 1 || !node.has_outer || !node.is_subobject ||
        node.object_name.index != (int32_t)ni[7]) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_object_graph_get_import_node(graph, 1U, &node, &error) != UASSET_OK ||
        node.is_export != 0U || node.package_index != -2 || node.outer_ref != -1 ||
        node.object_name.index != (int32_t)ni[4] ||
        node.import_class_name.index != (int32_t)ni[3] ||
        node.import_class_package.index != (int32_t)ni[1]) {
        goto fail;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_object_graph_get_export_node(graph, 3U, &node, &error) != UASSET_OK ||
        !node.is_class_default_object || node.object_flags != 0x10U || node.outer_chain_cycle ||
        node.has_lazy_guid_marker || node.has_lazy_guid) {
        goto fail;
    }
    memset(chain, 0, sizeof(chain));
    count = 0U;
    if (uasset_object_graph_get_outer_chain(graph, 2, chain, 4U, &count, &error) != UASSET_OK ||
        count != 2U || chain[0] != 2 || chain[1] != 1) {
        fprintf(stderr, "export outer chain mismatch\n");
        goto fail;
    }
    memset(chain, 0, sizeof(chain));
    if (uasset_object_graph_get_outer_chain(graph, -2, chain, 4U, &count, &error) != UASSET_OK ||
        count != 2U || chain[0] != -2 || chain[1] != -1) {
        goto fail;
    }
    count = 99U;
    if (uasset_object_graph_get_outer_chain(graph, 2, NULL, 0U, &count, &error) != UASSET_OK ||
        count != 2U) {
        goto fail;
    }
    if (uasset_object_graph_get_outer_chain(graph, 2, chain, 1U, &count, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        count != 2U) {
        goto fail;
    }
    if (uasset_object_graph_child_export_count(graph, 1, &count, &error) != UASSET_OK ||
        count != 2U ||
        uasset_object_graph_get_child_export(graph, 1, 0U, &child, &error) != UASSET_OK ||
        child != 1U ||
        uasset_object_graph_get_child_export(graph, 1, 1U, &child, &error) != UASSET_OK ||
        child != 2U ||
        uasset_object_graph_get_child_export(graph, 1, 2U, &child, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    found = 1U;
    if (uasset_object_graph_find_class_default_object(graph, -2, &cdo, &found, &error) !=
            UASSET_OK ||
        !found || cdo != 3U) {
        goto fail;
    }
    found = 0U;
    if (uasset_object_graph_get_default_object_class(graph, 3U, &cdo_class, &found, &error) !=
            UASSET_OK ||
        !found || cdo_class != -2) {
        goto fail;
    }
    if (uasset_object_graph_edge_count(graph) != 1U ||
        uasset_object_graph_export_edge_count(graph, 0U) != 1U ||
        uasset_object_graph_export_edge_count(graph, 1U) != 0U) {
        goto fail;
    }
    memset(&edge, 0, sizeof(edge));
    if (uasset_object_graph_get_export_edge(graph, 0U, 0U, &edge, &error) != UASSET_OK ||
        edge.kind != UASSET_OBJECT_GRAPH_REF_OBJECT || edge.target_package_index != -2 ||
        !edge.target_is_valid || edge.property_name.index != (int32_t)ni[9] ||
        edge.property_ordinal != 0U) {
        fprintf(stderr, "edge mismatch\n");
        goto fail;
    }
    if (uasset_object_graph_get_edge(graph, 0U, &edge, &error) != UASSET_OK ||
        edge.source_export_index != 0U) {
        goto fail;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_object_graph_get_object_path(graph, -2, &path, &error) != UASSET_OK ||
        path.length != strlen("/Script/CoreUObject.Object") ||
        memcmp(path.data, "/Script/CoreUObject.Object", path.length) != 0) {
        fprintf(stderr, "import path mismatch\n");
        uasset_string_release(&path);
        goto fail;
    }
    uasset_string_release(&path);
    memset(&path, 0, sizeof(path));
    if (uasset_object_graph_get_object_path(graph, 2, &path, &error) != UASSET_OK ||
        path.length != strlen("Root:SubA") || memcmp(path.data, "Root:SubA", path.length) != 0) {
        fprintf(stderr, "export path mismatch\n");
        uasset_string_release(&path);
        goto fail;
    }
    uasset_string_release(&path);
    uasset_object_graph_release(graph);
    uasset_package_release(package);
    return 1;
fail:
    uasset_object_graph_release(graph);
    uasset_package_release(package);
    return 0;
}

static int test_cycle(void) {
    uasset_error error;
    uasset_package* package = NULL;
    uint8_t payload = 0U;
    uint32_t index = 0U;
    uasset_export_info entry;
    uasset_object_graph* graph = NULL;
    uasset_object_graph_node_info node;
    int32_t chain[2];
    uint32_t count = 0U;
    memset(&error, 0, sizeof(error));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    if (uasset_package_add_name(package, "Asset", &index, &error) != UASSET_OK || index != 1U) {
        uasset_package_release(package);
        return 0;
    }
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.outer_index = 2; /* points to export 1 */
    entry.object_name.index = index;
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(package, &entry, &payload, 1U, &index, &error) != UASSET_OK ||
        index != 0U) {
        uasset_package_release(package);
        return 0;
    }
    entry.outer_index = 1; /* points to export 0 */
    if (uasset_package_add_export(package, &entry, &payload, 1U, &index, &error) != UASSET_OK ||
        index != 1U) {
        uasset_package_release(package);
        return 0;
    }
    if (uasset_package_build_object_graph(package, &graph, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    memset(&node, 0, sizeof(node));
    if (uasset_object_graph_get_export_node(graph, 0U, &node, &error) != UASSET_OK ||
        !node.outer_chain_cycle || !node.is_subobject) {
        uasset_object_graph_release(graph);
        uasset_package_release(package);
        return 0;
    }
    if (uasset_object_graph_get_outer_chain(graph, 1, chain, 2U, &count, &error) !=
        UASSET_ERROR_MALFORMED_STRUCTURE) {
        uasset_object_graph_release(graph);
        uasset_package_release(package);
        return 0;
    }
    uasset_string path;
    memset(&path, 0, sizeof(path));
    if (uasset_object_graph_get_object_path(graph, 1, &path, &error) !=
        UASSET_ERROR_MALFORMED_STRUCTURE) {
        uasset_object_graph_release(graph);
        uasset_package_release(package);
        return 0;
    }
    uasset_object_graph_release(graph);
    uasset_package_release(package);
    return 1;
}

static int test_soft_edges(void) {
    const char* names[] = {"None",
                           "/Script/CoreUObject",
                           "Package",
                           "Class",
                           "Object",
                           "Asset",
                           "SoftObjProp",
                           "SoftClassProp",
                           "SoftObjectProperty",
                           "SoftClassProperty",
                           "/Game/Test",
                           "Asset",
                           "/Script/Engine",
                           "Actor"};
    uint32_t ni[14];
    uasset_package* package = NULL;
    uasset_import_info import;
    uasset_error error;
    wire script;
    uint32_t index = 0U;
    uasset_object_graph* graph = NULL;
    uasset_object_graph_edge_info edge;
    uasset_string text;
    memset(&error, 0, sizeof(error));
    package = uasset_package_create(&error);
    if (package == NULL)
        return 0;
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (uasset_package_add_name(package, names[i], &ni[i], &error) != UASSET_OK)
            goto fail;
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[1];
    import.class_name.index = ni[2];
    import.object_name.index = ni[1];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 0U)
        goto fail;
    import.class_name.index = ni[3];
    import.object_name.index = ni[4];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK || index != 1U)
        goto fail;

    script.pos = 0U;
    script.bytes[script.pos++] = 0U; /* root class-control */
    /* SoftObjectProperty inline path: /Game/Test.Asset:Sub */
    put_name(&script, ni[6], 0U);
    put_name(&script, ni[8], 0U);
    put_u32(&script, 0U);
    put_u32(&script, 8U + 8U + 4U + 3U);
    script.bytes[script.pos++] = 0U;
    put_name(&script, ni[10], 0U);
    put_name(&script, ni[11], 0U);
    put_u32(&script, 3U);
    script.bytes[script.pos++] = 'S';
    script.bytes[script.pos++] = 'u';
    script.bytes[script.pos++] = 'b';
    /* SoftClassProperty inline path: /Script/Engine.Actor */
    put_name(&script, ni[7], 0U);
    put_name(&script, ni[9], 0U);
    put_u32(&script, 0U);
    put_u32(&script, 8U + 8U + 4U);
    script.bytes[script.pos++] = 0U;
    put_name(&script, ni[12], 0U);
    put_name(&script, ni[13], 0U);
    put_u32(&script, 0U);
    put_name(&script, 0U, 0U); /* None */
    const size_t script_end = script.pos;
    put_u32(&script, 0U); /* lazy marker absent */
    if (!add_export(package, -2, 0, ni[5], &script, (int64_t)script_end, 0U, &index, &error) ||
        index != 0U)
        goto fail;
    if (uasset_package_build_object_graph(package, &graph, &error) != UASSET_OK || graph == NULL)
        goto fail;
    if (uasset_object_graph_edge_count(graph) != 2U ||
        uasset_object_graph_export_edge_count(graph, 0U) != 2U)
        goto fail;

    memset(&edge, 0, sizeof(edge));
    if (uasset_object_graph_get_edge(graph, 0U, &edge, &error) != UASSET_OK ||
        edge.kind != UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT ||
        edge.property_name.index != (int32_t)ni[6] || edge.target_package_index != 0 ||
        !edge.target_is_valid || edge.soft_path_table_index != -1 ||
        edge.has_soft_path_table_index || !edge.has_soft_path_names ||
        edge.soft_package_name.index != (int32_t)ni[10] ||
        edge.soft_asset_name.index != (int32_t)ni[11])
        goto fail;
    memset(&text, 0, sizeof(text));
    if (uasset_object_graph_get_edge_reference_path(graph, 0U, &text, &error) != UASSET_OK ||
        text.length != strlen("/Game/Test.Asset:Sub") ||
        memcmp(text.data, "/Game/Test.Asset:Sub", text.length) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    memset(&edge, 0, sizeof(edge));
    if (uasset_object_graph_get_export_edge(graph, 0U, 1U, &edge, &error) != UASSET_OK ||
        edge.kind != UASSET_OBJECT_GRAPH_REF_SOFT_CLASS ||
        edge.property_name.index != (int32_t)ni[7] || edge.target_package_index != 0 ||
        !edge.target_is_valid || edge.soft_path_table_index != -1 || !edge.has_soft_path_names ||
        edge.soft_package_name.index != (int32_t)ni[12] ||
        edge.soft_asset_name.index != (int32_t)ni[13])
        goto fail;
    memset(&text, 0, sizeof(text));
    if (uasset_object_graph_get_export_edge_reference_path(graph, 0U, 1U, &text, &error) !=
            UASSET_OK ||
        text.length != strlen("/Script/Engine.Actor") ||
        memcmp(text.data, "/Script/Engine.Actor", text.length) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    uasset_object_graph_release(graph);
    uasset_package_release(package);
    return 1;
fail:
    uasset_object_graph_release(graph);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_graph() && test_cycle() && test_soft_edges() ? 0 : 1;
}

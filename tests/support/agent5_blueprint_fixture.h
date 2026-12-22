#ifndef LIBUASSET_AGENT5_BLUEPRINT_FIXTURE_H
#define LIBUASSET_AGENT5_BLUEPRINT_FIXTURE_H

/* Independent synthetic Blueprint wire/package builder for agent5 read-side
 * tests. It uses only the public C ABI and static specification layouts. */

#include <libuasset/libuasset.h>
#include <libuasset/libuasset_custom_versions.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define A5_BUF_CAPACITY 16384U
#define A5_CLASS_DEFAULT_OBJECT_FLAG 0x00000010U

typedef struct a5_buf {
    uint8_t data[A5_BUF_CAPACITY];
    size_t size;
} a5_buf;

typedef struct a5_type_node {
    uint32_t name;
    int32_t children;
} a5_type_node;

typedef struct a5_pkg {
    lu_package* package;
    int32_t core_top_ref;
    int32_t engine_top_ref;
    int32_t umg_top_ref;
    int32_t class_core_class_ref;
    int32_t class_blueprint_ref;
    int32_t class_blueprint_core_ref;
    int32_t class_bgc_ref;
    int32_t class_anim_blueprint_ref;
    int32_t class_widget_blueprint_ref;
    int32_t class_user_enum_ref;
    int32_t class_user_struct_ref;
    int32_t class_extension_ref;
    int32_t class_ed_graph_ref;
    int32_t class_ed_graph_node_ref;
    int32_t obj_interface_ref;
    int32_t obj_function_library_ref;
    int32_t obj_ed_graph_schema_ref;
    uint32_t n_none;
    uint32_t n_core;
    uint32_t n_engine;
    uint32_t n_umg;
    uint32_t n_package;
    uint32_t n_class;
    uint32_t n_object;
    uint32_t n_blueprint;
    uint32_t n_blueprint_core;
    uint32_t n_bgc;
    uint32_t n_anim_blueprint;
    uint32_t n_widget_blueprint;
    uint32_t n_user_enum;
    uint32_t n_user_struct;
    uint32_t n_extension;
    uint32_t n_ed_graph;
    uint32_t n_ed_graph_node;
    uint32_t n_interface;
    uint32_t n_function_library;
    uint32_t n_ed_graph_schema;
} a5_pkg;

static inline void a5_put_bytes(a5_buf* buf, const void* bytes, size_t size) {
    if (buf->size + size > A5_BUF_CAPACITY) {
        buf->size = A5_BUF_CAPACITY + 1U;
        return;
    }
    if (size != 0U) {
        memcpy(buf->data + buf->size, bytes, size);
    }
    buf->size += size;
}

static inline void a5_put_u8(a5_buf* buf, uint8_t value) {
    a5_put_bytes(buf, &value, 1U);
}

static inline void a5_put_u32(a5_buf* buf, uint32_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8U), (uint8_t)(value >> 16U),
                        (uint8_t)(value >> 24U)};
    a5_put_bytes(buf, bytes, 4U);
}

static inline void a5_put_i32(a5_buf* buf, int32_t value) {
    a5_put_u32(buf, (uint32_t)value);
}

static inline void a5_put_u64(a5_buf* buf, uint64_t value) {
    a5_put_u32(buf, (uint32_t)(value & 0xFFFFFFFFULL));
    a5_put_u32(buf, (uint32_t)(value >> 32U));
}

static inline void a5_put_name(a5_buf* buf, uint32_t name_index) {
    a5_put_u32(buf, name_index);
    a5_put_u32(buf, 0U);
}

static inline void a5_put_bool32(a5_buf* buf, int value) {
    a5_put_u32(buf, value ? 1U : 0U);
}

static inline void a5_put_fstring(a5_buf* buf, const char* text) {
    const size_t length = strlen(text);
    a5_put_i32(buf, (int32_t)(length + 1U));
    a5_put_bytes(buf, text, length);
    a5_put_u8(buf, 0U);
}

static inline void a5_put_guid(a5_buf* buf, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    a5_put_u32(buf, a);
    a5_put_u32(buf, b);
    a5_put_u32(buf, c);
    a5_put_u32(buf, d);
}

/* Base FText history (flags=0, history=0, Namespace, Key, SourceString). */
static inline void a5_put_ftext_base(a5_buf* buf, const char* namespace_text, const char* key_text,
                                     const char* source_text) {
    a5_put_u32(buf, 0U);
    a5_put_u8(buf, 0U);
    a5_put_fstring(buf, namespace_text);
    a5_put_fstring(buf, key_text);
    a5_put_fstring(buf, source_text);
}

/* None FText: flags, history=-1, culture-invariant bool, optional string. */
static inline void a5_put_ftext_none(a5_buf* buf, const char* invariant) {
    a5_put_u32(buf, 0U);
    a5_put_u8(buf, 0xFFU);
    if (invariant == NULL) {
        a5_put_bool32(buf, 0);
    } else {
        a5_put_bool32(buf, 1);
        a5_put_fstring(buf, invariant);
    }
}

/* Modern property tag. flags bits: 0x01 ArrayIndex, 0x02 PropertyGuid,
 * 0x04 Extensions (unsupported here), 0x10 BoolTrue, 0x20 SkippedSerialize. */
static inline void a5_put_tag(a5_buf* buf, uint32_t property_name, const a5_type_node* nodes,
                              size_t node_count, uint8_t flags, const uint8_t* property_guid,
                              const uint8_t* value, size_t value_size) {
    a5_put_name(buf, property_name);
    for (size_t index = 0; index < node_count; ++index) {
        a5_put_name(buf, nodes[index].name);
        a5_put_i32(buf, nodes[index].children);
    }
    a5_put_i32(buf, (int32_t)value_size);
    a5_put_u8(buf, flags);
    if ((flags & 0x01U) != 0U) {
        a5_put_i32(buf, 0);
    }
    if ((flags & 0x02U) != 0U) {
        if (property_guid != NULL) {
            a5_put_bytes(buf, property_guid, 16U);
        } else {
            uint8_t zero[16] = {0};
            a5_put_bytes(buf, zero, 16U);
        }
    }
    if (value_size != 0U) {
        a5_put_bytes(buf, value, value_size);
    }
}

/* Simple single-node property tag value helper. */
static inline void a5_put_tag_simple(a5_buf* buf, uint32_t property_name, uint32_t type_name,
                                     uint8_t flags, const uint8_t* value, size_t value_size) {
    const a5_type_node nodes[1] = {{type_name, 0}};
    a5_put_tag(buf, property_name, nodes, 1U, flags, NULL, value, value_size);
}

static inline void a5_put_terminator(a5_buf* buf) { a5_put_name(buf, 0U); }

static inline uint32_t a5_add_name(lu_package* package, const char* text) {
    uint32_t index = 0U;
    lu_error error = {0};
    if (lu_package_add_name(package, text, &index, &error) != LU_OK) {
        return UINT32_MAX;
    }
    return index;
}

static inline int32_t a5_add_import(lu_package* package, uint32_t class_package,
                                    uint32_t class_name, uint32_t object_name, int32_t outer_index) {
    lu_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = (int32_t)class_package;
    import.class_name.index = (int32_t)class_name;
    import.object_name.index = (int32_t)object_name;
    import.outer_index = outer_index;
    uint32_t index = 0U;
    lu_error error = {0};
    if (lu_package_add_import(package, &import, &index, &error) != LU_OK) {
        return 0;
    }
    return -(int32_t)(index + 1U);
}

static inline int32_t a5_add_object_import(a5_pkg* fixture, int32_t package_top_ref,
                                           const char* object_name) {
    const uint32_t name = a5_add_name(fixture->package, object_name);
    return a5_add_import(fixture->package, fixture->n_core, fixture->n_class, name,
                         package_top_ref);
}

static inline int a5_setup_package(a5_pkg* fixture) {
    memset(fixture, 0, sizeof(*fixture));
    lu_error error = {0};
    fixture->package = lu_package_create(&error);
    if (fixture->package == NULL) {
        return 0;
    }
    const lu_custom_version_key editor_key = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
    if (lu_package_declare_custom_version(fixture->package, editor_key, 64, &error) != LU_OK) {
        return 0;
    }
    fixture->n_none = 0U;
    fixture->n_core = a5_add_name(fixture->package, "/Script/CoreUObject");
    fixture->n_engine = a5_add_name(fixture->package, "/Script/Engine");
    fixture->n_umg = a5_add_name(fixture->package, "/Script/UMG");
    fixture->n_package = a5_add_name(fixture->package, "Package");
    fixture->n_class = a5_add_name(fixture->package, "Class");
    fixture->n_object = a5_add_name(fixture->package, "Object");
    fixture->n_blueprint = a5_add_name(fixture->package, "Blueprint");
    fixture->n_blueprint_core = a5_add_name(fixture->package, "BlueprintCore");
    fixture->n_bgc = a5_add_name(fixture->package, "BlueprintGeneratedClass");
    fixture->n_anim_blueprint = a5_add_name(fixture->package, "AnimBlueprint");
    fixture->n_widget_blueprint = a5_add_name(fixture->package, "WidgetBlueprint");
    fixture->n_user_enum = a5_add_name(fixture->package, "UserDefinedEnum");
    fixture->n_user_struct = a5_add_name(fixture->package, "UserDefinedStruct");
    fixture->n_extension = a5_add_name(fixture->package, "BlueprintExtension");
    fixture->n_ed_graph = a5_add_name(fixture->package, "EdGraph");
    fixture->n_ed_graph_node = a5_add_name(fixture->package, "EdGraphNode");
    fixture->n_interface = a5_add_name(fixture->package, "Interface");
    fixture->n_function_library = a5_add_name(fixture->package, "BlueprintFunctionLibrary");
    fixture->n_ed_graph_schema = a5_add_name(fixture->package, "EdGraphSchema");

    fixture->core_top_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_package, fixture->n_core, 0);
    fixture->engine_top_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_package, fixture->n_engine, 0);
    fixture->umg_top_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_package, fixture->n_umg, 0);
    fixture->class_core_class_ref = a5_add_import(fixture->package, fixture->n_core,
                                                  fixture->n_class, fixture->n_class,
                                                  fixture->core_top_ref);
    fixture->class_blueprint_ref = a5_add_import(fixture->package, fixture->n_core,
                                                 fixture->n_class, fixture->n_blueprint,
                                                 fixture->engine_top_ref);
    fixture->class_blueprint_core_ref = a5_add_import(fixture->package, fixture->n_core,
                                                      fixture->n_class, fixture->n_blueprint_core,
                                                      fixture->engine_top_ref);
    fixture->class_bgc_ref = a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                           fixture->n_bgc, fixture->engine_top_ref);
    fixture->class_anim_blueprint_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_anim_blueprint, fixture->engine_top_ref);
    fixture->class_widget_blueprint_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_widget_blueprint, fixture->umg_top_ref);
    fixture->class_user_enum_ref = a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                                 fixture->n_user_enum, fixture->engine_top_ref);
    fixture->class_user_struct_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_user_struct, fixture->engine_top_ref);
    fixture->class_extension_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_extension, fixture->engine_top_ref);
    fixture->class_ed_graph_ref = a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                                fixture->n_ed_graph, fixture->engine_top_ref);
    fixture->class_ed_graph_node_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_ed_graph_node, fixture->engine_top_ref);
    fixture->obj_interface_ref = a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                               fixture->n_interface, fixture->core_top_ref);
    fixture->obj_function_library_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_function_library, fixture->engine_top_ref);
    fixture->obj_ed_graph_schema_ref =
        a5_add_import(fixture->package, fixture->n_core, fixture->n_class,
                      fixture->n_ed_graph_schema, fixture->engine_top_ref);
    return fixture->package != NULL;
}

static inline void a5_release_package(a5_pkg* fixture) {
    if (fixture->package != NULL) {
        lu_package_release(fixture->package);
        fixture->package = NULL;
    }
}

/* Adds one export whose payload starts at script offset 0 and ends at script_end. */
static inline int a5_add_export(a5_pkg* fixture, int32_t class_ref, uint32_t object_name,
                                const uint8_t* payload, size_t payload_size, int64_t script_end,
                                uint32_t object_flags) {
    uint32_t name = object_name;
    if (name == 0U) {
        name = a5_add_name(fixture->package, "Asset");
    }
    lu_export_info info;
    memset(&info, 0, sizeof(info));
    info.class_index = class_ref;
    info.object_name.index = (int32_t)name;
    info.first_export_dependency = -1;
    info.object_flags = object_flags;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = script_end;
    uint32_t index = 0U;
    lu_error error = {0};
    if (lu_package_add_export(fixture->package, &info, payload, payload_size, &index, &error) !=
        LU_OK) {
        return -1;
    }
    return (int)index;
}

static inline uint32_t a5_tag_name(a5_pkg* fixture, const char* name) {
    return a5_add_name(fixture->package, name);
}

static inline size_t a5_add_bool_tag(a5_buf* buf, uint32_t property_name, uint32_t bool_type_name,
                                     int value) {
    const size_t before = buf->size;
    a5_put_tag_simple(buf, property_name, bool_type_name, value ? 0x10U : 0U, NULL, 0U);
    return buf->size - before;
}

#endif /* LIBUASSET_AGENT5_BLUEPRINT_FIXTURE_H */

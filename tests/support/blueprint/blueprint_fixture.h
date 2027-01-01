// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_BLUEPRINT_FIXTURE_H
#define LIBUASSET_BLUEPRINT_FIXTURE_H

/* Independent synthetic Blueprint wire/package builder for read-side tests. It uses only the
 * public C ABI and static specification layouts. */

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define BLUEPRINT_FIXTURE_BUF_CAPACITY 16384U
#define BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG 0x00000010U

typedef struct blueprint_fixture_buf {
    uint8_t data[BLUEPRINT_FIXTURE_BUF_CAPACITY];
    size_t size;
} blueprint_fixture_buf;

typedef struct blueprint_fixture_type_node {
    uint32_t name;
    int32_t children;
} blueprint_fixture_type_node;

typedef struct blueprint_fixture_pkg {
    uasset_package* package;
    int32_t core_top_ref;
    int32_t engine_top_ref;
    int32_t umg_top_ref;
    int32_t class_core_class_ref;
    int32_t class_blueprint_ref;
    int32_t class_blueprint_core_ref;
    int32_t class_bgc_ref;
    int32_t class_anim_bgc_ref;
    int32_t class_widget_bgc_ref;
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
    uint32_t n_anim_bgc;
    uint32_t n_widget_bgc;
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
} blueprint_fixture_pkg;

/** Returns a zero-initialized uasset_error for fixture API calls. */
static inline uasset_error blueprint_fixture_zero_error(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    return error;
}

static inline void blueprint_fixture_put_bytes(blueprint_fixture_buf* buf, const void* bytes,
                                               size_t size) {
    if (buf->size + size > BLUEPRINT_FIXTURE_BUF_CAPACITY) {
        buf->size = BLUEPRINT_FIXTURE_BUF_CAPACITY + 1U;
        return;
    }
    if (size != 0U) {
        memcpy(buf->data + buf->size, bytes, size);
    }
    buf->size += size;
}

static inline void blueprint_fixture_put_u8(blueprint_fixture_buf* buf, uint8_t value) {
    blueprint_fixture_put_bytes(buf, &value, 1U);
}

static inline void blueprint_fixture_put_u32(blueprint_fixture_buf* buf, uint32_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8U), (uint8_t)(value >> 16U),
                        (uint8_t)(value >> 24U)};
    blueprint_fixture_put_bytes(buf, bytes, 4U);
}

static inline void blueprint_fixture_put_i32(blueprint_fixture_buf* buf, int32_t value) {
    blueprint_fixture_put_u32(buf, (uint32_t)value);
}

static inline void blueprint_fixture_put_u64(blueprint_fixture_buf* buf, uint64_t value) {
    blueprint_fixture_put_u32(buf, (uint32_t)(value & 0xFFFFFFFFULL));
    blueprint_fixture_put_u32(buf, (uint32_t)(value >> 32U));
}

static inline void blueprint_fixture_put_name(blueprint_fixture_buf* buf, uint32_t name_index) {
    blueprint_fixture_put_u32(buf, name_index);
    blueprint_fixture_put_u32(buf, 0U);
}

static inline void blueprint_fixture_put_bool32(blueprint_fixture_buf* buf, int value) {
    blueprint_fixture_put_u32(buf, value ? 1U : 0U);
}

static inline void blueprint_fixture_put_fstring(blueprint_fixture_buf* buf, const char* text) {
    const size_t length = strlen(text);
    blueprint_fixture_put_i32(buf, (int32_t)(length + 1U));
    blueprint_fixture_put_bytes(buf, text, length);
    blueprint_fixture_put_u8(buf, 0U);
}

static inline void blueprint_fixture_put_guid(blueprint_fixture_buf* buf, uint32_t a, uint32_t b,
                                              uint32_t c, uint32_t d) {
    blueprint_fixture_put_u32(buf, a);
    blueprint_fixture_put_u32(buf, b);
    blueprint_fixture_put_u32(buf, c);
    blueprint_fixture_put_u32(buf, d);
}

/* Base FText history (flags=0, history=0, Namespace, Key, SourceString). */
static inline void blueprint_fixture_put_ftext_base(blueprint_fixture_buf* buf,
                                                    const char* namespace_text,
                                                    const char* key_text, const char* source_text) {
    blueprint_fixture_put_u32(buf, 0U);
    blueprint_fixture_put_u8(buf, 0U);
    blueprint_fixture_put_fstring(buf, namespace_text);
    blueprint_fixture_put_fstring(buf, key_text);
    blueprint_fixture_put_fstring(buf, source_text);
}

/* None FText: flags, history=-1, culture-invariant bool, optional string. */
static inline void blueprint_fixture_put_ftext_none(blueprint_fixture_buf* buf,
                                                    const char* invariant) {
    blueprint_fixture_put_u32(buf, 0U);
    blueprint_fixture_put_u8(buf, 0xFFU);
    if (invariant == NULL) {
        blueprint_fixture_put_bool32(buf, 0);
    } else {
        blueprint_fixture_put_bool32(buf, 1);
        blueprint_fixture_put_fstring(buf, invariant);
    }
}

/* Modern property tag. flags bits: 0x01 ArrayIndex, 0x02 PropertyGuid,
 * 0x04 Extensions (unsupported here), 0x10 BoolTrue, 0x20 SkippedSerialize. */
static inline void blueprint_fixture_put_tag(blueprint_fixture_buf* buf, uint32_t property_name,
                                             const blueprint_fixture_type_node* nodes,
                                             size_t node_count, uint8_t flags,
                                             const uint8_t* property_guid, const uint8_t* value,
                                             size_t value_size) {
    blueprint_fixture_put_name(buf, property_name);
    for (size_t index = 0; index < node_count; ++index) {
        blueprint_fixture_put_name(buf, nodes[index].name);
        blueprint_fixture_put_i32(buf, nodes[index].children);
    }
    blueprint_fixture_put_i32(buf, (int32_t)value_size);
    blueprint_fixture_put_u8(buf, flags);
    if ((flags & 0x01U) != 0U) {
        blueprint_fixture_put_i32(buf, 0);
    }
    if ((flags & 0x02U) != 0U) {
        if (property_guid != NULL) {
            blueprint_fixture_put_bytes(buf, property_guid, 16U);
        } else {
            uint8_t zero[16] = {0};
            blueprint_fixture_put_bytes(buf, zero, 16U);
        }
    }
    if (value_size != 0U) {
        blueprint_fixture_put_bytes(buf, value, value_size);
    }
}

/* Simple single-node property tag value helper. */
static inline void blueprint_fixture_put_tag_simple(blueprint_fixture_buf* buf,
                                                    uint32_t property_name, uint32_t type_name,
                                                    uint8_t flags, const uint8_t* value,
                                                    size_t value_size) {
    const blueprint_fixture_type_node nodes[1] = {{type_name, 0}};
    blueprint_fixture_put_tag(buf, property_name, nodes, 1U, flags, NULL, value, value_size);
}

static inline void blueprint_fixture_put_terminator(blueprint_fixture_buf* buf) {
    blueprint_fixture_put_name(buf, 0U);
}

static inline uint32_t blueprint_fixture_add_name(uasset_package* package, const char* text) {
    uint32_t index = 0U;
    uasset_error error = blueprint_fixture_zero_error();
    if (uasset_package_add_name(package, text, &index, &error) != UASSET_OK) {
        return UINT32_MAX;
    }
    return index;
}

static inline int32_t blueprint_fixture_add_import(uasset_package* package, uint32_t class_package,
                                                   uint32_t class_name, uint32_t object_name,
                                                   int32_t outer_index) {
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = (int32_t)class_package;
    import.class_name.index = (int32_t)class_name;
    import.object_name.index = (int32_t)object_name;
    import.outer_index = outer_index;
    uint32_t index = 0U;
    uasset_error error = blueprint_fixture_zero_error();
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        return 0;
    }
    return -(int32_t)(index + 1U);
}

static inline int32_t blueprint_fixture_add_object_import(blueprint_fixture_pkg* fixture,
                                                          int32_t package_top_ref,
                                                          const char* object_name) {
    const uint32_t name = blueprint_fixture_add_name(fixture->package, object_name);
    return blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class, name,
                                        package_top_ref);
}

static inline int blueprint_fixture_setup_package(blueprint_fixture_pkg* fixture) {
    memset(fixture, 0, sizeof(*fixture));
    uasset_error error = blueprint_fixture_zero_error();
    fixture->package = uasset_package_create(&error);
    if (fixture->package == NULL) {
        return 0;
    }
    const uasset_custom_version_key editor_key = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU,
                                                  0x2E46BB41U};
    if (uasset_package_declare_custom_version(fixture->package, editor_key, 40, &error) !=
        UASSET_OK) {
        return 0;
    }
    fixture->n_none = 0U;
    fixture->n_core = blueprint_fixture_add_name(fixture->package, "/Script/CoreUObject");
    fixture->n_engine = blueprint_fixture_add_name(fixture->package, "/Script/Engine");
    fixture->n_umg = blueprint_fixture_add_name(fixture->package, "/Script/UMG");
    fixture->n_package = blueprint_fixture_add_name(fixture->package, "Package");
    fixture->n_class = blueprint_fixture_add_name(fixture->package, "Class");
    fixture->n_object = blueprint_fixture_add_name(fixture->package, "Object");
    fixture->n_blueprint = blueprint_fixture_add_name(fixture->package, "Blueprint");
    fixture->n_blueprint_core = blueprint_fixture_add_name(fixture->package, "BlueprintCore");
    fixture->n_bgc = blueprint_fixture_add_name(fixture->package, "BlueprintGeneratedClass");
    fixture->n_anim_bgc =
        blueprint_fixture_add_name(fixture->package, "AnimBlueprintGeneratedClass");
    fixture->n_widget_bgc =
        blueprint_fixture_add_name(fixture->package, "WidgetBlueprintGeneratedClass");
    fixture->n_anim_blueprint = blueprint_fixture_add_name(fixture->package, "AnimBlueprint");
    fixture->n_widget_blueprint = blueprint_fixture_add_name(fixture->package, "WidgetBlueprint");
    fixture->n_user_enum = blueprint_fixture_add_name(fixture->package, "UserDefinedEnum");
    fixture->n_user_struct = blueprint_fixture_add_name(fixture->package, "UserDefinedStruct");
    fixture->n_extension = blueprint_fixture_add_name(fixture->package, "BlueprintExtension");
    fixture->n_ed_graph = blueprint_fixture_add_name(fixture->package, "EdGraph");
    fixture->n_ed_graph_node = blueprint_fixture_add_name(fixture->package, "EdGraphNode");
    fixture->n_interface = blueprint_fixture_add_name(fixture->package, "Interface");
    fixture->n_function_library =
        blueprint_fixture_add_name(fixture->package, "BlueprintFunctionLibrary");
    fixture->n_ed_graph_schema = blueprint_fixture_add_name(fixture->package, "EdGraphSchema");

    fixture->core_top_ref = blueprint_fixture_add_import(fixture->package, fixture->n_core,
                                                         fixture->n_package, fixture->n_core, 0);
    fixture->engine_top_ref = blueprint_fixture_add_import(
        fixture->package, fixture->n_core, fixture->n_package, fixture->n_engine, 0);
    fixture->umg_top_ref = blueprint_fixture_add_import(fixture->package, fixture->n_core,
                                                        fixture->n_package, fixture->n_umg, 0);
    fixture->class_core_class_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_class, fixture->core_top_ref);
    fixture->class_blueprint_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_blueprint, fixture->engine_top_ref);
    fixture->class_blueprint_core_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_blueprint_core, fixture->engine_top_ref);
    fixture->class_bgc_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_bgc, fixture->engine_top_ref);
    fixture->class_anim_blueprint_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_anim_blueprint, fixture->engine_top_ref);
    fixture->class_widget_blueprint_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_widget_blueprint, fixture->umg_top_ref);
    fixture->class_user_enum_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_user_enum, fixture->engine_top_ref);
    fixture->class_user_struct_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_user_struct, fixture->engine_top_ref);
    fixture->class_extension_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_extension, fixture->engine_top_ref);
    fixture->class_ed_graph_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_ed_graph, fixture->engine_top_ref);
    fixture->class_ed_graph_node_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_ed_graph_node, fixture->engine_top_ref);
    fixture->obj_interface_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_interface, fixture->core_top_ref);
    fixture->obj_function_library_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_function_library, fixture->engine_top_ref);
    fixture->obj_ed_graph_schema_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_ed_graph_schema, fixture->engine_top_ref);
    fixture->class_anim_bgc_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_anim_bgc, fixture->engine_top_ref);
    fixture->class_widget_bgc_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_widget_bgc, fixture->umg_top_ref);
    return fixture->package != NULL;
}

static inline void blueprint_fixture_release_package(blueprint_fixture_pkg* fixture) {
    if (fixture->package != NULL) {
        uasset_package_release(fixture->package);
        fixture->package = NULL;
    }
}

/* Adds one export whose payload starts at script offset 0 and ends at script_end. */
static inline int blueprint_fixture_add_export(blueprint_fixture_pkg* fixture, int32_t class_ref,
                                               uint32_t object_name, const uint8_t* payload,
                                               size_t payload_size, int64_t script_end,
                                               uint32_t object_flags) {
    uint32_t name = object_name;
    if (name == 0U) {
        name = blueprint_fixture_add_name(fixture->package, "Asset");
    }
    uasset_export_info info;
    memset(&info, 0, sizeof(info));
    info.class_index = class_ref;
    info.object_name.index = (int32_t)name;
    info.first_export_dependency = -1;
    info.object_flags = object_flags;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = script_end;
    uint32_t index = 0U;
    uasset_error error = blueprint_fixture_zero_error();
    if (uasset_package_add_export(fixture->package, &info, payload, payload_size, &index, &error) !=
        UASSET_OK) {
        return -1;
    }
    return (int)index;
}

static inline uint32_t blueprint_fixture_tag_name(blueprint_fixture_pkg* fixture,
                                                  const char* name) {
    return blueprint_fixture_add_name(fixture->package, name);
}

static inline size_t blueprint_fixture_add_bool_tag(blueprint_fixture_buf* buf,
                                                    uint32_t property_name, uint32_t bool_type_name,
                                                    int value) {
    const size_t before = buf->size;
    blueprint_fixture_put_tag_simple(buf, property_name, bool_type_name, value ? 0x10U : 0U, NULL,
                                     0U);
    return buf->size - before;
}

#endif /* LIBUASSET_BLUEPRINT_FIXTURE_H */

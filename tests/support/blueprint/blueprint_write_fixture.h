// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_BLUEPRINT_WRITE_FIXTURE_H
#define LIBUASSET_BLUEPRINT_WRITE_FIXTURE_H

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/objects/object_payload.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uasset_blueprint_format bp_format;

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct wire_buf {
    uint8_t data[4096];
    size_t size;
    uint8_t swapped;
} wire_buf;

static inline void put_u8(wire_buf* b, uint8_t v) {
    CHECK(b->size < sizeof b->data);
    if (b->size < sizeof b->data)
        b->data[b->size++] = v;
}
static inline void put_u32(wire_buf* b, uint32_t v) {
    for (uint32_t i = 0; i < 4U; ++i)
        put_u8(b, (uint8_t)(v >> (8U * (b->swapped ? 3U - i : i))));
}
static inline void put_i32(wire_buf* b, int32_t v) {
    put_u32(b, (uint32_t)v);
}
static inline void put_bool(wire_buf* b, int v) {
    put_u32(b, v ? 1U : 0U);
}
static inline void put_name(wire_buf* b, uint32_t idx, int32_t num) {
    put_i32(b, (int32_t)idx);
    put_i32(b, num);
}
static inline void put_guid(wire_buf* b, uint32_t a, uint32_t c2, uint32_t c, uint32_t d) {
    put_u32(b, a);
    put_u32(b, c2);
    put_u32(b, c);
    put_u32(b, d);
}
static inline void put_bytes(wire_buf* b, const uint8_t* data, size_t size) {
    for (size_t i = 0; i < size; ++i)
        put_u8(b, data[i]);
}
static inline void put_fstring_raw(wire_buf* b, const char* text, size_t length) {
    put_i32(b, (int32_t)(length + 1U));
    for (size_t i = 0; i < length; ++i)
        put_u8(b, (uint8_t)text[i]);
    put_u8(b, 0U);
}
static inline void put_ftext_none(wire_buf* b) {
    put_u32(b, 0U);
    put_u8(b, 0xFFU);
}

static inline bp_format modern_format(uint8_t swapped, uint8_t editor_only) {
    bp_format f;
    memset(&f, 0, sizeof f);
    f.struct_size = (uint32_t)sizeof f;
    f.swapped = swapped;
    f.file_version_ue4 = 522;
    f.blueprints_object_version = 10;
    f.framework_object_version = 31;
    f.release_object_version = 32;
    f.ue5_main_stream_version = 50;
    f.ue5_release_stream_version = 36;
    f.has_editor_only_data = editor_only;
    return f;
}

static inline uasset_blueprint_pin_type_desc simple_pin_type(uint32_t cat, uint32_t sub) {
    uasset_blueprint_pin_type_desc t;
    memset(&t, 0, sizeof t);
    t.struct_size = (uint32_t)sizeof t;
    t.pin_category.index = (int32_t)cat;
    t.pin_sub_category.index = (int32_t)sub;
    t.container_type = 0U;
    return t;
}

static inline void expected_pin_type(wire_buf* w, uint32_t cat, uint32_t sub) {
    put_name(w, cat, 0);
    put_name(w, sub, 0);
    put_i32(w, 0);
    put_u8(w, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
    put_i32(w, 0);
    put_name(w, 0U, 0);
    put_guid(w, 0U, 0U, 0U, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
}

static inline void expected_pin(wire_buf* w, int32_t owning, uint32_t a, uint32_t b, uint32_t c,
                                uint32_t d, uint32_t pin_name, int editor_only, uint8_t direction,
                                uint32_t cat, uint32_t sub, const char* tooltip, const char* def,
                                const char* autodef, uint32_t guid_b0, uint8_t has_linked,
                                uint8_t null_parent) {
    (void)guid_b0;
    put_i32(w, owning);
    put_guid(w, a, b, c, d);
    put_name(w, pin_name, 0);
    if (editor_only)
        put_ftext_none(w);
    put_i32(w, 7);
    put_fstring_raw(w, tooltip, strlen(tooltip));
    put_u8(w, direction);
    expected_pin_type(w, cat, sub);
    put_fstring_raw(w, def, strlen(def));
    put_fstring_raw(w, autodef, strlen(autodef));
    put_i32(w, 0);
    put_ftext_none(w);
    put_i32(w, has_linked ? 1 : 0);
    if (has_linked) {
        put_bool(w, 0U);
        put_i32(w, -1);
        put_guid(w, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    }
    put_i32(w, 0);
    put_bool(w, null_parent ? 1U : 0U);
    put_bool(w, 1U);
    if (editor_only) {
        put_guid(w, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
        put_u32(w, 0xA5U);
    }
}

static inline uasset_blueprint_pin_desc pin_desc(int32_t owning, uint32_t a, uint32_t b, uint32_t c,
                                                 uint32_t d, uint32_t pin_name, uint8_t direction,
                                                 uint32_t cat, uint32_t sub) {
    uasset_blueprint_pin_desc p;
    memset(&p, 0, sizeof p);
    p.struct_size = (uint32_t)sizeof p;
    p.owning_node = owning;
    p.pin_id[0] = (uint8_t)a;
    p.pin_id[4] = (uint8_t)b;
    p.pin_id[8] = (uint8_t)c;
    p.pin_id[12] = (uint8_t)d;
    p.pin_name.index = (int32_t)pin_name;
    p.source_index = 7;
    p.pin_tool_tip = "Tip";
    p.pin_tool_tip_size = 3U;
    p.direction = direction;
    p.pin_type = simple_pin_type(cat, sub);
    p.default_value = "Default";
    p.default_value_size = 7U;
    p.autogenerated_default_value = "Auto";
    p.autogenerated_default_value_size = 4U;
    p.default_object = 0;
    p.parent_pin.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    p.parent_pin.struct_size = (uint32_t)sizeof(uasset_blueprint_pin_ref);
    p.reference_pass_through_connection.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    p.reference_pass_through_connection.struct_size = (uint32_t)sizeof(uasset_blueprint_pin_ref);
    p.flags = 0xA5U;
    p.persistent_guid[0] = 0xB1U;
    p.persistent_guid[4] = 0xB2U;
    p.persistent_guid[8] = 0xB3U;
    p.persistent_guid[12] = 0xB4U;
    return p;
}

#endif

// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_BLUEPRINT_NODE_FIXTURE_H
#define LIBUASSET_BLUEPRINT_NODE_FIXTURE_H

/* Synthetic native node payload builders shared by graph/node tests. */

#include "support/blueprint/blueprint_graph_fixture.h"

typedef struct blueprint_node_pin {
    int is_null;
    int32_t owning_ref;
    uint32_t guid[4];
    uint32_t name_index;
    const blueprint_graph_ref* links;
    size_t link_count;
    const blueprint_graph_ref* sub_pins;
    size_t sub_pin_count;
    int has_parent;
    blueprint_graph_ref parent;
    int has_pass_through;
    blueprint_graph_ref pass_through;
} blueprint_node_pin;

/* Appends a full UEdGraphNode pin body with subpins/parent/pass-through. */
static inline void blueprint_node_put_one_pin_body(blueprint_fixture_pkg* pkg,
                                                   blueprint_fixture_buf* out,
                                                   const blueprint_node_pin* pin) {
    const uint32_t n_pin_category = blueprint_fixture_tag_name(pkg, "PinCategory");
    const uint32_t n_pin_sub_category = blueprint_fixture_tag_name(pkg, "PinSubCategory");
    const uint32_t n_member = blueprint_fixture_tag_name(pkg, "MemberName");
    blueprint_fixture_put_i32(out, pin->owning_ref);
    blueprint_fixture_put_guid(out, pin->guid[0], pin->guid[1], pin->guid[2], pin->guid[3]);
    blueprint_fixture_put_name(out, pin->name_index);
    blueprint_fixture_put_ftext_none(out, NULL);
    blueprint_fixture_put_i32(out, 5);
    blueprint_fixture_put_fstring(out, "Tip");
    blueprint_fixture_put_u8(out, 1U);
    blueprint_fixture_put_name(out, n_pin_category);
    blueprint_fixture_put_name(out, n_pin_sub_category);
    blueprint_fixture_put_i32(out, 0);
    blueprint_fixture_put_u8(out, 0U);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_i32(out, 0);
    blueprint_fixture_put_name(out, n_member);
    blueprint_fixture_put_guid(out, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_fstring(out, "Default");
    blueprint_fixture_put_fstring(out, "Auto");
    blueprint_fixture_put_i32(out, 0);
    blueprint_fixture_put_ftext_none(out, NULL);
    blueprint_graph_put_ref_array(out, pin->links, pin->link_count);
    blueprint_graph_put_ref_array(out, pin->sub_pins, pin->sub_pin_count);
    if (pin->has_parent) {
        blueprint_graph_ref refs[1] = {pin->parent};
        blueprint_fixture_put_bool32(out, 0);
        blueprint_fixture_put_i32(out, refs[0].owning_node);
        blueprint_fixture_put_guid(out, refs[0].guid[0], refs[0].guid[1], refs[0].guid[2],
                                   refs[0].guid[3]);
    } else {
        blueprint_fixture_put_bool32(out, 1);
    }
    if (pin->has_pass_through) {
        blueprint_fixture_put_bool32(out, 0);
        blueprint_fixture_put_i32(out, pin->pass_through.owning_node);
        blueprint_fixture_put_guid(out, pin->pass_through.guid[0], pin->pass_through.guid[1],
                                   pin->pass_through.guid[2], pin->pass_through.guid[3]);
    } else {
        blueprint_fixture_put_bool32(out, 1);
    }
    blueprint_fixture_put_guid(out, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(out, 0xA5U);
}

/* Appends the optimized Pins array from blueprint_node_pin descriptors. */
static inline void blueprint_node_put_pin_array(blueprint_fixture_pkg* pkg,
                                                blueprint_fixture_buf* out,
                                                const blueprint_node_pin* pins, size_t count) {
    blueprint_fixture_put_i32(out, (int32_t)count);
    for (size_t index = 0U; index < count; ++index) {
        if (pins[index].is_null) {
            blueprint_fixture_put_bool32(out, 1);
            continue;
        }
        blueprint_fixture_put_bool32(out, 0);
        blueprint_fixture_put_i32(out, pins[index].owning_ref);
        blueprint_fixture_put_guid(out, pins[index].guid[0], pins[index].guid[1],
                                   pins[index].guid[2], pins[index].guid[3]);
        blueprint_node_put_one_pin_body(pkg, out, &pins[index]);
    }
}

/* Appends one FEdGraphPinType record matching modern UE5 test gates. */
static inline void blueprint_node_put_pin_type(blueprint_fixture_pkg* pkg,
                                               blueprint_fixture_buf* out, const char* category) {
    blueprint_fixture_put_name(out, blueprint_fixture_tag_name(pkg, category));
    blueprint_fixture_put_name(out, blueprint_fixture_tag_name(pkg, "SubCategory"));
    blueprint_fixture_put_i32(out, 0);
    blueprint_fixture_put_u8(out, 0U);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_i32(out, 0);
    blueprint_fixture_put_name(out, blueprint_fixture_tag_name(pkg, "MemberName"));
    blueprint_fixture_put_guid(out, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
    blueprint_fixture_put_bool32(out, 0);
}

/* Appends TArray<FUserPinInfo> in the modern (UE4 >= 456) layout. */
static inline void blueprint_node_put_user_pin_infos(blueprint_fixture_pkg* pkg,
                                                     blueprint_fixture_buf* out, size_t count) {
    blueprint_fixture_put_i32(out, (int32_t)count);
    for (size_t index = 0U; index < count; ++index) {
        const char* name = index == 0U ? "NewPin" : "OtherPin";
        blueprint_fixture_put_name(out, blueprint_fixture_tag_name(pkg, name));
        blueprint_node_put_pin_type(pkg, out, index == 0U ? "exec" : "bool");
        blueprint_fixture_put_u8(out, (uint8_t)(index == 0U ? 0U : 1U));
        blueprint_fixture_put_fstring(out, index == 0U ? "DefaultA" : "DefaultB");
    }
}

/* Appends one modern FUserPinInfo with an explicit PinName index/number. */
static inline void blueprint_node_put_user_pin_info_named(blueprint_fixture_pkg* pkg,
                                                          blueprint_fixture_buf* out,
                                                          uint32_t name_index, uint32_t name_number,
                                                          const char* category, uint8_t direction,
                                                          const char* default_value) {
    blueprint_fixture_put_u32(out, name_index);
    blueprint_fixture_put_u32(out, name_number);
    blueprint_node_put_pin_type(pkg, out, category);
    blueprint_fixture_put_u8(out, direction);
    blueprint_fixture_put_fstring(out, default_value);
}

/* Byte-swapped native put helpers for big-endian format tests. */
static inline void blueprint_node_put_u32_swapped(blueprint_fixture_buf* out, uint32_t value) {
    uint8_t bytes[4] = {(uint8_t)(value >> 24U), (uint8_t)(value >> 16U), (uint8_t)(value >> 8U),
                        (uint8_t)value};
    blueprint_fixture_put_bytes(out, bytes, 4U);
}

static inline void blueprint_node_put_i32_swapped(blueprint_fixture_buf* out, int32_t value) {
    blueprint_node_put_u32_swapped(out, (uint32_t)value);
}

static inline void blueprint_node_put_name_swapped(blueprint_fixture_buf* out, uint32_t index,
                                                   uint32_t number) {
    blueprint_node_put_u32_swapped(out, index);
    blueprint_node_put_u32_swapped(out, number);
}

static inline void blueprint_node_put_bool32_swapped(blueprint_fixture_buf* out, int value) {
    blueprint_node_put_u32_swapped(out, value ? 1U : 0U);
}

static inline void blueprint_node_put_guid_swapped(blueprint_fixture_buf* out, uint32_t a,
                                                   uint32_t b, uint32_t c, uint32_t d) {
    blueprint_node_put_u32_swapped(out, a);
    blueprint_node_put_u32_swapped(out, b);
    blueprint_node_put_u32_swapped(out, c);
    blueprint_node_put_u32_swapped(out, d);
}

static inline void blueprint_node_put_fstring_swapped(blueprint_fixture_buf* out,
                                                      const char* text) {
    const size_t length = strlen(text);
    blueprint_node_put_i32_swapped(out, (int32_t)(length + 1U));
    blueprint_fixture_put_bytes(out, text, length);
    blueprint_fixture_put_u8(out, 0U);
}

/* Appends one modern byte-swapped FUserPinInfo with an explicit PinName ref. */
static inline void blueprint_node_put_user_pin_info_named_swapped(
    blueprint_fixture_pkg* pkg, blueprint_fixture_buf* out, uint32_t name_index,
    uint32_t name_number, const char* category, uint8_t direction, const char* default_value) {
    blueprint_node_put_name_swapped(out, name_index, name_number);
    blueprint_node_put_name_swapped(out, blueprint_fixture_tag_name(pkg, category), 0U);
    blueprint_node_put_name_swapped(out, blueprint_fixture_tag_name(pkg, "SubCategory"), 0U);
    blueprint_node_put_i32_swapped(out, 0);
    blueprint_fixture_put_u8(out, 0U);
    blueprint_node_put_bool32_swapped(out, 0);
    blueprint_node_put_bool32_swapped(out, 0);
    blueprint_node_put_i32_swapped(out, 0);
    blueprint_node_put_name_swapped(out, blueprint_fixture_tag_name(pkg, "MemberName"), 0U);
    blueprint_node_put_guid_swapped(out, 1U, 2U, 3U, 4U);
    blueprint_node_put_bool32_swapped(out, 0);
    blueprint_node_put_bool32_swapped(out, 0);
    blueprint_node_put_bool32_swapped(out, 0);
    blueprint_fixture_put_u8(out, direction);
    blueprint_node_put_fstring_swapped(out, default_value);
}

#endif /* LIBUASSET_BLUEPRINT_NODE_FIXTURE_H */

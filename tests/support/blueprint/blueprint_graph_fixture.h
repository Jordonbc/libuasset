// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_BLUEPRINT_GRAPH_FIXTURE_H
#define LIBUASSET_BLUEPRINT_GRAPH_FIXTURE_H

/* Synthetic owning-node Pins array builders shared by Blueprint graph tests. */

#include "support/blueprint/blueprint_fixture.h"

typedef struct blueprint_graph_ref {
    int is_null;
    int32_t owning_node;
    uint32_t guid[4];
} blueprint_graph_ref;

typedef struct blueprint_graph_pin {
    int is_null;
    int32_t owning_ref;
    uint32_t guid[4];
    const blueprint_graph_ref* links;
    size_t link_count;
} blueprint_graph_pin;

static inline blueprint_graph_ref blueprint_graph_make_ref(int32_t owning_node, uint32_t a,
                                                           uint32_t b, uint32_t c, uint32_t d) {
    blueprint_graph_ref ref;
    memset(&ref, 0, sizeof(ref));
    ref.owning_node = owning_node;
    ref.guid[0] = a;
    ref.guid[1] = b;
    ref.guid[2] = c;
    ref.guid[3] = d;
    return ref;
}

static inline blueprint_graph_ref blueprint_graph_make_null_ref(void) {
    blueprint_graph_ref ref;
    memset(&ref, 0, sizeof(ref));
    ref.is_null = 1;
    return ref;
}

static inline void blueprint_graph_put_ref_array(blueprint_fixture_buf* out,
                                                 const blueprint_graph_ref* refs, size_t count) {
    blueprint_fixture_put_i32(out, (int32_t)count);
    for (size_t index = 0U; index < count; ++index) {
        if (refs[index].is_null) {
            blueprint_fixture_put_bool32(out, 1);
            continue;
        }
        blueprint_fixture_put_bool32(out, 0);
        blueprint_fixture_put_i32(out, refs[index].owning_node);
        blueprint_fixture_put_guid(out, refs[index].guid[0], refs[index].guid[1],
                                   refs[index].guid[2], refs[index].guid[3]);
    }
}

/* Appends one optimized owning-node Pins array from compact pin descriptors. */
static inline void blueprint_graph_put_pin_array(blueprint_fixture_pkg* pkg,
                                                 blueprint_fixture_buf* out,
                                                 const blueprint_graph_pin* pins, size_t count) {
    const uint32_t n_pin_name = blueprint_fixture_tag_name(pkg, "PinName");
    const uint32_t n_pin_category = blueprint_fixture_tag_name(pkg, "PinCategory");
    const uint32_t n_pin_sub_category = blueprint_fixture_tag_name(pkg, "PinSubCategory");
    const uint32_t n_member = blueprint_fixture_tag_name(pkg, "MemberName");
    blueprint_fixture_put_i32(out, (int32_t)count);
    for (size_t index = 0U; index < count; ++index) {
        const blueprint_graph_pin* pin = &pins[index];
        if (pin->is_null) {
            blueprint_fixture_put_bool32(out, 1);
            continue;
        }
        blueprint_fixture_put_bool32(out, 0);
        blueprint_fixture_put_i32(out, pin->owning_ref);
        blueprint_fixture_put_guid(out, pin->guid[0], pin->guid[1], pin->guid[2], pin->guid[3]);
        /* Pin body. */
        blueprint_fixture_put_i32(out, pin->owning_ref);
        blueprint_fixture_put_guid(out, pin->guid[0], pin->guid[1], pin->guid[2], pin->guid[3]);
        blueprint_fixture_put_name(out, n_pin_name);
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
        blueprint_graph_put_ref_array(out, NULL, 0U); /* SubPins */
        blueprint_fixture_put_bool32(out, 1);         /* ParentPin null */
        blueprint_fixture_put_bool32(out, 1);         /* ReferencePassThrough null */
        blueprint_fixture_put_guid(out, 0x91U, 0x92U, 0x93U, 0x94U);
        blueprint_fixture_put_u32(out, 0xA5U);
    }
}

#endif /* LIBUASSET_BLUEPRINT_GRAPH_FIXTURE_H */

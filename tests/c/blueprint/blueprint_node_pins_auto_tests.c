// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_graph_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_blueprint_format make_format(void) {
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

/* Builds a unique native class import under /Script/<module>.<class>. */
static int32_t add_native_class(blueprint_fixture_pkg* pkg, const char* class_name,
                                const char* module) {
    const uint32_t n_module = blueprint_fixture_add_name(pkg->package, module);
    const uint32_t n_class = blueprint_fixture_add_name(pkg->package, class_name);
    const int32_t module_top =
        blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_package, n_module, 0);
    CHECK(module_top < 0);
    return blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_class, n_class,
                                        module_top);
}

/* Adds one UEdGraphNode-shaped export with the standard pin array. */
static int add_node_export(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                           const blueprint_graph_pin* pins, size_t pin_count,
                           int append_trailing_byte, uint32_t object_flags,
                           uint64_t* out_pins_offset) {
    const uint32_t n_pos_x = blueprint_fixture_tag_name(pkg, "NodePosX");
    const uint32_t n_int_property = blueprint_fixture_tag_name(pkg, "IntProperty");
    const uint32_t n_guid_name = blueprint_fixture_tag_name(pkg, "NodeGuid");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(pkg, "Guid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_i32(&value, -50);
    blueprint_fixture_put_tag_simple(&payload, n_pos_x, n_int_property, 0U, value.data, value.size);
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0xDEU, 0xADU, 0xBEU, 0xEFU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid_name, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    if (out_pins_offset != NULL) {
        *out_pins_offset = (uint64_t)payload.size;
    }
    blueprint_graph_put_pin_array(pkg, &payload, pins, pin_count);
    if (append_trailing_byte) {
        blueprint_fixture_put_u8(&payload, 0xEEU);
    }
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, object_flags);
}

static void make_standard_pins(blueprint_fixture_pkg* pkg, blueprint_graph_pin pins[2],
                               blueprint_graph_ref links[1]) {
    (void)pkg;
    memset(pins, 0, sizeof(blueprint_graph_pin) * 2U);
    memset(links, 0, sizeof(blueprint_graph_ref));
    links[0] = blueprint_graph_make_ref(1, 0x31U, 0x32U, 0x33U, 0x34U);
    pins[0].owning_ref = 1;
    pins[0].guid[0] = 0x21U;
    pins[0].guid[1] = 0x22U;
    pins[0].guid[2] = 0x23U;
    pins[0].guid[3] = 0x24U;
    pins[0].links = links;
    pins[0].link_count = 1U;
    pins[1].owning_ref = 1;
    pins[1].guid[0] = 0x41U;
    pins[1].guid[1] = 0x42U;
    pins[1].guid[2] = 0x43U;
    pins[1].guid[3] = 0x44U;
}

static void test_auto_discovery_accepts_exact_node(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_pin pins[2];
    blueprint_graph_ref links[1];
    make_standard_pins(&pkg, pins, links);
    uint64_t pins_offset = 0U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "ExactNode", pins, 2U, 0, 0U,
                          &pins_offset) == 0);
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_pin_list* list = NULL;
    uint64_t got_offset = 0U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &format, &list, &got_offset,
                                                 &error) == UASSET_OK);
    CHECK(list != NULL && got_offset == pins_offset);
    CHECK(uasset_blueprint_pin_list_count(list) == 2U);
    const uasset_blueprint_pin* real = uasset_blueprint_pin_list_get(list, 1U);
    CHECK(real != NULL && real->is_null == 0U && real->owning_node == 1);
    uasset_blueprint_pin_list_release(list);
    blueprint_fixture_release_package(&pkg);
}

static void test_auto_discovery_rejects_other_classes(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");
    const int32_t derived_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    blueprint_graph_pin pins[2];
    blueprint_graph_ref links[1];
    make_standard_pins(&pkg, pins, links);
    uint64_t pins_offset = 0U;
    CHECK(add_node_export(&pkg, actor_ref, "ActorExport", pins, 2U, 0, 0U, &pins_offset) == 0);
    CHECK(add_node_export(&pkg, derived_ref, "DerivedExport", pins, 2U, 1, 0U, &pins_offset) == 1);
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_pin_list* sentinel = (uasset_blueprint_pin_list*)(uintptr_t)0x55U;
    uasset_blueprint_pin_list* unchanged = sentinel;
    uint64_t offset_sentinel = 999U;
    uint64_t held_offset = offset_sentinel;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &format, &unchanged, &held_offset,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && held_offset == offset_sentinel);

    /* Documented K2Node derived class is accepted with its opaque tail preserved. */
    uasset_blueprint_pin_list* derived_pins = NULL;
    uint64_t derived_offset = 0U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 1U, &format, &derived_pins,
                                                 &derived_offset, &error) == UASSET_OK);
    CHECK(derived_pins != NULL && derived_offset == pins_offset);
    CHECK(uasset_blueprint_pin_list_count(derived_pins) == 2U);
    uasset_blueprint_pin_list_release(derived_pins);
    blueprint_fixture_release_package(&pkg);
}

static void test_auto_discovery_rejects_trailing_byte_cdo_and_gate(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_pin pins[2];
    blueprint_graph_ref links[1];
    make_standard_pins(&pkg, pins, links);
    uint64_t pins_offset = 0U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "TrailingByte", pins, 2U, 1, 0U,
                          &pins_offset) == 0);
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "CdoNode", pins, 2U, 0, 0x00000010U,
                          &pins_offset) == 1);
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "GoodNode", pins, 2U, 0, 0U,
                          &pins_offset) == 2);
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_pin_list* sentinel = (uasset_blueprint_pin_list*)(uintptr_t)0x55U;
    uasset_blueprint_pin_list* unchanged = sentinel;
    uint64_t held_offset = 999U;

    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &format, &unchanged, &held_offset,
                                                 &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && held_offset == 999U);

    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 1U, &format, &unchanged, &held_offset,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && held_offset == 999U);

    uasset_blueprint_format old_format = format;
    old_format.blueprints_object_version = 3;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 2U, &old_format, &unchanged,
                                                 &held_offset,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && held_offset == 999U);

    blueprint_fixture_release_package(&pkg);
}

static void test_auto_discovery_rejects_malformed_pins(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Node whose Pins array count claims one pin but the body is truncated. */
    const uint32_t n_guid_name = blueprint_fixture_tag_name(&pkg, "NodeGuid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 1);
    (void)n_guid_name;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "TruncatedPins"),
                                       payload.data, payload.size, script_end, 0U) == 0);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_pin_list* sentinel = (uasset_blueprint_pin_list*)(uintptr_t)0x55U;
    uasset_blueprint_pin_list* unchanged = sentinel;
    uint64_t held_offset = 777U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &format, &unchanged, &held_offset,
                                                 &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && held_offset == 777U && error.message[0] != '\0');
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 9U, &format, &unchanged, &held_offset,
                                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel && held_offset == 777U);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_auto_discovery_accepts_exact_node();
    test_auto_discovery_rejects_other_classes();
    test_auto_discovery_rejects_trailing_byte_cdo_and_gate();
    test_auto_discovery_rejects_malformed_pins();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>

#include "support/blueprint/blueprint_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "pin conformance line %d: %s\n", __LINE__, #expression);               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_blueprint_format make_format(int32_t ue4, int32_t blueprints, int32_t framework,
                                           int32_t ue5_main) {
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = ue4;
    format.blueprints_object_version = blueprints;
    format.framework_object_version = framework;
    format.release_object_version = 32;
    format.ue5_main_stream_version = ue5_main;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void test_pin_type_widths_and_map_terminal(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    uasset_blueprint_pin_type_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = (uint32_t)sizeof(desc);
    desc.pin_category.index = blueprint_fixture_tag_name(&pkg, "PinCategory");
    desc.pin_sub_category.index = blueprint_fixture_tag_name(&pkg, "PinSubCategory");
    desc.terminal.category.index = blueprint_fixture_tag_name(&pkg, "TerminalCategory");
    desc.terminal.sub_category.index = blueprint_fixture_tag_name(&pkg, "TerminalSubCategory");
    desc.container_type = 3U; /* Map */

    uasset_blueprint_format format = make_format(522, 10, 40, 50);
    uasset_error error = {0};
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin_type(pkg.package, &desc, &format, &encoded, &encoded_size,
                                           &error) == UASSET_OK);
    /* 16 name bytes + 4 subobject + 1 container + 32 terminal + 2 bools (8)
     * + member ref (28) + 3 bools (12) = 101. */
    CHECK(encoded != NULL && encoded_size == 101U);
    uasset_blueprint_pin_type decoded;
    memset(&decoded, 0, sizeof(decoded));
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(pkg.package, encoded, encoded_size, &format, &decoded,
                                           &consumed, &error) == UASSET_OK);
    CHECK(consumed == encoded_size && decoded.container_type == 3U && decoded.has_terminal_type);
    CHECK(decoded.terminal_category.data != NULL &&
          strcmp(decoded.terminal_category.data, "TerminalCategory") == 0);
    CHECK(decoded.terminal_sub_category.data != NULL &&
          strcmp(decoded.terminal_sub_category.data, "TerminalSubCategory") == 0);
    uasset_blueprint_pin_type_release(&decoded);
    uasset_buffer_release(encoded);

    /* A strict 4-byte bool with value 2 is malformed. */
    uasset_blueprint_pin_type_desc scalar = desc;
    scalar.container_type = 0U;
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin_type(pkg.package, &scalar, &format, &encoded, &encoded_size,
                                           &error) == UASSET_OK);
    CHECK(encoded_size == 69U);
    if (encoded != NULL && encoded_size == 69U) {
        encoded[25] = 2U; /* first bool after container byte */
        uasset_blueprint_pin_type bad;
        memset(&bad, 0, sizeof(bad));
        consumed = 0U;
        CHECK(uasset_blueprint_decode_pin_type(pkg.package, encoded, encoded_size, &format, &bad,
                                               &consumed,
                                               &error) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(consumed == 0U && bad.struct_size == 0U);
    }
    uasset_buffer_release(encoded);

    /* Pre-324 pin type layouts are rejected, not guessed. */
    uasset_blueprint_format old = make_format(323, 10, 40, 50);
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin_type(pkg.package, &scalar, &old, &encoded, &encoded_size,
                                           &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(encoded == NULL && encoded_size == 0U);
    uasset_blueprint_pin_type old_decoded;
    memset(&old_decoded, 0, sizeof(old_decoded));
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(pkg.package, (const uint8_t*)"\0", 1U, &old,
                                           &old_decoded, &consumed,
                                           &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    blueprint_fixture_release_package(&pkg);
}

static void test_pin_array_gates_and_consistency(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    const uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    (void)n_int;

    /* Pre-optimized Pins array (blueprints < 4) rejected. */
    uasset_blueprint_format old = make_format(522, 3, 40, 50);
    uasset_blueprint_pin_list* list = NULL;
    size_t consumed = 0U;
    uasset_error error = {0};
    const uint8_t count_only[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_blueprint_decode_pin_array(pkg.package, count_only, sizeof(count_only), &old,
                                            &list, &consumed,
                                            &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(list == NULL && consumed == 0U);

    /* Duplicate OwningNode/PinId header and body pair mismatch is malformed. */
    uasset_blueprint_format format = make_format(522, 10, 40, 50);
    blueprint_fixture_buf wire = {0};
    blueprint_fixture_put_i32(&wire, 1);    /* PinCount */
    blueprint_fixture_put_bool32(&wire, 0); /* non-null */
    blueprint_fixture_put_i32(&wire, -1);   /* header OwningNode */
    blueprint_fixture_put_guid(&wire, 1U, 2U, 3U, 4U);
    /* Full pin body with a mismatching PinId. */
    blueprint_fixture_put_i32(&wire, -1);
    blueprint_fixture_put_guid(&wire, 1U, 2U, 3U, 5U);
    blueprint_fixture_put_name(&wire, blueprint_fixture_tag_name(&pkg, "PinName"));
    blueprint_fixture_buf ftext = {0};
    blueprint_fixture_put_ftext_none(&ftext, NULL);
    blueprint_fixture_put_bytes(&wire, ftext.data, ftext.size);
    blueprint_fixture_put_i32(&wire, 0); /* SourceIndex */
    blueprint_fixture_put_fstring(&wire, "");
    blueprint_fixture_put_u8(&wire, 0U); /* Direction */
    blueprint_fixture_put_name(&wire, blueprint_fixture_tag_name(&pkg, "PinCategory"));
    blueprint_fixture_put_name(&wire, blueprint_fixture_tag_name(&pkg, "PinSubCategory"));
    blueprint_fixture_put_i32(&wire, 0);
    blueprint_fixture_put_u8(&wire, 0U); /* ContainerType */
    blueprint_fixture_put_bool32(&wire, 0);
    blueprint_fixture_put_bool32(&wire, 0);
    blueprint_fixture_put_i32(&wire, 0);
    blueprint_fixture_put_name(&wire, 0U);
    blueprint_fixture_put_bytes(&wire, (const uint8_t[16]){0}, 16U);
    blueprint_fixture_put_bool32(&wire, 0);
    blueprint_fixture_put_bool32(&wire, 0);
    blueprint_fixture_put_bool32(&wire, 0);
    blueprint_fixture_put_fstring(&wire, "");
    blueprint_fixture_put_fstring(&wire, "");
    blueprint_fixture_put_i32(&wire, 0);
    blueprint_fixture_put_bytes(&wire, ftext.data, ftext.size);
    blueprint_fixture_put_i32(&wire, 0);    /* LinkedTo */
    blueprint_fixture_put_i32(&wire, 0);    /* SubPins */
    blueprint_fixture_put_bool32(&wire, 1); /* ParentPin null */
    blueprint_fixture_put_bool32(&wire, 1); /* PassThrough null */
    blueprint_fixture_put_guid(&wire, 0U, 0U, 0U, 0U);
    blueprint_fixture_put_u32(&wire, 0U);
    list = NULL;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_array(pkg.package, wire.data, wire.size, &format, &list,
                                            &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(list == NULL && consumed == 0U);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_pin_type_widths_and_map_terminal();
    test_pin_array_gates_and_consistency();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/kismet.h>

#include "support/blueprint/blueprint_fixture.h"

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

static void build_function_payload(blueprint_fixture_buf* payload, uint32_t script_size,
                                   const char* code, size_t code_size, int64_t* script_end) {
    blueprint_fixture_put_u8(payload, 0U);
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
    blueprint_fixture_put_i32(payload, 0); /* SuperStruct */
    blueprint_fixture_put_i32(payload, 0); /* Children count */
    blueprint_fixture_put_i32(payload, 0); /* property schema count */
    blueprint_fixture_put_u32(payload, script_size);
    blueprint_fixture_put_u32(payload, (uint32_t)code_size);
    blueprint_fixture_put_bytes(payload, code, code_size);
    blueprint_fixture_put_u32(payload, 0U); /* FunctionFlags */
    blueprint_fixture_put_i32(payload, 0);  /* EventGraphFunction */
    blueprint_fixture_put_i32(payload, 0);  /* EventGraphCallOffset */
}

static void test_kismet_bytecode_framing(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
    const int32_t function_ref = blueprint_fixture_add_import(pkg.package, pkg.n_core, pkg.n_class,
                                                              n_function, pkg.core_top_ref);
    CHECK(function_ref != 0);

    blueprint_fixture_buf payload = {0};
    int64_t script_end = 0;
    build_function_payload(&payload, 5U, "ABC", 3U, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                       blueprint_fixture_tag_name(&pkg, "FuncA"), payload.data,
                                       payload.size, script_end, 0U) == 0);

    payload.size = 0U;
    build_function_payload(&payload, 1U, "WXYZ", 4U, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                       blueprint_fixture_tag_name(&pkg, "FuncB"), payload.data,
                                       payload.size, script_end, 0U) == 1);

    uasset_error error = {0};
    uasset_kismet_bytecode* bytecode = NULL;
    CHECK(uasset_kismet_decode_bytecode(pkg.package, 0U, &bytecode, &error) == UASSET_OK);
    CHECK(bytecode != NULL);
    uasset_kismet_bytecode_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_kismet_bytecode_get_info(bytecode, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info));
    CHECK(info.export_index == 0U && info.native_kind == 3U);
    CHECK(info.has_script_bytecode == 1U && info.script_bytecode_size == 5U &&
          info.serialized_script_size == 3U && info.stored_bytecode_size == 3U);
    CHECK(info.bytecode_offset_known == 1U);
    CHECK(info.script_sizes_offset == 25U && info.bytecode_offset == 33U &&
          info.bytecode_end_offset == 36U);
    CHECK(info.serialized_size_matches_blob == 1U);
    CHECK(info.size_fields_equal == 0U && info.size_fields_consistent == 1U);
    CHECK(info.opcode_decode_supported == 0U);
    const uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_kismet_bytecode_get_bytes(bytecode, &bytes, &size, &error) == UASSET_OK);
    CHECK(size == 3U && bytes != NULL && memcmp(bytes, "ABC", 3U) == 0);
    uasset_kismet_bytecode_release(bytecode);

    bytecode = NULL;
    CHECK(uasset_kismet_decode_bytecode(pkg.package, 1U, &bytecode, &error) == UASSET_OK);
    CHECK(uasset_kismet_bytecode_get_info(bytecode, &info, &error) == UASSET_OK);
    CHECK(info.script_bytecode_size == 1U && info.serialized_script_size == 4U &&
          info.stored_bytecode_size == 4U);
    CHECK(info.bytecode_offset_known == 1U && info.script_sizes_offset == 25U &&
          info.bytecode_offset == 33U && info.bytecode_end_offset == 37U);
    CHECK(info.serialized_size_matches_blob == 1U && info.size_fields_consistent == 0U);
    CHECK(uasset_kismet_bytecode_get_bytes(bytecode, &bytes, &size, &error) == UASSET_OK);
    CHECK(size == 4U && memcmp(bytes, "WXYZ", 4U) == 0);
    uasset_kismet_bytecode_release(bytecode);

    uasset_kismet_bytecode* sentinel = (uasset_kismet_bytecode*)(uintptr_t)0x1234U;
    uasset_kismet_bytecode* unchanged = sentinel;
    CHECK(uasset_kismet_decode_bytecode(pkg.package, 55U, &unchanged, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == sentinel);

    uasset_kismet_framing_validation validation;
    memset(&validation, 0, sizeof(validation));
    const uint8_t abc[3] = {'A', 'B', 'C'};
    CHECK(uasset_kismet_validate_bytecode_framing(abc, 3U, 5U, 3U, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.struct_size == (uint32_t)sizeof(validation));
    CHECK(validation.serialized_size_matches_blob == 1U && validation.size_fields_equal == 0U &&
          validation.size_fields_consistent == 1U);

    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_bytecode_framing(abc, 3U, 3U, 3U, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.size_fields_equal == 1U && validation.size_fields_consistent == 1U);

    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_bytecode_framing(abc, 3U, 2U, 3U, &validation, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(validation.size_fields_equal == 0U && validation.size_fields_consistent == 0U);

    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_bytecode_framing(abc, 3U, 5U, 4U, &validation, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(validation.serialized_size_matches_blob == 0U && validation.size_fields_consistent == 0U);

    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_kismet_bytecode_framing();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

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

static int setup_kismet_package(blueprint_fixture_pkg* fixture) {
    memset(fixture, 0, sizeof(*fixture));
    uasset_error error = blueprint_fixture_zero_error();
    fixture->package = uasset_package_create(&error);
    if (fixture->package == NULL) {
        return 0;
    }
    fixture->n_none = 0U;
    fixture->n_core = blueprint_fixture_add_name(fixture->package, "/Script/CoreUObject");
    fixture->n_package = blueprint_fixture_add_name(fixture->package, "Package");
    fixture->n_class = blueprint_fixture_add_name(fixture->package, "Class");
    fixture->core_top_ref = blueprint_fixture_add_import(fixture->package, fixture->n_core,
                                                         fixture->n_package, fixture->n_core, 0);
    fixture->class_core_class_ref =
        blueprint_fixture_add_import(fixture->package, fixture->n_core, fixture->n_class,
                                     fixture->n_class, fixture->core_top_ref);
    return fixture->core_top_ref != 0 && fixture->class_core_class_ref != 0;
}

static void test_kismet_bytecode_framing(void) {
    blueprint_fixture_pkg pkg;
    CHECK(setup_kismet_package(&pkg));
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
    CHECK(info.opcode_decode_supported == 1U);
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
    CHECK(info.serialized_size_matches_blob == 1U && info.size_fields_consistent == 1U);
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
          UASSET_OK);
    CHECK(validation.size_fields_equal == 0U && validation.size_fields_consistent == 1U);

    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_bytecode_framing(abc, 3U, 5U, 4U, &validation, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(validation.serialized_size_matches_blob == 0U && validation.size_fields_consistent == 0U);

    blueprint_fixture_release_package(&pkg);
}

static void put_i32_le(uint8_t* target, uint32_t offset, int32_t value) {
    const uint32_t bits = (uint32_t)value;
    target[offset + 0U] = (uint8_t)(bits & 0xFFU);
    target[offset + 1U] = (uint8_t)((bits >> 8U) & 0xFFU);
    target[offset + 2U] = (uint8_t)((bits >> 16U) & 0xFFU);
    target[offset + 3U] = (uint8_t)((bits >> 24U) & 0xFFU);
}

static void test_kismet_script_api(void) {
    const uint8_t block[15] = {7U,    0U,    0U,    0U,    7U, 0U, 0U, 0U,
                               0x25U, 0x04U, 0x1DU, 0x2AU, 0U, 0U, 0U};
    uasset_kismet_codec_options options;
    memset(&options, 0, sizeof(options));
    options.struct_size = (uint32_t)sizeof(options);
    options.file_version_ue4 = 522;
    options.file_version_ue5 = 1018;
    options.field_path_owner_serialized = 1U;

    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_kismet_script_validation validation;
    CHECK(uasset_kismet_validate_script(block, sizeof(block), &options, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.valid == 1U && validation.root_count == 2U &&
          validation.script_bytes_walked == 7U && validation.archive_bytes_walked == 7U);
    CHECK(validation.error_class == UASSET_KISMET_ERROR_NONE);

    uasset_kismet_script* script = NULL;
    CHECK(uasset_kismet_decode_script(block, sizeof(block), &options, &script, &error) ==
          UASSET_OK);
    CHECK(script != NULL && uasset_kismet_script_instruction_count(script) == 3U);
    uasset_kismet_instruction_info instruction;
    memset(&instruction, 0, sizeof(instruction));
    CHECK(uasset_kismet_script_get_instruction(script, 2U, &instruction, &error) == UASSET_OK);
    CHECK(instruction.token == 0x1DU && instruction.operand_count == 1U &&
          instruction.archive_offset == 2U && instruction.archive_size == 5U);
    uasset_kismet_operand_info operand;
    memset(&operand, 0, sizeof(operand));
    CHECK(uasset_kismet_script_get_operand(script, 2U, 0U, &operand, &error) == UASSET_OK);
    CHECK(operand.kind == UASSET_KISMET_OPERAND_SCALAR32 && operand.value == 42U);

    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_kismet_encode_script(script, NULL, &encoded, &encoded_size, &error) == UASSET_OK);
    CHECK(encoded_size == sizeof(block) && encoded != NULL &&
          memcmp(encoded, block, sizeof(block)) == 0);
    uasset_buffer_release(encoded);
    uasset_kismet_script_release(script);

    /* Standalone zeroed options retain current-version defaults. */
    {
        uasset_kismet_codec_options zero_options;
        memset(&zero_options, 0, sizeof(zero_options));
        zero_options.struct_size = (uint32_t)sizeof(zero_options);
        memset(&validation, 0, sizeof(validation));
        CHECK(uasset_kismet_validate_script(block, sizeof(block), &zero_options, &validation,
                                            &error) == UASSET_OK);
        CHECK(validation.valid == 1U && validation.skipped == 0U);
        uasset_kismet_script* zero_script = NULL;
        CHECK(uasset_kismet_decode_script(block, sizeof(block), &zero_options, &zero_script,
                                          &error) == UASSET_OK);
        CHECK(zero_script != NULL && uasset_kismet_script_instruction_count(zero_script) == 3U);
        uasset_kismet_script_release(zero_script);
    }

    /* SerializedScriptSize may exceed ScriptBytecodeSize (FieldRef slots). */
    {
        uint8_t wide_block[25];
        memset(wide_block, 0, sizeof(wide_block));
        put_i32_le(wide_block, 0U, 9);
        put_i32_le(wide_block, 4U, 17);
        wide_block[8] = 0x00U; /* LocalVariable FieldRef */
        put_i32_le(wide_block, 9U, 1);
        memset(&validation, 0, sizeof(validation));
        CHECK(uasset_kismet_validate_script(wide_block, sizeof(wide_block), &options, &validation,
                                            &error) == UASSET_OK);
        CHECK(validation.valid == 1U && validation.script_bytes_walked == 9U &&
              validation.archive_bytes_walked == 17U);
        uasset_kismet_framing_validation framing_validation;
        memset(&framing_validation, 0, sizeof(framing_validation));
        CHECK(uasset_kismet_validate_bytecode_framing(wide_block + 8U, 17U, 9U, 17U,
                                                      &framing_validation, &error) == UASSET_OK);
        CHECK(framing_validation.serialized_size_matches_blob == 1U &&
              framing_validation.size_fields_consistent == 1U);
    }

    /* Explicit Breakpoint preservation override applies in encode options. */
    {
        uint8_t breakpoint_block[9] = {1U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 0x50U};
        uasset_kismet_script* breakpoint_script = NULL;
        CHECK(uasset_kismet_decode_script(breakpoint_block, sizeof(breakpoint_block), NULL,
                                          &breakpoint_script, &error) == UASSET_OK);
        CHECK(breakpoint_script != NULL);
        uasset_kismet_codec_options convert_options;
        memset(&convert_options, 0, sizeof(convert_options));
        convert_options.struct_size = (uint32_t)sizeof(convert_options);
        convert_options.preserve_breakpoint = 0U;
        uint8_t* converted = NULL;
        size_t converted_size = 0U;
        CHECK(uasset_kismet_encode_script(breakpoint_script, &convert_options, &converted,
                                          &converted_size, &error) == UASSET_OK);
        CHECK(converted_size == 9U && converted != NULL && converted[8] == 0x5EU);
        uasset_buffer_release(converted);
        convert_options.preserve_breakpoint = 1U;
        uint8_t* preserved = NULL;
        size_t preserved_size = 0U;
        CHECK(uasset_kismet_encode_script(breakpoint_script, &convert_options, &preserved,
                                          &preserved_size, &error) == UASSET_OK);
        CHECK(preserved_size == 9U && preserved != NULL && preserved[8] == 0x50U);
        uasset_buffer_release(preserved);
        uasset_kismet_script_release(breakpoint_script);
    }

    /* ScriptBytecodeSize mismatch is distinguished from archive mismatch. */
    uint8_t bad[15];
    memcpy(bad, block, sizeof(block));
    put_i32_le(bad, 0U, 6);
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_script(bad, sizeof(bad), &options, &validation, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(validation.valid == 0U &&
          validation.error_class == UASSET_KISMET_ERROR_SCRIPT_SIZE_MISMATCH);
    memcpy(bad, block, sizeof(block));
    put_i32_le(bad, 4U, 6);
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_script(bad, sizeof(bad), &options, &validation, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(validation.error_class == UASSET_KISMET_ERROR_ARCHIVE_SIZE_MISMATCH);

    /* Skip/defer load policy does not interpret the body. */
    uasset_kismet_codec_options skip_options = options;
    skip_options.load_mode = UASSET_KISMET_LOAD_SKIP;
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_script(block, sizeof(block), &skip_options, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.skipped == 1U && validation.deferred == 0U && validation.valid == 1U);
    skip_options.load_mode = UASSET_KISMET_LOAD_DEFER;
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_script(block, sizeof(block), &skip_options, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.skipped == 1U && validation.deferred == 1U);

    /* Package export parse and validation. */
    blueprint_fixture_pkg pkg;
    CHECK(setup_kismet_package(&pkg));
    const uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
    const int32_t function_ref = blueprint_fixture_add_import(pkg.package, pkg.n_core, pkg.n_class,
                                                              n_function, pkg.core_top_ref);
    CHECK(function_ref != 0);
    blueprint_fixture_buf payload = {0};
    int64_t script_end = 0;
    const char code[7] = {0x25, 0x04, 0x1D, 0x2A, 0, 0, 0};
    build_function_payload(&payload, 7U, code, sizeof(code), &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                       blueprint_fixture_tag_name(&pkg, "FuncC"), payload.data,
                                       payload.size, script_end, 0U) == 0);
    memset(&validation, 0, sizeof(validation));
    const uasset_status package_validation =
        uasset_kismet_validate_bytecode(pkg.package, 0U, &options, &validation, &error);
    if (package_validation != UASSET_OK) {
        fprintf(stderr, "validate_bytecode: %d %s\n", (int)package_validation, error.message);
    }
    CHECK(package_validation == UASSET_OK);
    CHECK(validation.valid == 1U && validation.root_count == 2U);
    script = NULL;
    CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) == UASSET_OK);
    CHECK(script != NULL && uasset_kismet_script_instruction_count(script) == 3U);
    uasset_kismet_script_release(script);
    blueprint_fixture_release_package(&pkg);
}

static void test_kismet_owner_gate_lifetime(void) {
    const uasset_custom_version_key fortnite_key = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                    0x0DEAC7D6U};
    const uasset_custom_version_key release_key = {0x9C54D522U, 0xA8264FBEU, 0x94210746U,
                                                   0x61B482D0U};
    struct GateCase {
        int32_t fortnite;
        int32_t release;
        int has_gate;
    };
    const struct GateCase cases[] = {
        {32, -1, 0}, {33, -1, 1}, {-1, 29, 0}, {-1, 30, 1}, {32, 30, 1}, {33, 29, 1},
    };
    for (size_t case_index = 0U; case_index < sizeof(cases) / sizeof(cases[0]); ++case_index) {
        const struct GateCase* gate_case = &cases[case_index];
        blueprint_fixture_pkg pkg;
        CHECK(setup_kismet_package(&pkg));
        uasset_error error = blueprint_fixture_zero_error();
        if (gate_case->fortnite >= 0) {
            CHECK(uasset_package_declare_custom_version(pkg.package, fortnite_key,
                                                        gate_case->fortnite, &error) == UASSET_OK);
        }
        if (gate_case->release >= 0) {
            CHECK(uasset_package_declare_custom_version(pkg.package, release_key,
                                                        gate_case->release, &error) == UASSET_OK);
        }
        const uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
        const int32_t function_ref = blueprint_fixture_add_import(
            pkg.package, pkg.n_core, pkg.n_class, n_function, pkg.core_top_ref);
        CHECK(function_ref != 0);
        const uint32_t n_field = blueprint_fixture_tag_name(&pkg, "Field");
        uint8_t code[17];
        memset(code, 0, sizeof(code));
        code[0] = 0x00U; /* LocalVariable FieldRef */
        put_i32_le(code, 1U, 1);
        put_i32_le(code, 5U, (int32_t)n_field);
        const int32_t owner = gate_case->has_gate ? pkg.class_core_class_ref : 0;
        if (gate_case->has_gate) {
            put_i32_le(code, 13U, owner);
        }
        const size_t code_size = gate_case->has_gate ? 17U : 13U;
        blueprint_fixture_buf payload = {0};
        int64_t script_end = 0;
        build_function_payload(&payload, 9U, (const char*)code, code_size, &script_end);
        CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                           blueprint_fixture_tag_name(&pkg, "OwnerFunc"),
                                           payload.data, payload.size, script_end, 0U) == 0);

        uasset_kismet_codec_options options;
        memset(&options, 0, sizeof(options));
        options.struct_size = (uint32_t)sizeof(options);
        uasset_kismet_script* script = NULL;
        CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) ==
              UASSET_OK);
        CHECK(script != NULL && uasset_kismet_script_instruction_count(script) == 1U);
        if (script != NULL) {
            uasset_kismet_instruction_info instruction;
            memset(&instruction, 0, sizeof(instruction));
            CHECK(uasset_kismet_script_get_instruction(script, 0U, &instruction, &error) ==
                  UASSET_OK);
            CHECK(instruction.token == 0x00U && instruction.operand_count == 1U);
            uasset_kismet_operand_info operand;
            memset(&operand, 0, sizeof(operand));
            CHECK(uasset_kismet_script_get_operand(script, 0U, 0U, &operand, &error) == UASSET_OK);
            CHECK(operand.kind == UASSET_KISMET_OPERAND_FIELD_PATH && operand.count == 1U &&
                  operand.package_index == owner);
            uasset_name_ref segment;
            memset(&segment, 0, sizeof(segment));
            CHECK(uasset_kismet_script_get_operand_segment(script, 0U, 0U, 0U, &segment, &error) ==
                  UASSET_OK);
            CHECK(segment.index == (int32_t)n_field && segment.number == 0);
        }

        /* Release package before re-encoding to catch retained package pointers. */
        blueprint_fixture_release_package(&pkg);
        CHECK(script != NULL);
        if (script != NULL) {
            uint8_t expected[25];
            memset(expected, 0, sizeof(expected));
            put_i32_le(expected, 0U, 9);
            put_i32_le(expected, 4U, (int32_t)code_size);
            memcpy(expected + 8U, code, code_size);
            uint8_t* encoded = NULL;
            size_t encoded_size = 0U;
            CHECK(uasset_kismet_encode_script(script, NULL, &encoded, &encoded_size, &error) ==
                  UASSET_OK);
            CHECK(encoded_size == 8U + code_size && encoded != NULL &&
                  memcmp(encoded, expected, encoded_size) == 0);
            uasset_buffer_release(encoded);
            uasset_kismet_script_release(script);
        }
    }
}

static void check_field_owner_operand(uasset_kismet_script* script, int32_t expected_owner) {
    CHECK(script != NULL && uasset_kismet_script_instruction_count(script) == 1U);
    if (script == NULL) {
        return;
    }
    uasset_kismet_instruction_info instruction;
    memset(&instruction, 0, sizeof(instruction));
    CHECK(uasset_kismet_script_get_instruction(script, 0U, &instruction, NULL) == UASSET_OK);
    CHECK(instruction.token == 0x00U && instruction.operand_count == 1U);
    uasset_kismet_operand_info operand;
    memset(&operand, 0, sizeof(operand));
    CHECK(uasset_kismet_script_get_operand(script, 0U, 0U, &operand, NULL) == UASSET_OK);
    CHECK(operand.kind == UASSET_KISMET_OPERAND_FIELD_PATH && operand.count == 1U &&
          operand.package_index == expected_owner);
}

static void test_kismet_owner_gate_override(void) {
    const uasset_custom_version_key fortnite_key = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                    0x0DEAC7D6U};
    uasset_error error = blueprint_fixture_zero_error();

    /* Package gate on: option 2 forces the owner field off. */
    {
        blueprint_fixture_pkg pkg;
        CHECK(setup_kismet_package(&pkg));
        CHECK(uasset_package_declare_custom_version(pkg.package, fortnite_key, 33, &error) ==
              UASSET_OK);
        const uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
        const int32_t function_ref = blueprint_fixture_add_import(
            pkg.package, pkg.n_core, pkg.n_class, n_function, pkg.core_top_ref);
        const uint32_t n_field = blueprint_fixture_tag_name(&pkg, "Field");
        uint8_t code[13];
        memset(code, 0, sizeof(code));
        code[0] = 0x00U;
        put_i32_le(code, 1U, 1);
        put_i32_le(code, 5U, (int32_t)n_field);
        blueprint_fixture_buf payload = {0};
        int64_t script_end = 0;
        build_function_payload(&payload, 9U, (const char*)code, sizeof(code), &script_end);
        CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                           blueprint_fixture_tag_name(&pkg, "OwnerOff"),
                                           payload.data, payload.size, script_end, 0U) == 0);

        uasset_kismet_codec_options options;
        memset(&options, 0, sizeof(options));
        options.struct_size = (uint32_t)sizeof(options);
        uasset_kismet_script* script = NULL;
        CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        options.field_path_owner_serialized = 2U;
        script = NULL;
        CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) ==
              UASSET_OK);
        check_field_owner_operand(script, 0);
        uasset_kismet_script_release(script);
        blueprint_fixture_release_package(&pkg);
    }

    /* Package gate off: option 1 forces the owner field on. */
    {
        blueprint_fixture_pkg pkg;
        CHECK(setup_kismet_package(&pkg));
        CHECK(uasset_package_declare_custom_version(pkg.package, fortnite_key, 32, &error) ==
              UASSET_OK);
        const uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
        const int32_t function_ref = blueprint_fixture_add_import(
            pkg.package, pkg.n_core, pkg.n_class, n_function, pkg.core_top_ref);
        const uint32_t n_field = blueprint_fixture_tag_name(&pkg, "Field");
        uint8_t code[17];
        memset(code, 0, sizeof(code));
        code[0] = 0x00U;
        put_i32_le(code, 1U, 1);
        put_i32_le(code, 5U, (int32_t)n_field);
        put_i32_le(code, 13U, pkg.class_core_class_ref);
        blueprint_fixture_buf payload = {0};
        int64_t script_end = 0;
        build_function_payload(&payload, 9U, (const char*)code, sizeof(code), &script_end);
        CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                           blueprint_fixture_tag_name(&pkg, "OwnerOn"),
                                           payload.data, payload.size, script_end, 0U) == 0);

        uasset_kismet_codec_options options;
        memset(&options, 0, sizeof(options));
        options.struct_size = (uint32_t)sizeof(options);
        uasset_kismet_script* script = NULL;
        CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        options.field_path_owner_serialized = 1U;
        script = NULL;
        CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) ==
              UASSET_OK);
        check_field_owner_operand(script, pkg.class_core_class_ref);
        uasset_kismet_script_release(script);
        blueprint_fixture_release_package(&pkg);
    }
}

int main(void) {
    test_kismet_bytecode_framing();
    test_kismet_script_api();
    test_kismet_owner_gate_lifetime();
    test_kismet_owner_gate_override();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}

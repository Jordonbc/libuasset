// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/kismet.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put_u32_le(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void put_u32_be(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void test_package_byte_order_parse(void) {
    blueprint_fixture_pkg pkg;
    std::memset(&pkg, 0, sizeof(pkg));
    uasset_error error = blueprint_fixture_zero_error();
    pkg.package = uasset_package_create(&error);
    CHECK(pkg.package != nullptr);
    if (pkg.package == nullptr) {
        return;
    }
    pkg.package->package.byte_swapped = true;
    pkg.package->package.summary.byte_swapped = true;

    pkg.n_core = blueprint_fixture_add_name(pkg.package, "/Script/CoreUObject");
    pkg.n_package = blueprint_fixture_add_name(pkg.package, "Package");
    pkg.n_class = blueprint_fixture_add_name(pkg.package, "Class");
    pkg.core_top_ref =
        blueprint_fixture_add_import(pkg.package, pkg.n_core, pkg.n_package, pkg.n_core, 0);
    pkg.class_core_class_ref = blueprint_fixture_add_import(pkg.package, pkg.n_core, pkg.n_class,
                                                            pkg.n_class, pkg.core_top_ref);
    const std::uint32_t n_function = blueprint_fixture_tag_name(&pkg, "Function");
    const std::int32_t function_ref = blueprint_fixture_add_import(
        pkg.package, pkg.n_core, pkg.n_class, n_function, pkg.core_top_ref);
    CHECK(function_ref != 0);

    /* Function payload in big-endian package byte order, body: IntZero, Return, IntConst 42. */
    std::vector<std::uint8_t> payload;
    const std::uint8_t code[7] = {0x25U, 0x04U, 0x1DU, 0x00U, 0x00U, 0x00U, 0x2AU};
    payload.push_back(0U);
    put_u32_be(payload, 0U);
    put_u32_be(payload, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_u32_be(payload, 0U); /* lazy marker bool32 */
    put_u32_be(payload, 0U); /* SuperStruct */
    put_u32_be(payload, 0U); /* Children count */
    put_u32_be(payload, 0U); /* property schema count */
    put_u32_be(payload, 7U); /* ScriptBytecodeSize */
    put_u32_be(payload, 7U); /* SerializedScriptSize */
    payload.insert(payload.end(), code, code + sizeof(code));
    put_u32_be(payload, 0U); /* FunctionFlags */
    put_u32_be(payload, 0U); /* EventGraphFunction */
    put_u32_be(payload, 0U); /* EventGraphCallOffset */

    CHECK(blueprint_fixture_add_export(&pkg, function_ref,
                                       blueprint_fixture_tag_name(&pkg, "FuncBE"), payload.data(),
                                       payload.size(), script_end, 0U) == 0);

    uasset_kismet_codec_options options;
    std::memset(&options, 0, sizeof(options));
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));

    uasset_kismet_script_validation validation;
    std::memset(&validation, 0, sizeof(validation));
    CHECK(uasset_kismet_validate_bytecode(pkg.package, 0U, &options, &validation, &error) ==
          UASSET_OK);
    CHECK(validation.valid == 1U && validation.root_count == 2U &&
          validation.script_bytes_walked == 7U && validation.archive_bytes_walked == 7U);

    uasset_kismet_script* script = nullptr;
    CHECK(uasset_kismet_parse_bytecode(pkg.package, 0U, &options, &script, &error) == UASSET_OK);
    CHECK(script != nullptr && uasset_kismet_script_instruction_count(script) == 3U);
    if (script != nullptr) {
        uasset_kismet_instruction_info instruction;
        std::memset(&instruction, 0, sizeof(instruction));
        CHECK(uasset_kismet_script_get_instruction(script, 2U, &instruction, &error) == UASSET_OK);
        CHECK(instruction.token == 0x1DU);
        uasset_kismet_operand_info operand;
        std::memset(&operand, 0, sizeof(operand));
        CHECK(uasset_kismet_script_get_operand(script, 2U, 0U, &operand, &error) == UASSET_OK);
        CHECK(operand.kind == UASSET_KISMET_OPERAND_SCALAR32 && operand.value == 42U);

        std::vector<std::uint8_t> expected;
        put_u32_be(expected, 7U);
        put_u32_be(expected, 7U);
        expected.insert(expected.end(), code, code + sizeof(code));
        std::uint8_t* encoded = nullptr;
        std::size_t encoded_size = 0U;
        CHECK(uasset_kismet_encode_script(script, nullptr, &encoded, &encoded_size, &error) ==
              UASSET_OK);
        CHECK(encoded != nullptr && encoded_size == expected.size() &&
              std::memcmp(encoded, expected.data(), encoded_size) == 0);
        uasset_buffer_release(encoded);
    }
    uasset_kismet_script_release(script);
    blueprint_fixture_release_package(&pkg);
}

void test_field_path_owner_override(void) {
    /* LocalVariable FieldRef path {0}: 8-byte script slot, 13 or 17 archive bytes. */
    std::vector<std::uint8_t> with_owner = {9U, 0U, 0U, 0U, 17U, 0U, 0U, 0U, 0x00U};
    put_u32_le(with_owner, 1); /* segment count */
    put_u32_le(with_owner, 0); /* name index */
    put_u32_le(with_owner, 0); /* name number */
    put_u32_le(with_owner, 0); /* owner package index */
    std::vector<std::uint8_t> no_owner(with_owner.begin(), with_owner.begin() + 21U);
    no_owner[4] = 13U;

    uasset_error error{};
    uasset_kismet_script_validation validation;
    uasset_kismet_codec_options options{};
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));
    options.field_path_owner_serialized = 3U;
    CHECK(uasset_kismet_validate_script(with_owner.data(), with_owner.size(), &options, &validation,
                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);

    options.field_path_owner_serialized = 1U;
    CHECK(uasset_kismet_validate_script(with_owner.data(), with_owner.size(), &options, &validation,
                                        &error) == UASSET_OK);
    CHECK(uasset_kismet_validate_script(no_owner.data(), no_owner.size(), &options, &validation,
                                        &error) == UASSET_ERROR_MALFORMED_PROPERTY);

    options.field_path_owner_serialized = 2U;
    CHECK(uasset_kismet_validate_script(no_owner.data(), no_owner.size(), &options, &validation,
                                        &error) == UASSET_OK);
    CHECK(uasset_kismet_validate_script(with_owner.data(), with_owner.size(), &options, &validation,
                                        &error) == UASSET_ERROR_MALFORMED_PROPERTY);

    /* Zero keeps standalone auto behavior (owners off). */
    options.field_path_owner_serialized = 0U;
    CHECK(uasset_kismet_validate_script(no_owner.data(), no_owner.size(), &options, &validation,
                                        &error) == UASSET_OK);
    CHECK(uasset_kismet_validate_script(with_owner.data(), with_owner.size(), &options, &validation,
                                        &error) == UASSET_ERROR_MALFORMED_PROPERTY);
}

} // namespace

int main() {
    test_package_byte_order_parse();
    test_field_path_owner_override();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.blueprint.kismet_c_api_tests\n");
    return 0;
}

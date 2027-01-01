// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/values.h>

#include "assets/material_conformance.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../../support/property/property_value_fixture.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr uasset_custom_version_key GCoreKey = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr uasset_custom_version_key GFrameworkKey = {0xCFFC743FU, 0x43B04480U, 0x939114DFU,
                                                     0x171D2073U};

struct MaterialFixture {
    uasset_package* package = nullptr;
    std::vector<uint8_t> payload;
    uasset_tagged_stream_range range{};
};

MaterialFixture make_fixture(const char* struct_name, const std::vector<uint8_t>& value,
                             int32_t core_version, int32_t framework_version) {
    MaterialFixture result;
    result.package = uasset_package_create(nullptr);
    if (result.package == nullptr) {
        return result;
    }
    CHECK(uasset_package_declare_custom_version(result.package, pv_fortnite_key, 273, nullptr) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(result.package, pv_editor_key, 40, nullptr) ==
          UASSET_OK);
    if (core_version >= 0) {
        CHECK(uasset_package_declare_custom_version(result.package, GCoreKey, core_version,
                                                    nullptr) == UASSET_OK);
    }
    if (framework_version >= 0) {
        CHECK(uasset_package_declare_custom_version(result.package, GFrameworkKey,
                                                    framework_version, nullptr) == UASSET_OK);
    }
    static const char* const fixed_names[] = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset", "StructProperty"};
    uint32_t index = 0U;
    for (const char* name : fixed_names) {
        CHECK(uasset_package_add_name(result.package, name, &index, nullptr) == UASSET_OK);
    }
    uint32_t struct_name_index = 0U;
    uint32_t property_name_index = 0U;
    uint32_t input_name_index = 0U;
    CHECK(uasset_package_add_name(result.package, struct_name, &struct_name_index, nullptr) ==
          UASSET_OK);
    CHECK(uasset_package_add_name(result.package, "Prop", &property_name_index, nullptr) ==
          UASSET_OK);
    CHECK(uasset_package_add_name(result.package, "InputName", &input_name_index, nullptr) ==
          UASSET_OK);
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1U;
    import.class_name.index = 2U;
    import.object_name.index = 1U;
    uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(result.package, &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = 3U;
    import.outer_index = -1;
    import.object_name.index = 4U;
    CHECK(uasset_package_add_import(result.package, &import, &import_index, nullptr) == UASSET_OK);
    uint8_t stream[512] = {0};
    const pv_type_node nodes[] = {{6U, 1U}, {struct_name_index, 1U}, {PV_CORE, 0U}};
    size_t pos =
        pv_tag(stream, 0U, property_name_index, nodes, 3U, 0x08U, value.data(), value.size());
    pos = pv_terminator(stream, pos);
    result.payload.assign(stream, stream + pos);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = 5U;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<int64_t>(pos);
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(result.package, &entry, result.payload.data(),
                                    result.payload.size(), &export_index, nullptr) == UASSET_OK);
    result.range.offset = 0U;
    result.range.length = pos;
    result.range.export_index = 0U;
    result.range.class_stream = 0U;
    return result;
}

void release_fixture(MaterialFixture& fixture) {
    if (fixture.package != nullptr) {
        uasset_package_release(fixture.package);
        fixture.package = nullptr;
    }
}

std::vector<uint8_t> expression_input_value(bool legacy_input_name) {
    std::vector<uint8_t> value;
    uint8_t buffer[256] = {0};
    size_t pos = 0U;
    pos = pv_word(buffer, pos, static_cast<uint32_t>(-1));
    pos = pv_word(buffer, pos, 2U);
    if (legacy_input_name) {
        pos = pv_fstring_ansi(buffer, pos, "InputName");
    } else {
        pos = pv_name(buffer, pos, 9U); // InputName name-table entry
    }
    for (uint32_t mask = 1U; mask <= 5U; ++mask) {
        pos = pv_word(buffer, pos, mask);
    }
    value.assign(buffer, buffer + pos);
    return value;
}

void decode_and_check(const MaterialFixture& fixture, bool expect_name, std::int32_t expected_ref,
                      std::int32_t expected_first_mask) {
    uasset_property_value* decoded = nullptr;
    const uasset_status status = uasset_package_decode_property_value(
        fixture.package, &fixture.range, 0U, &decoded, nullptr);
    CHECK(status == UASSET_OK);
    if (status != UASSET_OK || decoded == nullptr) {
        return;
    }
    CHECK(uasset_property_value_node_count(decoded) == 9U);
    uasset_value_node_info root{};
    root.struct_size = static_cast<uint32_t>(sizeof(root));
    CHECK(uasset_property_value_get_node(decoded, 0U, &root, nullptr) == UASSET_OK);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 8U);
    bool found_input_name = false;
    bool found_name = false;
    bool found_first_mask = false;
    uint32_t child = root.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info node{};
        node.struct_size = static_cast<uint32_t>(sizeof(node));
        CHECK(uasset_property_value_get_node(decoded, child, &node, nullptr) == UASSET_OK);
        uasset_string property_name{};
        CHECK(uasset_property_value_get_property_name(decoded, child, &property_name, nullptr) ==
              UASSET_OK);
        if (property_name.data != nullptr && property_name.length == 9U &&
            std::memcmp(property_name.data, "InputName", 9U) == 0) {
            found_input_name = true;
            if (expect_name) {
                found_name = node.kind == UASSET_VALUE_NAME && node.has_name_ref != 0U &&
                             node.name_ref.index == expected_ref;
            }
        }
        uasset_string_release(&property_name);
        uasset_string mask_name{};
        CHECK(uasset_property_value_get_property_name(decoded, child, &mask_name, nullptr) ==
              UASSET_OK);
        if (mask_name.data != nullptr && mask_name.length == 4U &&
            std::memcmp(mask_name.data, "Mask", 4U) == 0) {
            found_first_mask =
                node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == expected_first_mask;
        }
        uasset_string_release(&mask_name);
        child = node.next_sibling;
    }
    CHECK(found_input_name);
    CHECK(found_name == expect_name);
    CHECK(found_first_mask);
    uasset_property_value_release(decoded);
}

void legacy_fstring_consumed_and_use_constant_false() {
    using namespace libuasset;
    MaterialNativeGates gates;
    gates.core_material_input_native = true;
    gates.framework_pins_store_fname = false;
    gates.fortnite_linear_color = false;
    for (const bool swapped : {false, true}) {
        MaterialExpressionInputWrite input;
        input.pins_store_fname = false;
        input.legacy_input_name_utf8 = "InputName";
        input.expression_ref = -3;
        input.output_index = 4;
        input.masks = {1, 2, 3, 4, 5};
        input.kind = MaterialInputKind::color;
        input.use_constant = false;
        input.word_value = 0x11223344U;
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_material_expression_input(swapped, input, gates);
        CHECK(bytes.has_value());
        if (!bytes) {
            continue;
        }
        // 8 prefix + 14 FString + 20 masks + 4 bool + 4 legacy FColor word.
        CHECK(bytes->size() == 50U);
        const ValueResult<MaterialExpressionInput> decoded =
            decode_material_expression_input(swapped, *bytes, gates, MaterialInputKind::color);
        CHECK(decoded.has_value());
        if (!decoded) {
            continue;
        }
        CHECK(!decoded->has_input_name_fname);
        CHECK(decoded->legacy_input_name_utf8 == "InputName");
        CHECK(decoded->masks == (std::array<std::int32_t, 5>{1, 2, 3, 4, 5}));
        CHECK(decoded->has_use_constant && !decoded->use_constant && !decoded->has_constant);
        CHECK(!decoded->linear_color);
        CHECK(decoded->word_value == 0x11223344U);
        CHECK(decoded->consumed == bytes->size());
        CHECK(decoded->opaque_tail_offset == decoded->consumed);
    }
}

void expression_input_gates() {
    // Core >= 1 and Framework >= 31: FName InputName.
    {
        MaterialFixture fixture =
            make_fixture("FExpressionInput", expression_input_value(false), 1, 31);
        decode_and_check(fixture, true, 9U, 1);
        release_fixture(fixture);
    }
    // Framework < 31: legacy FString InputName converted to Name, masks decoded after it.
    {
        MaterialFixture fixture =
            make_fixture("FExpressionInput", expression_input_value(true), 1, 30);
        decode_and_check(fixture, true, 9U, 1);
        release_fixture(fixture);
    }
    // Core gate 0: native bytes must not be decoded.
    {
        MaterialFixture fixture =
            make_fixture("FExpressionInput", expression_input_value(false), 0, 31);
        uasset_property_value* decoded = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.package, &fixture.range, 0U, &decoded,
                                                   nullptr) != UASSET_OK);
        CHECK(decoded == nullptr);
        release_fixture(fixture);
    }
}

} // namespace

int main() {
    legacy_fstring_consumed_and_use_constant_false();
    expression_input_gates();
    return GFailures == 0 ? 0 : 1;
}

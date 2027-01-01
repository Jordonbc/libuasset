// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "property/container_value_wire.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

const uasset_custom_version_key GOptionKey{0x68C409FCU, 0x70954986U, 0x8963ACD2U, 0xC4865183U};

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_VALUE,
    N_OPTION,
    N_INT,
    N_OBJECT_PROPERTY,
    N_CLASS_PROPERTY,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {
    "None",  "/Script/CoreUObject", "Package",     "Class",          "Object",       "Asset",
    "Value", "OptionProperty",      "IntProperty", "ObjectProperty", "ClassProperty"};

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void putName(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put32(out, index);
    put32(out, 0U);
}

std::vector<std::uint8_t> tag_stream(const std::vector<std::uint8_t>& value) {
    std::vector<std::uint8_t> out;
    putName(out, N_VALUE);
    putName(out, N_OPTION);
    put32(out, static_cast<std::uint32_t>(value.size()));
    put32(out, 0U);
    out.insert(out.end(), value.begin(), value.end());
    putName(out, N_NONE);
    return out;
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(const std::vector<std::uint8_t>& value, int option_version = -1) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = 400;
    fixture.owner->package.summary.versions.ue5 = 1010;
    for (std::uint32_t index = 1U; index < N_NAME_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.owner.get(), GNames[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &added, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &added, nullptr) == UASSET_OK);
    if (option_version >= 0) {
        CHECK(uasset_package_declare_custom_version(fixture.owner.get(), GOptionKey, option_version,
                                                    nullptr) == UASSET_OK);
    }
    const std::vector<std::uint8_t> stream = tag_stream(value);
    fixture.payload = stream;
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry{};
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    CHECK(uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &added, nullptr) == UASSET_OK);
    fixture.range.offset = 0U;
    fixture.range.length = stream.size();
    fixture.range.export_index = 0U;
    return fixture;
}

void set_schema(uasset_value_type_desc& root, uasset_value_type_desc& child, const char* root_name,
                const char* leaf_name) {
    child = uasset_value_type_desc{};
    child.type_name = leaf_name;
    root = uasset_value_type_desc{};
    root.type_name = root_name;
    root.child_count = 1U;
    root.children = &child;
}

uasset_status decode_with_schema(const Fixture& fixture, const uasset_value_type_desc& schema,
                                 uasset_property_value** out) {
    return uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range,
                                                             0U, &schema, out, nullptr);
}

std::vector<std::uint8_t> bool_and_value(bool present, const std::vector<std::uint8_t>& value) {
    std::vector<std::uint8_t> out;
    put32(out, present ? 1U : 0U);
    out.insert(out.end(), value.begin(), value.end());
    return out;
}

void check_int(const Fixture& fixture, bool present, std::int32_t expected,
               std::size_t expected_size) {
    uasset_value_type_desc child{};
    uasset_value_type_desc schema{};
    set_schema(schema, child, "OptionProperty", "IntProperty");
    uasset_property_value* value = nullptr;
    CHECK(decode_with_schema(fixture, schema, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
          info.kind == UASSET_VALUE_OPTIONAL &&
          ((info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U) == present &&
          info.value_size == expected_size);
    if (present) {
        CHECK(info.child_count == 1U);
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == expected);
    }
    uasset_property_value_release(value);
}

void test_version_branches() {
    {
        std::vector<std::uint8_t> payload;
        put32(payload, 42U);
        /* Absent custom version resolves to 0: presence false still consumes the inner value. */
        check_int(make_fixture(bool_and_value(false, payload)), false, 0, 8U);
        check_int(make_fixture(bool_and_value(true, payload)), true, 42, 8U);
        check_int(make_fixture(bool_and_value(false, payload), 0), false, 0, 8U);
        check_int(make_fixture(bool_and_value(true, payload), 0), true, 42, 8U);
    }
    for (int version : {1, 2, 3}) {
        std::vector<std::uint8_t> value;
        put32(value, 42U);
        check_int(make_fixture(bool_and_value(true, value), version), true, 42, 8U);
        check_int(make_fixture(bool_and_value(false, {}), version), false, 0, 4U);
    }
    {
        /* Invalid generic archive boolean. */
        std::vector<std::uint8_t> invalid;
        put32(invalid, 2U);
        put32(invalid, 42U);
        Fixture fixture = make_fixture(invalid, 1);
        uasset_value_type_desc child{};
        uasset_value_type_desc schema{};
        set_schema(schema, child, "OptionProperty", "IntProperty");
        uasset_property_value* value = nullptr;
        CHECK(decode_with_schema(fixture, schema, &value) == UASSET_ERROR_MALFORMED_PROPERTY &&
              value == nullptr);
    }
    {
        /* Custom versions > 3 are rejected for this deprecated key. */
        std::vector<std::uint8_t> invalid_bytes;
        put32(invalid_bytes, 1U);
        put32(invalid_bytes, 42U);
        Fixture fixture = make_fixture(invalid_bytes, -1);
        fixture.owner->package.summary.custom_versions.set(
            libuasset::Guid{GOptionKey.a, GOptionKey.b, GOptionKey.c, GOptionKey.d}, 4);
        uasset_value_type_desc child{};
        uasset_value_type_desc schema{};
        set_schema(schema, child, "OptionProperty", "IntProperty");
        uasset_property_value* value = nullptr;
        CHECK(decode_with_schema(fixture, schema, &value) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              value == nullptr);
    }
}

void check_object(const Fixture& fixture, bool present, std::uint32_t expected_kind,
                  std::size_t expected_size) {
    uasset_value_type_desc child{};
    uasset_value_type_desc schema{};
    set_schema(schema, child, "OptionalProperty", "ObjectProperty");
    uasset_property_value* value = nullptr;
    CHECK(decode_with_schema(fixture, schema, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
          info.kind == UASSET_VALUE_OPTIONAL &&
          ((info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U) == present &&
          info.value_size == expected_size);
    if (present) {
        CHECK(info.child_count == 1U);
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.kind == expected_kind);
    }
    uasset_property_value_release(value);
}

void test_object_and_class_heuristics() {
    std::vector<std::uint8_t> ref;
    put32(ref, 0U);
    /* v0/v1: ObjectProperty non-nullable => direct reference with no presence bool. */
    check_object(make_fixture(ref, 0), true, UASSET_VALUE_OBJECT_REF, 4U);
    check_object(make_fixture(ref, 1), true, UASSET_VALUE_OBJECT_REF, 4U);
    /* v2 removes the direct path; bool32 + reference is required. */
    check_object(make_fixture(bool_and_value(true, ref), 2), true, UASSET_VALUE_OBJECT_REF, 8U);
    check_object(make_fixture(bool_and_value(false, {}), 2), false, 0U, 4U);
    /* v3 removes the Object/Class special case entirely. */
    check_object(make_fixture(bool_and_value(true, ref), 3), true, UASSET_VALUE_OBJECT_REF, 8U);

    /* ClassProperty v0: heuristic false => presence bool + unconditional reference. */
    {
        Fixture fixture = make_fixture(bool_and_value(true, ref), 0);
        uasset_value_type_desc child{};
        uasset_value_type_desc schema{};
        set_schema(schema, child, "OptionalProperty", "ClassProperty");
        uasset_property_value* value = nullptr;
        CHECK(decode_with_schema(fixture, schema, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
                  (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && info.value_size == 8U);
            CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_CLASS_REF);
            uasset_property_value_release(value);
        }
    }
    {
        Fixture fixture = make_fixture(bool_and_value(false, {}), 1);
        uasset_value_type_desc child{};
        uasset_value_type_desc schema{};
        set_schema(schema, child, "OptionalProperty", "ClassProperty");
        uasset_property_value* value = nullptr;
        CHECK(decode_with_schema(fixture, schema, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
                  (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U && info.value_size == 4U);
            uasset_property_value_release(value);
        }
    }
}

void test_write_and_mutation_boundary() {
    Fixture fixture = make_fixture(bool_and_value(true, {0x2AU, 0U, 0U, 0U}), 1);
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_OPTIONAL, 0U, UASSET_TYPED_CONTAINER_STEP_LEGACY_OPTION_PROPERTY,
         "OptionProperty", nullptr, nullptr},
        {UASSET_TYPED_CONTAINER_NUMERIC, UASSET_NUMERIC_INT32, 0U, "IntProperty", nullptr,
         nullptr}};
    uasset_typed_container_node nodes[2]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_OPTIONAL;
    nodes[0].child_count = 1U;
    nodes[1].kind = UASSET_TYPED_CONTAINER_NUMERIC;
    nodes[1].value.numeric.kind = UASSET_NUMERIC_INT32;
    nodes[1].value.numeric.value.i32 = 42;

    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    CHECK(uasset_encode_typed_container_value(fixture.owner.get(), schema, 2U, nodes, 2U, 0U, &data,
                                              &size, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr);
    uasset_buffer_release(data);

    error = {};
    CHECK(uasset_transform_typed_container_value(
              fixture.owner.get(), schema, 2U, fixture.payload.data() + 24U, 8U, 0U,
              UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET, 0U, 0U, 0U, nullptr, 0U, &data, &size,
              &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr);
    uasset_buffer_release(data);

    /* Structured-archive text slot form is documented even though text packages
     * are rejected at package open. */
    CHECK(libuasset::container_detail::format_legacy_option_text_slot(false, "42") == "[false]");
    CHECK(libuasset::container_detail::format_legacy_option_text_slot(true, "42") == "[true,42]");
    CHECK(libuasset::container_detail::legacy_option_property_version(fixture.owner->package) == 1);
}

} // namespace

int main() {
    test_version_branches();
    test_object_and_class_heuristics();
    test_write_and_mutation_boundary();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d legacy OptionProperty check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.legacy_option_property\n");
    return 0;
}

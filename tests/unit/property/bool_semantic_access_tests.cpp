// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_TRUE_FLAG,
    N_FALSE_FLAG,
    N_INT_FLAG,
    N_BOOL_ARRAY,
    N_BOOL_OPTIONAL,
    N_BOOL_MAP,
    N_BAD_BOOL_ARRAY,
    N_BOOL_TYPE,
    N_INT_TYPE,
    N_ARRAY_TYPE,
    N_OPTIONAL_TYPE,
    N_MAP_TYPE
};

const char* const GNames[] = {
    "None",
    "/Script/CoreUObject",
    "Package",
    "Class",
    "Object",
    "Asset",
    "trueFlag",
    "falseFlag",
    "intFlag",
    "boolArray",
    "boolOptional",
    "boolMap",
    "badBoolArray",
    "BoolProperty",
    "IntProperty",
    "ArrayProperty",
    "OptionalProperty",
    "MapProperty",
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        const unsigned shift = static_cast<unsigned>(swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_modern_tag(std::vector<std::uint8_t>& out, std::uint32_t property, std::uint32_t root_type,
                    const std::vector<std::uint32_t>& children,
                    const std::vector<std::uint8_t>& value, std::uint8_t flags, bool swapped) {
    put_name(out, property, swapped);
    put_name(out, root_type, swapped);
    put_word(out, static_cast<std::uint32_t>(children.size()), swapped);
    for (const std::uint32_t child : children) {
        put_name(out, child, swapped);
        put_word(out, 0U, swapped);
    }
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_bool_tag(std::vector<std::uint8_t>& out, std::uint32_t property, bool value,
                         bool swapped) {
    put_name(out, property, swapped);
    put_name(out, N_BOOL_TYPE, swapped);
    put_word(out, 0U, swapped);     /* Size = 0. */
    put_word(out, 0U, swapped);     /* Legacy ArrayIndex. */
    out.push_back(value ? 1U : 0U); /* BoolVal. */
    out.push_back(0U);              /* HasPropertyGuid = false. */
    out.push_back(0U);              /* Extension mask = none. */
}

void put_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

struct Fixture {
    Owner owner{nullptr, uasset_package_release};
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(const std::vector<std::uint8_t>& stream, int32_t ue5, bool swapped) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = 522;
    fixture.owner->package.summary.versions.ue5 = ue5;
    fixture.owner->package.summary.byte_swapped = swapped;
    fixture.owner->package.byte_swapped = swapped;
    std::uint32_t index = 0U;
    for (const char* text : GNames) {
        CHECK(uasset_package_add_name(fixture.owner.get(), text, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(fixture.owner.get(), &entry, stream.data(), stream.size(),
                                    &index, nullptr) == UASSET_OK);
    fixture.range = {0U, stream.size(), 0U, 0U};
    return fixture;
}

void test_direct_and_archive_bool(void) {
    std::uint8_t out = 89U;
    const std::uint8_t zero[] = {0U};
    const std::uint8_t one[] = {1U};
    const std::uint8_t invalid[] = {2U};
    CHECK(uasset_bool_value_decode(zero, 1U, &out, nullptr) == UASSET_OK && out == 0U);
    CHECK(uasset_bool_value_decode(one, 1U, &out, nullptr) == UASSET_OK && out == 1U);
    out = 89U;
    CHECK(uasset_bool_value_decode(invalid, 1U, &out, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          out == 89U);
    CHECK(uasset_bool_value_decode(nullptr, 1U, &out, nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
          out == 89U);
    CHECK(uasset_bool_value_decode(one, 1U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    for (const bool swapped : {false, true}) {
        for (std::uint32_t value = 0U; value <= 1U; ++value) {
            std::vector<std::uint8_t> wire;
            put_word(wire, value, swapped);
            out = 89U;
            CHECK(uasset_archive_bool_decode(swapped ? 1U : 0U, wire.data(), wire.size(), &out,
                                             nullptr) == UASSET_OK &&
                  out == value);
        }
        std::vector<std::uint8_t> invalid_archive;
        put_word(invalid_archive, 2U, swapped);
        out = 89U;
        CHECK(uasset_archive_bool_decode(swapped ? 1U : 0U, invalid_archive.data(),
                                         invalid_archive.size(), &out,
                                         nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              out == 89U);
        std::vector<std::uint8_t> one_byte = {1U};
        out = 89U;
        CHECK(uasset_archive_bool_decode(swapped ? 1U : 0U, one_byte.data(), one_byte.size(), &out,
                                         nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              out == 89U);
        std::vector<std::uint8_t> too_long = {0U, 0U, 0U, 0U, 0U};
        CHECK(uasset_archive_bool_decode(swapped ? 1U : 0U, too_long.data(), too_long.size(), &out,
                                         nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              out == 89U);
    }
    std::vector<std::uint8_t> archive;
    put_word(archive, 1U, false);
    out = 89U;
    CHECK(uasset_bool_value_decode(archive.data(), archive.size(), &out, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          out == 89U);
    CHECK(uasset_archive_bool_decode(0U, nullptr, 4U, &out, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          out == 89U);
    CHECK(uasset_archive_bool_decode(0U, archive.data(), 4U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_tagged_bool_and_nonbool_flag_both_endian(void) {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> stream;
        put_modern_tag(stream, N_TRUE_FLAG, N_BOOL_TYPE, {}, {}, 0x10U, swapped);
        put_modern_tag(stream, N_FALSE_FLAG, N_BOOL_TYPE, {}, {}, 0x00U, swapped);
        std::vector<std::uint8_t> int_value;
        put_word(int_value, 42U, swapped);
        put_modern_tag(stream, N_INT_FLAG, N_INT_TYPE, {}, int_value, 0x10U, swapped);
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, 1018, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        for (const std::uint32_t ordinal : {0U, 1U}) {
            uasset_property_value* value = nullptr;
            CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, ordinal,
                                                       &value, nullptr) == UASSET_OK &&
                  value != nullptr);
            std::uint8_t boolean = 89U;
            CHECK(uasset_bool_property_value_get(value, 0U, &boolean, nullptr) == UASSET_OK);
            CHECK(boolean == (ordinal == 0U ? 1U : 0U));
            uasset_value_node_info root{};
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_BOOL && root.value_size == 0U &&
                  root.raw_tag_flags == (ordinal == 0U ? 0x10U : 0x00U));
            uasset_property_value_release(value);
        }

        uasset_property_value* int_property = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 2U,
                                                   &int_property, nullptr) == UASSET_OK &&
              int_property != nullptr);
        uasset_value_node_info int_root{};
        CHECK(uasset_property_value_get_node(int_property, 0U, &int_root, nullptr) == UASSET_OK &&
              int_root.kind == UASSET_VALUE_INT32 && int_root.numeric.value.i32 == 42 &&
              int_root.raw_tag_flags == 0x10U && int_root.value_size == 4U);
        std::uint8_t sentinel = 77U;
        CHECK(uasset_bool_property_value_get(int_property, 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel == 77U);
        std::uint8_t bool_out = 77U;
        CHECK(uasset_package_get_bool_property(fixture.owner.get(), &fixture.range, 2U, &bool_out,
                                               nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              bool_out == 77U);
        uasset_property_value_release(int_property);

        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_tagged_properties(fixture.owner.get(), &fixture.range, &list,
                                                    nullptr) == UASSET_OK &&
              list != nullptr && uasset_tagged_property_list_count(list) == 3U);
        if (list != nullptr && uasset_tagged_property_list_count(list) == 3U) {
            uasset_tagged_property_info info{};
            uasset_string type_text;
            std::memset(&type_text, 0, sizeof(type_text));
            CHECK(uasset_tagged_property_list_get(list, 2U, &info, nullptr) == UASSET_OK &&
                  info.bool_true == 1U && info.root_type.index == N_INT_TYPE);
            CHECK(uasset_package_resolve_name(fixture.owner.get(), info.root_type, &type_text,
                                              nullptr) == UASSET_OK);
            CHECK(std::string(type_text.data, type_text.length) == "IntProperty");
            uasset_string_release(&type_text);
        }
        uasset_tagged_property_list_release(list);
    }

    /* Legacy BoolVal lives in the tag header, not in value bytes. */
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> stream;
        put_legacy_bool_tag(stream, N_TRUE_FLAG, true, swapped);
        put_legacy_bool_tag(stream, N_FALSE_FLAG, false, swapped);
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, 1011, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        for (const std::uint32_t ordinal : {0U, 1U}) {
            uasset_property_value* value = nullptr;
            CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, ordinal,
                                                       &value, nullptr) == UASSET_OK &&
                  value != nullptr);
            std::uint8_t boolean = 89U;
            CHECK(uasset_bool_property_value_get(value, 0U, &boolean, nullptr) == UASSET_OK &&
                  boolean == (ordinal == 0U ? 1U : 0U));
            uasset_value_node_info root{};
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.kind == UASSET_VALUE_BOOL && root.value_size == 0U);
            uasset_property_value_release(value);
            std::uint8_t header_bool = 89U;
            CHECK(uasset_package_get_bool_property(fixture.owner.get(), &fixture.range, ordinal,
                                                   &header_bool, nullptr) == UASSET_OK &&
                  header_bool == (ordinal == 0U ? 1U : 0U));
        }
    }
}

void test_nested_bool_members_both_endian(void) {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> stream;

        std::vector<std::uint8_t> array_value;
        put_word(array_value, 2U, swapped);
        array_value.push_back(1U);
        array_value.push_back(0U);
        put_modern_tag(stream, N_BOOL_ARRAY, N_ARRAY_TYPE, {N_BOOL_TYPE}, array_value, 0U, swapped);

        std::vector<std::uint8_t> optional_value;
        put_word(optional_value, 1U, swapped);
        optional_value.push_back(1U);
        put_modern_tag(stream, N_BOOL_OPTIONAL, N_OPTIONAL_TYPE, {N_BOOL_TYPE}, optional_value, 0U,
                       swapped);

        std::vector<std::uint8_t> map_value;
        put_word(map_value, 0U, swapped);
        put_word(map_value, 1U, swapped);
        put_word(map_value, 5U, swapped);
        map_value.push_back(1U);
        put_modern_tag(stream, N_BOOL_MAP, N_MAP_TYPE, {N_INT_TYPE, N_BOOL_TYPE}, map_value, 0U,
                       swapped);

        std::vector<std::uint8_t> bad_array_value;
        put_word(bad_array_value, 1U, swapped);
        bad_array_value.insert(bad_array_value.end(), {1U, 0U, 0U, 0U});
        put_modern_tag(stream, N_BAD_BOOL_ARRAY, N_ARRAY_TYPE, {N_BOOL_TYPE}, bad_array_value, 0U,
                       swapped);
        put_terminator(stream, swapped);

        Fixture fixture = make_fixture(stream, 1018, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }

        uasset_property_value* array_value_decoded = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U,
                                                   &array_value_decoded, nullptr) == UASSET_OK &&
              array_value_decoded != nullptr);
        uasset_value_node_info root{};
        CHECK(uasset_property_value_get_node(array_value_decoded, 0U, &root, nullptr) ==
                  UASSET_OK &&
              root.kind == UASSET_VALUE_ARRAY && root.child_count == 2U);
        const std::uint32_t first = root.first_child;
        uasset_value_node_info first_info{};
        CHECK(uasset_property_value_get_node(array_value_decoded, first, &first_info, nullptr) ==
                  UASSET_OK &&
              first_info.kind == UASSET_VALUE_BOOL && first_info.value_size == 1U);
        std::uint8_t boolean = 89U;
        CHECK(uasset_bool_property_value_get(array_value_decoded, first, &boolean, nullptr) ==
                  UASSET_OK &&
              boolean == 1U);
        const std::uint32_t second = first_info.next_sibling;
        uasset_value_node_info second_info{};
        CHECK(uasset_property_value_get_node(array_value_decoded, second, &second_info, nullptr) ==
                  UASSET_OK &&
              second_info.kind == UASSET_VALUE_BOOL && second_info.value_size == 1U);
        CHECK(uasset_bool_property_value_get(array_value_decoded, second, &boolean, nullptr) ==
                  UASSET_OK &&
              boolean == 0U);
        boolean = 77U;
        CHECK(uasset_bool_property_value_get(array_value_decoded, 0U, &boolean, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              boolean == 77U);
        uasset_property_value_release(array_value_decoded);

        uasset_property_value* optional_decoded = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U,
                                                   &optional_decoded, nullptr) == UASSET_OK &&
              optional_decoded != nullptr);
        uasset_value_node_info optional_root{};
        CHECK(uasset_property_value_get_node(optional_decoded, 0U, &optional_root, nullptr) ==
                  UASSET_OK &&
              optional_root.kind == UASSET_VALUE_OPTIONAL &&
              (optional_root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U &&
              optional_root.child_count == 1U);
        boolean = 89U;
        CHECK(uasset_bool_property_value_get(optional_decoded, optional_root.first_child, &boolean,
                                             nullptr) == UASSET_OK &&
              boolean == 1U);
        uasset_property_value_release(optional_decoded);

        uasset_property_value* map_decoded = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 2U,
                                                   &map_decoded, nullptr) == UASSET_OK &&
              map_decoded != nullptr);
        uasset_value_node_info map_root{};
        CHECK(uasset_property_value_get_node(map_decoded, 0U, &map_root, nullptr) == UASSET_OK &&
              map_root.kind == UASSET_VALUE_MAP && map_root.child_count == 1U);
        uasset_value_node_info entry{};
        CHECK(uasset_property_value_get_node(map_decoded, map_root.first_child, &entry, nullptr) ==
                  UASSET_OK &&
              entry.kind == UASSET_VALUE_MAP_PAIR && entry.child_count == 2U);
        uasset_value_node_info key{};
        uasset_value_node_info value_node{};
        CHECK(uasset_property_value_get_node(map_decoded, entry.first_child, &key, nullptr) ==
                  UASSET_OK &&
              key.kind == UASSET_VALUE_INT32 && key.numeric.value.i32 == 5 &&
              key.next_sibling < UASSET_VALUE_MAX_NODES);
        CHECK(uasset_property_value_get_node(map_decoded, key.next_sibling, &value_node, nullptr) ==
                  UASSET_OK &&
              value_node.kind == UASSET_VALUE_BOOL &&
              value_node.role == UASSET_VALUE_ROLE_MAP_VALUE);
        boolean = 0U;
        CHECK(uasset_bool_property_value_get(map_decoded, key.next_sibling, &boolean, nullptr) ==
                  UASSET_OK &&
              boolean == 1U);
        uasset_property_value_release(map_decoded);

        uasset_property_value* sentinel = reinterpret_cast<uasset_property_value*>(1);
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 3U,
                                                   &sentinel,
                                                   nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == reinterpret_cast<uasset_property_value*>(1));
    }
}

} // namespace

int main() {
    test_direct_and_archive_bool();
    test_tagged_bool_and_nonbool_flag_both_endian();
    test_nested_bool_members_both_endian();
    return GFailures == 0 ? 0 : 1;
}

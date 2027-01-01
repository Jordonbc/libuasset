// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

/** Independent big/little-endian word writer. */
void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t word, bool swapped) {
    for (std::uint32_t index = 0; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
              bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                    std::uint32_t size, bool swapped, std::uint32_t extra_kind,
                    std::uint32_t extra_name = 0U, bool has_extension = true) {
    put_name(out, name, swapped);
    put_name(out, type, swapped);
    put_word(out, size, swapped);
    put_word(out, 0U, swapped);
    if (extra_kind == 1U) {
        put_name(out, extra_name, swapped);
    } else if (extra_kind == 2U) {
        put_name(out, extra_name, swapped);
        for (std::uint32_t index = 0; index < 4U; ++index) {
            put_word(out, 0U, swapped);
        }
    } else if (extra_kind == 3U) {
        put_name(out, extra_name, swapped);
    }
    out.push_back(0U);
    if (has_extension) {
        out.push_back(0U);
    }
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Asset",
                                 "Count",
                                 "IntProperty",
                                 "BoolProperty",
                                 "bFlag",
                                 "ByteProperty",
                                 "Raw",
                                 "EnumProperty",
                                 "EValue",
                                 "NameProperty",
                                 "OptionalProperty",
                                 "StructProperty",
                                 "Vector",
                                 "ArrayProperty",
                                 "MapProperty",
                                 "SetProperty",
                                 "TextProperty",
                                 "Caption",
                                 "DelegateProperty",
                                 "FunctionName",
                                 "MulticastInlineDelegateProperty",
                                 "FieldPathProperty",
                                 "UnknownProperty",
                                 "Int64Property",
                                 "StrProperty"};
    std::uint32_t index = 0U;
    for (const char* name : names) {
        if (uasset_package_add_name(fixture.owner.get(), name, &index, nullptr) != UASSET_OK) {
            return fixture;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

uasset_status decode(const Fixture& fixture, std::uint32_t ordinal, uasset_property_value** out) {
    return uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, ordinal, out,
                                                nullptr);
}

bool node_matches(const uasset_property_value* value, std::uint32_t index, std::uint32_t kind,
                  std::uint32_t role) {
    uasset_value_node_info info{};
    return uasset_property_value_get_node(value, index, &info, nullptr) == UASSET_OK &&
           info.kind == kind && info.role == role;
}

bool test_legacy_scalars() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, 6U, 7U, 4U, swapped, 0U);
    put_word(stream, 42U, swapped);
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    fixture.owner->package.summary.versions.ue5 = 1011;
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 42 &&
          (info.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> bool_stream;
    put_name(bool_stream, 9U, swapped);
    put_name(bool_stream, 8U, swapped);
    put_word(bool_stream, 0U, swapped);
    put_word(bool_stream, 0U, swapped);
    bool_stream.push_back(1U);
    bool_stream.push_back(0U);
    put_name(bool_stream, 0U, swapped);
    Fixture bool_fixture = make_fixture(std::move(bool_stream), swapped);
    CHECK(bool_fixture.owner != nullptr);
    bool_fixture.owner->package.summary.versions.ue5 = 1010;
    value = nullptr;
    CHECK(decode(bool_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_BOOL && info.boolean == 1U && info.value_size == 0U);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> byte_stream;
    put_legacy_tag(byte_stream, 11U, 10U, 1U, swapped, 1U, 0U);
    byte_stream.push_back(0x7FU);
    put_name(byte_stream, 0U, swapped);
    Fixture byte_fixture = make_fixture(std::move(byte_stream), swapped);
    CHECK(byte_fixture.owner != nullptr);
    byte_fixture.owner->package.summary.versions.ue5 = 1011;
    value = nullptr;
    CHECK(decode(byte_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UINT8 && info.byte_value == 0x7FU &&
          (info.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U);
    uasset_property_value_release(value);
    return true;
}

constexpr std::uint32_t kPropertyNameIndex = 6U;
constexpr std::uint32_t kNoneNameIndex = 0U;
constexpr std::uint32_t kIntPropertyType = 7U;
constexpr std::uint32_t kNamePropertyType = 14U;
constexpr std::uint32_t kOptionalPropertyType = 15U;
constexpr std::uint32_t kInt64PropertyType = 28U;
constexpr std::uint32_t kStrPropertyType = 29U;
constexpr std::uint32_t kLegacyUe5WithExtensions = 1011U;
constexpr std::uint32_t kOptionalPresent = 1U;
constexpr std::size_t kOptionalPresenceBytes = sizeof(std::uint32_t);
constexpr std::uint64_t kConvertedInt64Value = 0x2AULL;
constexpr std::int32_t kConvertedInt32Value = 42;

/** Builds a legacy OptionalProperty with a complete legacy inner tag and raw value. */
Fixture make_legacy_optional_case(std::uint32_t declared_inner_type, std::uint32_t inner_tag_type,
                                  const std::vector<std::uint8_t>& inner_value) {
    const bool swapped = false;
    std::vector<std::uint8_t> inner_tag;
    put_legacy_tag(inner_tag, kPropertyNameIndex, inner_tag_type,
                   static_cast<std::uint32_t>(inner_value.size()), swapped, 0U);
    std::vector<std::uint8_t> stream;
    const std::uint32_t value_size =
        static_cast<std::uint32_t>(kOptionalPresenceBytes + inner_tag.size() + inner_value.size());
    put_legacy_tag(stream, kPropertyNameIndex, kOptionalPropertyType, value_size, swapped, 3U,
                   declared_inner_type);
    put_word(stream, kOptionalPresent, swapped);
    stream.insert(stream.end(), inner_tag.begin(), inner_tag.end());
    stream.insert(stream.end(), inner_value.begin(), inner_value.end());
    put_name(stream, kNoneNameIndex, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    if (fixture.owner != nullptr) {
        fixture.owner->package.summary.versions.ue5 =
            static_cast<std::int32_t>(kLegacyUe5WithExtensions);
    }
    return fixture;
}

bool test_legacy_optional_inner_conversion() {
    const bool swapped = false;
    std::vector<std::uint8_t> int64_value;
    put_u64(int64_value, kConvertedInt64Value, swapped);
    Fixture numeric = make_legacy_optional_case(kIntPropertyType, kInt64PropertyType, int64_value);
    CHECK(numeric.owner != nullptr);
    uasset_property_value* value = nullptr;
    CHECK(decode(numeric, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
          (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == kConvertedInt32Value &&
          info.role == UASSET_VALUE_ROLE_OPTIONAL_VALUE &&
          (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> string_value;
    put_word(string_value, 3U, swapped);
    string_value.push_back(static_cast<std::uint8_t>('H'));
    string_value.push_back(static_cast<std::uint8_t>('i'));
    string_value.push_back(0U);
    Fixture string_case =
        make_legacy_optional_case(kNamePropertyType, kStrPropertyType, string_value);
    CHECK(string_case.owner != nullptr);
    value = nullptr;
    CHECK(decode(string_case, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_NAME && info.has_name_ref == 0U &&
          (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
    uasset_string text{};
    CHECK(uasset_property_value_get_name_text(value, 1U, &text, nullptr) == UASSET_OK &&
          text.length == 2U && text.data != nullptr && text.data[0] == 'H' && text.data[1] == 'i');
    uasset_string_release(&text);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> int_value;
    put_word(int_value, 7U, swapped);
    Fixture unconverted = make_legacy_optional_case(kNamePropertyType, kIntPropertyType, int_value);
    CHECK(unconverted.owner != nullptr);
    value = nullptr;
    CHECK(decode(unconverted, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
          (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U &&
          (info.flags & UASSET_VALUE_FLAG_NORMALIZED_EMPTY) != 0U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.value_size == int_value.size());
    CHECK(uasset_property_value_diagnostic_count(value) >= 1U);
    uasset_property_value_release(value);
    return true;
}

bool test_legacy_optional_and_array_struct() {
    const bool swapped = false;
    std::vector<std::uint8_t> inner;
    put_legacy_tag(inner, 13U, 7U, 4U, swapped, 0U);
    put_word(inner, 42U, swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, 12U, 15U, static_cast<std::uint32_t>(4U + inner.size()), swapped, 3U,
                   7U);
    put_word(stream, 1U, swapped);
    stream.insert(stream.end(), inner.begin(), inner.end());
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    fixture.owner->package.summary.versions.ue5 = 1011;
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_node_count(value) == 2U);
    CHECK(node_matches(value, 0U, UASSET_VALUE_OPTIONAL, UASSET_VALUE_ROLE_ROOT));
    CHECK(node_matches(value, 1U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_OPTIONAL_VALUE));
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 42);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> inner_tag;
    put_legacy_tag(inner_tag, 13U, 16U, 24U, swapped, 2U, 17U);
    std::vector<std::uint8_t> array_stream;
    const std::uint32_t array_value_size = static_cast<std::uint32_t>(4U + inner_tag.size() + 24U);
    put_legacy_tag(array_stream, 18U, 18U, array_value_size, swapped, 3U, 16U);
    put_word(array_stream, 1U, swapped);
    array_stream.insert(array_stream.end(), inner_tag.begin(), inner_tag.end());
    put_u64(array_stream, 0x3FF0000000000000ULL, swapped);
    put_u64(array_stream, 0x4000000000000000ULL, swapped);
    put_u64(array_stream, 0x4008000000000000ULL, swapped);
    put_name(array_stream, 0U, swapped);
    Fixture array_fixture = make_fixture(std::move(array_stream), swapped);
    CHECK(array_fixture.owner != nullptr);
    array_fixture.owner->package.summary.versions.ue5 = 1011;
    value = nullptr;
    CHECK(decode(array_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(node_matches(value, 0U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_ROOT));
    CHECK(node_matches(value, 1U, UASSET_VALUE_STRUCT, UASSET_VALUE_ROLE_ELEMENT));
    CHECK(node_matches(value, 2U, UASSET_VALUE_DOUBLE, UASSET_VALUE_ROLE_FIELD));
    CHECK(uasset_property_value_node_count(value) == 5U);
    uasset_property_value_release(value);
    return true;
}

bool test_override_records() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_name(stream, 6U, swapped);      // Count
    put_type(stream, 18U, 1U, swapped); // ArrayProperty, one child
    put_type(stream, 7U, 0U, swapped);  // IntProperty
    put_word(stream, 28U, swapped);     // value size: seven words
    stream.push_back(0x04U);            // HasExtensions
    stream.push_back(0x02U);            // OverridableInformation
    stream.push_back(0U);               // None operation
    put_word(stream, 1U, swapped);      // ExperimentalOverridableLogic
    put_word(stream, 0xFFFFFFFFU, swapped);
    put_word(stream, 1U, swapped);
    put_word(stream, 1U, swapped);
    put_word(stream, 0U, swapped);
    put_word(stream, 0U, swapped);
    put_word(stream, 1U, swapped);
    put_word(stream, 2U, swapped);
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY &&
          (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && info.child_count == 4U);
    CHECK(uasset_property_value_node_count(value) == 7U);
    CHECK(node_matches(value, 1U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_REMOVED));
    CHECK(node_matches(value, 2U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_ELEMENT));
    CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 1);
    CHECK(node_matches(value, 3U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_MODIFIED));
    CHECK(node_matches(value, 4U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_SHADOWED));
    CHECK(node_matches(value, 5U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_ADDED));
    CHECK(node_matches(value, 6U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_ELEMENT));
    CHECK(uasset_property_value_get_node(value, 6U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 2);
    uasset_property_value_release(value);
    return true;
}

bool test_override_map() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_name(stream, 6U, swapped);
    put_type(stream, 19U, 2U, swapped);
    put_type(stream, 7U, 0U, swapped);
    put_type(stream, 7U, 0U, swapped);
    put_word(stream, 40U, swapped);
    stream.push_back(0x04U);
    stream.push_back(0x02U);
    stream.push_back(0U);
    put_word(stream, 1U, swapped);
    put_word(stream, 0xFFFFFFFFU, swapped); /* Replaced sentinel */
    put_word(stream, 1U, swapped);          /* Removed count */
    put_word(stream, 1U, swapped);          /* key 1 */
    put_word(stream, 1U, swapped);          /* Modified count */
    put_word(stream, 2U, swapped);          /* key 2 */
    put_word(stream, 20U, swapped);         /* value 20 */
    put_word(stream, 0U, swapped);          /* Shadowed count */
    put_word(stream, 1U, swapped);          /* Added count */
    put_word(stream, 3U, swapped);          /* key 3 */
    put_word(stream, 30U, swapped);         /* value 30 */
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_MAP && (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U &&
          info.child_count == 4U);
    CHECK(uasset_property_value_node_count(value) == 12U);
    CHECK(node_matches(value, 1U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_REMOVED));
    CHECK(node_matches(value, 2U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_ELEMENT));
    CHECK(node_matches(value, 3U, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_MODIFIED));
    CHECK(node_matches(value, 4U, UASSET_VALUE_MAP_PAIR, UASSET_VALUE_ROLE_MAP_ENTRY));
    CHECK(node_matches(value, 5U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_MAP_KEY));
    CHECK(uasset_property_value_get_node(value, 5U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 2);
    CHECK(node_matches(value, 6U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_MAP_VALUE));
    CHECK(uasset_property_value_get_node(value, 6U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 20);
    CHECK(node_matches(value, 7U, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_SHADOWED));
    CHECK(node_matches(value, 8U, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_ADDED));
    CHECK(uasset_property_value_get_node(value, 10U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 3 && info.role == UASSET_VALUE_ROLE_MAP_KEY);
    CHECK(uasset_property_value_get_node(value, 11U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 30 && info.role == UASSET_VALUE_ROLE_MAP_VALUE);
    uasset_property_value_release(value);
    return true;
}

bool test_override_full_replacements() {
    const bool swapped = false;
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_type(stream, 18U, 1U, swapped);
        put_type(stream, 7U, 0U, swapped);
        put_word(stream, 12U, swapped);
        stream.push_back(0x04U);
        stream.push_back(0x02U);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        put_word(stream, 2U, swapped);
        put_word(stream, 5U, swapped);
        put_word(stream, 6U, swapped);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_ARRAY &&
              (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && info.child_count == 1U &&
              info.value_offset == 0U && info.value_size == 12U);
        CHECK(node_matches(value, 1U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_REPLACED));
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.element_count == 2U && info.value_offset == 4U && info.value_size == 8U);
        CHECK(node_matches(value, 2U, UASSET_VALUE_INT32, UASSET_VALUE_ROLE_ELEMENT));
        CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 5);
        CHECK(uasset_property_value_get_node(value, 3U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 6);
        uasset_property_value_release(value);
    }
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_type(stream, 19U, 2U, swapped);
        put_type(stream, 7U, 0U, swapped);
        put_type(stream, 7U, 0U, swapped);
        put_word(stream, 12U, swapped);
        stream.push_back(0x04U);
        stream.push_back(0x02U);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        put_word(stream, 1U, swapped);
        put_word(stream, 7U, swapped);
        put_word(stream, 8U, swapped);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_MAP &&
              (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && info.child_count == 1U &&
              info.value_offset == 0U && info.value_size == 12U);
        CHECK(node_matches(value, 1U, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_REPLACED));
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.element_count == 1U && info.value_offset == 4U && info.value_size == 8U);
        CHECK(node_matches(value, 2U, UASSET_VALUE_MAP_PAIR, UASSET_VALUE_ROLE_MAP_ENTRY));
        CHECK(uasset_property_value_get_node(value, 3U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 7);
        CHECK(uasset_property_value_get_node(value, 4U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 8);
        uasset_property_value_release(value);
    }
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_name(stream, 18U, swapped);
        put_word(stream, 24U, swapped);
        put_word(stream, 0U, swapped);
        put_name(stream, 7U, swapped);
        stream.push_back(0U);
        stream.push_back(0x02U);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        put_word(stream, 0xFFFFFFFFU, swapped);
        put_word(stream, 1U, swapped);
        put_word(stream, 1U, swapped);
        put_word(stream, 0U, swapped);
        put_word(stream, 1U, swapped);
        put_word(stream, 2U, swapped);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        fixture.owner->package.summary.versions.ue5 = 1011;
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_ARRAY &&
              (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && info.child_count == 3U &&
              info.value_size == 24U);
        CHECK(node_matches(value, 1U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_REMOVED));
        CHECK(node_matches(value, 3U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_MODIFIED));
        CHECK(node_matches(value, 4U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_ADDED));
        CHECK(uasset_property_value_get_node(value, 5U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 2);
        uasset_property_value_release(value);
    }
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_name(stream, 19U, swapped);
        put_word(stream, 12U, swapped);
        put_word(stream, 0U, swapped);
        put_name(stream, 7U, swapped);
        put_name(stream, 7U, swapped);
        stream.push_back(0U);
        stream.push_back(0x02U);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        put_word(stream, 1U, swapped);
        put_word(stream, 7U, swapped);
        put_word(stream, 8U, swapped);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        fixture.owner->package.summary.versions.ue5 = 1011;
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_MAP &&
              (info.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && info.child_count == 1U &&
              info.value_offset == 0U && info.value_size == 12U);
        CHECK(node_matches(value, 1U, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_REPLACED));
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.element_count == 1U && info.value_offset == 4U && info.value_size == 8U);
        CHECK(uasset_property_value_get_node(value, 3U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 7);
        CHECK(uasset_property_value_get_node(value, 4U, &info, nullptr) == UASSET_OK &&
              info.numeric.value.i32 == 8);
        uasset_property_value_release(value);
    }
    return true;
}

bool test_container_type_validation_and_byte_ambiguity() {
    const bool swapped = false;
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_type(stream, 18U, 1U, swapped);
        put_type(stream, 16U, 0U, swapped);
        put_word(stream, 4U, swapped);
        stream.push_back(0U);
        put_word(stream, 0U, swapped);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_ERROR_MALFORMED_PROPERTY && value == nullptr);
    }
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_type(stream, 18U, 1U, swapped);
        put_type(stream, 10U, 0U, swapped);
        put_word(stream, 5U, swapped);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        stream.push_back(0x7FU);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_ARRAY && info.child_count == 1U);
        CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_UINT8 && info.byte_value == 0x7FU);
        uasset_property_value_release(value);
    }
    {
        std::vector<std::uint8_t> stream;
        put_name(stream, 6U, swapped);
        put_name(stream, 18U, swapped);
        put_word(stream, 5U, swapped);
        put_word(stream, 0U, swapped);
        put_name(stream, 10U, swapped);
        stream.push_back(0U);
        stream.push_back(0U);
        put_word(stream, 1U, swapped);
        stream.push_back(0x7FU);
        put_name(stream, 0U, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped);
        CHECK(fixture.owner != nullptr);
        fixture.owner->package.summary.versions.ue5 = 1011;
        uasset_property_value* value = nullptr;
        CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 5U);
        CHECK(uasset_property_value_diagnostic_count(value) >= 1U);
        uasset_property_value_release(value);
    }
    return true;
}

bool test_swapped_and_unresolved_values() {
    const bool swapped = true;
    std::vector<std::uint8_t> stream;
    put_name(stream, 6U, swapped);
    put_type(stream, 18U, 1U, swapped);
    put_type(stream, 7U, 0U, swapped);
    put_word(stream, 12U, swapped);
    stream.push_back(0U);
    put_word(stream, 2U, swapped);
    put_word(stream, 1U, swapped);
    put_word(stream, 2U, swapped);
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(node_matches(value, 0U, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_ROOT));
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
          info.element_count == 2U);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK &&
          info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 1);
    CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
          info.numeric.value.i32 == 2);
    uasset_property_value_release(value);

    const bool plain = false;
    std::vector<std::uint8_t> unknown_stream;
    put_name(unknown_stream, 27U, plain);
    put_type(unknown_stream, 27U, 0U, plain);
    put_word(unknown_stream, 3U, plain);
    unknown_stream.push_back(0U);
    unknown_stream.push_back(0xAAU);
    unknown_stream.push_back(0xBBU);
    unknown_stream.push_back(0xCCU);
    put_name(unknown_stream, 0U, plain);
    Fixture unknown_fixture = make_fixture(std::move(unknown_stream), plain);
    CHECK(unknown_fixture.owner != nullptr);
    value = nullptr;
    CHECK(decode(unknown_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
          info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 3U);
    uasset_property_value_release(value);

    std::vector<std::uint8_t> text_stream;
    put_name(text_stream, 22U, plain);
    put_type(text_stream, 21U, 0U, plain);
    put_word(text_stream, 14U, plain);
    text_stream.push_back(0U);
    put_word(text_stream, 0U, plain);
    text_stream.push_back(13U); /* Unknown history type: unresolved opaque fallback. */
    put_word(text_stream, 0U, plain);
    text_stream.push_back(0xFFU);
    put_word(text_stream, 1U, plain);
    put_name(text_stream, 0U, plain);
    Fixture text_fixture = make_fixture(std::move(text_stream), plain);
    CHECK(text_fixture.owner != nullptr);
    value = nullptr;
    CHECK(decode(text_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
          info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 14U);
    uasset_property_value_release(value);
    return true;
}

bool test_delegate_payload_fallback() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_name(stream, 23U, swapped);
    put_type(stream, 23U, 0U, swapped);
    put_word(stream, 16U, swapped);
    stream.push_back(0U);
    put_word(stream, 1U, swapped);
    put_name(stream, 24U, swapped);
    put_word(stream, 1U, swapped);
    put_name(stream, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    fixture.owner->package.summary.custom_versions.set(
        libuasset::kFortniteMainBranchObjectVersionKey, 262);
    uasset_property_value* value = nullptr;
    CHECK(decode(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 16U);
    uasset_property_value_release(value);
    return true;
}

} // namespace

int main() {
    if (!test_legacy_scalars()) {
        return 1;
    }
    if (!test_legacy_optional_and_array_struct()) {
        return 1;
    }
    if (!test_legacy_optional_inner_conversion()) {
        return 1;
    }
    if (!test_override_records()) {
        return 1;
    }
    if (!test_override_map()) {
        return 1;
    }
    if (!test_override_full_replacements()) {
        return 1;
    }
    if (!test_container_type_validation_and_byte_ambiguity()) {
        return 1;
    }
    if (!test_swapped_and_unresolved_values()) {
        return 1;
    }
    if (!test_delegate_payload_fallback()) {
        return 1;
    }
    return 0;
}

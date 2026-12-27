// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/package/version_gate_fixture.h"

namespace {

using version_gate_test::Fixture;
using version_gate_test::status_is_malformed;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0U,
    N_CORE = 1U,
    N_PACKAGE = 2U,
    N_CLASS = 3U,
    N_OBJECT = 4U,
    N_ASSET = 5U,
    N_FIELD = 6U,
    N_FIELD2 = 7U,
    N_INT_PROPERTY = 8U,
    N_STRUCT_PROPERTY = 9U,
    N_ARRAY_PROPERTY = 10U,
    N_SET_PROPERTY = 11U,
    N_MAP_PROPERTY = 12U,
    N_FLOAT_PROPERTY = 13U,
    N_VECTOR = 14U,
    N_X = 15U,
    N_Y = 16U,
    N_Z = 17U,
    N_NAME_COUNT = 18U
};

const std::vector<std::string> GNames = {"None",
                                         "/Script/CoreUObject",
                                         "Package",
                                         "Class",
                                         "Object",
                                         "Asset",
                                         "Field",
                                         "Field2",
                                         "IntProperty",
                                         "StructProperty",
                                         "ArrayProperty",
                                         "SetProperty",
                                         "MapProperty",
                                         "FloatProperty",
                                         "Vector",
                                         "X",
                                         "Y",
                                         "Z"};

constexpr std::uint32_t kFloatOneBits = 0x3F800000U;
constexpr std::uint32_t kFloatTwoBits = 0x40000000U;
constexpr std::uint32_t kFloatThreeBits = 0x40400000U;
constexpr std::uint32_t kLegacyUe5Version = 1010U;
constexpr std::uint32_t kModernUe5Version = 1012U;
constexpr std::uint32_t kPreArrayInnerTypeVersion = 281U;
constexpr std::uint32_t kArrayInnerTypeVersion = 282U;
constexpr std::uint32_t kPreStructGuidVersion = 440U;
constexpr std::uint32_t kStructGuidVersion = 441U;
constexpr std::uint32_t kPrePropertyGuidVersion = 502U;
constexpr std::uint32_t kPropertyGuidVersion = 503U;
constexpr std::uint32_t kPreSetMapSupportVersion = 508U;
constexpr std::uint32_t kSetMapSupportVersion = 509U;
constexpr std::uint32_t kScalarValueSize = 4U;
constexpr std::uint32_t kArrayValueSize = 12U;
constexpr std::uint32_t kSetValueSize = 12U;
constexpr std::uint32_t kMapValueSize = 16U;
constexpr std::uint32_t kFirstValue = 7U;
constexpr std::uint32_t kSecondValue = 8U;
constexpr std::uint32_t kIntValue = 42U;
constexpr std::uint32_t kOtherIntValue = 99U;
constexpr std::uint32_t kMapKeyValue = 1U;
constexpr std::uint32_t kMapStoredValue = 2U;
constexpr std::uint32_t kArrayElementCount = 2U;
constexpr std::uint32_t kStructMemberCount = 3U;
constexpr std::uint32_t kGuidWords[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
constexpr std::uint32_t kPropertyGuidWords[4] = {0xAAAA0001U, 0xBBBB0002U, 0xCCCC0003U,
                                                 0xDDDD0004U};
constexpr std::size_t kGuidByteCount = 16U;

/** Builds the expected native little-endian GUID byte sequence. */
void expected_guid_bytes(const std::uint32_t words[4], std::uint8_t out[kGuidByteCount]) {
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

/** Appends the common legacy tag header through ArrayIndex. */
void put_legacy_header(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                       std::uint32_t size, bool swapped) {
    version_gate_test::put_name(out, name, swapped);
    version_gate_test::put_name(out, type, swapped);
    version_gate_test::put_i32(out, static_cast<std::int32_t>(size), swapped);
    version_gate_test::put_i32(out, 0, swapped);
}

/** Appends one tagged FloatProperty tag and its 4-byte value. */
void append_legacy_float(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t bits,
                         bool swapped) {
    put_legacy_header(out, name, N_FLOAT_PROPERTY, kScalarValueSize, swapped);
    version_gate_test::put_u32(out, bits, swapped);
}

/** Builds the pre-native tagged Vector payload with X, Y and Z fields. */
std::vector<std::uint8_t> make_tagged_vector_value(bool swapped) {
    std::vector<std::uint8_t> value;
    append_legacy_float(value, N_X, kFloatOneBits, swapped);
    append_legacy_float(value, N_Y, kFloatTwoBits, swapped);
    append_legacy_float(value, N_Z, kFloatThreeBits, swapped);
    version_gate_test::put_name(value, N_NONE, swapped);
    return value;
}

/** Reads all tags from a fixture range. */
uasset_status read_tags(const Fixture& fixture, uasset_tagged_property_list** out) {
    return uasset_package_read_tagged_properties(fixture.owner.get(), &fixture.range, out, nullptr);
}

/** Fetches one tag's metadata from a property list. */
bool tag_info(const uasset_tagged_property_list* list, std::uint32_t ordinal,
              uasset_tagged_property_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_tagged_property_list_get(list, ordinal, &out, nullptr) == UASSET_OK;
}

/** Fetches one decoded node's information. */
bool node_info(const uasset_property_value* value, std::uint32_t index,
               uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    return uasset_property_value_get_node(value, index, &out, nullptr) == UASSET_OK;
}

/** Checks a decoded legacy scalar IntProperty value. */
void expect_int_value(const Fixture& fixture, std::uint32_t ordinal, std::uint32_t expected) {
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, ordinal, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info root{};
    CHECK(node_info(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_INT32 &&
          root.numeric.value.i32 == static_cast<std::int32_t>(expected) &&
          (root.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U);
    uasset_property_value_release(value);
}

/** Checks a legacy container value that cannot be decoded without its schema. */
void expect_unknown_container(const Fixture& fixture, std::uint32_t ordinal,
                              std::uint64_t expected_value_size) {
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, ordinal, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info root{};
    CHECK(node_info(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_UNKNOWN && root.value_size == expected_value_size &&
          uasset_property_value_diagnostic_count(value) > 0U);
    uasset_property_value_release(value);
}

/** Builds the legacy ArrayProperty tag at UE4 281 or 282. */
std::vector<std::uint8_t> make_array_stream(bool include_inner_type, bool swapped) {
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_ARRAY_PROPERTY, kArrayValueSize, swapped);
    if (include_inner_type) {
        version_gate_test::put_name(stream, N_INT_PROPERTY, swapped);
    }
    version_gate_test::put_u32(stream, kArrayElementCount, swapped);
    version_gate_test::put_u32(stream, kFirstValue, swapped);
    version_gate_test::put_u32(stream, kSecondValue, swapped);
    put_legacy_header(stream, N_FIELD2, N_INT_PROPERTY, kScalarValueSize, swapped);
    version_gate_test::put_u32(stream, kOtherIntValue, swapped);
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Verifies the 281/282 ArrayProperty legacy inner type gate. */
void test_array_inner_type_gate(bool swapped) {
    Fixture pre =
        version_gate_test::make_fixture(GNames, make_array_stream(false, swapped),
                                        kPreArrayInnerTypeVersion, kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(pre, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 2U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.root_type.index == static_cast<std::int32_t>(N_ARRAY_PROPERTY) &&
                  info.has_legacy_inner_type == 0U && info.value_size == kArrayValueSize);
            CHECK(tag_info(list, 1U, info));
            CHECK(info.root_type.index == static_cast<std::int32_t>(N_INT_PROPERTY) &&
                  info.value_size == kScalarValueSize);
            uasset_tagged_property_list_release(list);
        }
        expect_unknown_container(pre, 0U, kArrayValueSize);
        expect_int_value(pre, 1U, kOtherIntValue);
    }

    Fixture at =
        version_gate_test::make_fixture(GNames, make_array_stream(true, swapped),
                                        kArrayInnerTypeVersion, kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(at, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 2U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_inner_type != 0U &&
                  info.legacy_inner_type.index == static_cast<std::int32_t>(N_INT_PROPERTY) &&
                  info.value_size == kArrayValueSize);
            uasset_tagged_property_list_release(list);
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(at.owner.get(), &at.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == kArrayElementCount &&
                  root.child_count == 2U);
            uasset_value_node_info first{};
            CHECK(node_info(value, root.first_child, first));
            CHECK(first.kind == UASSET_VALUE_INT32 &&
                  first.numeric.value.i32 == static_cast<std::int32_t>(kFirstValue));
            uasset_value_node_info second{};
            CHECK(node_info(value, first.next_sibling, second));
            CHECK(second.kind == UASSET_VALUE_INT32 &&
                  second.numeric.value.i32 == static_cast<std::int32_t>(kSecondValue));
            uasset_property_value_release(value);
        }
        expect_int_value(at, 1U, kOtherIntValue);
    }

    std::vector<std::uint8_t> truncated;
    put_legacy_header(truncated, N_FIELD, N_ARRAY_PROPERTY, kArrayValueSize, swapped);
    version_gate_test::put_u32(truncated, N_INT_PROPERTY, swapped);
    Fixture malformed = version_gate_test::make_fixture(GNames, truncated, kArrayInnerTypeVersion,
                                                        kLegacyUe5Version, swapped);
    CHECK(malformed.owner != nullptr);
    if (malformed.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(malformed, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }
}

/** Builds the legacy Vector struct tag with optional 441 StructGuid. */
std::vector<std::uint8_t> make_struct_guid_stream(bool include_guid, const std::uint32_t guid[4],
                                                  bool swapped) {
    const std::vector<std::uint8_t> nested = make_tagged_vector_value(swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_STRUCT_PROPERTY, static_cast<std::uint32_t>(nested.size()),
                      swapped);
    version_gate_test::put_name(stream, N_VECTOR, swapped);
    if (include_guid) {
        version_gate_test::put_guid(stream, guid, swapped);
    }
    stream.insert(stream.end(), nested.begin(), nested.end());
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Checks the semantic Vector fields decoded from a struct property. */
void expect_tagged_vector(const Fixture& fixture) {
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info root{};
    CHECK(node_info(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == kStructMemberCount &&
          (root.flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) == 0U);
    const std::uint32_t expected_bits[3] = {kFloatOneBits, kFloatTwoBits, kFloatThreeBits};
    std::uint32_t child = root.first_child;
    for (std::uint32_t index = 0U; index < kStructMemberCount; ++index) {
        uasset_value_node_info field{};
        CHECK(node_info(value, child, field));
        CHECK(field.kind == UASSET_VALUE_FLOAT && field.numeric.kind == UASSET_NUMERIC_FLOAT);
        std::uint32_t bits = 0U;
        const float measured = field.numeric.value.f32;
        std::memcpy(&bits, &measured, sizeof(bits));
        CHECK(bits == expected_bits[index]);
        child = field.next_sibling;
    }
    CHECK(child == UASSET_VALUE_NO_INDEX);
    uasset_property_value_release(value);
}

/** Verifies the 440/441 StructProperty tag GUID gate. */
void test_struct_guid_tag_gate(bool swapped) {
    Fixture pre =
        version_gate_test::make_fixture(GNames, make_struct_guid_stream(false, kGuidWords, swapped),
                                        kPreStructGuidVersion, kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(pre, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 1U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_struct_name != 0U &&
                  info.legacy_struct_name.index == static_cast<std::int32_t>(N_VECTOR) &&
                  info.has_legacy_struct_guid == 0U);
            uasset_tagged_property_list_release(list);
        }
        expect_tagged_vector(pre);
    }

    Fixture at =
        version_gate_test::make_fixture(GNames, make_struct_guid_stream(true, kGuidWords, swapped),
                                        kStructGuidVersion, kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(at, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 1U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            std::uint8_t expected[kGuidByteCount];
            expected_guid_bytes(kGuidWords, expected);
            CHECK(info.has_legacy_struct_guid != 0U &&
                  std::memcmp(info.legacy_struct_guid, expected, kGuidByteCount) == 0);
            uasset_tagged_property_list_release(list);
        }
        expect_tagged_vector(at);
    }

    std::vector<std::uint8_t> truncated;
    put_legacy_header(truncated, N_FIELD, N_STRUCT_PROPERTY, 0U, swapped);
    version_gate_test::put_name(truncated, N_VECTOR, swapped);
    version_gate_test::put_u32(truncated, kGuidWords[0], swapped);
    version_gate_test::put_u32(truncated, kGuidWords[1], swapped);
    Fixture malformed = version_gate_test::make_fixture(GNames, truncated, kStructGuidVersion,
                                                        kLegacyUe5Version, swapped);
    CHECK(malformed.owner != nullptr);
    if (malformed.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(malformed, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }

    Fixture pre_with_guid =
        version_gate_test::make_fixture(GNames, make_struct_guid_stream(true, kGuidWords, swapped),
                                        kPreStructGuidVersion, kLegacyUe5Version, swapped);
    CHECK(pre_with_guid.owner != nullptr);
    if (pre_with_guid.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(pre_with_guid, &list);
        CHECK(status != UASSET_OK && list == nullptr);
    }
}

/** Builds a legacy IntProperty tag stream with optional 503 property GUID. */
std::vector<std::uint8_t> make_property_guid_stream(std::uint32_t flag_value, bool include_guid,
                                                    bool swapped) {
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_INT_PROPERTY, kScalarValueSize, swapped);
    stream.push_back(static_cast<std::uint8_t>(flag_value));
    if (include_guid) {
        version_gate_test::put_guid(stream, kPropertyGuidWords, swapped);
    }
    version_gate_test::put_u32(stream, kIntValue, swapped);
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Verifies the 502/503 PropertyGuid legacy tag gate. */
void test_property_guid_tag_gate(bool swapped) {
    std::vector<std::uint8_t> pre_stream;
    put_legacy_header(pre_stream, N_FIELD, N_INT_PROPERTY, kScalarValueSize, swapped);
    version_gate_test::put_u32(pre_stream, kIntValue, swapped);
    version_gate_test::put_name(pre_stream, N_NONE, swapped);
    Fixture pre = version_gate_test::make_fixture(GNames, pre_stream, kPrePropertyGuidVersion,
                                                  kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(pre, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_property_guid == 0U && info.value_size == kScalarValueSize);
            uasset_tagged_property_list_release(list);
        }
        expect_int_value(pre, 0U, kIntValue);
    }

    Fixture absent_flag =
        version_gate_test::make_fixture(GNames, make_property_guid_stream(0U, false, swapped),
                                        kPropertyGuidVersion, kLegacyUe5Version, swapped);
    CHECK(absent_flag.owner != nullptr);
    if (absent_flag.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(absent_flag, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_property_guid == 0U && info.value_size == kScalarValueSize);
            uasset_tagged_property_list_release(list);
        }
        expect_int_value(absent_flag, 0U, kIntValue);
    }

    Fixture present_flag =
        version_gate_test::make_fixture(GNames, make_property_guid_stream(1U, true, swapped),
                                        kPropertyGuidVersion, kLegacyUe5Version, swapped);
    CHECK(present_flag.owner != nullptr);
    if (present_flag.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(present_flag, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            std::uint8_t expected[kGuidByteCount];
            expected_guid_bytes(kPropertyGuidWords, expected);
            CHECK(info.has_property_guid != 0U && info.value_size == kScalarValueSize &&
                  std::memcmp(info.property_guid, expected, kGuidByteCount) == 0);
            uasset_tagged_property_list_release(list);
        }
        expect_int_value(present_flag, 0U, kIntValue);
    }

    Fixture invalid_flag =
        version_gate_test::make_fixture(GNames, make_property_guid_stream(2U, false, swapped),
                                        kPropertyGuidVersion, kLegacyUe5Version, swapped);
    CHECK(invalid_flag.owner != nullptr);
    if (invalid_flag.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(invalid_flag, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }

    std::vector<std::uint8_t> truncated;
    put_legacy_header(truncated, N_FIELD, N_INT_PROPERTY, kScalarValueSize, swapped);
    truncated.push_back(1U);
    version_gate_test::put_u32(truncated, kPropertyGuidWords[0], swapped);
    version_gate_test::put_u32(truncated, kPropertyGuidWords[1], swapped);
    Fixture truncated_guid = version_gate_test::make_fixture(
        GNames, truncated, kPropertyGuidVersion, kLegacyUe5Version, swapped);
    CHECK(truncated_guid.owner != nullptr);
    if (truncated_guid.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(truncated_guid, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }

    Fixture pre_with_guid =
        version_gate_test::make_fixture(GNames, make_property_guid_stream(1U, true, swapped),
                                        kPrePropertyGuidVersion, kLegacyUe5Version, swapped);
    CHECK(pre_with_guid.owner != nullptr);
    if (pre_with_guid.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(pre_with_guid, &list);
        CHECK(status != UASSET_OK && list == nullptr);
    }
}

/** Builds the legacy SetProperty value with one present element. */
std::vector<std::uint8_t> make_set_value(bool swapped) {
    std::vector<std::uint8_t> value;
    version_gate_test::put_i32(value, 0, swapped);
    version_gate_test::put_i32(value, 1, swapped);
    version_gate_test::put_u32(value, kFirstValue, swapped);
    return value;
}

/** Builds the legacy MapProperty value with one integer pair. */
std::vector<std::uint8_t> make_map_value(bool swapped) {
    std::vector<std::uint8_t> value;
    version_gate_test::put_i32(value, 0, swapped);
    version_gate_test::put_i32(value, 1, swapped);
    version_gate_test::put_u32(value, kMapKeyValue, swapped);
    version_gate_test::put_u32(value, kMapStoredValue, swapped);
    return value;
}

/** Builds a 508/509 SetProperty legacy tag stream with a trailing IntProperty. */
std::vector<std::uint8_t> make_set_stream(bool include_inner_type, bool swapped) {
    const std::vector<std::uint8_t> value = make_set_value(swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_SET_PROPERTY, static_cast<std::uint32_t>(value.size()),
                      swapped);
    if (include_inner_type) {
        version_gate_test::put_name(stream, N_INT_PROPERTY, swapped);
    }
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
    put_legacy_header(stream, N_FIELD2, N_INT_PROPERTY, kScalarValueSize, swapped);
    stream.push_back(0U);
    version_gate_test::put_u32(stream, kOtherIntValue, swapped);
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Builds a 508/509 MapProperty legacy tag stream with a trailing IntProperty. */
std::vector<std::uint8_t> make_map_stream(bool include_key_value_types, bool swapped) {
    const std::vector<std::uint8_t> value = make_map_value(swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_MAP_PROPERTY, static_cast<std::uint32_t>(value.size()),
                      swapped);
    if (include_key_value_types) {
        version_gate_test::put_name(stream, N_INT_PROPERTY, swapped);
        version_gate_test::put_name(stream, N_INT_PROPERTY, swapped);
    }
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
    put_legacy_header(stream, N_FIELD2, N_INT_PROPERTY, kScalarValueSize, swapped);
    stream.push_back(0U);
    version_gate_test::put_u32(stream, kOtherIntValue, swapped);
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Verifies the 508/509 SetProperty inner-type tag gate. */
void test_set_tag_support_gate(bool swapped) {
    Fixture pre =
        version_gate_test::make_fixture(GNames, make_set_stream(false, swapped),
                                        kPreSetMapSupportVersion, kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(pre, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 2U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_inner_type == 0U && info.value_size == kSetValueSize);
            uasset_tagged_property_list_release(list);
        }
        expect_unknown_container(pre, 0U, kSetValueSize);
        expect_int_value(pre, 1U, kOtherIntValue);
    }

    Fixture at = version_gate_test::make_fixture(GNames, make_set_stream(true, swapped),
                                                 kSetMapSupportVersion, kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(at, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_inner_type != 0U &&
                  info.legacy_inner_type.index == static_cast<std::int32_t>(N_INT_PROPERTY));
            uasset_tagged_property_list_release(list);
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(at.owner.get(), &at.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_SET && root.element_count == 1U &&
                  root.child_count == 1U);
            uasset_value_node_info element{};
            CHECK(node_info(value, root.first_child, element));
            CHECK(element.kind == UASSET_VALUE_INT32 &&
                  element.role == UASSET_VALUE_ROLE_SET_ELEMENT &&
                  element.numeric.value.i32 == static_cast<std::int32_t>(kFirstValue));
            uasset_property_value_release(value);
        }
        expect_int_value(at, 1U, kOtherIntValue);
    }

    std::vector<std::uint8_t> truncated;
    put_legacy_header(truncated, N_FIELD, N_SET_PROPERTY, kSetValueSize, swapped);
    version_gate_test::put_u32(truncated, N_INT_PROPERTY, swapped);
    Fixture malformed = version_gate_test::make_fixture(GNames, truncated, kSetMapSupportVersion,
                                                        kLegacyUe5Version, swapped);
    CHECK(malformed.owner != nullptr);
    if (malformed.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(malformed, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }
}

/** Verifies the 508/509 MapProperty key/value type tag gate. */
void test_map_tag_support_gate(bool swapped) {
    Fixture pre =
        version_gate_test::make_fixture(GNames, make_map_stream(false, swapped),
                                        kPreSetMapSupportVersion, kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(pre, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            CHECK(uasset_tagged_property_list_count(list) == 2U);
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_inner_type == 0U && info.has_legacy_value_type == 0U &&
                  info.value_size == kMapValueSize);
            uasset_tagged_property_list_release(list);
        }
        expect_unknown_container(pre, 0U, kMapValueSize);
        expect_int_value(pre, 1U, kOtherIntValue);
    }

    Fixture at = version_gate_test::make_fixture(GNames, make_map_stream(true, swapped),
                                                 kSetMapSupportVersion, kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        CHECK(read_tags(at, &list) == UASSET_OK && list != nullptr);
        if (list != nullptr) {
            uasset_tagged_property_info info{};
            CHECK(tag_info(list, 0U, info));
            CHECK(info.has_legacy_inner_type != 0U && info.has_legacy_value_type != 0U &&
                  info.legacy_inner_type.index == static_cast<std::int32_t>(N_INT_PROPERTY) &&
                  info.legacy_value_type.index == static_cast<std::int32_t>(N_INT_PROPERTY));
            uasset_tagged_property_list_release(list);
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(at.owner.get(), &at.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_MAP && root.element_count == 1U &&
                  root.child_count == 1U);
            uasset_value_node_info pair{};
            CHECK(node_info(value, root.first_child, pair));
            CHECK(pair.kind == UASSET_VALUE_MAP_PAIR && pair.role == UASSET_VALUE_ROLE_MAP_ENTRY);
            uasset_value_node_info key{};
            CHECK(node_info(value, pair.first_child, key));
            CHECK(key.kind == UASSET_VALUE_INT32 && key.role == UASSET_VALUE_ROLE_MAP_KEY &&
                  key.numeric.value.i32 == static_cast<std::int32_t>(kMapKeyValue));
            uasset_value_node_info stored{};
            CHECK(node_info(value, key.next_sibling, stored));
            CHECK(stored.kind == UASSET_VALUE_INT32 && stored.role == UASSET_VALUE_ROLE_MAP_VALUE &&
                  stored.numeric.value.i32 == static_cast<std::int32_t>(kMapStoredValue));
            uasset_property_value_release(value);
        }
        expect_int_value(at, 1U, kOtherIntValue);
    }

    std::vector<std::uint8_t> truncated;
    put_legacy_header(truncated, N_FIELD, N_MAP_PROPERTY, kMapValueSize, swapped);
    version_gate_test::put_u32(truncated, N_INT_PROPERTY, swapped);
    Fixture malformed = version_gate_test::make_fixture(GNames, truncated, kSetMapSupportVersion,
                                                        kLegacyUe5Version, swapped);
    CHECK(malformed.owner != nullptr);
    if (malformed.owner != nullptr) {
        uasset_tagged_property_list* list = nullptr;
        const uasset_status status = read_tags(malformed, &list);
        CHECK(status_is_malformed(status) && list == nullptr);
    }
}

/** Checks that UE5 1012 selects modern type-tree tags instead of 509 extras. */
void test_modern_tag_layout_disables_legacy_extras(bool swapped) {
    std::vector<std::uint8_t> stream;
    const std::vector<std::uint8_t> set_value = make_set_value(swapped);
    version_gate_test::put_name(stream, N_FIELD, swapped);
    version_gate_test::put_name(stream, N_SET_PROPERTY, swapped);
    version_gate_test::put_i32(stream, 1, swapped);
    version_gate_test::put_name(stream, N_INT_PROPERTY, swapped);
    version_gate_test::put_i32(stream, 0, swapped);
    version_gate_test::put_i32(stream, static_cast<std::int32_t>(set_value.size()), swapped);
    stream.push_back(0U);
    stream.insert(stream.end(), set_value.begin(), set_value.end());
    version_gate_test::put_name(stream, N_NONE, swapped);
    Fixture modern =
        version_gate_test::make_fixture(GNames, stream, 522, kModernUe5Version, swapped);
    CHECK(modern.owner != nullptr);
    if (modern.owner == nullptr) {
        return;
    }
    uasset_tagged_property_list* list = nullptr;
    CHECK(read_tags(modern, &list) == UASSET_OK && list != nullptr);
    if (list != nullptr) {
        CHECK(uasset_tagged_property_list_count(list) == 1U);
        uasset_tagged_property_info info{};
        CHECK(tag_info(list, 0U, info));
        CHECK(info.modern != 0U &&
              info.root_type.index == static_cast<std::int32_t>(N_SET_PROPERTY) &&
              info.has_legacy_inner_type == 0U && info.value_size == kSetValueSize);
        CHECK(uasset_tagged_property_list_type_node_count(list, 0U) == 2U);
        uasset_tagged_property_list_release(list);
    }
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(modern.owner.get(), &modern.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_SET && root.element_count == 1U);
        uasset_value_node_info element{};
        CHECK(node_info(value, root.first_child, element));
        CHECK(element.kind == UASSET_VALUE_INT32 &&
              element.numeric.value.i32 == static_cast<std::int32_t>(kFirstValue));
        uasset_property_value_release(value);
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_array_inner_type_gate(swapped);
        test_struct_guid_tag_gate(swapped);
        test_property_guid_tag_gate(swapped);
        test_set_tag_support_gate(swapped);
        test_map_tag_support_gate(swapped);
        test_modern_tag_layout_disables_legacy_extras(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

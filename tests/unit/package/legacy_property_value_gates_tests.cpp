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
    N_STRUCT_PROPERTY = 7U,
    N_ARRAY_PROPERTY = 8U,
    N_FLOAT_PROPERTY = 9U,
    N_VECTOR = 10U,
    N_X = 11U,
    N_Y = 12U,
    N_Z = 13U,
    N_INT_PROPERTY = 14U,
    N_NAME_COUNT = 15U
};

const std::vector<std::string> GNames = {
    "None",           "/Script/CoreUObject", "Package",       "Class",  "Object", "Asset", "Field",
    "StructProperty", "ArrayProperty",       "FloatProperty", "Vector", "X",      "Y",     "Z",
    "IntProperty"};

constexpr std::uint32_t kLegacyUe5Version = 1010U;
constexpr std::uint32_t kExtensionUe5Version = 1011U;
constexpr std::uint32_t kModernUe5Version = 1012U;
constexpr std::uint32_t kCurrentUe4Version = 522U;
constexpr std::uint32_t kPreNativeImmutableVersion = 465U;
constexpr std::uint32_t kNativeImmutableVersion = 466U;
constexpr std::uint32_t kPreInnerArrayTagVersion = 499U;
constexpr std::uint32_t kInnerArrayTagVersion = 500U;
constexpr std::uint32_t kArrayElementCount = 2U;
constexpr std::uint32_t kVectorFieldCount = 3U;
constexpr std::uint32_t kIntPropertySize = 4U;
constexpr std::uint32_t kTrailingIntValue = 99U;
constexpr std::uint32_t kZeroGuid[4] = {0U, 0U, 0U, 0U};
constexpr std::uint32_t kFloatBits[3] = {0x3F800000U, 0x40000000U, 0x40400000U};
constexpr double kDoubleValues[6] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};

/** Appends a double in the requested archive byte order. */
void put_double(std::vector<std::uint8_t>& out, double value, bool swapped) {
    std::uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    version_gate_test::put_u64(out, bits, swapped);
}

/** Appends the common legacy tag header through ArrayIndex. */
void put_legacy_header(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                       std::uint32_t size, bool swapped) {
    version_gate_test::put_name(out, name, swapped);
    version_gate_test::put_name(out, type, swapped);
    version_gate_test::put_i32(out, static_cast<std::int32_t>(size), swapped);
    version_gate_test::put_i32(out, 0, swapped);
}

/** Appends the 16-byte legacy StructProperty GUID extra. */
void put_zero_struct_guid(std::vector<std::uint8_t>& out, bool swapped) {
    version_gate_test::put_guid(out, kZeroGuid, swapped);
}

/** Appends one nested FloatProperty field used by a tagged Vector value. */
void append_vector_float(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t bits,
                         bool swapped) {
    put_legacy_header(out, name, N_FLOAT_PROPERTY, 4U, swapped);
    version_gate_test::put_u32(out, bits, swapped);
}

/** Builds a tagged Vector value from three float bit patterns. */
std::vector<std::uint8_t> make_tagged_vector_value(const std::uint32_t bits[3], bool swapped) {
    std::vector<std::uint8_t> value;
    append_vector_float(value, N_X, bits[0], swapped);
    append_vector_float(value, N_Y, bits[1], swapped);
    append_vector_float(value, N_Z, bits[2], swapped);
    version_gate_test::put_name(value, N_NONE, swapped);
    return value;
}

/** Builds a legacy StructProperty tag stream at UE4 465 or 466. */
std::vector<std::uint8_t> make_vector_property_stream(const std::vector<std::uint8_t>& value,
                                                      bool swapped) {
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_STRUCT_PROPERTY, static_cast<std::uint32_t>(value.size()),
                      swapped);
    version_gate_test::put_name(stream, N_VECTOR, swapped);
    put_zero_struct_guid(stream, swapped);
    stream.insert(stream.end(), value.begin(), value.end());
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Fetches one decoded node's information. */
bool node_info(const uasset_property_value* value, std::uint32_t index,
               uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    return uasset_property_value_get_node(value, index, &out, nullptr) == UASSET_OK;
}

/** Validates one three-component vector node as float or double components. */
void check_vector_node(const uasset_property_value* value, std::uint32_t node_index, bool native,
                       const double expected[3], bool expect_struct_root) {
    uasset_value_node_info root{};
    CHECK(node_info(value, node_index, root));
    if (expect_struct_root) {
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == kVectorFieldCount);
        CHECK(((root.flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) != 0U) == native);
    }
    std::uint32_t child = root.first_child;
    for (std::uint32_t index = 0U; index < kVectorFieldCount; ++index) {
        uasset_value_node_info field{};
        CHECK(node_info(value, child, field));
        if (native) {
            CHECK(field.kind == UASSET_VALUE_DOUBLE &&
                  field.numeric.kind == UASSET_NUMERIC_DOUBLE &&
                  field.numeric.value.f64 == expected[index]);
        } else {
            CHECK(field.kind == UASSET_VALUE_FLOAT && field.numeric.kind == UASSET_NUMERIC_FLOAT &&
                  field.numeric.value.f32 == static_cast<float>(expected[index]));
        }
        child = field.next_sibling;
    }
}

/** Decodes one property fixture value, releasing it after validation. */
uasset_status decode_first(const Fixture& fixture, uasset_property_value** out) {
    return uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, out,
                                                nullptr);
}

/** Verifies the 465/466 native immutable struct gate for Vector. */
void test_native_immutable_struct_gate(bool swapped) {
    const std::uint32_t pre_bits[3] = {kFloatBits[0], kFloatBits[1], kFloatBits[2]};
    const std::vector<std::uint8_t> tagged = make_tagged_vector_value(pre_bits, swapped);
    Fixture pre =
        version_gate_test::make_fixture(GNames, make_vector_property_stream(tagged, swapped),
                                        kPreNativeImmutableVersion, kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        uasset_property_value* value = nullptr;
        CHECK(decode_first(pre, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            const double expected[3] = {1.0, 2.0, 3.0};
            check_vector_node(value, 0U, false, expected, true);
            uasset_property_value_release(value);
        }
    }

    std::vector<std::uint8_t> native;
    for (std::uint32_t index = 0U; index < kVectorFieldCount; ++index) {
        put_double(native, kDoubleValues[index], swapped);
    }
    Fixture at =
        version_gate_test::make_fixture(GNames, make_vector_property_stream(native, swapped),
                                        kNativeImmutableVersion, kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        uasset_property_value* value = nullptr;
        CHECK(decode_first(at, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            const double expected[3] = {1.0, 2.0, 3.0};
            check_vector_node(value, 0U, true, expected, true);
            uasset_property_value_release(value);
        }
    }

    std::vector<std::uint8_t> truncated = native;
    truncated.resize(truncated.size() - kIntPropertySize);
    Fixture malformed =
        version_gate_test::make_fixture(GNames, make_vector_property_stream(truncated, swapped),
                                        kNativeImmutableVersion, kLegacyUe5Version, swapped);
    CHECK(malformed.owner != nullptr);
    if (malformed.owner != nullptr) {
        uasset_property_value* value = nullptr;
        const uasset_status status = decode_first(malformed, &value);
        CHECK(status_is_malformed(status) && value == nullptr);
    }
}

/** Builds two native Vector elements as three doubles each. */
std::vector<std::uint8_t> make_native_vector_elements(bool swapped) {
    std::vector<std::uint8_t> elements;
    for (std::uint32_t element = 0U; element < kArrayElementCount; ++element) {
        for (std::uint32_t component = 0U; component < kVectorFieldCount; ++component) {
            put_double(elements, kDoubleValues[element * kVectorFieldCount + component], swapped);
        }
    }
    return elements;
}

/** Builds a 499/500 legacy ArrayProperty stream of native Vector elements. */
std::vector<std::uint8_t> make_legacy_vector_array_stream(bool include_inner_tag,
                                                          bool wrong_inner_type, bool swapped) {
    const std::vector<std::uint8_t> elements = make_native_vector_elements(swapped);
    std::vector<std::uint8_t> inner_tag;
    if (include_inner_tag) {
        put_legacy_header(inner_tag, N_FIELD,
                          wrong_inner_type ? N_FLOAT_PROPERTY : N_STRUCT_PROPERTY,
                          static_cast<std::uint32_t>(elements.size()), swapped);
        if (!wrong_inner_type) {
            version_gate_test::put_name(inner_tag, N_VECTOR, swapped);
            put_zero_struct_guid(inner_tag, swapped);
        }
    }
    std::vector<std::uint8_t> value;
    version_gate_test::put_i32(value, static_cast<std::int32_t>(kArrayElementCount), swapped);
    value.insert(value.end(), inner_tag.begin(), inner_tag.end());
    value.insert(value.end(), elements.begin(), elements.end());
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_ARRAY_PROPERTY, static_cast<std::uint32_t>(value.size()),
                      swapped);
    version_gate_test::put_name(stream, N_STRUCT_PROPERTY, swapped);
    stream.insert(stream.end(), value.begin(), value.end());
    put_legacy_header(stream, N_FIELD, N_INT_PROPERTY, kIntPropertySize, swapped);
    version_gate_test::put_u32(stream, kTrailingIntValue, swapped);
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Builds a UE5 1011 legacy ArrayProperty of native Vector elements with inner tag. */
std::vector<std::uint8_t> make_1011_native_array_stream(bool swapped) {
    const std::vector<std::uint8_t> elements = make_native_vector_elements(swapped);
    std::vector<std::uint8_t> inner_tag;
    put_legacy_header(inner_tag, N_FIELD, N_STRUCT_PROPERTY,
                      static_cast<std::uint32_t>(elements.size()), swapped);
    version_gate_test::put_name(inner_tag, N_VECTOR, swapped);
    put_zero_struct_guid(inner_tag, swapped);
    inner_tag.push_back(0U);
    inner_tag.push_back(0U);
    std::vector<std::uint8_t> value;
    version_gate_test::put_i32(value, static_cast<std::int32_t>(kArrayElementCount), swapped);
    value.insert(value.end(), inner_tag.begin(), inner_tag.end());
    value.insert(value.end(), elements.begin(), elements.end());
    std::vector<std::uint8_t> stream;
    put_legacy_header(stream, N_FIELD, N_ARRAY_PROPERTY, static_cast<std::uint32_t>(value.size()),
                      swapped);
    version_gate_test::put_name(stream, N_STRUCT_PROPERTY, swapped);
    stream.push_back(0U);
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Builds a UE5 1012 modern ArrayProperty(StructProperty(Vector)) stream. */
std::vector<std::uint8_t> make_1012_native_array_stream(bool swapped) {
    const std::vector<std::uint8_t> elements = make_native_vector_elements(swapped);
    std::vector<std::uint8_t> value;
    version_gate_test::put_i32(value, static_cast<std::int32_t>(kArrayElementCount), swapped);
    value.insert(value.end(), elements.begin(), elements.end());
    std::vector<std::uint8_t> stream;
    version_gate_test::put_name(stream, N_FIELD, swapped);
    version_gate_test::put_name(stream, N_ARRAY_PROPERTY, swapped);
    version_gate_test::put_i32(stream, 1, swapped);
    version_gate_test::put_name(stream, N_STRUCT_PROPERTY, swapped);
    version_gate_test::put_i32(stream, 1, swapped);
    version_gate_test::put_name(stream, N_VECTOR, swapped);
    version_gate_test::put_i32(stream, 1, swapped);
    version_gate_test::put_name(stream, N_CORE, swapped);
    version_gate_test::put_i32(stream, 0, swapped);
    version_gate_test::put_i32(stream, static_cast<std::int32_t>(value.size()), swapped);
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
    version_gate_test::put_name(stream, N_NONE, swapped);
    return stream;
}

/** Validates an array of two Vector elements with values 1..3 and 4..6. */
void check_vector_array(const Fixture& fixture, bool native) {
    uasset_property_value* value = nullptr;
    CHECK(decode_first(fixture, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info root{};
    CHECK(node_info(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == kArrayElementCount &&
          root.child_count == kArrayElementCount);
    std::uint32_t element_index = root.first_child;
    for (std::uint32_t element = 0U; element < kArrayElementCount; ++element) {
        uasset_value_node_info element_info{};
        CHECK(node_info(value, element_index, element_info));
        CHECK(element_info.kind == UASSET_VALUE_STRUCT &&
              element_info.role == UASSET_VALUE_ROLE_ELEMENT);
        const double offset = static_cast<double>(element * kVectorFieldCount);
        const double expected[3] = {1.0 + offset, 2.0 + offset, 3.0 + offset};
        check_vector_node(value, element_index, native, expected, false);
        element_index = element_info.next_sibling;
    }
    CHECK(element_index == UASSET_VALUE_NO_INDEX);
    uasset_property_value_release(value);
}

/** Validates that ordinal 0 preserves raw bytes and ordinal 1 decodes an int. */
void check_unknown_array_with_trailing(const Fixture& fixture) {
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_tagged_properties(fixture.owner.get(), &fixture.range, &list,
                                                nullptr) == UASSET_OK &&
          list != nullptr);
    std::uint64_t declared_value_size = 0U;
    if (list != nullptr) {
        CHECK(uasset_tagged_property_list_count(list) == 2U);
        uasset_tagged_property_info info{};
        CHECK(uasset_tagged_property_list_get(list, 0U, &info, nullptr) == UASSET_OK);
        declared_value_size = info.value_size;
        uasset_tagged_property_list_release(list);
    }
    uasset_property_value* value = nullptr;
    CHECK(decode_first(fixture, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_UNKNOWN && root.value_size == declared_value_size &&
              uasset_property_value_diagnostic_count(value) > 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_INT32 &&
              root.numeric.value.i32 == static_cast<std::int32_t>(kTrailingIntValue));
        uasset_property_value_release(value);
    }
}

/** Verifies the 499/500 inner array tag info gate and 1012 modern contrast. */
void test_inner_array_tag_info_gate(bool swapped) {
    Fixture pre = version_gate_test::make_fixture(
        GNames, make_legacy_vector_array_stream(false, false, swapped), kPreInnerArrayTagVersion,
        kLegacyUe5Version, swapped);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        check_unknown_array_with_trailing(pre);
    }

    Fixture pre_with_inner_tag = version_gate_test::make_fixture(
        GNames, make_legacy_vector_array_stream(true, false, swapped), kPreInnerArrayTagVersion,
        kLegacyUe5Version, swapped);
    CHECK(pre_with_inner_tag.owner != nullptr);
    if (pre_with_inner_tag.owner != nullptr) {
        check_unknown_array_with_trailing(pre_with_inner_tag);
    }

    Fixture at = version_gate_test::make_fixture(
        GNames, make_legacy_vector_array_stream(true, false, swapped), kInnerArrayTagVersion,
        kLegacyUe5Version, swapped);
    CHECK(at.owner != nullptr);
    if (at.owner != nullptr) {
        check_vector_array(at, true);
    }

    Fixture wrong = version_gate_test::make_fixture(
        GNames, make_legacy_vector_array_stream(true, true, swapped), kInnerArrayTagVersion,
        kLegacyUe5Version, swapped);
    CHECK(wrong.owner != nullptr);
    if (wrong.owner != nullptr) {
        uasset_property_value* value = nullptr;
        const uasset_status status = decode_first(wrong, &value);
        CHECK(status_is_malformed(status) && value == nullptr);
    }

    Fixture legacy_extended =
        version_gate_test::make_fixture(GNames, make_1011_native_array_stream(swapped),
                                        kCurrentUe4Version, kExtensionUe5Version, swapped);
    CHECK(legacy_extended.owner != nullptr);
    if (legacy_extended.owner != nullptr) {
        check_vector_array(legacy_extended, true);
    }

    Fixture modern =
        version_gate_test::make_fixture(GNames, make_1012_native_array_stream(swapped),
                                        kCurrentUe4Version, kModernUe5Version, swapped);
    CHECK(modern.owner != nullptr);
    if (modern.owner != nullptr) {
        check_vector_array(modern, true);
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_native_immutable_struct_gate(swapped);
        test_inner_array_tag_info_gate(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

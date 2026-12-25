#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/values.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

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
    N_VALUE,
    N_ARRAY_VALUE,
    N_STRUCT_VALUE,
    N_PROP0,
    N_PROP1,
    N_PROP2,
    N_PROP3,
    N_PROP4,
    N_PROP5,
    N_PROP6,
    N_PROP7,
    N_PROP8,
    N_MY_STRUCT,
    N_MY_GAME,
    N_INT8,
    N_INT16,
    N_INT32,
    N_INT64,
    N_UINT16,
    N_UINT32,
    N_UINT64,
    N_FLOAT,
    N_DOUBLE,
    N_ARRAY_TYPE,
    N_STRUCT_TYPE,
    N_VECTOR,
    N_INT_POINT
};

const char* const GNames[] = {
    "None",           "/Script/CoreUObject",
    "Package",        "Class",
    "Object",         "Asset",
    "Value",          "ArrayValue",
    "StructValue",    "Prop0",
    "Prop1",          "Prop2",
    "Prop3",          "Prop4",
    "Prop5",          "Prop6",
    "Prop7",          "Prop8",
    "MyStruct",       "MyGame",
    "Int8Property",   "Int16Property",
    "IntProperty",    "Int64Property",
    "UInt16Property", "UInt32Property",
    "UInt64Property", "FloatProperty",
    "DoubleProperty", "ArrayProperty",
    "StructProperty", "Vector",
    "IntPoint",
};

struct Sample {
    lu_numeric_kind kind;
    std::uint32_t type_name;
    std::uint32_t node_kind;
    std::size_t width;
    std::array<std::uint8_t, 8> little;
};

const Sample GSamples[] = {
    {LU_NUMERIC_INT8, N_INT8, LU_VALUE_INT8, 1U, {0x80U}},
    {LU_NUMERIC_INT16, N_INT16, LU_VALUE_INT16, 2U, {0x34U, 0x80U}},
    {LU_NUMERIC_INT32, N_INT32, LU_VALUE_INT32, 4U, {0xFEU, 0xFFU, 0xFFU, 0xFFU}},
    {LU_NUMERIC_INT64, N_INT64, LU_VALUE_INT64, 8U, {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0x80U}},
    {LU_NUMERIC_UINT16, N_UINT16, LU_VALUE_UINT16, 2U, {0xCDU, 0xABU}},
    {LU_NUMERIC_UINT32, N_UINT32, LU_VALUE_UINT32, 4U, {0x78U, 0x56U, 0x34U, 0xF2U}},
    {LU_NUMERIC_UINT64,
     N_UINT64,
     LU_VALUE_UINT64,
     8U,
     {0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0xF8U}},
    {LU_NUMERIC_FLOAT, N_FLOAT, LU_VALUE_FLOAT, 4U, {0x45U, 0x23U, 0xC1U, 0x7FU}},
    {LU_NUMERIC_DOUBLE, N_DOUBLE, LU_VALUE_DOUBLE, 8U, {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0x80U}},
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        const unsigned shift = static_cast<unsigned>(swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::size_t index = 0U; index < 8U; ++index) {
        const unsigned shift = static_cast<unsigned>(swapped ? 7U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void append_sample(std::vector<std::uint8_t>& out, const Sample& sample, bool swapped) {
    for (std::size_t index = 0U; index < sample.width; ++index) {
        out.push_back(sample.little[swapped ? sample.width - 1U - index : index]);
    }
}

void put_modern_leaf_tag(std::vector<std::uint8_t>& out, std::uint32_t property,
                         std::uint32_t type_name, const std::vector<std::uint8_t>& value,
                         bool swapped) {
    put_name(out, property, swapped);
    put_name(out, type_name, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_modern_array_tag(std::vector<std::uint8_t>& out, std::uint32_t property,
                          std::uint32_t child_type, const std::vector<std::uint8_t>& value,
                          bool swapped) {
    put_name(out, property, swapped);
    put_name(out, N_ARRAY_TYPE, swapped);
    put_word(out, 1U, swapped);
    put_name(out, child_type, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_modern_struct_tag(std::vector<std::uint8_t>& out, std::uint32_t property,
                           std::uint32_t struct_name, std::uint32_t owner_name,
                           const std::vector<std::uint8_t>& value, std::uint8_t flags,
                           bool swapped) {
    put_name(out, property, swapped);
    put_name(out, N_STRUCT_TYPE, swapped);
    put_word(out, 1U, swapped);
    put_name(out, struct_name, swapped);
    put_word(out, 1U, swapped);
    put_name(out, owner_name, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

struct Fixture {
    Owner owner{nullptr, lu_package_release};
    lu_tagged_stream_range range{};
};

Fixture make_fixture(const std::vector<std::uint8_t>& stream, bool swapped) {
    Fixture fixture;
    fixture.owner.reset(lu_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = 522;
    fixture.owner->package.summary.versions.ue5 = 1018;
    fixture.owner->package.summary.byte_swapped = swapped;
    fixture.owner->package.byte_swapped = swapped;
    std::uint32_t index = 0U;
    for (const char* text : GNames) {
        CHECK(lu_package_add_name(fixture.owner.get(), text, &index, nullptr) == LU_OK);
    }
    lu_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(lu_package_add_import(fixture.owner.get(), &import, &index, nullptr) == LU_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(lu_package_add_import(fixture.owner.get(), &import, &index, nullptr) == LU_OK);
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    CHECK(lu_package_add_export(fixture.owner.get(), &entry, stream.data(), stream.size(), &index,
                                nullptr) == LU_OK);
    fixture.range = {0U, stream.size(), 0U, 0U};
    return fixture;
}

std::uint32_t property_name(std::uint32_t ordinal) {
    return N_PROP0 + ordinal;
}

void check_sample_value(const lu_numeric_value& value, const Sample& sample) {
    CHECK(value.kind == static_cast<std::uint32_t>(sample.kind));
    switch (sample.kind) {
    case LU_NUMERIC_INT8:
        CHECK(value.value.i8 == -128);
        break;
    case LU_NUMERIC_INT16:
        CHECK(value.value.i16 == -32716);
        break;
    case LU_NUMERIC_INT32:
        CHECK(value.value.i32 == -2);
        break;
    case LU_NUMERIC_INT64:
        CHECK(value.value.i64 == INT64_MIN);
        break;
    case LU_NUMERIC_UINT16:
        CHECK(value.value.u16 == 0xABCDU);
        break;
    case LU_NUMERIC_UINT32:
        CHECK(value.value.u32 == UINT32_C(0xF2345678));
        break;
    case LU_NUMERIC_UINT64:
        CHECK(value.value.u64 == UINT64_C(0xF877665544332211));
        break;
    case LU_NUMERIC_FLOAT: {
        std::uint32_t bits = 0U;
        std::memcpy(&bits, &value.value.f32, sizeof(bits));
        CHECK(bits == UINT32_C(0x7FC12345));
        break;
    }
    case LU_NUMERIC_DOUBLE: {
        std::uint64_t bits = 0U;
        std::memcpy(&bits, &value.value.f64, sizeof(bits));
        CHECK(bits == UINT64_C(0x8000000000000000));
        break;
    }
    }
}

void check_node_matches(const lu_value_node_info& info, const Sample& sample) {
    CHECK(info.kind == sample.node_kind);
    check_sample_value(info.numeric, sample);
}

void test_raw_scalar_all_widths_both_endian() {
    for (const bool swapped : {false, true}) {
        for (const Sample& sample : GSamples) {
            std::vector<std::uint8_t> wire;
            append_sample(wire, sample, swapped);
            lu_numeric_value value{};
            CHECK(lu_numeric_decode(sample.kind, swapped ? 1U : 0U, wire.data(), wire.size(),
                                    &value, nullptr) == LU_OK);
            check_sample_value(value, sample);
            std::vector<std::uint8_t> too_long = wire;
            too_long.push_back(0U);
            lu_numeric_value sentinel{};
            sentinel.kind = UINT32_MAX;
            CHECK(lu_numeric_decode(sample.kind, swapped ? 1U : 0U, too_long.data(),
                                    too_long.size(), &sentinel,
                                    nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
                  sentinel.kind == UINT32_MAX);
        }
    }
}

void test_top_level_tagged_scalars_both_endian() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> stream;
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            std::vector<std::uint8_t> value;
            append_sample(value, GSamples[index], swapped);
            put_modern_leaf_tag(stream, property_name(static_cast<std::uint32_t>(index)),
                                GSamples[index].type_name, value, swapped);
        }
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            const Sample& sample = GSamples[index];
            lu_numeric_value numeric{};
            CHECK(lu_package_get_numeric_property(fixture.owner.get(), &fixture.range,
                                                  static_cast<std::uint32_t>(index), &numeric,
                                                  nullptr) == LU_OK);
            check_sample_value(numeric, sample);

            lu_property_value* value = nullptr;
            CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range,
                                                   static_cast<std::uint32_t>(index), &value,
                                                   nullptr) == LU_OK &&
                  value != nullptr);
            lu_value_node_info root{};
            if (value != nullptr) {
                CHECK(lu_property_value_get_node(value, 0U, &root, nullptr) == LU_OK);
                check_node_matches(root, sample);
                CHECK(root.value_size == sample.width && root.raw_tag_flags == 0U);
                lu_property_value_release(value);
            }
        }
    }

    std::vector<std::uint8_t> malformed;
    put_modern_leaf_tag(malformed, N_VALUE, N_INT32, {0x01U, 0x02U, 0x03U, 0x04U, 0x05U}, false);
    put_terminator(malformed, false);
    Fixture fixture = make_fixture(malformed, false);
    if (fixture.owner != nullptr) {
        lu_numeric_value sentinel{};
        sentinel.kind = UINT32_MAX;
        CHECK(lu_package_get_numeric_property(fixture.owner.get(), &fixture.range, 0U, &sentinel,
                                              nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
              sentinel.kind == UINT32_MAX);
        lu_property_value* value =
            reinterpret_cast<lu_property_value*>(static_cast<std::uintptr_t>(1U));
        CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
              value == reinterpret_cast<lu_property_value*>(static_cast<std::uintptr_t>(1U)));
    }
}

void test_container_elements_all_widths_both_endian() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> stream;
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            const Sample& sample = GSamples[index];
            std::vector<std::uint8_t> value;
            put_word(value, 2U, swapped);
            append_sample(value, sample, swapped);
            append_sample(value, sample, swapped);
            put_modern_array_tag(stream, property_name(static_cast<std::uint32_t>(index)),
                                 sample.type_name, value, swapped);
        }
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            const Sample& sample = GSamples[index];
            lu_property_value* value = nullptr;
            CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range,
                                                   static_cast<std::uint32_t>(index), &value,
                                                   nullptr) == LU_OK &&
                  value != nullptr);
            if (value == nullptr) {
                continue;
            }
            lu_value_node_info root{};
            CHECK(lu_property_value_get_node(value, 0U, &root, nullptr) == LU_OK &&
                  root.kind == LU_VALUE_ARRAY && root.child_count == 2U);
            lu_value_node_info first{};
            CHECK(lu_property_value_get_node(value, root.first_child, &first, nullptr) == LU_OK);
            check_node_matches(first, sample);
            CHECK(first.value_size == sample.width);
            lu_value_node_info second{};
            CHECK(lu_property_value_get_node(value, first.next_sibling, &second, nullptr) == LU_OK);
            check_node_matches(second, sample);
            CHECK(second.value_size == sample.width);
            lu_property_value_release(value);
        }
    }
}

void test_tagged_struct_fields_all_widths_both_endian() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> nested;
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            std::vector<std::uint8_t> field_value;
            append_sample(field_value, GSamples[index], swapped);
            put_modern_leaf_tag(nested, property_name(static_cast<std::uint32_t>(index)),
                                GSamples[index].type_name, field_value, swapped);
        }
        put_terminator(nested, swapped);

        std::vector<std::uint8_t> stream;
        put_modern_struct_tag(stream, N_STRUCT_VALUE, N_MY_STRUCT, N_MY_GAME, nested, 0U, swapped);
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        lu_property_value* value = nullptr;
        CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == LU_OK &&
              value != nullptr);
        if (value == nullptr) {
            continue;
        }
        lu_value_node_info root{};
        CHECK(lu_property_value_get_node(value, 0U, &root, nullptr) == LU_OK &&
              root.kind == LU_VALUE_STRUCT && root.child_count == std::size(GSamples));
        std::uint32_t child = root.first_child;
        for (std::size_t index = 0U; index < std::size(GSamples); ++index) {
            lu_value_node_info field{};
            CHECK(child != LU_VALUE_NO_INDEX &&
                  lu_property_value_get_node(value, child, &field, nullptr) == LU_OK);
            check_node_matches(field, GSamples[index]);
            CHECK(field.value_size == GSamples[index].width);
            child = field.next_sibling;
        }
        CHECK(child == LU_VALUE_NO_INDEX);
        lu_property_value_release(value);
    }
}

void test_native_struct_direct_fields_both_endian() {
    for (const bool swapped : {false, true}) {
        const std::uint64_t vector_bits[3] = {UINT64_C(0x8000000000000000),
                                              UINT64_C(0x7FF8000012345678),
                                              UINT64_C(0x3FF8000000000000)};
        std::vector<std::uint8_t> vector_value;
        for (const std::uint64_t bits : vector_bits) {
            put_u64(vector_value, bits, swapped);
        }
        std::vector<std::uint8_t> point_value;
        put_word(point_value, 0x80000000U, swapped);
        put_word(point_value, 0x7FFFFFFFU, swapped);

        std::vector<std::uint8_t> stream;
        put_modern_struct_tag(stream, N_STRUCT_VALUE, N_VECTOR, N_CORE, vector_value, 0x08U,
                              swapped);
        put_modern_struct_tag(stream, N_ARRAY_VALUE, N_INT_POINT, N_CORE, point_value, 0x08U,
                              swapped);
        put_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }

        lu_property_value* vector = nullptr;
        CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &vector,
                                               nullptr) == LU_OK &&
              vector != nullptr);
        if (vector != nullptr) {
            lu_value_node_info root{};
            CHECK(lu_property_value_get_node(vector, 0U, &root, nullptr) == LU_OK &&
                  root.kind == LU_VALUE_STRUCT && root.child_count == 3U);
            std::uint32_t child = root.first_child;
            for (const std::uint64_t bits : vector_bits) {
                lu_value_node_info field{};
                CHECK(child != LU_VALUE_NO_INDEX &&
                      lu_property_value_get_node(vector, child, &field, nullptr) == LU_OK &&
                      field.kind == LU_VALUE_DOUBLE && field.numeric.kind == LU_NUMERIC_DOUBLE &&
                      field.value_size == 8U);
                std::uint64_t actual = 0U;
                std::memcpy(&actual, &field.numeric.value.f64, sizeof(actual));
                CHECK(actual == bits);
                child = field.next_sibling;
            }
            CHECK(child == LU_VALUE_NO_INDEX);
            lu_property_value_release(vector);
        }

        lu_property_value* point = nullptr;
        CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &point,
                                               nullptr) == LU_OK &&
              point != nullptr);
        if (point != nullptr) {
            lu_value_node_info root{};
            CHECK(lu_property_value_get_node(point, 0U, &root, nullptr) == LU_OK &&
                  root.kind == LU_VALUE_STRUCT && root.child_count == 2U);
            lu_value_node_info x{};
            CHECK(lu_property_value_get_node(point, root.first_child, &x, nullptr) == LU_OK &&
                  x.kind == LU_VALUE_INT32 && x.value_size == 4U &&
                  x.numeric.value.i32 == INT32_MIN);
            lu_value_node_info y{};
            CHECK(lu_property_value_get_node(point, x.next_sibling, &y, nullptr) == LU_OK &&
                  y.kind == LU_VALUE_INT32 && y.value_size == 4U &&
                  y.numeric.value.i32 == INT32_MAX);
            lu_property_value_release(point);
        }
    }
}

} // namespace

int main() {
    test_raw_scalar_all_widths_both_endian();
    test_top_level_tagged_scalars_both_endian();
    test_container_elements_all_widths_both_endian();
    test_tagged_struct_fields_all_widths_both_endian();
    test_native_struct_direct_fields_both_endian();
    return GFailures == 0 ? 0 : 1;
}

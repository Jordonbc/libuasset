#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/enum_property.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

const uasset_enum_member GStateMembers[] = {{"EState::First", 3}, {"EState::Max", 9}};
const uasset_enum_member GFlagMembers[] = {{"A", 1}, {"B", 2}, {"C", 4}};
const uasset_enum_member GNegativeMembers[] = {{"NegA", -5}, {"NegB", -2}};

enum {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_PROP,
    N_INT,
    N_INT64,
    N_UINT16,
    N_UINT32,
    N_FLOAT,
    N_ESTATE,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",           "/Script/CoreUObject",
                                     "Package",        "Class",
                                     "Object",         "Asset",
                                     "Value",          "IntProperty",
                                     "Int64Property",  "UInt16Property",
                                     "UInt32Property", "FloatProperty",
                                     "EState"};

void put32(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (uint32_t index = 0U; index < 4U; ++index) {
        const uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<uint8_t>((value >> (byte * 8U)) & 0xFFU));
    }
}

void put_name(std::vector<uint8_t>& out, uint32_t index, bool swapped) {
    put32(out, index, swapped);
    put32(out, 0U, swapped);
}

void put_integer(std::vector<uint8_t>& out, uint64_t value, uint32_t width, bool swapped) {
    for (uint32_t index = 0U; index < width; ++index) {
        const uint32_t byte = swapped ? width - 1U - index : index;
        out.push_back(static_cast<uint8_t>((value >> (byte * 8U)) & 0xFFU));
    }
}

void append_tag(std::vector<uint8_t>& out, bool swapped, int32_t version, uint32_t name,
                uint32_t type, uint32_t width, uint64_t raw_value) {
    put_name(out, name, swapped);
    put_name(out, type, swapped);
    if (version >= 1012) {
        put32(out, 0U, swapped); /* No child type nodes. */
        put32(out, width, swapped);
        out.push_back(0U); /* Flags. */
    } else {
        put32(out, width, swapped);
        put32(out, 0U, swapped); /* ArrayIndex. */
        out.push_back(0U);       /* No PropertyGuid. */
        out.push_back(0U);       /* Extension mask (1011 layout). */
    }
    put_integer(out, raw_value, width, swapped);
}

Owner make_fixture(const std::vector<uint8_t>& payload, bool swapped, int32_t version,
                   uasset_tagged_stream_range& range) {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue5 = version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (const char* name : GNames) {
        if (uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return Owner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return Owner(nullptr, uasset_package_release);
    }
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return Owner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                              nullptr) != UASSET_OK) {
        return Owner(nullptr, uasset_package_release);
    }
    range.offset = 1U;
    range.length = payload.size() - 2U;
    range.export_index = 0U;
    range.class_stream = 0U;
    return package;
}

uasset_enum_schema make_schema(const uasset_enum_member* members, uint32_t count, uint8_t is_flags,
                           uint8_t width, uint8_t is_unsigned) {
    uasset_enum_schema schema{};
    schema.struct_size = sizeof(schema);
    schema.members = members;
    schema.member_count = count;
    schema.is_flags = is_flags;
    schema.underlying_width = width;
    schema.underlying_unsigned = is_unsigned;
    return schema;
}

void test_valid_and_fallback_conversion(bool swapped, int32_t version) {
    struct Case {
        uint32_t type_name;
        uint32_t width;
        uint64_t raw;
        const uasset_enum_member* members;
        uint32_t member_count;
        uint8_t is_flags;
        uint8_t dest_width;
        uint8_t dest_unsigned;
        uint32_t resolution;
        uint32_t warning;
        int64_t expected;
    };
    const Case cases[] = {
        {N_INT, 4U, 5U, GStateMembers, 2U, 0U, 2U, 0U, UASSET_ENUM_RESOLUTION_MEMBER,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 5},
        {N_INT, 4U, 20U, GStateMembers, 2U, 0U, 2U, 0U, UASSET_ENUM_RESOLUTION_FALLBACK,
         UASSET_ENUM_CONVERSION_WARNING_INVALID_NON_FLAG_MAXIMUM, 9},
        {N_INT64, 8U, 9U, GStateMembers, 2U, 0U, 2U, 0U, UASSET_ENUM_RESOLUTION_MEMBER,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 9},
        {N_UINT16, 2U, 3U, GStateMembers, 2U, 0U, 2U, 1U, UASSET_ENUM_RESOLUTION_MEMBER,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 3},
        {N_UINT32, 4U, 1U, GFlagMembers, 3U, 1U, 1U, 1U, UASSET_ENUM_RESOLUTION_MEMBER,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 1},
        {N_INT, 4U, 3U, GFlagMembers, 3U, 1U, 1U, 1U, UASSET_ENUM_RESOLUTION_BITFIELD,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 3},
        {N_INT, 4U, 0U, GFlagMembers, 3U, 1U, 1U, 1U, UASSET_ENUM_RESOLUTION_NONE,
         UASSET_ENUM_CONVERSION_WARNING_NONE, 0},
        {N_INT, 4U, 8U, GFlagMembers, 3U, 1U, 1U, 1U, UASSET_ENUM_RESOLUTION_FALLBACK,
         UASSET_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO, 0},
        {N_INT64, 8U, static_cast<uint64_t>(-1LL), GFlagMembers, 3U, 1U, 1U, 1U,
         UASSET_ENUM_RESOLUTION_FALLBACK, UASSET_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO, 0},
    };
    for (const Case& test_case : cases) {
        std::vector<uint8_t> payload{0xbb};
        append_tag(payload, swapped, version, N_PROP, test_case.type_name, test_case.width,
                   test_case.raw);
        put_name(payload, N_NONE, swapped);
        payload.push_back(0xcc);
        uasset_tagged_stream_range range{};
        Owner package = make_fixture(payload, swapped, version, range);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        const uasset_enum_schema schema =
            make_schema(test_case.members, test_case.member_count, test_case.is_flags,
                        test_case.dest_width, test_case.dest_unsigned);
        uasset_numeric_enum_raw_value raw{};
        uasset_enum_numeric_conversion_result result{};
        std::memset(&raw, 0x11, sizeof(raw));
        std::memset(&result, 0x22, sizeof(result));
        CHECK(uasset_package_get_numeric_enum_property_converted(package.get(), &range, 0U, &schema,
                                                             &raw, &result, nullptr) == UASSET_OK);
        CHECK(raw.struct_size == sizeof(raw) &&
              raw.stored_type.index == static_cast<int32_t>(test_case.type_name));
        CHECK(raw.stored_width == test_case.width);
        CHECK(raw.raw_bits == test_case.raw);
        CHECK(raw.stored_numeric_kind == (test_case.type_name == N_INT      ? UASSET_NUMERIC_INT32
                                          : test_case.type_name == N_INT64  ? UASSET_NUMERIC_INT64
                                          : test_case.type_name == N_UINT16 ? UASSET_NUMERIC_UINT16
                                                                            : UASSET_NUMERIC_UINT32));
        CHECK(result.struct_size == sizeof(result) && result.resolution == test_case.resolution &&
              result.warning == test_case.warning &&
              result.destination_width == test_case.dest_width &&
              result.value == test_case.expected);
        for (uint32_t byte = 0U; byte < test_case.width; ++byte) {
            const uint32_t source = swapped ? test_case.width - 1U - byte : byte;
            CHECK(raw.raw_bytes[byte] ==
                  static_cast<uint8_t>((test_case.raw >> (source * 8U)) & 0xFFU));
        }
        const uint8_t* current = nullptr;
        size_t current_size = 0U;
        CHECK(uasset_package_get_export_payload(package.get(), 0U, &current, &current_size, nullptr) ==
                  UASSET_OK &&
              current != nullptr && current_size == payload.size() &&
              std::memcmp(current, payload.data(), payload.size()) == 0);
    }
}

void test_negative_range_and_schema_rejections() {
    std::vector<uint8_t> payload{0xbb};
    append_tag(payload, false, 1012, N_PROP, N_INT, 4U,
               static_cast<uint64_t>(static_cast<uint32_t>(-3)));
    put_name(payload, N_NONE, false);
    payload.push_back(0xcc);
    uasset_tagged_stream_range range{};
    Owner package = make_fixture(payload, false, 1012, range);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const uasset_enum_schema negative = make_schema(GNegativeMembers, 2U, 0U, 1U, 0U);
    uasset_numeric_enum_raw_value raw{};
    uasset_enum_numeric_conversion_result result{};
    CHECK(uasset_package_get_numeric_enum_property_converted(package.get(), &range, 0U, &negative, &raw,
                                                         &result, nullptr) == UASSET_OK);
    CHECK(raw.stored_value == -3 && raw.raw_bits == 0xFFFFFFFDU);
    CHECK(result.resolution == UASSET_ENUM_RESOLUTION_MEMBER &&
          result.warning == UASSET_ENUM_CONVERSION_WARNING_NONE && result.value == -3);

    uasset_enum_schema invalid = make_schema(GStateMembers, 2U, 0U, 1U, 1U);
    uasset_enum_member too_large = {"TooLarge", 300};
    invalid.members = &too_large;
    invalid.member_count = 1U;
    uasset_numeric_enum_raw_value sentinel_raw{};
    uasset_enum_numeric_conversion_result sentinel_result{};
    std::memset(&sentinel_raw, 0x31, sizeof(sentinel_raw));
    std::memset(&sentinel_result, 0x42, sizeof(sentinel_result));
    const uasset_numeric_enum_raw_value before_raw = sentinel_raw;
    const uasset_enum_numeric_conversion_result before_result = sentinel_result;
    CHECK(uasset_package_get_numeric_enum_property_converted(package.get(), &range, 0U, &invalid,
                                                         &sentinel_raw, &sentinel_result,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel_raw, &before_raw, sizeof(sentinel_raw)) == 0 &&
          std::memcmp(&sentinel_result, &before_result, sizeof(sentinel_result)) == 0);

    invalid = make_schema(GFlagMembers, 3U, 1U, 3U, 1U);
    CHECK(uasset_package_get_numeric_enum_property_converted(package.get(), &range, 0U, &invalid,
                                                         &sentinel_raw, &sentinel_result,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    invalid = make_schema(GFlagMembers, 3U, 1U, 1U, 1U);
    invalid.reserved2[1] = 1U;
    CHECK(uasset_package_get_numeric_enum_property_converted(package.get(), &range, 0U, &invalid,
                                                         &sentinel_raw, &sentinel_result,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_unsupported_and_malformed_rejections() {
    std::vector<uint8_t> float_payload{0xbb};
    append_tag(float_payload, false, 1012, N_PROP, N_FLOAT, 4U, 0U);
    put_name(float_payload, N_NONE, false);
    float_payload.push_back(0xcc);
    uasset_tagged_stream_range float_range{};
    Owner float_package = make_fixture(float_payload, false, 1012, float_range);
    CHECK(float_package != nullptr);
    if (float_package) {
        const uasset_enum_schema schema = make_schema(GStateMembers, 2U, 0U, 4U, 0U);
        uasset_numeric_enum_raw_value raw{};
        uasset_enum_numeric_conversion_result result{};
        CHECK(uasset_package_get_numeric_enum_property_converted(float_package.get(), &float_range, 0U,
                                                             &schema, &raw, &result, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    std::vector<uint8_t> bad_width{0xbb};
    put_name(bad_width, N_PROP, false);
    put_name(bad_width, N_INT, false);
    put32(bad_width, 0U, false);
    put32(bad_width, 2U, false); /* IntProperty stored width must be 4. */
    bad_width.push_back(0U);
    put_integer(bad_width, 5U, 2U, false);
    put_name(bad_width, N_NONE, false);
    bad_width.push_back(0xcc);
    uasset_tagged_stream_range bad_range{};
    Owner bad_package = make_fixture(bad_width, false, 1012, bad_range);
    CHECK(bad_package != nullptr);
    if (bad_package) {
        const uasset_enum_schema schema = make_schema(GStateMembers, 2U, 0U, 4U, 0U);
        uasset_numeric_enum_raw_value raw{};
        uasset_enum_numeric_conversion_result result{};
        CHECK(uasset_package_get_numeric_enum_property_converted(bad_package.get(), &bad_range, 0U,
                                                             &schema, &raw, &result, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        for (const int32_t version : {1011, 1012}) {
            test_valid_and_fallback_conversion(swapped, version);
        }
    }
    test_negative_range_and_schema_rejections();
    test_unsupported_and_malformed_rejections();
    return GFailures == 0 ? 0 : 1;
}

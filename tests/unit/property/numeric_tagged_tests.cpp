#include "api/common/c_api_internal.h"
#include "property/properties.h"
#include <libuasset/advanced/property/numeric.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {
int GFailures = 0;
#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
constexpr int32_t kLegacy = 1011;
constexpr int32_t kModern = 1012;
constexpr uint8_t kNative = 0x08, kSkip = 0x20;

/** Build one flat tag independently of the production binary writer. */
void word(std::vector<uint8_t>& bytes, uint32_t n, bool swapped) {
    constexpr size_t kBytes = sizeof(uint32_t);
    for (size_t i = 0; i < kBytes; ++i) {
        const size_t shift = (swapped ? kBytes - 1 - i : i) * 8;
        bytes.push_back(static_cast<uint8_t>(n >> shift));
    }
}

std::vector<uint8_t> tagged(int32_t version, bool swapped, uint32_t width, uint8_t flags = 0) {
    std::vector<uint8_t> result{};
    word(result, 6, swapped);
    word(result, 0, swapped); // FName: Value
    word(result, 7, swapped);
    word(result, 0, swapped); // FName: IntProperty
    if (version == kModern) {
        word(result, 0, swapped); // root child count
        word(result, width, swapped);
        result.push_back(flags);
    } else {
        word(result, width, swapped);
        word(result, 0, swapped); // Size; ArrayIndex
        result.push_back(0);
        result.push_back(0); // HasGuid; extension mask
    }
    if (flags != kSkip) {
        for (uint32_t i = 0; i < width; ++i)
            result.push_back(swapped ? (i + 1 == width ? 2 : 0) : (i == 0 ? 2 : 0));
    }
    word(result, 0, swapped);
    word(result, 0, swapped); // None
    return result;
}

/** Only the fixture seed accesses the internal version/endianness settings:
 * the public constructor currently targets a fixed UE version. All property
 * access and serialization under test go through the actual C ABI. */
Owner make_fixture(int32_t version, bool swapped, const std::vector<uint8_t>& bytes) {
    lu_error e{};
    Owner p(lu_package_create(&e), lu_package_release);
    CHECK(p);
    if (!p)
        return p;
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",   "/Script/CoreUObject", "Package", "Class",
                        "Object", "NumericAsset",        "Value",   "IntProperty"};
    uint32_t idx = 0;
    for (const char* name : names)
        CHECK(lu_package_add_name(p.get(), name, &idx, &e) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p.get(), &imp, &idx, &e) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p.get(), &imp, &idx, &e) == LU_OK);
    lu_export_info exp{};
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    CHECK(lu_package_add_export(p.get(), &exp, bytes.data(), bytes.size(), &idx, &e) == LU_OK);
    return p;
}

/** Assert independent golden byte order and that no unrelated bytes moved. */
void valid_case(int32_t version, bool swapped) {
    constexpr uint32_t kWidth = sizeof(int32_t);
    const std::vector<uint8_t> wire = tagged(version, swapped, kWidth);
    Owner p = make_fixture(version, swapped, wire);
    if (!p)
        return;
    const lu_tagged_stream_range range{0, wire.size(), 0, 0};
    lu_numeric_value v{};
    lu_error e{};
    lu_tagged_property_list* discovered = nullptr;
    CHECK(lu_package_read_tagged_properties(p.get(), &range, &discovered, &e) == LU_OK);
    CHECK(lu_tagged_property_list_count(discovered) == 1);
    lu_tagged_property_info info{};
    CHECK(lu_tagged_property_list_get(discovered, 0, &info, &e) == LU_OK);
    CHECK(info.name.index == 6 && info.root_type.index == 7 && info.tag_offset == 0 &&
          info.modern == (version == kModern) && info.value_size == kWidth &&
          info.value_offset == wire.size() - sizeof(int32_t) - 2 * sizeof(uint32_t) &&
          info.has_array_index == (version == kLegacy) && info.array_index == 0);
    lu_tagged_property_list_release(discovered);
    CHECK(lu_package_get_numeric_property(p.get(), &range, 0, &v, &e) == LU_OK);
    CHECK(v.kind == LU_NUMERIC_INT32 && v.value.i32 == 2);
    v.value.i32 = 0x12345678;
    CHECK(lu_package_set_numeric_property(p.get(), &range, 0, &v, &e) == LU_OK);
    std::vector<uint8_t> expect = wire;
    const std::array<uint8_t, kWidth> little{0x78, 0x56, 0x34, 0x12}, big{0x12, 0x34, 0x56, 0x78};
    const std::array<uint8_t, kWidth>& encoded = swapped ? big : little;
    const size_t value_offset = wire.size() - 2 * sizeof(uint32_t) - kWidth;
    std::memcpy(expect.data() + value_offset, encoded.data(), encoded.size());
    const uint8_t* bytes = nullptr;
    size_t length = 0;
    CHECK(lu_package_get_export_payload(p.get(), 0, &bytes, &length, &e) == LU_OK &&
          length == wire.size());
    CHECK(bytes && length == expect.size() && std::memcmp(bytes, expect.data(), length) == 0);
    uint8_t* encoded_package = nullptr;
    size_t encoded_size = 0;
    const lu_status status =
        lu_package_write_memory(p.get(), nullptr, &encoded_package, &encoded_size, &e);
    if (status != LU_OK)
        std::fprintf(stderr, "version %d swapped=%d: %s\n", version, swapped, e.message);
    CHECK(status == LU_OK);
    if (status != LU_OK)
        return;
    Owner reopened(lu_package_open_memory(encoded_package, encoded_size, nullptr, &e),
                   lu_package_release);
    lu_buffer_release(encoded_package);
    CHECK(reopened);
    if (!reopened)
        return;
    CHECK(lu_package_get_numeric_property(reopened.get(), &range, 0, &v, &e) == LU_OK);
    CHECK(v.kind == LU_NUMERIC_INT32 && v.value.i32 == 0x12345678);
}

/** Reject wrong Size/native/skipped payloads before touching any bytes. */
void rejected_case(uint32_t width, uint8_t flags, lu_status status) {
    const std::vector<uint8_t> wire = tagged(kModern, false, width, flags);
    Owner p = make_fixture(kModern, false, wire);
    if (!p)
        return;
    const lu_tagged_stream_range range{0, wire.size(), 0, 0};
    lu_numeric_value v{};
    v.kind = LU_NUMERIC_INT32;
    v.value.i32 = 29;
    lu_error e{};
    CHECK(lu_package_get_numeric_property(p.get(), &range, 0, &v, &e) == status);
    CHECK(v.value.i32 == 29);
    CHECK(lu_package_set_numeric_property(p.get(), &range, 0, &v, &e) == status);
    const uint8_t* bytes = nullptr;
    size_t length = 0;
    CHECK(lu_package_get_export_payload(p.get(), 0, &bytes, &length, &e) == LU_OK);
    CHECK(bytes && length == wire.size() && std::memcmp(bytes, wire.data(), length) == 0);
}
} // namespace
int main() {
    for (const int32_t version : {kLegacy, kModern})
        for (const bool swapped : {false, true})
            valid_case(version, swapped);
    rejected_case(2, 0, LU_ERROR_MALFORMED_PROPERTY);
    rejected_case(6, 0, LU_ERROR_MALFORMED_PROPERTY);
    rejected_case(4, kNative, LU_ERROR_UNSUPPORTED_OPERATION);
    rejected_case(4, 0x40, LU_ERROR_UNSUPPORTED_OPERATION);
    rejected_case(0, kSkip, LU_ERROR_UNSUPPORTED_OPERATION);
    return GFailures == 0 ? 0 : 1;
}

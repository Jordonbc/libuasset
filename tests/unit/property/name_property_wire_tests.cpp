// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/name_property.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

void put32(std::vector<uint8_t>& bytes, uint32_t n, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        bytes.push_back(static_cast<uint8_t>(n >> ((swapped ? 3 - i : i) * 8)));
}

Owner fixture(int32_t version, bool swapped, const std::vector<uint8_t>& payload) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return p;
    // Seed the versions/order not writable through the public constructor.
    // All serialization and NameProperty operations use the public ABI.
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",  "/Script/CoreUObject", "Package",      "Class", "Object",
                        "Asset", "Selection",           "NameProperty", "From",  "To"};
    uint32_t i;
    for (const char* text : names)
        CHECK(uasset_package_add_name(p.get(), text, &i, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &imp, &i, nullptr) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &imp, &i, nullptr) == UASSET_OK);
    uasset_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(uasset_package_add_export(p.get(), &e, payload.data(), payload.size(), &i, nullptr) ==
          UASSET_OK);
    return p;
}

void roundtrip(int32_t version, bool swapped) {
    const bool modern = version >= 1012;
    std::vector<uint8_t> payload{0xde, 0xad};
    const auto word = [&](uint32_t value) { put32(payload, value, swapped); };
    word(6);
    word(0);
    word(7);
    word(0);
    if (modern)
        word(0);
    word(8);
    if (modern) {
        payload.push_back(0);
    } else {
        word(0);
        payload.push_back(0);
        payload.push_back(0);
    }
    const size_t value_offset = payload.size();
    word(8); // "From".
    word(UINT32_C(0x80000000));
    word(0);
    word(0);
    const uasset_tagged_stream_range range{2, payload.size() - 2, 0, 0};
    payload.push_back(0xf1);

    Owner p = fixture(version, swapped, payload);
    if (!p)
        return;
    uasset_name_ref v{};
    CHECK(uasset_package_get_name_property(p.get(), &range, 0, &v, nullptr) == UASSET_OK &&
          v.index == 8 && v.number == std::numeric_limits<int32_t>::min());
    CHECK(uasset_package_decode_name_value(p.get(), payload.data() + value_offset, 8, &v,
                                           nullptr) == UASSET_OK &&
          v.index == 8 && v.number == std::numeric_limits<int32_t>::min());
    const uasset_name_ref replacement{9, std::numeric_limits<int32_t>::max()};
    const std::array<uint8_t, 8> expected =
        swapped ? std::array<uint8_t, 8>{0, 0, 0, 9, 0x7f, 0xff, 0xff, 0xff}
                : std::array<uint8_t, 8>{9, 0, 0, 0, 0xff, 0xff, 0xff, 0x7f};
    std::array<uint8_t, 8> direct{};
    CHECK(uasset_package_encode_name_value(p.get(), replacement, direct.data(), direct.size(),
                                           nullptr) == UASSET_OK &&
          direct == expected);
    CHECK(uasset_package_set_name_property(p.get(), &range, 0, replacement, nullptr) == UASSET_OK);
    std::copy(expected.begin(), expected.end(),
              payload.begin() + static_cast<ptrdiff_t>(value_offset));
    uint8_t* bytes = nullptr;
    size_t count = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &bytes, &count, nullptr) == UASSET_OK);
    Owner loaded(uasset_package_open_memory(bytes, count, nullptr, nullptr),
                 uasset_package_release);
    uasset_buffer_release(bytes);
    CHECK(loaded);
    if (!loaded)
        return;
    CHECK(uasset_package_get_name_property(loaded.get(), &range, 0, &v, nullptr) == UASSET_OK &&
          v.index == replacement.index && v.number == replacement.number);
    const uint8_t* actual = nullptr;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(loaded.get(), 0, &actual, &size, nullptr) ==
              UASSET_OK &&
          actual && size == payload.size() && std::equal(payload.begin(), payload.end(), actual));
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        roundtrip(1011, swapped);
        roundtrip(1012, swapped);
    }
    return Failures != 0;
}

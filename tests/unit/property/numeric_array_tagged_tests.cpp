// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/array.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
int Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

void word(std::vector<uint8_t>& wire, uint32_t n, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        wire.push_back(static_cast<uint8_t>(n >> ((swapped ? 3 - i : i) * 8)));
}

void tagged(int32_t version, bool swapped) {
    const bool modern = version >= 1012;
    std::vector<uint8_t> wire{0xdd};
    const auto append_word = [&](uint32_t n) { word(wire, n, swapped); };
    append_word(6);
    append_word(0); // Values.
    append_word(7);
    append_word(0); // ArrayProperty.
    if (modern) {
        append_word(1); // One root child.
        append_word(8);
        append_word(0); // IntProperty.
        append_word(0); // No children.
        append_word(12);
        wire.push_back(0); // Flags.
    } else {
        append_word(12);
        append_word(0); // ArrayIndex.
        append_word(8);
        append_word(0);    // Legacy inner type name.
        wire.push_back(0); // No GUID.
        wire.push_back(0); // No extension.
    }
    const size_t offset = wire.size();
    append_word(2);
    append_word(13);
    append_word(0x01020304);
    append_word(0);
    append_word(0); // None.
    const uasset_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0xee);

    // Version/endianness fixture seed; all value access and serialization below use public calls.
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return;
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",   "/Script/CoreUObject", "Package",    "Class", "Object", "Asset",
                        "Values", "ArrayProperty",       "IntProperty"};
    uint32_t idx = 0;
    for (const char* name : names)
        CHECK(uasset_package_add_name(p.get(), name, &idx, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &imp, &idx, nullptr) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &imp, &idx, nullptr) == UASSET_OK);
    uasset_export_info exp{};
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    CHECK(uasset_package_add_export(p.get(), &exp, wire.data(), wire.size(), &idx, nullptr) ==
          UASSET_OK);
    uasset_error error{};
    uasset_numeric_value values[2]{};
    uint32_t count = 0, kind = 0;
    const auto read =
        uasset_package_get_numeric_array(p.get(), &range, 0, values, 2, &count, &kind, &error);
    if (read != UASSET_OK)
        std::fprintf(stderr, "v%d swapped=%d: %s\n", version, swapped, error.message);
    CHECK(read == UASSET_OK && kind == UASSET_NUMERIC_INT32 && count == 2 &&
          values[0].value.i32 == 13 && values[1].value.i32 == 0x01020304);
    values[1].value.i32 = 0x11223344;
    CHECK(uasset_package_set_numeric_array(p.get(), &range, 0, kind, values, count, nullptr) ==
          UASSET_OK);
    uint8_t* encoded = nullptr;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &encoded, &size, nullptr) == UASSET_OK);
    Owner loaded(uasset_package_open_memory(encoded, size, nullptr, nullptr),
                 uasset_package_release);
    uasset_buffer_release(encoded);
    CHECK(loaded);
    if (!loaded)
        return;
    CHECK(uasset_package_get_numeric_array(loaded.get(), &range, 0, values, 2, &count, &kind,
                                           nullptr) == UASSET_OK &&
          kind == UASSET_NUMERIC_INT32 && count == 2 && values[1].value.i32 == 0x11223344);
    const uint8_t* actual = nullptr;
    size_t actual_size = 0;
    const std::vector<uint8_t> expected = swapped ? std::vector<uint8_t>{0x11, 0x22, 0x33, 0x44}
                                                  : std::vector<uint8_t>{0x44, 0x33, 0x22, 0x11};
    std::copy(expected.begin(), expected.end(), wire.begin() + static_cast<ptrdiff_t>(offset) + 8);
    CHECK(uasset_package_get_export_payload(loaded.get(), 0, &actual, &actual_size, nullptr) ==
              UASSET_OK &&
          actual && actual_size == wire.size() && std::equal(wire.begin(), wire.end(), actual));
}
} // namespace

int main() {
    for (const int32_t version : {1011, 1012})
        for (const bool swapped : {false, true})
            tagged(version, swapped);
    return Failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/fstring.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using String = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

void word(std::vector<uint8_t>& bytes, uint32_t n, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        bytes.push_back(static_cast<uint8_t>(n >> ((swapped ? 3 - i : i) * 8)));
}

Owner create(int32_t version, bool swapped, const std::vector<uint8_t>& payload) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return p;
    // Fixture-only version/byte-order seed; all operations under test are C ABI.
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",    "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                        "Caption", "StrProperty"};
    uint32_t i = 0;
    for (const auto* s : names)
        CHECK(uasset_package_add_name(p.get(), s, &i, nullptr) == UASSET_OK);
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

void verify(int32_t version, bool swapped) {
    std::vector<uint8_t> payload{0xaa, 0xbb};
    word(payload, 6, swapped);
    word(payload, 0, swapped);
    word(payload, 7, swapped);
    word(payload, 0, swapped);
    const bool modern = version >= 1012;
    if (modern)
        word(payload, 0, swapped);
    word(payload, 8, swapped);
    if (!modern)
        word(payload, 0, swapped);
    payload.push_back(0); // Modern flags or legacy GUID marker.
    if (!modern)
        payload.push_back(0); // Legacy extensions.
    const size_t offset = payload.size();
    const std::array<uint8_t, 8> original =
        swapped ? std::array<uint8_t, 8>{0xff, 0xff, 0xff, 0xfe, 0x03, 0xa9, 0, 0}
                : std::array<uint8_t, 8>{0xfe, 0xff, 0xff, 0xff, 0xa9, 0x03, 0, 0};
    payload.insert(payload.end(), original.begin(), original.end());
    word(payload, 0, swapped);
    word(payload, 0, swapped); // None.
    const uasset_tagged_stream_range range{2, payload.size() - 2, 0, 0};
    payload.push_back(0xcc);
    Owner p = create(version, swapped, payload);
    if (!p)
        return;
    uasset_fstring_value* raw = nullptr;
    CHECK(uasset_package_get_fstring_property(p.get(), &range, 0, &raw, nullptr) == UASSET_OK);
    String old(raw, uasset_fstring_release);
    uasset_fstring_view view{};
    CHECK(uasset_fstring_get_view(old.get(), &view, nullptr) == UASSET_OK &&
          view.form == UASSET_FSTRING_UTF16 && view.units == 1 && view.utf16 &&
          view.utf16[0] == 0x03a9);
    const uint16_t unit = 0x03b2;
    const uasset_fstring_view input{UASSET_FSTRING_UTF16, 1, nullptr, &unit};
    raw = nullptr;
    CHECK(uasset_fstring_create(&input, &raw, nullptr) == UASSET_OK);
    String replacement(raw, uasset_fstring_release);
    CHECK(uasset_package_set_fstring_property(p.get(), &range, 0, replacement.get(), nullptr) ==
          UASSET_OK);
    const std::array<uint8_t, 8> expected =
        swapped ? std::array<uint8_t, 8>{0xff, 0xff, 0xff, 0xfe, 0x03, 0xb2, 0, 0}
                : std::array<uint8_t, 8>{0xfe, 0xff, 0xff, 0xff, 0xb2, 0x03, 0, 0};
    std::copy(expected.begin(), expected.end(), payload.begin() + static_cast<ptrdiff_t>(offset));
    uint8_t* saved = nullptr;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &saved, &size, nullptr) == UASSET_OK);
    Owner reloaded(uasset_package_open_memory(saved, size, nullptr, nullptr),
                   uasset_package_release);
    uasset_buffer_release(saved);
    CHECK(reloaded);
    if (!reloaded)
        return;
    const uint8_t* export_bytes = nullptr;
    size_t export_size = 0;
    CHECK(uasset_package_get_export_payload(reloaded.get(), 0, &export_bytes, &export_size,
                                            nullptr) == UASSET_OK &&
          export_bytes && export_size == payload.size() &&
          std::equal(payload.begin(), payload.end(), export_bytes));
    raw = nullptr;
    CHECK(uasset_package_get_fstring_property(reloaded.get(), &range, 0, &raw, nullptr) ==
          UASSET_OK);
    String changed(raw, uasset_fstring_release);
    CHECK(uasset_fstring_get_view(changed.get(), &view, nullptr) == UASSET_OK &&
          view.form == UASSET_FSTRING_UTF16 && view.units == 1 && view.utf16 &&
          view.utf16[0] == unit);
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        verify(1011, swapped);
        verify(1012, swapped);
    }
    return Failures != 0;
}

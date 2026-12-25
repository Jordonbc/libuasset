#include "api/common/c_api_internal.h"
#include <libuasset/advanced/property/fstring.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using String = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;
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
    Owner p(lu_package_create(nullptr), lu_package_release);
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
        CHECK(lu_package_add_name(p.get(), s, &i, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p.get(), &imp, &i, nullptr) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p.get(), &imp, &i, nullptr) == LU_OK);
    lu_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(lu_package_add_export(p.get(), &e, payload.data(), payload.size(), &i, nullptr) == LU_OK);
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
    const lu_tagged_stream_range range{2, payload.size() - 2, 0, 0};
    payload.push_back(0xcc);
    Owner p = create(version, swapped, payload);
    if (!p)
        return;
    lu_fstring_value* raw = nullptr;
    CHECK(lu_package_get_fstring_property(p.get(), &range, 0, &raw, nullptr) == LU_OK);
    String old(raw, lu_fstring_release);
    lu_fstring_view view{};
    CHECK(lu_fstring_get_view(old.get(), &view, nullptr) == LU_OK &&
          view.form == LU_FSTRING_UTF16 && view.units == 1 && view.utf16 &&
          view.utf16[0] == 0x03a9);
    const uint16_t unit = 0x03b2;
    const lu_fstring_view input{LU_FSTRING_UTF16, 1, nullptr, &unit};
    raw = nullptr;
    CHECK(lu_fstring_create(&input, &raw, nullptr) == LU_OK);
    String replacement(raw, lu_fstring_release);
    CHECK(lu_package_set_fstring_property(p.get(), &range, 0, replacement.get(), nullptr) == LU_OK);
    const std::array<uint8_t, 8> expected =
        swapped ? std::array<uint8_t, 8>{0xff, 0xff, 0xff, 0xfe, 0x03, 0xb2, 0, 0}
                : std::array<uint8_t, 8>{0xfe, 0xff, 0xff, 0xff, 0xb2, 0x03, 0, 0};
    std::copy(expected.begin(), expected.end(), payload.begin() + static_cast<ptrdiff_t>(offset));
    uint8_t* saved = nullptr;
    size_t size = 0;
    CHECK(lu_package_write_memory(p.get(), nullptr, &saved, &size, nullptr) == LU_OK);
    Owner reloaded(lu_package_open_memory(saved, size, nullptr, nullptr), lu_package_release);
    lu_buffer_release(saved);
    CHECK(reloaded);
    if (!reloaded)
        return;
    const uint8_t* export_bytes = nullptr;
    size_t export_size = 0;
    CHECK(lu_package_get_export_payload(reloaded.get(), 0, &export_bytes, &export_size, nullptr) ==
              LU_OK &&
          export_bytes && export_size == payload.size() &&
          std::equal(payload.begin(), payload.end(), export_bytes));
    raw = nullptr;
    CHECK(lu_package_get_fstring_property(reloaded.get(), &range, 0, &raw, nullptr) == LU_OK);
    String changed(raw, lu_fstring_release);
    CHECK(lu_fstring_get_view(changed.get(), &view, nullptr) == LU_OK &&
          view.form == LU_FSTRING_UTF16 && view.units == 1 && view.utf16 && view.utf16[0] == unit);
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        verify(1011, swapped);
        verify(1012, swapped);
    }
    return Failures != 0;
}

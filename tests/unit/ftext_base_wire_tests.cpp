#include "c_api_internal.h"
#include "libuasset/libuasset_custom_versions.h"
#include "libuasset/libuasset_ftext_base.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Text = std::unique_ptr<lu_ftext_base_value, decltype(&lu_ftext_base_release)>;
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

Owner make(int32_t file_ue4, int32_t file_ue5, bool swapped, bool notes,
           const std::vector<uint8_t>& wire) {
    Owner p(lu_package_create(nullptr), lu_package_release);
    CHECK(p);
    if (!p)
        return p;
    p->package.summary.versions.ue4 = file_ue4;
    p->package.summary.versions.ue5 = file_ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    if (notes) {
        constexpr lu_custom_version_key fortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                 0x0deac7d6U};
        CHECK(lu_package_declare_custom_version(p.get(), fortnite, 260, nullptr) == LU_OK);
    }
    const char* names[]{"None",    "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                        "Caption", "TextProperty"};
    uint32_t index = 0;
    for (const char* name : names)
        CHECK(lu_package_add_name(p.get(), name, &index, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    lu_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(lu_package_add_export(p.get(), &e, wire.data(), wire.size(), &index, nullptr) == LU_OK);
    return p;
}

void verify(int32_t version, bool swapped, bool notes, bool prehistory) {
    std::vector<uint8_t> text;
    word(text, 0x08, swapped);
    text.push_back(0);
    word(text, 2, swapped);
    text.push_back('N');
    text.push_back(0);
    word(text, 2, swapped);
    text.push_back('K');
    text.push_back(0);
    const size_t source_value = text.size();
    word(text, 0xfffffffeU, swapped);
    text.push_back(swapped ? 0x03 : 0xa9);
    text.push_back(swapped ? 0xa9 : 0x03);
    text.push_back(0);
    text.push_back(0);
    if (notes) {
        word(text, 2, swapped);
        text.push_back('D');
        text.push_back(0);
    }
    std::vector<uint8_t> wire{0xab};
    word(wire, 6, swapped);
    word(wire, 0, swapped);
    word(wire, 7, swapped);
    word(wire, 0, swapped);
    const bool modern = version >= 1012;
    if (modern)
        word(wire, 0, swapped);
    word(wire, static_cast<uint32_t>(text.size()), swapped);
    if (!modern)
        word(wire, 0, swapped);
    wire.push_back(0);
    if (!modern)
        wire.push_back(0);
    const size_t offset = wire.size() + source_value;
    wire.insert(wire.end(), text.begin(), text.end());
    word(wire, 0, swapped);
    word(wire, 0, swapped);
    const lu_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0xcd);

    Owner p = make(prehistory ? 367 : 522, version, swapped, notes, wire);
    if (!p)
        return;
    lu_ftext_base_value* value = nullptr;
    if (prehistory) {
        CHECK(lu_package_get_ftext_base(p.get(), &range, 0, &value, nullptr) ==
                  LU_ERROR_UNSUPPORTED_OPERATION &&
              value == nullptr);
        lu_ftext_base_release(value);
        return;
    }
    CHECK(lu_package_get_ftext_base(p.get(), &range, 0, &value, nullptr) == LU_OK);
    Text first(value, lu_ftext_base_release);
    lu_ftext_base_view base_view{};
    CHECK(lu_ftext_base_get_view(first.get(), &base_view, nullptr) == LU_OK &&
          base_view.flags == 0x08 && (base_view.dev_notes != nullptr) == notes);
    lu_fstring_view string_view{};
    CHECK(lu_fstring_get_view(base_view.source, &string_view, nullptr) == LU_OK &&
          string_view.form == LU_FSTRING_UTF16 && string_view.units == 1 && string_view.utf16 &&
          *string_view.utf16 == 0x03a9);
    const uint16_t changed_unit = 0x03b2;
    const lu_fstring_view raw{LU_FSTRING_UTF16, 1, nullptr, &changed_unit};
    lu_fstring_value* str = nullptr;
    CHECK(lu_fstring_create(&raw, &str, nullptr) == LU_OK);
    String replacement(str, lu_fstring_release);
    CHECK(lu_package_set_ftext_base_source(p.get(), &range, 0, replacement.get(), nullptr) ==
          LU_OK);
    wire[offset + (swapped ? 5 : 4)] = 0xb2;
    uint8_t* encoded = nullptr;
    size_t count = 0;
    CHECK(lu_package_write_memory(p.get(), nullptr, &encoded, &count, nullptr) == LU_OK);
    Owner again(lu_package_open_memory(encoded, count, nullptr, nullptr), lu_package_release);
    lu_buffer_release(encoded);
    CHECK(again);
    if (!again)
        return;
    const uint8_t* payload = nullptr;
    size_t payload_size = 0;
    CHECK(lu_package_get_export_payload(again.get(), 0, &payload, &payload_size, nullptr) ==
              LU_OK &&
          payload && payload_size == wire.size() && std::equal(wire.begin(), wire.end(), payload));
    value = nullptr;
    CHECK(lu_package_get_ftext_base(again.get(), &range, 0, &value, nullptr) == LU_OK);
    Text loaded(value, lu_ftext_base_release);
    CHECK(lu_ftext_base_get_view(loaded.get(), &base_view, nullptr) == LU_OK &&
          base_view.flags == 0x08 && (base_view.dev_notes != nullptr) == notes);
    CHECK(lu_fstring_get_view(base_view.source, &string_view, nullptr) == LU_OK &&
          string_view.form == LU_FSTRING_UTF16 && string_view.units == 1 && string_view.utf16 &&
          *string_view.utf16 == changed_unit);
}
} // namespace

int main() {
    for (const int32_t version : {1011, 1012})
        for (const bool swapped : {false, true})
            for (const bool notes : {false, true})
                verify(version, swapped, notes, false);
    verify(1011, false, false, true);
    return Failures != 0;
}

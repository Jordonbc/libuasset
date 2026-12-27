// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/ftext.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using NoText = std::unique_ptr<uasset_ftext_none_value, decltype(&uasset_ftext_none_release)>;
using TableText = std::unique_ptr<uasset_ftext_table_value, decltype(&uasset_ftext_table_release)>;
using Text = std::unique_ptr<uasset_ftext_base_value, decltype(&uasset_ftext_base_release)>;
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

Owner make(int32_t file_ue4, int32_t file_ue5, bool swapped, bool notes,
           const std::vector<uint8_t>& wire, int32_t custom_version = -1) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return p;
    p->package.summary.versions.ue4 = file_ue4;
    p->package.summary.versions.ue5 = file_ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    if (notes) {
        constexpr uasset_custom_version_key fortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                     0x0deac7d6U};
        CHECK(uasset_package_declare_custom_version(p.get(), fortnite, 260, nullptr) == UASSET_OK);
    }
    if (custom_version >= 0) {
        constexpr uasset_custom_version_key GEditor{0xe4b068edU, 0xf49442e9U, 0xa231da0bU,
                                                    0x2e46bb41U};
        CHECK(uasset_package_declare_custom_version(p.get(), GEditor, custom_version, nullptr) ==
              UASSET_OK);
    }
    const char* names[]{"None",    "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                        "Caption", "TextProperty"};
    uint32_t index = 0;
    for (const char* name : names)
        CHECK(uasset_package_add_name(p.get(), name, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    uasset_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(uasset_package_add_export(p.get(), &e, wire.data(), wire.size(), &index, nullptr) ==
          UASSET_OK);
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
    const uasset_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0xcd);

    Owner p = make(prehistory ? 367 : 522, version, swapped, notes, wire);
    if (!p)
        return;
    uasset_ftext_base_value* value = nullptr;
    if (prehistory) {
        CHECK(uasset_package_get_ftext_base(p.get(), &range, 0, &value, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              value == nullptr);
        uasset_ftext_base_release(value);
        return;
    }
    CHECK(uasset_package_get_ftext_base(p.get(), &range, 0, &value, nullptr) == UASSET_OK);
    Text first(value, uasset_ftext_base_release);
    uasset_ftext_base_view base_view{};
    CHECK(uasset_ftext_base_get_view(first.get(), &base_view, nullptr) == UASSET_OK &&
          base_view.flags == 0x08 && (base_view.dev_notes != nullptr) == notes);
    uasset_fstring_view string_view{};
    CHECK(uasset_fstring_get_view(base_view.source, &string_view, nullptr) == UASSET_OK &&
          string_view.form == UASSET_FSTRING_UTF16 && string_view.units == 1 && string_view.utf16 &&
          *string_view.utf16 == 0x03a9);
    const uint16_t changed_unit = 0x03b2;
    const uasset_fstring_view raw{UASSET_FSTRING_UTF16, 1, nullptr, &changed_unit};
    uasset_fstring_value* str = nullptr;
    CHECK(uasset_fstring_create(&raw, &str, nullptr) == UASSET_OK);
    String replacement(str, uasset_fstring_release);
    CHECK(uasset_package_set_ftext_base_source(p.get(), &range, 0, replacement.get(), nullptr) ==
          UASSET_OK);
    wire[offset + (swapped ? 5 : 4)] = 0xb2;
    uint8_t* encoded = nullptr;
    size_t count = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &encoded, &count, nullptr) == UASSET_OK);
    Owner again(uasset_package_open_memory(encoded, count, nullptr, nullptr),
                uasset_package_release);
    uasset_buffer_release(encoded);
    CHECK(again);
    if (!again)
        return;
    const uint8_t* payload = nullptr;
    size_t payload_size = 0;
    CHECK(uasset_package_get_export_payload(again.get(), 0, &payload, &payload_size, nullptr) ==
              UASSET_OK &&
          payload && payload_size == wire.size() && std::equal(wire.begin(), wire.end(), payload));
    value = nullptr;
    CHECK(uasset_package_get_ftext_base(again.get(), &range, 0, &value, nullptr) == UASSET_OK);
    Text loaded(value, uasset_ftext_base_release);
    CHECK(uasset_ftext_base_get_view(loaded.get(), &base_view, nullptr) == UASSET_OK &&
          base_view.flags == 0x08 && (base_view.dev_notes != nullptr) == notes);
    CHECK(uasset_fstring_get_view(base_view.source, &string_view, nullptr) == UASSET_OK &&
          string_view.form == UASSET_FSTRING_UTF16 && string_view.units == 1 && string_view.utf16 &&
          *string_view.utf16 == changed_unit);
}
/** Compile and exercise range-tagged TableId/key bytes in both archive orders.
 */
void verify_table(int32_t version, bool swapped, bool prehistory) {
    constexpr int32_t GModernTag = 1012;
    constexpr uint32_t GTableId = 6;
    constexpr uint32_t GTableSuffix = 0xfffffffeU;
    constexpr int8_t GTableHistory = 11;
    const bool modern = version >= GModernTag;
    std::vector<uint8_t> text;
    word(text, 0x08, swapped);
    text.push_back(GTableHistory);
    word(text, GTableId, swapped);
    word(text, GTableSuffix, swapped);
    word(text, 0xfffffffeU, swapped); // two UTF-16 units, including terminator.
    const size_t key_byte = text.size() + (swapped ? 1 : 0);
    text.push_back(swapped ? 0x03 : 0xa9);
    text.push_back(swapped ? 0xa9 : 0x03);
    text.push_back(0);
    text.push_back(0);

    std::vector<uint8_t> wire{0x2a};
    word(wire, 6, swapped);
    word(wire, 0, swapped);
    word(wire, 7, swapped);
    word(wire, 0, swapped);
    if (modern)
        word(wire, 0, swapped);
    word(wire, static_cast<uint32_t>(text.size()), swapped);
    if (!modern)
        word(wire, 0, swapped);
    wire.push_back(0);
    if (!modern)
        wire.push_back(0);
    const size_t offset = wire.size() + key_byte;
    wire.insert(wire.end(), text.begin(), text.end());
    word(wire, 0, swapped);
    word(wire, 0, swapped);
    const uasset_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0xca);

    Owner p = make(prehistory ? 367 : 522, version, swapped, false, wire);
    if (!p)
        return;
    uasset_ftext_table_value* entry = nullptr;
    const uasset_status read = uasset_package_get_ftext_table(p.get(), &range, 0, &entry, nullptr);
    /* The legacy tag layout carries no TextProperty-specific extras, and the
     * StringTableEntry payload is identical in both tag generations. */
    if (prehistory) {
        CHECK(read == UASSET_ERROR_UNSUPPORTED_OPERATION && entry == nullptr);
        uasset_ftext_table_release(entry);
        return;
    }
    CHECK(read == UASSET_OK && entry);
    TableText first(entry, uasset_ftext_table_release);
    uasset_ftext_table_view view{};
    uasset_fstring_view key{};
    CHECK(uasset_ftext_table_get_view(first.get(), &view, nullptr) == UASSET_OK &&
          view.flags == 0x08 && view.table_id.index == static_cast<int32_t>(GTableId) &&
          view.table_id.number == -2);
    CHECK(uasset_fstring_get_view(view.key, &key, nullptr) == UASSET_OK &&
          key.form == UASSET_FSTRING_UTF16 && key.units == 1 && key.utf16 && *key.utf16 == 0x03a9);
    const uint16_t changed_unit = 0x03b2;
    const uasset_fstring_view raw{UASSET_FSTRING_UTF16, 1, nullptr, &changed_unit};
    uasset_fstring_value* value = nullptr;
    CHECK(uasset_fstring_create(&raw, &value, nullptr) == UASSET_OK);
    String replacement(value, uasset_fstring_release);
    CHECK(uasset_package_set_ftext_table_key(p.get(), &range, 0, replacement.get(), nullptr) ==
          UASSET_OK);
    CHECK(uasset_package_set_ftext_base_source(p.get(), &range, 0, replacement.get(), nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    wire[offset] = 0xb2;
    uint8_t* encoded = nullptr;
    size_t count = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &encoded, &count, nullptr) == UASSET_OK);
    Owner reopened(uasset_package_open_memory(encoded, count, nullptr, nullptr),
                   uasset_package_release);
    uasset_buffer_release(encoded);
    CHECK(reopened);
    if (!reopened)
        return;
    const uint8_t* payload = nullptr;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(reopened.get(), 0, &payload, &size, nullptr) ==
              UASSET_OK &&
          payload && size == wire.size() && std::equal(wire.begin(), wire.end(), payload));
    entry = nullptr;
    CHECK(uasset_package_get_ftext_table(reopened.get(), &range, 0, &entry, nullptr) == UASSET_OK);
    TableText after(entry, uasset_ftext_table_release);
    CHECK(uasset_ftext_table_get_view(after.get(), &view, nullptr) == UASSET_OK &&
          view.table_id.index == static_cast<int32_t>(GTableId) && view.table_id.number == -2);
    CHECK(uasset_fstring_get_view(view.key, &key, nullptr) == UASSET_OK &&
          key.form == UASSET_FSTRING_UTF16 && key.units == 1 && key.utf16 &&
          *key.utf16 == changed_unit);
}
/** Exercise the Dev-Editor boundary and raw u32 marker in both archive orders. */
void verify_none(int32_t version, bool swapped, int32_t custom_version, int marker) {
    constexpr int32_t GEditorGate = 32;
    constexpr uint8_t GNoneHistory = 255;
    constexpr uint32_t GCultureInvariant = 2;
    const bool store_marker = marker >= 0;
    const bool expect_marker = custom_version >= GEditorGate;
    const bool present = marker == 1;
    std::vector<uint8_t> text;
    word(text, GCultureInvariant, swapped);
    text.push_back(GNoneHistory);
    if (store_marker)
        word(text, static_cast<uint32_t>(marker), swapped);
    size_t invariant_offset = 0;
    if (present) {
        word(text, 0xfffffffeU, swapped);
        invariant_offset = text.size() + (swapped ? 1 : 0);
        text.push_back(swapped ? 0x03 : 0xa9);
        text.push_back(swapped ? 0xa9 : 0x03);
        text.push_back(0);
        text.push_back(0);
    }
    std::vector<uint8_t> wire{0xba};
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
    const size_t offset = wire.size() + invariant_offset;
    wire.insert(wire.end(), text.begin(), text.end());
    word(wire, 0, swapped);
    word(wire, 0, swapped);
    const uasset_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0x26);

    Owner p = make(522, version, swapped, false, wire, custom_version);
    if (!p)
        return;
    uasset_ftext_none_value* value = nullptr;
    const uasset_status initial =
        uasset_package_get_ftext_none(p.get(), &range, 0, &value, nullptr);
    NoText first(value, uasset_ftext_none_release);
    constexpr uint16_t GReplacement = 0x03b2;
    const uasset_fstring_view raw{UASSET_FSTRING_UTF16, 1, nullptr, &GReplacement};
    uasset_fstring_value* string = nullptr;
    CHECK(uasset_fstring_create(&raw, &string, nullptr) == UASSET_OK);
    String replacement(string, uasset_fstring_release);
    if (store_marker != expect_marker || marker > 1) {
        CHECK(initial != UASSET_OK && !value);
        CHECK(uasset_package_set_ftext_none_string(p.get(), &range, 0, replacement.get(),
                                                   nullptr) != UASSET_OK);
    } else {
        CHECK(initial == UASSET_OK && value);
        uasset_ftext_none_view view{};
        CHECK(uasset_ftext_none_get_view(value, &view, nullptr) == UASSET_OK &&
              view.flags == GCultureInvariant && view.marker_serialized == expect_marker &&
              (view.invariant_string != nullptr) == present);
        if (present) {
            uasset_fstring_view stored{};
            CHECK(uasset_fstring_get_view(view.invariant_string, &stored, nullptr) == UASSET_OK &&
                  stored.form == UASSET_FSTRING_UTF16 && stored.units == 1 && stored.utf16 &&
                  *stored.utf16 == 0x03a9);
            CHECK(uasset_package_set_ftext_none_string(p.get(), &range, 0, replacement.get(),
                                                       nullptr) == UASSET_OK);
            wire[offset] = 0xb2;
        } else {
            CHECK(uasset_package_set_ftext_none_string(p.get(), &range, 0, replacement.get(),
                                                       nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }

    uint8_t* file = nullptr;
    size_t count = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &file, &count, nullptr) == UASSET_OK);
    Owner reopened(uasset_package_open_memory(file, count, nullptr, nullptr),
                   uasset_package_release);
    uasset_buffer_release(file);
    CHECK(reopened);
    if (!reopened)
        return;
    const uint8_t* payload = nullptr;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(reopened.get(), 0, &payload, &size, nullptr) ==
              UASSET_OK &&
          payload && size == wire.size() && std::equal(wire.begin(), wire.end(), payload));
    if (store_marker == expect_marker && marker <= 1) {
        value = nullptr;
        CHECK(uasset_package_get_ftext_none(reopened.get(), &range, 0, &value, nullptr) ==
              UASSET_OK);
        NoText after(value, uasset_ftext_none_release);
        uasset_ftext_none_view view{};
        CHECK(uasset_ftext_none_get_view(after.get(), &view, nullptr) == UASSET_OK &&
              view.marker_serialized == expect_marker);
        if (present) {
            uasset_fstring_view edited{};
            CHECK(uasset_fstring_get_view(view.invariant_string, &edited, nullptr) == UASSET_OK &&
                  edited.form == UASSET_FSTRING_UTF16 && edited.units == 1 && edited.utf16 &&
                  *edited.utf16 == GReplacement);
        }
    }
}
} // namespace

int main() {
    for (const int32_t version : {1011, 1012})
        for (const bool swapped : {false, true})
            for (const bool notes : {false, true})
                verify(version, swapped, notes, false);
    verify(1011, false, false, true);
    for (const bool swapped : {false, true}) {
        verify_table(1012, swapped, false);
        verify_table(1011, swapped, false);
    }
    verify_table(1012, false, true);
    for (const int32_t version : {1011, 1012}) {
        for (const bool swapped : {false, true}) {
            verify_none(version, swapped, -1, -1);
            verify_none(version, swapped, 31, -1);
            verify_none(version, swapped, 31, 0);
            verify_none(version, swapped, 32, -1);
            verify_none(version, swapped, 32, 0);
            verify_none(version, swapped, 32, 1);
            verify_none(version, swapped, 32, 2);
        }
    }
    return Failures != 0;
}

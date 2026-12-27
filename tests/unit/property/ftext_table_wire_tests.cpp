// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/ftext.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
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

constexpr std::uint32_t GNoneName = 0U;
constexpr std::uint32_t GCaptionName = 6U;
constexpr std::uint32_t GTextTypeName = 7U;
constexpr std::uint32_t GTableName = 8U;
constexpr std::int32_t GTableNumber = -3;
constexpr std::uint32_t GTextFlags = 8U;
constexpr std::uint8_t GStringTableHistory = 11U;
constexpr std::uint8_t GBaseHistory = 0U;
constexpr std::int32_t GNumberedType = 1;
constexpr std::uint32_t GUE5ExtensionGate = 1011U;

void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::size_t index = 0; index < 4U; ++index) {
        const std::size_t shift = (swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void fname(std::vector<std::uint8_t>& out, std::uint32_t index, std::int32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, static_cast<std::uint32_t>(number), swapped);
}

void fstring_ansi(std::vector<std::uint8_t>& out, const std::string& text, bool swapped) {
    word(out, static_cast<std::uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

/** Build a legacy TextProperty stream with one StringTableEntry-shaped value. */
std::vector<std::uint8_t> build_stream(std::uint32_t ue5, bool swapped, std::size_t& key_offset,
                                       std::uint8_t history = GStringTableHistory,
                                       std::int32_t type_number = 0) {
    std::vector<std::uint8_t> value;
    word(value, GTextFlags, swapped);
    value.push_back(history);
    fname(value, GTableName, GTableNumber, swapped);
    key_offset = value.size();
    fstring_ansi(value, "old", swapped);

    std::vector<std::uint8_t> stream;
    fname(stream, GCaptionName, 0, swapped);
    fname(stream, GTextTypeName, type_number, swapped);
    word(stream, static_cast<std::uint32_t>(value.size()), swapped);
    word(stream, 0U, swapped); /* array index */
    stream.push_back(0U);      /* has property GUID */
    if (ue5 >= GUE5ExtensionGate)
        stream.push_back(0U); /* extension mask */
    const std::size_t value_start = stream.size();
    stream.insert(stream.end(), value.begin(), value.end());
    key_offset += value_start;
    fname(stream, GNoneName, 0, swapped);
    return stream;
}

Owner fixture(std::uint32_t ue5, bool swapped, const std::vector<std::uint8_t>& payload,
              std::size_t stream_length) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (!p)
        return p;
    p->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",    "/Script/CoreUObject", "Package",   "Class", "Object", "Asset",
                        "Caption", "TextProperty",        "StoryTable"};
    std::uint32_t index = 0;
    for (const char* name : names)
        CHECK(uasset_package_add_name(p.get(), name, &index, nullptr) == UASSET_OK);
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    CHECK(uasset_package_add_export(p.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    return p;
}

void test_legacy_table_edit(std::uint32_t ue5, bool swapped) {
    std::size_t key_offset = 0;
    std::vector<std::uint8_t> payload = build_stream(ue5, swapped, key_offset);
    const std::size_t stream_length = payload.size();
    payload.push_back(0x97U); /* trailing byte outside the tagged stream */
    std::vector<std::uint8_t> expected = payload;
    Owner p = fixture(ue5, swapped, payload, stream_length);
    if (!p)
        return;
    const uasset_tagged_stream_range range{0, stream_length, 0, 0};

    uasset_ftext_table_value* value = nullptr;
    CHECK(uasset_package_get_ftext_table(p.get(), &range, 0, &value, nullptr) == UASSET_OK &&
          value);
    if (value != nullptr) {
        uasset_ftext_table_view view{};
        CHECK(uasset_ftext_table_get_view(value, &view, nullptr) == UASSET_OK &&
              view.flags == GTextFlags &&
              view.table_id.index == static_cast<std::int32_t>(GTableName) &&
              view.table_id.number == GTableNumber);
        uasset_fstring_view key{};
        CHECK(uasset_fstring_get_view(view.key, &key, nullptr) == UASSET_OK && key.ansi &&
              key.units == 3U && std::memcmp(key.ansi, "old", 3U) == 0);
        CHECK(uasset_package_set_ftext_table_key(p.get(), &range, 0, view.key, nullptr) ==
              UASSET_OK);
        uasset_ftext_table_release(value);
        value = nullptr;
    }

    uasset_fstring_value* shorter = nullptr;
    const uasset_fstring_view shorter_view{UASSET_FSTRING_ANSI, 1U,
                                           reinterpret_cast<const std::uint8_t*>("x"), nullptr};
    CHECK(uasset_fstring_create(&shorter_view, &shorter, nullptr) == UASSET_OK && shorter);
    if (shorter != nullptr) {
        CHECK(uasset_package_set_ftext_table_key(p.get(), &range, 0, shorter, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_fstring_release(shorter);
    }

    const std::string replacement = "new";
    const uasset_fstring_view replacement_view{
        UASSET_FSTRING_ANSI, replacement.size(),
        reinterpret_cast<const std::uint8_t*>(replacement.data()), nullptr};
    uasset_fstring_value* changed = nullptr;
    CHECK(uasset_fstring_create(&replacement_view, &changed, nullptr) == UASSET_OK && changed);
    if (changed != nullptr) {
        CHECK(uasset_package_set_ftext_table_key(p.get(), &range, 0, changed, nullptr) ==
              UASSET_OK);
        uasset_fstring_release(changed);
    }
    std::memcpy(expected.data() + key_offset + 4U, replacement.data(), replacement.size());
    const std::uint8_t* actual = nullptr;
    std::size_t actual_size = 0;
    CHECK(uasset_package_get_export_payload(p.get(), 0, &actual, &actual_size, nullptr) ==
              UASSET_OK &&
          actual != nullptr && actual_size == expected.size() &&
          std::equal(expected.begin(), expected.end(), actual));
    CHECK(uasset_package_get_ftext_table(p.get(), &range, 0, &value, nullptr) == UASSET_OK &&
          value);
    if (value != nullptr) {
        uasset_ftext_table_view view{};
        CHECK(uasset_ftext_table_get_view(value, &view, nullptr) == UASSET_OK);
        uasset_fstring_view key{};
        CHECK(uasset_fstring_get_view(view.key, &key, nullptr) == UASSET_OK && key.ansi &&
              key.units == 3U && std::memcmp(key.ansi, "new", 3U) == 0);
        uasset_ftext_table_release(value);
    }
}

/** Verify malformed legacy tag framing and unsupported history stay rejected. */
void test_legacy_table_rejections(bool swapped, std::uint8_t history, std::int32_t type_number) {
    std::size_t key_offset = 0;
    std::vector<std::uint8_t> payload =
        build_stream(GUE5ExtensionGate, swapped, key_offset, history, type_number);
    const std::size_t stream_length = payload.size();
    payload.push_back(0x5aU);
    Owner p = fixture(GUE5ExtensionGate, swapped, payload, stream_length);
    if (!p)
        return;
    const uasset_tagged_stream_range range{0, stream_length, 0, 0};
    uasset_ftext_table_value* value = nullptr;
    CHECK(uasset_package_get_ftext_table(p.get(), &range, 0, &value, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          value == nullptr);
    uasset_ftext_table_release(value);
    const uasset_fstring_view key_view{UASSET_FSTRING_ANSI, 3U,
                                       reinterpret_cast<const std::uint8_t*>("new"), nullptr};
    uasset_fstring_value* key = nullptr;
    CHECK(uasset_fstring_create(&key_view, &key, nullptr) == UASSET_OK && key);
    if (key != nullptr) {
        CHECK(uasset_package_set_ftext_table_key(p.get(), &range, 0, key, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_fstring_release(key);
    }
    const std::uint8_t* actual = nullptr;
    std::size_t actual_size = 0;
    CHECK(uasset_package_get_export_payload(p.get(), 0, &actual, &actual_size, nullptr) ==
              UASSET_OK &&
          actual != nullptr && actual_size == payload.size() &&
          std::equal(payload.begin(), payload.end(), actual));
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_legacy_table_edit(1011U, swapped);
        test_legacy_table_edit(1010U, swapped);
        test_legacy_table_rejections(swapped, GBaseHistory, 0);
        test_legacy_table_rejections(swapped, GStringTableHistory, GNumberedType);
    }
    return Failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/reference_values.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)>;

unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr uint32_t GNameAlpha = 1;
constexpr uint32_t GNameGamma = 2;
constexpr uint32_t GNameImport = 3;

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < sizeof(value); ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? sizeof(value) - 1 - i : i) * 8)));
}

Owner make_package(bool swapped) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None", "Alpha", "Gamma", "ImportClass"};
    uint32_t index = 0;
    for (const char* text : names)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info import{};
    import.class_package.index = GNameAlpha;
    import.class_name.index = GNameGamma;
    import.object_name.index = GNameImport;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    import.object_name.index = GNameAlpha;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    return p;
}

void test_archive_bool_encode() {
    for (const bool swapped : {false, true}) {
        uint8_t out[4]{};
        CHECK(uasset_archive_bool_encode(1U, swapped ? 1U : 0U, out, sizeof(out), nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        word(expected, 1U, swapped);
        CHECK(out[0] == expected[0] && out[1] == expected[1] && out[2] == expected[2] &&
              out[3] == expected[3]);
        CHECK(uasset_archive_bool_encode(0U, swapped ? 1U : 0U, out, sizeof(out), nullptr) ==
              UASSET_OK);
        for (uint8_t byte : out)
            CHECK(byte == 0U);
    }
    uint8_t untouched[4]{0xaa, 0xbb, 0xcc, 0xdd};
    uasset_error error{};
    CHECK(uasset_archive_bool_encode(2U, 0U, untouched, sizeof(untouched), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched[0] == 0xaa && untouched[3] == 0xdd);
    CHECK(uasset_archive_bool_encode(1U, 2U, untouched, sizeof(untouched), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_archive_bool_encode(1U, 0U, untouched, 3U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_archive_bool_encode(1U, 0U, nullptr, sizeof(untouched), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched[0] == 0xaa);
}

void test_plain_byte_codec() {
    uint8_t out[1]{0xee};
    uasset_error error{};
    CHECK(uasset_byte_value_encode(0x5aU, out, sizeof(out), nullptr) == UASSET_OK &&
          out[0] == 0x5aU);
    uint8_t decoded = 0U;
    CHECK(uasset_byte_value_decode(out, sizeof(out), &decoded, nullptr) == UASSET_OK &&
          decoded == 0x5aU);
    out[0] = 0xee;
    CHECK(uasset_byte_value_encode(0x5aU, out, 2U, &error) == UASSET_ERROR_INVALID_ARGUMENT &&
          out[0] == 0xee);
    CHECK(uasset_byte_value_encode(0x5aU, nullptr, 1U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    decoded = 0x77U;
    const uint8_t two[2]{1U, 2U};
    CHECK(uasset_byte_value_decode(two, sizeof(two), &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          decoded == 0x77U);
    CHECK(uasset_byte_value_decode(two, 1U, &decoded, nullptr) == UASSET_OK && decoded == 1U);
}

void test_enum_value_codec() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        if (!p)
            continue;
        uint8_t wire[8]{};
        const uasset_name_ref value{static_cast<int32_t>(GNameGamma), -3};
        uasset_error error{};
        CHECK(uasset_package_encode_name_value(p.get(), value, wire, sizeof(wire), nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        word(expected, GNameGamma, swapped);
        word(expected, static_cast<uint32_t>(-3), swapped);
        CHECK(std::memcmp(wire, expected.data(), expected.size()) == 0);
        uasset_name_ref decoded{};
        CHECK(uasset_package_decode_name_value(p.get(), wire, sizeof(wire), &decoded, nullptr) ==
              UASSET_OK);
        CHECK(decoded.index == static_cast<int32_t>(GNameGamma) && decoded.number == -3);

        uasset_name_ref untouched{9, 9};
        const uasset_name_ref missing{static_cast<int32_t>(GNameImport + 5U), 0};
        CHECK(uasset_package_encode_name_value(p.get(), missing, wire, sizeof(wire), &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_name_value(p.get(), wire, 7U, &untouched, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(untouched.index == 9 && untouched.number == 9);
    }
}

void test_byte_alias_codec() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        if (!p)
            continue;
        uint8_t wire[8]{};
        const uasset_name_ref value{static_cast<int32_t>(GNameAlpha), 7};
        CHECK(uasset_enum_value_encode(p.get(), value, wire, sizeof(wire), nullptr) == UASSET_OK);
        uasset_name_ref decoded{};
        CHECK(uasset_enum_value_decode(p.get(), wire, sizeof(wire), &decoded, nullptr) ==
              UASSET_OK);
        CHECK(decoded.index == static_cast<int32_t>(GNameAlpha) && decoded.number == 7);
        uasset_error error{};
        CHECK(uasset_enum_value_encode(p.get(), uasset_name_ref{999, 0}, wire, sizeof(wire),
                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_fstring_encode_view() {
    uasset_error error{};
    // Canonical empty form.
    uasset_fstring_view empty{};
    empty.form = UASSET_FSTRING_EMPTY;
    uint8_t* raw = nullptr;
    size_t size = 0;
    CHECK(uasset_fstring_encode_view(&empty, 0U, &raw, &size, nullptr) == UASSET_OK);
    Buffer empty_bytes(raw, uasset_buffer_release);
    CHECK(size == 4U && raw[0] == 0U && raw[1] == 0U && raw[2] == 0U && raw[3] == 0U);
    // Legacy ANSI empty form N == 1 with a single NUL byte.
    uasset_fstring_view legacy_ansi{};
    legacy_ansi.form = UASSET_FSTRING_ANSI;
    legacy_ansi.units = 0U;
    raw = nullptr;
    size = 0;
    CHECK(uasset_fstring_encode_view(&legacy_ansi, 0U, &raw, &size, nullptr) == UASSET_OK);
    Buffer legacy_ansi_bytes(raw, uasset_buffer_release);
    constexpr size_t GLegacyAnsiSize = 5U;
    CHECK(size == GLegacyAnsiSize && raw[0] == 1U && raw[1] == 0U && raw[2] == 0U && raw[3] == 0U &&
          raw[4] == 0U);
    // Legacy UTF-16 empty form N == -1 with a single zero code unit.
    uasset_fstring_view legacy_wide{};
    legacy_wide.form = UASSET_FSTRING_UTF16;
    raw = nullptr;
    size = 0;
    CHECK(uasset_fstring_encode_view(&legacy_wide, 0U, &raw, &size, nullptr) == UASSET_OK);
    Buffer legacy_wide_bytes(raw, uasset_buffer_release);
    (void)legacy_wide_bytes;
    const uint8_t expected_wide[] = {0xff, 0xff, 0xff, 0xff, 0x00, 0x00};
    CHECK(size == sizeof(expected_wide) &&
          std::memcmp(raw, expected_wide, sizeof(expected_wide)) == 0);
    // Non-empty ANSI and UTF-16 views in both byte orders.
    const uint8_t ascii[] = {'H', 'i'};
    uasset_fstring_view ansi{};
    ansi.form = UASSET_FSTRING_ANSI;
    ansi.units = sizeof(ascii);
    ansi.ansi = ascii;
    raw = nullptr;
    size = 0;
    CHECK(uasset_fstring_encode_view(&ansi, 1U, &raw, &size, nullptr) == UASSET_OK);
    Buffer ansi_bytes(raw, uasset_buffer_release);
    const uint8_t expected_ansi_be[] = {0x00, 0x00, 0x00, 0x03, 'H', 'i', 0x00};
    CHECK(size == sizeof(expected_ansi_be) &&
          std::memcmp(raw, expected_ansi_be, sizeof(expected_ansi_be)) == 0);
    const uint16_t wide[] = {'H', 0x03a9U};
    uasset_fstring_view utf16{};
    utf16.form = UASSET_FSTRING_UTF16;
    utf16.units = 2U;
    utf16.utf16 = wide;
    raw = nullptr;
    size = 0;
    CHECK(uasset_fstring_encode_view(&utf16, 0U, &raw, &size, nullptr) == UASSET_OK);
    Buffer wide_bytes(raw, uasset_buffer_release);
    const uint8_t expected_utf16_le[] = {0xfd, 0xff, 0xff, 0xff, 'H', 0x00, 0xa9, 0x03, 0x00, 0x00};
    CHECK(size == sizeof(expected_utf16_le) &&
          std::memcmp(raw, expected_utf16_le, sizeof(expected_utf16_le)) == 0);
    // Decoding the legacy ANSI empty preserves its form on view round-trip.
    uasset_fstring_value* decoded = nullptr;
    CHECK(uasset_fstring_decode(0U, legacy_ansi_bytes.get(), GLegacyAnsiSize, &decoded, nullptr) ==
              UASSET_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        uasset_fstring_view view{};
        CHECK(uasset_fstring_get_view(decoded, &view, nullptr) == UASSET_OK);
        CHECK(view.form == UASSET_FSTRING_ANSI && view.units == 0U);
        uasset_fstring_release(decoded);
    }
    // Zero-unit views with null pointers construct canonical EMPTY safely.
    for (const uint32_t form : {static_cast<uint32_t>(UASSET_FSTRING_ANSI),
                                static_cast<uint32_t>(UASSET_FSTRING_UTF16)}) {
        uasset_fstring_view zero_view{};
        zero_view.form = form;
        zero_view.units = 0U;
        uasset_fstring_value* created = nullptr;
        CHECK(uasset_fstring_create(&zero_view, &created, &error) == UASSET_OK &&
              created != nullptr);
        if (created != nullptr) {
            uint8_t* encoded = nullptr;
            size_t encoded_size = 0U;
            CHECK(uasset_fstring_encode(created, 1U, &encoded, &encoded_size, nullptr) ==
                  UASSET_OK);
            Buffer encoded_owner(encoded, uasset_buffer_release);
            CHECK(encoded_size == 4U && encoded[0] == 0U && encoded[1] == 0U && encoded[2] == 0U &&
                  encoded[3] == 0U);
            uasset_fstring_release(created);
        }
    }
    // Invalid views leave outputs unchanged.
    raw = reinterpret_cast<uint8_t*>(0x1);
    size = 0x55U;
    uasset_fstring_view bad{};
    bad.form = UASSET_FSTRING_EMPTY;
    bad.units = 1U;
    CHECK(uasset_fstring_encode_view(&bad, 0U, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 0x55U);
    uasset_fstring_view missing{};
    missing.form = UASSET_FSTRING_ANSI;
    missing.units = 1U;
    CHECK(uasset_fstring_encode_view(&missing, 0U, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1));
    CHECK(uasset_fstring_encode_view(&ansi, 2U, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_reference_and_lazy_annotation_encode() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        if (!p)
            continue;
        const int32_t indices[] = {0, -1, -2};
        for (int32_t index : indices) {
            uint8_t wire[4]{0xee, 0xee, 0xee, 0xee};
            CHECK(uasset_package_encode_reference_value(p.get(), index, wire, sizeof(wire),
                                                        nullptr) == UASSET_OK);
            std::vector<uint8_t> expected;
            word(expected, static_cast<uint32_t>(index), swapped);
            CHECK(std::memcmp(wire, expected.data(), 4U) == 0);
        }
        uint8_t bad[4]{0xaa, 0xbb, 0xcc, 0xdd};
        uasset_error error{};
        CHECK(uasset_package_encode_reference_value(p.get(), 1, bad, sizeof(bad), &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              bad[0] == 0xaa);
        CHECK(uasset_package_encode_reference_value(p.get(), -99, bad, sizeof(bad), &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_encode_reference_value(p.get(), 0, bad, 3U, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        // Absent lazy GUID annotation.
        uint8_t annotation[20]{};
        const uint32_t words[4]{0x11223344U, 0x55667788U, 0x99aabbccU, 0xddeeff00U};
        CHECK(uasset_package_encode_lazy_guid_annotation(p.get(), 0U, nullptr, annotation, 4U,
                                                         nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        word(expected, 0U, swapped);
        CHECK(std::memcmp(annotation, expected.data(), 4U) == 0);
        // Present GUID annotation.
        CHECK(uasset_package_encode_lazy_guid_annotation(p.get(), 1U, words, annotation, 20U,
                                                         nullptr) == UASSET_OK);
        expected.clear();
        word(expected, 1U, swapped);
        for (uint32_t value : words)
            word(expected, value, swapped);
        CHECK(expected.size() == 20U && std::memcmp(annotation, expected.data(), 20U) == 0);
        // Zero GUID, wrong size and invalid flag fail without writing.
        const uint32_t zero[4]{0U, 0U, 0U, 0U};
        CHECK(uasset_package_encode_lazy_guid_annotation(p.get(), 1U, zero, annotation, 20U,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_encode_lazy_guid_annotation(p.get(), 1U, words, annotation, 4U,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_encode_lazy_guid_annotation(p.get(), 2U, words, annotation, 20U,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}
} // namespace

int main() {
    test_archive_bool_encode();
    test_plain_byte_codec();
    test_enum_value_codec();
    test_byte_alias_codec();
    test_fstring_encode_view();
    test_reference_and_lazy_annotation_encode();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}

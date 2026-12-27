// SPDX-License-Identifier: MPL-2.0

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace {
using libuasset::BinaryReader;
using libuasset::BinaryWriter;
int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}
#define CHECK(expression) check((expression), #expression, __LINE__)
std::vector<std::uint8_t> make_bytes(std::initializer_list<unsigned int> values) {
    std::vector<std::uint8_t> out;
    out.reserve(values.size());
    for (unsigned int value : values) {
        out.push_back(static_cast<std::uint8_t>(value));
    }
    return out;
}

bool fstring_read_result(std::initializer_list<unsigned int> raw, std::size_t max_string_characters,
                         std::size_t max_characters) {
    const std::vector<std::uint8_t> bytes = make_bytes(raw);
    BinaryReader reader(bytes);
    libuasset::ParseLimits limits;
    limits.max_string_characters = max_string_characters;
    return reader.read_fstring(limits, max_characters).has_value();
}

bool fstring_read_default(std::initializer_list<unsigned int> raw) {
    return fstring_read_result(raw, libuasset::ParseLimits{}.max_string_characters, 0);
}

bool fstring_read_override(std::initializer_list<unsigned int> raw, std::size_t max_characters) {
    return fstring_read_result(raw, libuasset::ParseLimits{}.max_string_characters, max_characters);
}
void test_tv01_scalar_boolean_record() {
    BinaryWriter writer;
    writer.write_u16(0x1234U);
    writer.write_i32(-2);
    writer.write_bool32(true);
    const std::vector<std::uint8_t> expected =
        make_bytes({0x34, 0x12, 0xFE, 0xFF, 0xFF, 0xFF, 0x01, 0x00, 0x00, 0x00});
    CHECK(expected.size() == 10);
    CHECK(writer.bytes() == expected);
    BinaryReader reader(expected);
    std::uint16_t u16_value = 0;
    std::int32_t i32_value = 0;
    bool bool_value = false;
    CHECK(reader.read_u16(u16_value).has_value());
    CHECK(u16_value == 0x1234U);
    CHECK(reader.read_i32(i32_value).has_value());
    CHECK(i32_value == -2);
    CHECK(reader.read_bool32(bool_value).has_value());
    CHECK(bool_value);
    CHECK(reader.at_end());
    CHECK(reader.position() == 10U);
}
void test_tv02_strings_name_and_packed_int() {
    // FString "Hi" (ANSI).
    const std::vector<std::uint8_t> hi_ansi =
        make_bytes({0x03, 0x00, 0x00, 0x00, 0x48, 0x69, 0x00});
    CHECK(hi_ansi.size() == 7);
    {
        BinaryWriter writer;
        const libuasset::Status status = writer.write_fstring(libuasset::FString::from_ascii("Hi"));
        CHECK(status.has_value());
        CHECK(writer.bytes() == hi_ansi);
    }
    {
        BinaryReader reader(hi_ansi);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoding == libuasset::FString::Encoding::ansi);
            CHECK(!value->encoded_as_zero_length);
            CHECK(!value->is_legacy_empty_nul());
            CHECK(value->ansi == "Hi");
            CHECK(value->to_utf8() == "Hi");
            CHECK(libuasset::serialized_fstring_size(*value) == 7U);
        }
        CHECK(reader.at_end());
    }
    // FString UTF-16 for U+00E9 ("é").
    const std::vector<std::uint8_t> e_acute_utf16 =
        make_bytes({0xFE, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x00, 0x00});
    CHECK(e_acute_utf16.size() == 8);
    libuasset::FString wide_e;
    wide_e.encoding = libuasset::FString::Encoding::utf16;
    wide_e.encoded_as_zero_length = false;
    wide_e.utf16.push_back(static_cast<char16_t>(0x00E9U));
    {
        BinaryWriter writer;
        const libuasset::Status status = writer.write_fstring(wide_e);
        CHECK(status.has_value());
        CHECK(writer.bytes() == e_acute_utf16);
    }
    {
        BinaryReader reader(e_acute_utf16);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoding == libuasset::FString::Encoding::utf16);
            CHECK(!value->encoded_as_zero_length);
            CHECK(value->utf16.size() == 1U);
            if (value->utf16.size() == 1U) {
                CHECK(value->utf16[0] == static_cast<char16_t>(0x00E9U));
            }
            CHECK(value->to_utf8() == "\xC3\xA9");
            CHECK(libuasset::serialized_fstring_size(*value) == 8U);
        }
        CHECK(reader.at_end());
    }
    // FString canonical empty N == 0.
    const std::vector<std::uint8_t> empty_zero = make_bytes({0x00, 0x00, 0x00, 0x00});
    {
        BinaryWriter writer;
        CHECK(writer.write_fstring(libuasset::FString::empty()).has_value());
        CHECK(writer.bytes() == empty_zero);
    }
    {
        BinaryReader reader(empty_zero);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoded_as_zero_length);
            CHECK(value->is_semantically_empty());
            CHECK(!value->is_legacy_empty_nul());
            CHECK(libuasset::serialized_fstring_size(*value) == 4U);
        }
    }
    // FString legacy N == 1 empty string and writer preservation.
    const std::vector<std::uint8_t> empty_legacy = make_bytes({0x01, 0x00, 0x00, 0x00, 0x00});
    {
        BinaryReader reader(empty_legacy);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoding == libuasset::FString::Encoding::ansi);
            CHECK(!value->encoded_as_zero_length);
            CHECK(value->is_semantically_empty());
            CHECK(value->is_legacy_empty_nul());
            CHECK(libuasset::serialized_fstring_size(*value) == 5U);
            BinaryWriter writer;
            CHECK(writer.write_fstring(*value).has_value());
            CHECK(writer.bytes() == empty_legacy);
        }
    }
    // FString legacy wide empty N == -1 and writer preservation.
    const std::vector<std::uint8_t> empty_wide_legacy =
        make_bytes({0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00});
    {
        BinaryReader reader(empty_wide_legacy);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoding == libuasset::FString::Encoding::utf16);
            CHECK(!value->encoded_as_zero_length);
            CHECK(value->is_semantically_empty());
            CHECK(value->is_legacy_empty_nul());
            CHECK(libuasset::serialized_fstring_size(*value) == 6U);
            BinaryWriter writer;
            CHECK(writer.write_fstring(*value).has_value());
            CHECK(writer.bytes() == empty_wide_legacy);
        }
    }
    // FUtf8String and FAnsiString "Hi".
    const std::vector<std::uint8_t> compact_hi = make_bytes({0x02, 0x00, 0x00, 0x00, 0x48, 0x69});
    CHECK(compact_hi.size() == 6);
    {
        libuasset::FUtf8String utf8;
        utf8.bytes = "Hi";
        BinaryWriter writer;
        CHECK(writer.write_utf8_string(utf8).has_value());
        CHECK(writer.bytes() == compact_hi);
        BinaryReader reader(compact_hi);
        libuasset::ValueResult<libuasset::FUtf8String> read =
            reader.read_utf8_string(libuasset::ParseLimits{});
        CHECK(read.has_value());
        if (read) {
            CHECK(read->bytes == "Hi");
        }
        CHECK(reader.at_end());
    }
    {
        libuasset::FAnsiString ansi;
        ansi.bytes = "Hi";
        BinaryWriter writer;
        CHECK(writer.write_ansi_string(ansi).has_value());
        CHECK(writer.bytes() == compact_hi);
        BinaryReader reader(compact_hi);
        libuasset::ValueResult<libuasset::FAnsiString> read =
            reader.read_ansi_string(libuasset::ParseLimits{});
        CHECK(read.has_value());
        if (read) {
            CHECK(read->bytes == "Hi");
        }
        CHECK(reader.at_end());
    }
    // FName reference (5, 0).
    const std::vector<std::uint8_t> fname_5_0 =
        make_bytes({0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    {
        BinaryWriter writer;
        writer.write_name_ref(libuasset::NameRef{5, 0});
        CHECK(writer.bytes() == fname_5_0);
        BinaryReader reader(fname_5_0);
        libuasset::NameRef reference;
        CHECK(reader.read_name_ref(reference).has_value());
        CHECK(reference.index == 5);
        CHECK(reference.number == 0);
        CHECK(!reference.is_none_index());
        CHECK(reader.at_end());
    }
    // Packed integer 300 (0x12C).
    const std::vector<std::uint8_t> packed_300 = make_bytes({0x59, 0x04});
    {
        BinaryWriter writer;
        writer.write_packed_u32(300U);
        CHECK(writer.bytes() == packed_300);
    }
    {
        BinaryWriter writer;
        writer.write_packed_u64(300U);
        CHECK(writer.bytes() == packed_300);
    }
    {
        BinaryReader reader(packed_300);
        libuasset::ValueResult<std::uint32_t> value = reader.read_packed_u32();
        CHECK(value.has_value());
        if (value) {
            CHECK(*value == 300U);
        }
        CHECK(reader.at_end());
    }
    {
        BinaryReader reader(packed_300);
        libuasset::ValueResult<std::uint64_t> value = reader.read_packed_u64();
        CHECK(value.has_value());
        if (value) {
            CHECK(*value == 300U);
        }
        CHECK(reader.at_end());
    }
}
void test_tv03_guid() {
    const libuasset::Guid guid{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    const std::vector<std::uint8_t> expected =
        make_bytes({0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55, 0xCC, 0xBB, 0xAA, 0x99, 0x00,
                    0xFF, 0xEE, 0xDD});
    CHECK(expected.size() == 16);
    BinaryWriter writer;
    writer.write_guid(guid);
    CHECK(writer.bytes() == expected);
    BinaryReader reader(expected);
    libuasset::Guid read_guid;
    CHECK(reader.read_guid(read_guid).has_value());
    CHECK(read_guid == guid);
    CHECK(reader.at_end());
}
void test_fstring_rejections_and_limits() {
    // ANSI/UTF-16 non-NUL terminators, INT32_MIN, and truncated payloads.
    CHECK(!fstring_read_default({0x03, 0x00, 0x00, 0x00, 0x48, 0x69, 0x58}));
    CHECK(!fstring_read_default({0xFE, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x00, 0x01}));
    CHECK(!fstring_read_default({0x00, 0x00, 0x00, 0x80}));
    CHECK(!fstring_read_default({0x03, 0x00}));
    CHECK(!fstring_read_default({0x05, 0x00, 0x00, 0x00, 0x48, 0x69}));
    CHECK(!fstring_read_default({0xFE, 0xFF, 0xFF, 0xFF, 0xE9, 0x00}));

    // Configured ParseLimits bound.
    CHECK(fstring_read_result({0x03, 0x00, 0x00, 0x00, 0x48, 0x69, 0x00}, 3, 0));
    CHECK(!fstring_read_result({0x05, 0x00, 0x00, 0x00, 0x41, 0x42, 0x43, 0x44, 0x00}, 3, 0));

    // Explicit max_characters override for ANSI and UTF-16.
    CHECK(fstring_read_override({0x02, 0x00, 0x00, 0x00, 0x41, 0x00}, 1));
    CHECK(!fstring_read_override({0x03, 0x00, 0x00, 0x00, 0x41, 0x42, 0x00}, 1));
    CHECK(fstring_read_override({0xFE, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x00, 0x00}, 1));
    CHECK(!fstring_read_override({0xFD, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x41, 0x00, 0x00, 0x00}, 1));
}
void test_utf8_conversion_roundtrip() {
    libuasset::ValueResult<libuasset::FString> ansi = libuasset::FString::from_utf8("Hi");
    CHECK(ansi.has_value());
    if (ansi) {
        CHECK(ansi->encoding == libuasset::FString::Encoding::ansi);
        CHECK(ansi->ansi == "Hi");
        CHECK(ansi->to_utf8() == "Hi");
    }
    libuasset::ValueResult<libuasset::FString> wide = libuasset::FString::from_utf8("\xC3\xA9");
    CHECK(wide.has_value());
    if (wide) {
        CHECK(wide->encoding == libuasset::FString::Encoding::utf16);
        CHECK(wide->utf16.size() == 1U);
        CHECK(wide->to_utf8() == "\xC3\xA9");
        BinaryWriter writer;
        CHECK(writer.write_fstring(*wide).has_value());
        CHECK(writer.bytes() == make_bytes({0xFE, 0xFF, 0xFF, 0xFF, 0xE9, 0x00, 0x00, 0x00}));
    }
    libuasset::ValueResult<libuasset::FString> mixed = libuasset::FString::from_utf8("A\xC3\xA9"
                                                                                     "Z");
    CHECK(mixed.has_value());
    if (mixed) {
        CHECK(mixed->encoding == libuasset::FString::Encoding::utf16);
        CHECK(mixed->to_utf8() == "A\xC3\xA9Z");
    }
    libuasset::ValueResult<libuasset::FString> empty = libuasset::FString::from_utf8("");
    CHECK(empty.has_value());
    if (empty) {
        CHECK(empty->encoded_as_zero_length);
        CHECK(empty->is_semantically_empty());
    }
    // UTF-8 surrogate pair round-trip through UTF-16.
    const std::string emoji = "\xF0\x9F\x98\x80";
    libuasset::ValueResult<std::u16string> units = libuasset::utf8_to_utf16(emoji);
    CHECK(units.has_value());
    if (units) {
        CHECK(units->size() == 2U);
        if (units->size() == 2U) {
            CHECK((*units)[0] == static_cast<char16_t>(0xD83DU));
            CHECK((*units)[1] == static_cast<char16_t>(0xDE00U));
        }
        CHECK(libuasset::utf16_to_utf8(*units) == emoji);
    }
    CHECK(!libuasset::utf8_to_utf16("\xC0\x80").has_value());
    CHECK(!libuasset::utf8_to_utf16("\xE2\x82").has_value());
    CHECK(!libuasset::FString::from_utf8("\xC0\x80").has_value());
}
void test_byte_swapping() {
    {
        BinaryWriter writer(true);
        writer.write_u16(0x1234U);
        CHECK(writer.bytes() == make_bytes({0x12, 0x34}));
    }
    {
        BinaryWriter writer(true);
        writer.write_u32(0x11223344U);
        CHECK(writer.bytes() == make_bytes({0x11, 0x22, 0x33, 0x44}));
    }
    {
        BinaryWriter writer(true);
        writer.write_u64(0x0102030405060708ULL);
        CHECK(writer.bytes() == make_bytes({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}));
    }
    {
        const std::vector<std::uint8_t> bytes = make_bytes(
            {0x12, 0x34, 0x11, 0x22, 0x33, 0x44, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08});
        BinaryReader reader(bytes, true);
        std::uint16_t u16_value = 0;
        std::uint32_t u32_value = 0;
        std::uint64_t u64_value = 0;
        CHECK(reader.read_u16(u16_value).has_value());
        CHECK(u16_value == 0x1234U);
        CHECK(reader.read_u32(u32_value).has_value());
        CHECK(u32_value == 0x11223344U);
        CHECK(reader.read_u64(u64_value).has_value());
        CHECK(u64_value == 0x0102030405060708ULL);
        CHECK(reader.at_end());
    }
    {
        // Swapped writer/reader round-trip for signed scalars, floats, bool and GUID.
        const libuasset::Guid guid{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
        BinaryWriter writer(true);
        writer.write_i16(-1234);
        writer.write_i32(-123456);
        writer.write_f32(1.5F);
        writer.write_f64(-2.0);
        writer.write_bool32(true);
        writer.write_guid(guid);
        BinaryReader reader(writer.bytes(), true);
        std::int16_t i16_value = 0;
        std::int32_t i32_value = 0;
        float f32_value = 0.0F;
        double f64_value = 0.0;
        bool bool_value = false;
        libuasset::Guid guid_value;
        CHECK(reader.read_i16(i16_value).has_value());
        CHECK(i16_value == -1234);
        CHECK(reader.read_i32(i32_value).has_value());
        CHECK(i32_value == -123456);
        CHECK(reader.read_f32(f32_value).has_value());
        CHECK(f32_value == 1.5F);
        CHECK(reader.read_f64(f64_value).has_value());
        CHECK(f64_value == -2.0);
        CHECK(reader.read_bool32(bool_value).has_value());
        CHECK(bool_value);
        CHECK(reader.read_guid(guid_value).has_value());
        CHECK(guid_value == guid);
        CHECK(reader.at_end());
    }
    {
        // Raw byte payloads are never swapped.
        const std::vector<std::uint8_t> raw = make_bytes({0xDE, 0xAD, 0xBE, 0xEF});
        BinaryWriter writer(true);
        writer.write_bytes(raw);
        CHECK(writer.bytes() == raw);
        BinaryReader reader(raw, true);
        libuasset::ValueResult<std::span<const std::uint8_t>> span = reader.read_span(4);
        CHECK(span.has_value());
        if (span) {
            CHECK(span->size() == 4U);
            CHECK((*span)[0] == 0xDEU);
            CHECK((*span)[3] == 0xEFU);
        }
        CHECK(reader.at_end());
    }
    {
        // ANSI string payload bytes are not swapped; its int32 length is.
        BinaryWriter writer(true);
        CHECK(writer.write_fstring(libuasset::FString::from_ascii("Hi")).has_value());
        CHECK(writer.bytes() == make_bytes({0x00, 0x00, 0x00, 0x03, 0x48, 0x69, 0x00}));
        BinaryReader reader(writer.bytes(), true);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->ansi == "Hi");
        }
        CHECK(reader.at_end());
    }
    {
        // UTF-16 code units are swapped as 16-bit scalars.
        libuasset::FString wide_e;
        wide_e.encoding = libuasset::FString::Encoding::utf16;
        wide_e.encoded_as_zero_length = false;
        wide_e.utf16.push_back(static_cast<char16_t>(0x00E9U));
        BinaryWriter writer(true);
        CHECK(writer.write_fstring(wide_e).has_value());
        CHECK(writer.bytes() == make_bytes({0xFF, 0xFF, 0xFF, 0xFE, 0x00, 0xE9, 0x00, 0x00}));
        BinaryReader reader(writer.bytes(), true);
        libuasset::ValueResult<libuasset::FString> value =
            reader.read_fstring(libuasset::ParseLimits{});
        CHECK(value.has_value());
        if (value) {
            CHECK(value->encoding == libuasset::FString::Encoding::utf16);
            CHECK(value->utf16.size() == 1U);
            if (value->utf16.size() == 1U) {
                CHECK(value->utf16[0] == static_cast<char16_t>(0x00E9U));
            }
        }
        CHECK(reader.at_end());
    }
}
void test_bounds_seek_and_subreader() {
    const std::vector<std::uint8_t> data = make_bytes({10, 20, 30, 40, 50});
    BinaryReader reader(data);
    CHECK(reader.size() == 5U);
    CHECK(reader.position() == 0U);
    CHECK(reader.remaining() == 5U);
    CHECK(!reader.at_end());
    std::uint8_t byte = 0;
    CHECK(reader.read_u8(byte).has_value());
    CHECK(byte == 10U);
    CHECK(reader.position() == 1U);
    CHECK(reader.remaining() == 4U);
    CHECK(reader.seek(3).has_value());
    CHECK(reader.position() == 3U);
    CHECK(reader.skip(1).has_value());
    CHECK(reader.position() == 4U);
    CHECK(!reader.skip(2).has_value());
    CHECK(reader.position() == 4U);
    CHECK(!reader.seek(6).has_value());
    CHECK(reader.position() == 4U);
    CHECK(!reader.read_span(2).has_value());
    CHECK(reader.position() == 4U);
    CHECK(reader.seek(5).has_value());
    CHECK(reader.at_end());
    CHECK(!reader.read_u8(byte).has_value());
    CHECK(!reader.seek(6).has_value());
    // subreader advances parent and validates count.
    BinaryReader parent(data);
    CHECK(parent.skip(1).has_value());
    libuasset::ValueResult<libuasset::BinaryReader> sub = parent.subreader(3);
    CHECK(sub.has_value());
    if (sub) {
        CHECK(parent.position() == 4U);
        CHECK(sub->position() == 0U);
        CHECK(sub->size() == 3U);
        CHECK(!sub->byte_swapped());
        std::uint8_t first = 0;
        CHECK(sub->read_u8(first).has_value());
        CHECK(first == 20U);
        std::uint8_t second = 0;
        CHECK(sub->read_u8(second).has_value());
        CHECK(second == 30U);
    }
    CHECK(parent.position() == 4U);
    CHECK(!parent.subreader(2).has_value());
    CHECK(parent.position() == 4U);
    BinaryReader swapped_parent(data, true);
    libuasset::ValueResult<libuasset::BinaryReader> swapped_sub = swapped_parent.subreader(2);
    CHECK(swapped_sub.has_value());
    if (swapped_sub) {
        CHECK(swapped_sub->byte_swapped());
    }
    CHECK(swapped_parent.position() == 2U);
    // reader_at does not consume the parent cursor.
    BinaryReader original(data);
    libuasset::ValueResult<libuasset::BinaryReader> view = original.reader_at(2, 2);
    CHECK(view.has_value());
    if (view) {
        CHECK(view->size() == 2U);
        std::uint8_t first = 0;
        CHECK(view->read_u8(first).has_value());
        CHECK(first == 30U);
    }
    CHECK(original.position() == 0U);
    CHECK(!original.reader_at(4, 2).has_value());
    CHECK(!original.reader_at(6, 0).has_value());
}
void test_booleans_packed_and_guid_order() {
    {
        const std::vector<std::uint8_t> bytes = make_bytes({0x02, 0x00, 0x00, 0x00});
        BinaryReader invalid_bool32(bytes);
        bool value = false;
        CHECK(!invalid_bool32.read_bool32(value).has_value());
    }
    {
        const std::vector<std::uint8_t> bytes = make_bytes({0x00, 0x00, 0x00, 0x00});
        BinaryReader false_bool32(bytes);
        bool value = true;
        CHECK(false_bool32.read_bool32(value).has_value());
        CHECK(!value);
    }
    {
        const std::vector<std::uint8_t> bytes = make_bytes({0x02});
        BinaryReader invalid_bool8(bytes);
        bool value = false;
        CHECK(!invalid_bool8.read_bool8(value).has_value());
    }
    {
        const std::vector<std::uint8_t> bytes = make_bytes({0x01});
        BinaryReader true_bool8(bytes);
        bool value = false;
        CHECK(true_bool8.read_bool8(value).has_value());
        CHECK(value);
        BinaryWriter writer;
        writer.write_bool8(true);
        CHECK(writer.bytes() == bytes);
    }
    // Packed integer overflow beyond 64 bits and overlong encodings.
    {
        std::vector<std::uint8_t> bytes;
        for (int index = 0; index < 10; ++index) {
            bytes.push_back(0x01U); // continuation set, zero data group
        }
        BinaryReader reader(bytes);
        CHECK(!reader.read_packed_uint(10).has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        for (int index = 0; index < 9; ++index) {
            bytes.push_back(0x01U);
        }
        bytes.push_back(0x04U); // final group value 2 at shift 63 overflows
        BinaryReader reader(bytes);
        CHECK(!reader.read_packed_u64().has_value());
        BinaryReader second(bytes);
        CHECK(!second.read_packed_u32().has_value());
    }
    {
        BinaryWriter writer;
        writer.write_packed_u64(0x100000000ULL);
        BinaryReader reader(writer.bytes());
        CHECK(!reader.read_packed_u32().has_value());
        BinaryReader wide_reader(writer.bytes());
        libuasset::ValueResult<std::uint64_t> value = wide_reader.read_packed_u64();
        CHECK(value.has_value());
        if (value) {
            CHECK(*value == 0x100000000ULL);
        }
    }
    {
        BinaryWriter zero_writer;
        zero_writer.write_packed_u32(0U);
        CHECK(zero_writer.bytes() == make_bytes({0x00}));
        BinaryReader reader(zero_writer.bytes());
        libuasset::ValueResult<std::uint32_t> value = reader.read_packed_u32();
        CHECK(value.has_value());
        if (value) {
            CHECK(*value == 0U);
        }
    }
    {
        BinaryWriter max_writer;
        max_writer.write_packed_u64(std::numeric_limits<std::uint64_t>::max());
        CHECK(max_writer.bytes().size() == 10U);
        BinaryReader reader(max_writer.bytes());
        libuasset::ValueResult<std::uint64_t> value = reader.read_packed_u64();
        CHECK(value.has_value());
        if (value) {
            CHECK(*value == std::numeric_limits<std::uint64_t>::max());
        }
        CHECK(reader.at_end());
    }
    // GUID ordering compares A, B, C, D unsigned words in order.
    const libuasset::Guid zero{0, 0, 0, 0};
    const libuasset::Guid base{1, 2, 3, 4};
    const libuasset::Guid same{1, 2, 3, 4};
    const libuasset::Guid larger_d{1, 2, 3, 5};
    const libuasset::Guid larger_c{1, 2, 4, 0};
    const libuasset::Guid larger_b{1, 3, 0, 0};
    const libuasset::Guid larger_a{2, 0, 0, 0};
    const libuasset::Guid high{0xFFFFFFFFU, 0, 0, 0};
    CHECK(zero.is_zero());
    CHECK(!base.is_zero());
    CHECK(libuasset::compare_guid(base, same) == 0);
    CHECK(libuasset::compare_guid(base, larger_d) < 0);
    CHECK(libuasset::compare_guid(larger_d, base) > 0);
    CHECK(libuasset::compare_guid(base, larger_c) < 0);
    CHECK(libuasset::compare_guid(base, larger_b) < 0);
    CHECK(libuasset::compare_guid(base, larger_a) < 0);
    CHECK(libuasset::compare_guid(base, high) < 0);
    CHECK(libuasset::compare_guid(zero, base) < 0);
}
void test_engine_version_fields() {
    libuasset::EngineVersion version;
    CHECK(version.is_empty());
    CHECK(!version.is_licensee_build());
    version.major = 5;
    version.minor = 9;
    version.patch = 1;
    version.changelist = 0x8000002AU;
    version.branch = libuasset::FString::from_ascii("Main");
    CHECK(!version.is_empty());
    CHECK(version.is_licensee_build());
    CHECK(version.changelist_number() == 0x2AU);
    const std::vector<std::uint8_t> expected = make_bytes({
        0x05, 0x00, 0x09, 0x00, 0x01, 0x00, 0x2A, 0x00, 0x00, 0x80,
        0x05, 0x00, 0x00, 0x00, 0x4D, 0x61, 0x69, 0x6E, 0x00,
    });
    CHECK(expected.size() == 19U);
    BinaryWriter writer;
    writer.write_engine_version(version);
    CHECK(writer.bytes() == expected);
    BinaryReader reader(expected);
    libuasset::ValueResult<libuasset::EngineVersion> read =
        reader.read_engine_version(libuasset::ParseLimits{});
    CHECK(read.has_value());
    if (read) {
        CHECK(*read == version);
        CHECK(read->is_licensee_build());
        CHECK(read->changelist_number() == 0x2AU);
    }
    CHECK(reader.at_end());
    // Empty engine version has a 4-byte empty branch FString (14 bytes total).
    BinaryWriter empty_writer;
    empty_writer.write_engine_version(libuasset::EngineVersion{});
    CHECK(empty_writer.bytes().size() == 14U);
}
void test_tv09_scalar_direct_values() {
    {
        const std::vector<std::uint8_t> expected = make_bytes({0xFE, 0xFF, 0xFF, 0xFF});
        BinaryReader reader(expected);
        std::int32_t value = 0;
        CHECK(reader.read_i32(value).has_value());
        CHECK(value == -2);
        BinaryWriter writer;
        writer.write_i32(-2);
        CHECK(writer.bytes() == expected);
    }
    {
        const std::vector<std::uint8_t> expected =
            make_bytes({0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
        BinaryReader reader(expected);
        std::uint64_t value = 0;
        CHECK(reader.read_u64(value).has_value());
        CHECK(value == 1U);
        BinaryWriter writer;
        writer.write_u64(1U);
        CHECK(writer.bytes() == expected);
    }
    {
        const std::vector<std::uint8_t> expected = make_bytes({0x00, 0x00, 0xC0, 0x3F});
        BinaryReader reader(expected);
        float value = 0.0F;
        CHECK(reader.read_f32(value).has_value());
        CHECK(value == 1.5F);
        BinaryWriter writer;
        writer.write_f32(1.5F);
        CHECK(writer.bytes() == expected);
    }
    {
        const std::vector<std::uint8_t> expected =
            make_bytes({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0});
        BinaryReader reader(expected);
        double value = 0.0;
        CHECK(reader.read_f64(value).has_value());
        CHECK(value == -2.0);
        BinaryWriter writer;
        writer.write_f64(-2.0);
        CHECK(writer.bytes() == expected);
    }
    {
        const std::vector<std::uint8_t> expected = make_bytes({0xFF});
        BinaryReader reader(expected);
        std::uint8_t value = 0;
        CHECK(reader.read_u8(value).has_value());
        CHECK(value == 0xFFU);
        BinaryWriter writer;
        writer.write_u8(0xFFU);
        CHECK(writer.bytes() == expected);
    }
    {
        // Direct/nested bool is a single byte, not a 4-byte archive bool.
        const std::vector<std::uint8_t> expected = make_bytes({0x01});
        BinaryReader reader(expected);
        bool value = false;
        CHECK(reader.read_bool8(value).has_value());
        CHECK(value);
        BinaryWriter writer;
        writer.write_bool8(true);
        CHECK(writer.bytes() == expected);
    }
    {
        // Enum value is a serialized FName reference, not a raw integer.
        const std::vector<std::uint8_t> expected =
            make_bytes({0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
        BinaryReader reader(expected);
        libuasset::NameRef reference;
        CHECK(reader.read_name_ref(reference).has_value());
        CHECK(reference.index == 20);
        CHECK(reference.number == 0);
        BinaryWriter writer;
        writer.write_name_ref(libuasset::NameRef{20, 0});
        CHECK(writer.bytes() == expected);
    }
    {
        // Array of two ints: int32 count followed by two int32 elements.
        const std::vector<std::uint8_t> expected = make_bytes({
            0x02,
            0x00,
            0x00,
            0x00,
            0x01,
            0x00,
            0x00,
            0x00,
            0x02,
            0x00,
            0x00,
            0x00,
        });
        BinaryReader reader(expected);
        std::int32_t count = 0;
        CHECK(reader.read_i32(count).has_value());
        CHECK(count == 2);
        for (std::int32_t index = 0; index < count; ++index) {
            std::int32_t element = 0;
            CHECK(reader.read_i32(element).has_value());
            CHECK(element == index + 1);
        }
        CHECK(reader.at_end());
        BinaryWriter writer;
        writer.write_i32(2);
        writer.write_i32(1);
        writer.write_i32(2);
        CHECK(writer.bytes() == expected);
    }
}
} // namespace
int main() {
    test_tv01_scalar_boolean_record();
    test_tv02_strings_name_and_packed_int();
    test_tv03_guid();
    test_fstring_rejections_and_limits();
    test_utf8_conversion_roundtrip();
    test_byte_swapping();
    test_bounds_seek_and_subreader();
    test_booleans_packed_and_guid_order();
    test_engine_version_fields();
    test_tv09_scalar_direct_values();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.binary\n";
        return 0;
    }
    std::cerr << GFailures << " binary primitive check(s) failed\n";
    return 1;
}

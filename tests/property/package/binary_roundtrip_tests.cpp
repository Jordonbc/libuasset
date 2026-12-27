// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <rapidcheck.h>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace {

void append_utf8_code_point(std::string& out, std::uint32_t code_point) {
    if (code_point <= 0x7FU) {
        out.push_back(static_cast<char>(code_point));
    } else if (code_point <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (code_point >> 6)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    } else if (code_point <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (code_point >> 12)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (code_point >> 18)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 12) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    }
}

std::string generate_valid_utf8_string() {
    const bool ascii_only = *rc::gen::arbitrary<bool>().as("ascii utf8 string");
    const std::vector<std::uint32_t> code_points =
        *rc::gen::resize(12, rc::gen::arbitrary<std::vector<std::uint32_t>>()).as("utf8 points");
    std::string text;
    for (std::uint32_t raw : code_points) {
        std::uint32_t code_point = 0;
        if (ascii_only) {
            code_point = 0x20U + (raw % 0x5FU);
        } else {
            switch (raw % 3U) {
            case 0U:
                code_point = 0x80U + ((raw / 3U) % (0x800U - 0x80U));
                break;
            case 1U:
                code_point = 0x800U + ((raw / 3U) % (0xD800U - 0x800U));
                break;
            default:
                code_point = 0x10000U + ((raw / 3U) % (0x110000U - 0x10000U));
                break;
            }
        }
        append_utf8_code_point(text, code_point);
    }
    return text;
}

} // namespace

int main() {
    const bool passed = rc::check(
        "property.binary_roundtrip: BinaryWriter/BinaryReader preserve scalar and string values",
        [] {
            const std::uint8_t u8 = *rc::gen::arbitrary<std::uint8_t>().as("u8");
            const std::int8_t i8 = *rc::gen::arbitrary<std::int8_t>().as("i8");
            const std::uint16_t u16 = *rc::gen::arbitrary<std::uint16_t>().as("u16");
            const std::int16_t i16 = *rc::gen::arbitrary<std::int16_t>().as("i16");
            const std::uint32_t u32 = *rc::gen::arbitrary<std::uint32_t>().as("u32");
            const std::int32_t i32 = *rc::gen::arbitrary<std::int32_t>().as("i32");
            const std::uint64_t u64 = *rc::gen::arbitrary<std::uint64_t>().as("u64");
            const std::int64_t i64 = *rc::gen::arbitrary<std::int64_t>().as("i64");
            const std::uint32_t f32_bits = *rc::gen::arbitrary<std::uint32_t>().as("f32 bits");
            const std::uint64_t f64_bits = *rc::gen::arbitrary<std::uint64_t>().as("f64 bits");
            const float f32 = std::bit_cast<float>(f32_bits);
            const double f64 = std::bit_cast<double>(f64_bits);
            const bool bool8 = *rc::gen::arbitrary<bool>().as("bool8");
            const bool bool32 = *rc::gen::arbitrary<bool>().as("bool32");
            const bool byte_swapped = *rc::gen::arbitrary<bool>().as("byte swapped");
            const libuasset::Guid guid{*rc::gen::arbitrary<std::uint32_t>().as("guid a"),
                                       *rc::gen::arbitrary<std::uint32_t>().as("guid b"),
                                       *rc::gen::arbitrary<std::uint32_t>().as("guid c"),
                                       *rc::gen::arbitrary<std::uint32_t>().as("guid d")};
            const libuasset::NameRef name_ref{
                *rc::gen::arbitrary<std::int32_t>().as("name index"),
                *rc::gen::arbitrary<std::int32_t>().as("name number")};

            const std::string utf8_text = generate_valid_utf8_string();
            const libuasset::ValueResult<libuasset::FString> parsed_fstring =
                libuasset::FString::from_utf8(utf8_text);
            RC_PRE(parsed_fstring.has_value());
            const libuasset::FString fstring = *parsed_fstring;
            RC_ASSERT(fstring.to_utf8() == utf8_text);

            const std::string branch_text = generate_valid_utf8_string();
            const libuasset::ValueResult<libuasset::FString> parsed_branch =
                libuasset::FString::from_utf8(branch_text);
            RC_PRE(parsed_branch.has_value());
            RC_ASSERT(parsed_branch->to_utf8() == branch_text);

            libuasset::EngineVersion engine_version;
            engine_version.major = *rc::gen::arbitrary<std::uint16_t>().as("major");
            engine_version.minor = *rc::gen::arbitrary<std::uint16_t>().as("minor");
            engine_version.patch = *rc::gen::arbitrary<std::uint16_t>().as("patch");
            engine_version.changelist = *rc::gen::arbitrary<std::uint32_t>().as("changelist");
            engine_version.branch = *parsed_branch;

            const std::string raw_utf8 =
                *rc::gen::resize(24, rc::gen::string<std::string>()).as("raw utf8 bytes");
            const std::string raw_ansi =
                *rc::gen::resize(24, rc::gen::string<std::string>()).as("raw ansi bytes");
            const libuasset::FUtf8String utf8_string{raw_utf8};
            const libuasset::FAnsiString ansi_string{raw_ansi};
            const std::uint32_t packed32 = *rc::gen::arbitrary<std::uint32_t>().as("packed u32");
            const std::uint64_t packed64 = *rc::gen::arbitrary<std::uint64_t>().as("packed u64");

            libuasset::BinaryWriter writer(byte_swapped);
            writer.write_u8(u8);
            writer.write_i8(i8);
            writer.write_u16(u16);
            writer.write_i16(i16);
            writer.write_u32(u32);
            writer.write_i32(i32);
            writer.write_u64(u64);
            writer.write_i64(i64);
            writer.write_f32(f32);
            writer.write_f64(f64);
            writer.write_bool8(bool8);
            writer.write_bool32(bool32);
            writer.write_guid(guid);
            writer.write_name_ref(name_ref);
            writer.write_engine_version(engine_version);
            RC_ASSERT(writer.write_fstring(fstring).has_value());
            RC_ASSERT(writer.write_utf8_string(utf8_string).has_value());
            RC_ASSERT(writer.write_ansi_string(ansi_string).has_value());
            writer.write_packed_u32(packed32);
            writer.write_packed_u64(packed64);

            libuasset::BinaryReader reader(writer.bytes(), byte_swapped);
            std::uint8_t read_u8 = 0;
            std::int8_t read_i8 = 0;
            std::uint16_t read_u16 = 0;
            std::int16_t read_i16 = 0;
            std::uint32_t read_u32 = 0;
            std::int32_t read_i32 = 0;
            std::uint64_t read_u64 = 0;
            std::int64_t read_i64 = 0;
            float read_f32 = 0.0F;
            double read_f64 = 0.0;
            bool read_bool8 = false;
            bool read_bool32 = false;
            libuasset::Guid read_guid;
            libuasset::NameRef read_name_ref;

            RC_ASSERT(reader.read_u8(read_u8).has_value());
            RC_ASSERT(reader.read_i8(read_i8).has_value());
            RC_ASSERT(reader.read_u16(read_u16).has_value());
            RC_ASSERT(reader.read_i16(read_i16).has_value());
            RC_ASSERT(reader.read_u32(read_u32).has_value());
            RC_ASSERT(reader.read_i32(read_i32).has_value());
            RC_ASSERT(reader.read_u64(read_u64).has_value());
            RC_ASSERT(reader.read_i64(read_i64).has_value());
            RC_ASSERT(reader.read_f32(read_f32).has_value());
            RC_ASSERT(reader.read_f64(read_f64).has_value());
            RC_ASSERT(reader.read_bool8(read_bool8).has_value());
            RC_ASSERT(reader.read_bool32(read_bool32).has_value());
            RC_ASSERT(reader.read_guid(read_guid).has_value());
            RC_ASSERT(reader.read_name_ref(read_name_ref).has_value());

            const libuasset::ParseLimits limits;
            const libuasset::ValueResult<libuasset::EngineVersion> read_version =
                reader.read_engine_version(limits);
            RC_ASSERT(read_version.has_value());
            const libuasset::ValueResult<libuasset::FString> read_fstring =
                reader.read_fstring(limits);
            RC_ASSERT(read_fstring.has_value());
            const libuasset::ValueResult<libuasset::FUtf8String> read_utf8 =
                reader.read_utf8_string(limits);
            RC_ASSERT(read_utf8.has_value());
            const libuasset::ValueResult<libuasset::FAnsiString> read_ansi =
                reader.read_ansi_string(limits);
            RC_ASSERT(read_ansi.has_value());
            const libuasset::ValueResult<std::uint32_t> read_packed32 = reader.read_packed_u32();
            RC_ASSERT(read_packed32.has_value());
            const libuasset::ValueResult<std::uint64_t> read_packed64 = reader.read_packed_u64();
            RC_ASSERT(read_packed64.has_value());

            RC_ASSERT(read_u8 == u8);
            RC_ASSERT(read_i8 == i8);
            RC_ASSERT(read_u16 == u16);
            RC_ASSERT(read_i16 == i16);
            RC_ASSERT(read_u32 == u32);
            RC_ASSERT(read_i32 == i32);
            RC_ASSERT(read_u64 == u64);
            RC_ASSERT(read_i64 == i64);
            RC_ASSERT(std::bit_cast<std::uint32_t>(read_f32) == f32_bits);
            RC_ASSERT(std::bit_cast<std::uint64_t>(read_f64) == f64_bits);
            RC_ASSERT(read_bool8 == bool8);
            RC_ASSERT(read_bool32 == bool32);
            RC_ASSERT(read_guid == guid);
            RC_ASSERT(read_name_ref == name_ref);
            RC_ASSERT(*read_version == engine_version);
            RC_ASSERT(*read_fstring == fstring);
            RC_ASSERT(*read_utf8 == utf8_string);
            RC_ASSERT(*read_ansi == ansi_string);
            RC_ASSERT(*read_packed32 == packed32);
            RC_ASSERT(*read_packed64 == packed64);
            RC_ASSERT(reader.at_end());
            RC_ASSERT(reader.position() == writer.size());

            libuasset::BinaryWriter reserialized(byte_swapped);
            reserialized.write_u8(read_u8);
            reserialized.write_i8(read_i8);
            reserialized.write_u16(read_u16);
            reserialized.write_i16(read_i16);
            reserialized.write_u32(read_u32);
            reserialized.write_i32(read_i32);
            reserialized.write_u64(read_u64);
            reserialized.write_i64(read_i64);
            reserialized.write_f32(read_f32);
            reserialized.write_f64(read_f64);
            reserialized.write_bool8(read_bool8);
            reserialized.write_bool32(read_bool32);
            reserialized.write_guid(read_guid);
            reserialized.write_name_ref(read_name_ref);
            reserialized.write_engine_version(*read_version);
            RC_ASSERT(reserialized.write_fstring(*read_fstring).has_value());
            RC_ASSERT(reserialized.write_utf8_string(*read_utf8).has_value());
            RC_ASSERT(reserialized.write_ansi_string(*read_ansi).has_value());
            reserialized.write_packed_u32(*read_packed32);
            reserialized.write_packed_u64(*read_packed64);
            RC_ASSERT(reserialized.bytes() == writer.bytes());

            libuasset::BinaryWriter little16(false);
            little16.write_u16(u16);
            libuasset::BinaryWriter swapped16(true);
            swapped16.write_u16(u16);
            std::vector<std::uint8_t> swapped16_bytes = swapped16.bytes();
            std::reverse(swapped16_bytes.begin(), swapped16_bytes.end());
            RC_ASSERT(little16.bytes() == swapped16_bytes);

            libuasset::BinaryWriter little32(false);
            little32.write_u32(u32);
            libuasset::BinaryWriter swapped32(true);
            swapped32.write_u32(u32);
            std::vector<std::uint8_t> swapped32_bytes = swapped32.bytes();
            std::reverse(swapped32_bytes.begin(), swapped32_bytes.end());
            RC_ASSERT(little32.bytes() == swapped32_bytes);

            libuasset::BinaryWriter little64(false);
            little64.write_u64(u64);
            libuasset::BinaryWriter swapped64(true);
            swapped64.write_u64(u64);
            std::vector<std::uint8_t> swapped64_bytes = swapped64.bytes();
            std::reverse(swapped64_bytes.begin(), swapped64_bytes.end());
            RC_ASSERT(little64.bytes() == swapped64_bytes);

            for (std::size_t cut = 0; cut < 4; ++cut) {
                libuasset::BinaryWriter truncated_source(false);
                truncated_source.write_u32(u32);
                std::vector<std::uint8_t> truncated = truncated_source.bytes();
                truncated.resize(cut);
                libuasset::BinaryReader truncated_reader(truncated, false);
                std::uint32_t discarded = 0;
                RC_ASSERT(!truncated_reader.read_u32(discarded).has_value());
            }

            libuasset::BinaryWriter fstring_source(false);
            RC_ASSERT(
                fstring_source.write_fstring(libuasset::FString::from_ascii("abc")).has_value());
            std::vector<std::uint8_t> missing_nul = fstring_source.bytes();
            missing_nul.pop_back();
            libuasset::BinaryReader missing_nul_reader(missing_nul, false);
            RC_ASSERT(!missing_nul_reader.read_fstring(limits).has_value());

            std::vector<std::uint8_t> fstring_header_only = fstring_source.bytes();
            fstring_header_only.resize(2);
            libuasset::BinaryReader short_fstring_reader(fstring_header_only, false);
            RC_ASSERT(!short_fstring_reader.read_fstring(limits).has_value());

            libuasset::BinaryWriter bad_bool32_source(false);
            bad_bool32_source.write_u32(2U);
            libuasset::BinaryReader bad_bool32_reader(bad_bool32_source.bytes(), false);
            bool discarded_bool = false;
            RC_ASSERT(!bad_bool32_reader.read_bool32(discarded_bool).has_value());

            libuasset::BinaryWriter truncated_packed_source(false);
            truncated_packed_source.write_u8(1U);
            libuasset::BinaryReader truncated_packed_reader(truncated_packed_source.bytes(), false);
            RC_ASSERT(!truncated_packed_reader.read_packed_u32().has_value());
        });
    return passed ? 0 : 1;
}

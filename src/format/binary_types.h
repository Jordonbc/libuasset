// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"

namespace libuasset {

/**
 * Unreal FString preserving its serialized representation.
 *
 * FString binary representation from Specifications/01-Binary-Encoding.md
 * section 4.1. The representation distinguishes ANSI and UTF-16 forms and the
 * legacy single-NUL empty form so an unmodified string can be re-emitted
 * byte-for-byte. UTF-16 storage preserves every on-wire unit (including units
 * after a legacy U+FFFF terminator), while to_utf8() stops decoding at U+FFFF
 * per the legacy Windows formatting workaround.
 */
struct FString {
    /**
     * Storage encoding of the string payload.
     */
    enum class Encoding {
        /** ANSI (or UTF-8-compatible) single-byte payload. */
        ansi,
        /** UTF-16 code-unit payload. */
        utf16,
    };

    /** Active storage encoding. */
    Encoding encoding = Encoding::ansi;
    /** True when serialized as just an int32 length of 0. */
    bool encoded_as_zero_length = true;
    /** ANSI payload bytes (used when encoding is ansi). */
    std::string ansi;
    /** UTF-16 payload units without the NUL terminator (used when utf16). */
    std::u16string utf16;

    /** Returns true when encoding is utf16. */
    bool is_wide() const noexcept {
        return encoding == Encoding::utf16;
    }
    /** Returns true when the payload contains no characters. */
    bool is_semantically_empty() const noexcept;
    /** Returns true for the legacy encoded as a single NUL terminator. */
    bool is_legacy_empty_nul() const noexcept {
        return !encoded_as_zero_length && is_semantically_empty();
    }
    /** Converts the payload to UTF-8. */
    std::string to_utf8() const;
    /** Returns the payload length in stored character units. */
    std::size_t stored_character_units() const noexcept;

    /** Returns a zero-length encoded empty ANSI string. */
    static FString empty();
    /**
     * Constructs an ANSI string from raw ASCII/ANSI bytes.
     *
     * @param text Bytes copied verbatim into the ANSI payload.
     */
    static FString from_ascii(std::string_view text);
    /**
     * Constructs an FString from UTF-8, selecting ANSI when pure ASCII.
     *
     * @param text UTF-8 input.
     * @return FString or malformed_structure Error for invalid UTF-8.
     */
    static ValueResult<FString> from_utf8(std::string_view text);

    friend bool operator==(const FString& left, const FString& right) = default;
};

/**
 * FUtf8String from Specifications/01-Binary-Encoding.md section 4.2: int32
 * byte count followed by that many UTF-8 bytes with no NUL terminator.
 */
struct FUtf8String {
    /** Raw UTF-8 payload bytes without a terminator. */
    std::string bytes;

    friend bool operator==(const FUtf8String& left, const FUtf8String& right) = default;
};

/**
 * FAnsiString shares the non-TCHAR compact string serializer with
 * FUtf8String (Specifications/12-Property-Types/Strings-And-Names.md).
 */
struct FAnsiString {
    /** Raw ANSI payload bytes without a terminator. */
    std::string bytes;

    friend bool operator==(const FAnsiString& left, const FAnsiString& right) = default;
};

/**
 * In-package FName reference: (NameIndex, Number), 8 bytes.
 */
struct NameRef {
    /** Zero-based name table index. */
    std::int32_t index = 0;
    /** FName number suffix; zero for an unsuffixed name. */
    std::int32_t number = 0;

    /** Returns true when the reference is (index 0, number 0). */
    bool is_none_index() const noexcept {
        return index == 0 && number == 0;
    }

    friend bool operator==(const NameRef& left, const NameRef& right) = default;
};

/**
 * FGuid: four little-endian uint32 words A, B, C, D.
 */
struct Guid {
    /** First 32-bit word. */
    std::uint32_t a = 0;
    /** Second 32-bit word. */
    std::uint32_t b = 0;
    /** Third 32-bit word. */
    std::uint32_t c = 0;
    /** Fourth 32-bit word. */
    std::uint32_t d = 0;

    /** Returns true when all four words are zero. */
    bool is_zero() const noexcept {
        return a == 0 && b == 0 && c == 0 && d == 0;
    }
    /** Formats the GUID as AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE. */
    std::string to_string() const;

    friend bool operator==(const Guid& left, const Guid& right) = default;
};

/**
 * Lexicographically compares GUIDs by words A, B, C, D.
 *
 * @param left First GUID.
 * @param right Second GUID.
 * @return Negative, zero, or positive when left precedes, equals, or follows right.
 */
int compare_guid(const Guid& left, const Guid& right) noexcept;

/**
 * FEngineVersion: uint16 Major, Minor, Patch; uint32 Changelist; FString Branch.
 */
struct EngineVersion {
    /** Major version. */
    std::uint16_t major = 0;
    /** Minor version. */
    std::uint16_t minor = 0;
    /** Patch version. */
    std::uint16_t patch = 0;
    /** Changelist number with optional licensee flag in the high bit. */
    std::uint32_t changelist = 0;
    /** Branch name string. */
    FString branch;

    /** Returns true when all numeric fields are zero and branch is empty. */
    bool is_empty() const noexcept;
    /** Returns true when the high changelist bit marks a licensee build. */
    bool is_licensee_build() const noexcept {
        static constexpr std::uint32_t kLicenseeFlagBit = 0x80000000U;
        return (changelist & kLicenseeFlagBit) != 0;
    }
    /** Returns changelist without the licensee flag bit. */
    std::uint32_t changelist_number() const noexcept {
        static constexpr std::uint32_t kChangelistMask = 0x7FFFFFFFU;
        return changelist & kChangelistMask;
    }

    friend bool operator==(const EngineVersion& left, const EngineVersion& right) = default;
};

/**
 * Returns the serialized byte size of an FString in its current encoding.
 */
std::size_t serialized_fstring_size(const FString& value) noexcept;
/**
 * Decodes UTF-16 code units to UTF-8, replacing unpaired surrogates and
 * stopping at U+FFFF legacy terminators.
 *
 * @param units UTF-16 code units without trailing NUL.
 * @return UTF-8 text.
 */
std::string utf16_to_utf8(std::u16string_view units);
/**
 * Encodes UTF-8 text to UTF-16 code units.
 *
 * @param bytes UTF-8 input.
 * @return UTF-16 code units or malformed_structure Error for invalid UTF-8.
 */
ValueResult<std::u16string> utf8_to_utf16(std::string_view bytes);
/**
 * Returns true when every byte is below 0x80 (pure ASCII/ANSI).
 *
 * @param bytes Input bytes to test.
 */
bool is_pure_ansi(std::string_view bytes) noexcept;

} // namespace libuasset

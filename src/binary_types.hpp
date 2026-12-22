#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "error.hpp"

namespace libuasset {

// FString binary representation from Specifications/01-Binary-Encoding.md
// section 4.1. The representation distinguishes ANSI and UTF-16 forms and the
// legacy single-NUL empty form so an unmodified string can be re-emitted
// byte-for-byte.
struct FString {
    enum class Encoding {
        ansi,
        utf16,
    };

    Encoding encoding = Encoding::ansi;
    bool encoded_as_zero_length = true;
    std::string ansi;
    std::u16string utf16;

    bool is_wide() const noexcept { return encoding == Encoding::utf16; }
    bool is_semantically_empty() const noexcept;
    bool is_legacy_empty_nul() const noexcept {
        return !encoded_as_zero_length && is_semantically_empty();
    }
    std::string to_utf8() const;
    std::size_t stored_character_units() const noexcept;

    static FString empty();
    static FString from_ascii(std::string_view text);
    static ValueResult<FString> from_utf8(std::string_view text);

    friend bool operator==(const FString& left, const FString& right) = default;
};

// FUtf8String from Specifications/01-Binary-Encoding.md section 4.2: int32
// byte count followed by that many UTF-8 bytes with no NUL terminator.
struct FUtf8String {
    std::string bytes;

    friend bool operator==(const FUtf8String& left, const FUtf8String& right) = default;
};

// FAnsiString shares the non-TCHAR compact string serializer with
// FUtf8String (Specifications/12-Property-Types/Strings-And-Names.md).
struct FAnsiString {
    std::string bytes;

    friend bool operator==(const FAnsiString& left, const FAnsiString& right) = default;
};

// In-package FName reference: (NameIndex, Number), 8 bytes.
struct NameRef {
    std::int32_t index = 0;
    std::int32_t number = 0;

    bool is_none_index() const noexcept { return index == 0 && number == 0; }

    friend bool operator==(const NameRef& left, const NameRef& right) = default;
};

// FGuid: four little-endian uint32 words A, B, C, D.
struct Guid {
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t c = 0;
    std::uint32_t d = 0;

    bool is_zero() const noexcept { return a == 0 && b == 0 && c == 0 && d == 0; }
    std::string to_string() const;

    friend bool operator==(const Guid& left, const Guid& right) = default;
};

int compare_guid(const Guid& left, const Guid& right) noexcept;

// FEngineVersion: uint16 Major, Minor, Patch; uint32 Changelist; FString Branch.
struct EngineVersion {
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint16_t patch = 0;
    std::uint32_t changelist = 0;
    FString branch;

    bool is_empty() const noexcept;
    bool is_licensee_build() const noexcept { return (changelist & 0x80000000U) != 0; }
    std::uint32_t changelist_number() const noexcept { return changelist & 0x7FFFFFFFU; }

    friend bool operator==(const EngineVersion& left, const EngineVersion& right) = default;
};

std::size_t serialized_fstring_size(const FString& value) noexcept;
std::string utf16_to_utf8(std::u16string_view units);
ValueResult<std::u16string> utf8_to_utf16(std::string_view bytes);
bool is_pure_ansi(std::string_view bytes) noexcept;

} // namespace libuasset

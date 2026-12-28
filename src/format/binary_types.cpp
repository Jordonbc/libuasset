// SPDX-License-Identifier: MPL-2.0

#include "format/binary_types.h"

#include <cstddef>
#include <limits>

namespace libuasset {

namespace {

constexpr std::uint32_t GMaxOneByteCodePoint = 0x7FU;
constexpr std::uint32_t GMaxTwoByteCodePoint = 0x7FFU;
constexpr std::uint32_t GMaxThreeByteCodePoint = 0xFFFFU;
constexpr std::uint32_t GMaxUnicodeCodePoint = 0x10FFFFU;
constexpr std::uint32_t GAsciiUpperBound = 0x80U;
constexpr std::uint32_t GMinTwoByteCodePoint = 0x80U;
constexpr std::uint32_t GMinThreeByteCodePoint = 0x800U;
constexpr std::uint32_t GAstralPlaneBase = 0x10000U;
constexpr std::uint32_t GReplacementCharacter = 0xFFFDU;
constexpr std::uint32_t GLegacyUtf16Terminator = 0xFFFFU;

constexpr std::uint16_t GHighSurrogateMin = 0xD800U;
constexpr std::uint16_t GHighSurrogateMax = 0xDBFFU;
constexpr std::uint16_t GLowSurrogateMin = 0xDC00U;
constexpr std::uint16_t GLowSurrogateMax = 0xDFFFU;

constexpr std::uint32_t GUtf8ContinuationPrefix = 0x80U;
constexpr std::uint32_t GUtf8ContinuationMask = 0xC0U;
constexpr std::uint32_t GUtf8ContinuationPayloadMask = 0x3FU;
constexpr std::uint32_t GUtf8TwoBytePrefix = 0xC0U;
constexpr std::uint32_t GUtf8TwoByteLeadingMask = 0xE0U;
constexpr std::uint32_t GUtf8TwoBytePayloadMask = 0x1FU;
constexpr std::uint32_t GUtf8ThreeBytePrefix = 0xE0U;
constexpr std::uint32_t GUtf8ThreeByteLeadingMask = 0xF0U;
constexpr std::uint32_t GUtf8ThreeBytePayloadMask = 0x0FU;
constexpr std::uint32_t GUtf8FourBytePrefix = 0xF0U;
constexpr std::uint32_t GUtf8FourByteLeadingMask = 0xF8U;
constexpr std::uint32_t GUtf8FourBytePayloadMask = 0x07U;
constexpr unsigned GUtf8ContinuationBits = 6U;
constexpr std::size_t GUtf8TwoByteExtraBytes = 1U;
constexpr std::size_t GUtf8ThreeByteExtraBytes = 2U;
constexpr std::size_t GUtf8FourByteExtraBytes = 3U;
constexpr std::uint32_t GSurrogateShift = 10U;
constexpr std::uint32_t GSurrogatePayloadMask = 0x3FFU;

constexpr std::size_t GFstringLengthPrefixSize = 4U;
constexpr std::size_t GAnsiTerminatorSize = 1U;
constexpr std::size_t GUtf16CodeUnitSize = 2U;

constexpr std::size_t GGuidFormattedLength = 36U;
constexpr int GHexDigitBits = 4;
constexpr int GHexDigitMask = 0xF;
constexpr int GWideFieldNibbles = 8;
constexpr int GNarrowFieldNibbles = 4;
constexpr unsigned GGuidWordHighShift = 16U;
constexpr std::uint32_t GGuidLowWordMask = 0xFFFFU;

void append_utf8_code_point(std::string& out, std::uint32_t code_point) {
    if (code_point <= GMaxOneByteCodePoint) {
        out.push_back(static_cast<char>(code_point));
    } else if (code_point <= GMaxTwoByteCodePoint) {
        out.push_back(
            static_cast<char>(GUtf8TwoBytePrefix | (code_point >> GUtf8ContinuationBits)));
        out.push_back(static_cast<char>(GUtf8ContinuationPrefix |
                                        (code_point & GUtf8ContinuationPayloadMask)));
    } else if (code_point <= GMaxThreeByteCodePoint) {
        out.push_back(
            static_cast<char>(GUtf8ThreeBytePrefix | (code_point >> (2U * GUtf8ContinuationBits))));
        out.push_back(static_cast<char>(
            GUtf8ContinuationPrefix |
            ((code_point >> GUtf8ContinuationBits) & GUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(GUtf8ContinuationPrefix |
                                        (code_point & GUtf8ContinuationPayloadMask)));
    } else {
        out.push_back(
            static_cast<char>(GUtf8FourBytePrefix | (code_point >> (3U * GUtf8ContinuationBits))));
        out.push_back(static_cast<char>(
            GUtf8ContinuationPrefix |
            ((code_point >> (2U * GUtf8ContinuationBits)) & GUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(
            GUtf8ContinuationPrefix |
            ((code_point >> GUtf8ContinuationBits) & GUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(GUtf8ContinuationPrefix |
                                        (code_point & GUtf8ContinuationPayloadMask)));
    }
}

} // namespace

bool is_pure_ansi(std::string_view bytes) noexcept {
    for (char value : bytes) {
        const unsigned char byte = static_cast<unsigned char>(value);
        if (byte >= GAsciiUpperBound) {
            return false;
        }
    }
    return true;
}

std::size_t serialized_fstring_size(const FString& value) noexcept {
    if (value.encoded_as_zero_length || value.is_semantically_empty()) {
        if (!value.encoded_as_zero_length && value.is_semantically_empty()) {
            return value.encoding == FString::Encoding::utf16
                       ? GFstringLengthPrefixSize + GUtf16CodeUnitSize
                       : GFstringLengthPrefixSize + GAnsiTerminatorSize;
        }
        return GFstringLengthPrefixSize;
    }
    if (value.encoding == FString::Encoding::utf16) {
        return GFstringLengthPrefixSize +
               (value.utf16.size() + GAnsiTerminatorSize) * GUtf16CodeUnitSize;
    }
    return GFstringLengthPrefixSize + value.ansi.size() + GAnsiTerminatorSize;
}

std::string utf16_to_utf8(std::u16string_view units) {
    std::string out;
    out.reserve(units.size());
    for (std::size_t index = 0; index < units.size(); ++index) {
        const std::uint16_t unit = static_cast<std::uint16_t>(units[index]);
        if (unit == GLegacyUtf16Terminator) {
            // Specifications/01-Binary-Encoding.md section 4.1: code unit
            // 0xFFFF terminates decoded UTF-16 strings for legacy Windows
            // compatibility.
            break;
        }
        if (unit >= GHighSurrogateMin && unit <= GHighSurrogateMax) {
            if (index + 1 < units.size()) {
                const std::uint16_t low = static_cast<std::uint16_t>(units[index + 1]);
                if (low >= GLowSurrogateMin && low <= GLowSurrogateMax) {
                    const std::uint32_t code_point =
                        GAstralPlaneBase +
                        ((static_cast<std::uint32_t>(unit) - GHighSurrogateMin)
                         << GSurrogateShift) +
                        (static_cast<std::uint32_t>(low) - GLowSurrogateMin);
                    append_utf8_code_point(out, code_point);
                    ++index;
                    continue;
                }
            }
            append_utf8_code_point(out, GReplacementCharacter);
            continue;
        }
        if (unit >= GLowSurrogateMin && unit <= GLowSurrogateMax) {
            append_utf8_code_point(out, GReplacementCharacter);
            continue;
        }
        append_utf8_code_point(out, static_cast<std::uint32_t>(unit));
    }
    return out;
}

ValueResult<std::u16string> utf8_to_utf16(std::string_view bytes) {
    std::u16string out;
    out.reserve(bytes.size());
    std::size_t index = 0;
    while (index < bytes.size()) {
        const unsigned char first = static_cast<unsigned char>(bytes[index]);
        std::uint32_t code_point = 0;
        std::size_t extra_bytes = 0;
        if (first < GAsciiUpperBound) {
            code_point = first;
        } else if ((first & GUtf8TwoByteLeadingMask) == GUtf8TwoBytePrefix) {
            code_point = first & GUtf8TwoBytePayloadMask;
            extra_bytes = GUtf8TwoByteExtraBytes;
        } else if ((first & GUtf8ThreeByteLeadingMask) == GUtf8ThreeBytePrefix) {
            code_point = first & GUtf8ThreeBytePayloadMask;
            extra_bytes = GUtf8ThreeByteExtraBytes;
        } else if ((first & GUtf8FourByteLeadingMask) == GUtf8FourBytePrefix) {
            code_point = first & GUtf8FourBytePayloadMask;
            extra_bytes = GUtf8FourByteExtraBytes;
        } else {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 leading byte"));
        }
        if (index + extra_bytes >= bytes.size()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Truncated UTF-8 sequence"));
        }
        for (std::size_t offset = 1; offset <= extra_bytes; ++offset) {
            const unsigned char continuation = static_cast<unsigned char>(bytes[index + offset]);
            if ((continuation & GUtf8ContinuationMask) != GUtf8ContinuationPrefix) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid UTF-8 continuation byte"));
            }
            code_point = (code_point << GUtf8ContinuationBits) |
                         (continuation & GUtf8ContinuationPayloadMask);
        }
        const std::uint32_t minimum_code_point =
            extra_bytes == 0
                ? 0U
                : (extra_bytes == GUtf8TwoByteExtraBytes
                       ? GMinTwoByteCodePoint
                       : (extra_bytes == GUtf8ThreeByteExtraBytes ? GMinThreeByteCodePoint
                                                                  : GAstralPlaneBase));
        if (code_point < minimum_code_point || code_point > GMaxUnicodeCodePoint ||
            (code_point >= GHighSurrogateMin && code_point <= GLowSurrogateMax)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 code point"));
        }
        if (code_point <= GMaxThreeByteCodePoint) {
            out.push_back(static_cast<char16_t>(code_point));
        } else {
            const std::uint32_t adjusted = code_point - GAstralPlaneBase;
            out.push_back(static_cast<char16_t>(GHighSurrogateMin + (adjusted >> GSurrogateShift)));
            out.push_back(
                static_cast<char16_t>(GLowSurrogateMin + (adjusted & GSurrogatePayloadMask)));
        }
        index += extra_bytes + 1;
    }
    return out;
}

bool FString::is_semantically_empty() const noexcept {
    if (encoding == Encoding::utf16) {
        return utf16.empty();
    }
    return ansi.empty();
}

std::size_t FString::stored_character_units() const noexcept {
    return encoding == Encoding::utf16 ? utf16.size() : ansi.size();
}

std::string FString::to_utf8() const {
    if (encoding == Encoding::utf16) {
        return utf16_to_utf8(utf16);
    }
    return ansi;
}

FString FString::empty() {
    FString value;
    value.encoding = Encoding::ansi;
    value.encoded_as_zero_length = true;
    return value;
}

FString FString::from_ascii(std::string_view text) {
    FString value;
    value.encoding = Encoding::ansi;
    value.encoded_as_zero_length = text.empty();
    value.ansi.assign(text.begin(), text.end());
    return value;
}

ValueResult<FString> FString::from_utf8(std::string_view text) {
    if (text.empty()) {
        return FString::empty();
    }
    if (is_pure_ansi(text)) {
        return FString::from_ascii(text);
    }
    const ValueResult<std::u16string> wide = utf8_to_utf16(text);
    if (!wide) {
        return std::unexpected(wide.error());
    }
    FString value;
    value.encoding = Encoding::utf16;
    value.encoded_as_zero_length = false;
    value.utf16 = *wide;
    return value;
}

std::string Guid::to_string() const {
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(GGuidFormattedLength);
    const auto append_nibbles = [&](std::uint32_t value, int count) {
        for (int shift = (count - 1) * GHexDigitBits; shift >= 0; shift -= GHexDigitBits) {
            out.push_back(kHexDigits[(value >> shift) & GHexDigitMask]);
        }
    };
    // Unreal's FGuid::ToString(EGuidFormats::DigitsWithHyphens) layout:
    // AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE over the four uint32 words.
    append_nibbles(a, GWideFieldNibbles);
    out.push_back('-');
    append_nibbles(b >> GGuidWordHighShift, GNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(b & GGuidLowWordMask, GNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(c >> GGuidWordHighShift, GNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(c & GGuidLowWordMask, GNarrowFieldNibbles);
    append_nibbles(d, GWideFieldNibbles);
    return out;
}

int compare_guid(const Guid& left, const Guid& right) noexcept {
    if (left.a != right.a) {
        return left.a < right.a ? -1 : 1;
    }
    if (left.b != right.b) {
        return left.b < right.b ? -1 : 1;
    }
    if (left.c != right.c) {
        return left.c < right.c ? -1 : 1;
    }
    if (left.d != right.d) {
        return left.d < right.d ? -1 : 1;
    }
    return 0;
}

bool EngineVersion::is_empty() const noexcept {
    return major == 0 && minor == 0 && patch == 0 && changelist == 0 &&
           branch.is_semantically_empty();
}

} // namespace libuasset

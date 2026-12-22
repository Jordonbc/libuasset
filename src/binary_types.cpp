#include "binary_types.h"

#include <cstddef>
#include <limits>

namespace libuasset {

namespace {

constexpr std::uint32_t kMaxOneByteCodePoint = 0x7FU;
constexpr std::uint32_t kMaxTwoByteCodePoint = 0x7FFU;
constexpr std::uint32_t kMaxThreeByteCodePoint = 0xFFFFU;
constexpr std::uint32_t kMaxUnicodeCodePoint = 0x10FFFFU;
constexpr std::uint32_t kAsciiUpperBound = 0x80U;
constexpr std::uint32_t kMinTwoByteCodePoint = 0x80U;
constexpr std::uint32_t kMinThreeByteCodePoint = 0x800U;
constexpr std::uint32_t kAstralPlaneBase = 0x10000U;
constexpr std::uint32_t kReplacementCharacter = 0xFFFDU;
constexpr std::uint32_t kLegacyUtf16Terminator = 0xFFFFU;

constexpr std::uint16_t kHighSurrogateMin = 0xD800U;
constexpr std::uint16_t kHighSurrogateMax = 0xDBFFU;
constexpr std::uint16_t kLowSurrogateMin = 0xDC00U;
constexpr std::uint16_t kLowSurrogateMax = 0xDFFFU;

constexpr std::uint32_t kUtf8ContinuationPrefix = 0x80U;
constexpr std::uint32_t kUtf8ContinuationMask = 0xC0U;
constexpr std::uint32_t kUtf8ContinuationPayloadMask = 0x3FU;
constexpr std::uint32_t kUtf8TwoBytePrefix = 0xC0U;
constexpr std::uint32_t kUtf8TwoByteLeadingMask = 0xE0U;
constexpr std::uint32_t kUtf8TwoBytePayloadMask = 0x1FU;
constexpr std::uint32_t kUtf8ThreeBytePrefix = 0xE0U;
constexpr std::uint32_t kUtf8ThreeByteLeadingMask = 0xF0U;
constexpr std::uint32_t kUtf8ThreeBytePayloadMask = 0x0FU;
constexpr std::uint32_t kUtf8FourBytePrefix = 0xF0U;
constexpr std::uint32_t kUtf8FourByteLeadingMask = 0xF8U;
constexpr std::uint32_t kUtf8FourBytePayloadMask = 0x07U;
constexpr unsigned kUtf8ContinuationBits = 6U;
constexpr std::size_t kUtf8TwoByteExtraBytes = 1U;
constexpr std::size_t kUtf8ThreeByteExtraBytes = 2U;
constexpr std::size_t kUtf8FourByteExtraBytes = 3U;
constexpr std::uint32_t kSurrogateShift = 10U;
constexpr std::uint32_t kSurrogatePayloadMask = 0x3FFU;

constexpr std::size_t kFstringLengthPrefixSize = 4U;
constexpr std::size_t kAnsiTerminatorSize = 1U;
constexpr std::size_t kUtf16CodeUnitSize = 2U;

constexpr std::size_t kGuidFormattedLength = 36U;
constexpr int kHexDigitBits = 4;
constexpr int kHexDigitMask = 0xF;
constexpr int kWideFieldNibbles = 8;
constexpr int kNarrowFieldNibbles = 4;
constexpr unsigned kGuidWordHighShift = 16U;
constexpr std::uint32_t kGuidLowWordMask = 0xFFFFU;

void append_utf8_code_point(std::string& out, std::uint32_t code_point) {
    if (code_point <= kMaxOneByteCodePoint) {
        out.push_back(static_cast<char>(code_point));
    } else if (code_point <= kMaxTwoByteCodePoint) {
        out.push_back(static_cast<char>(kUtf8TwoBytePrefix |
                                        (code_point >> kUtf8ContinuationBits)));
        out.push_back(static_cast<char>(kUtf8ContinuationPrefix |
                                        (code_point & kUtf8ContinuationPayloadMask)));
    } else if (code_point <= kMaxThreeByteCodePoint) {
        out.push_back(static_cast<char>(kUtf8ThreeBytePrefix |
                                        (code_point >> (2U * kUtf8ContinuationBits))));
        out.push_back(static_cast<char>(
            kUtf8ContinuationPrefix |
            ((code_point >> kUtf8ContinuationBits) & kUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(kUtf8ContinuationPrefix |
                                        (code_point & kUtf8ContinuationPayloadMask)));
    } else {
        out.push_back(static_cast<char>(kUtf8FourBytePrefix |
                                        (code_point >> (3U * kUtf8ContinuationBits))));
        out.push_back(static_cast<char>(
            kUtf8ContinuationPrefix |
            ((code_point >> (2U * kUtf8ContinuationBits)) & kUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(
            kUtf8ContinuationPrefix |
            ((code_point >> kUtf8ContinuationBits) & kUtf8ContinuationPayloadMask)));
        out.push_back(static_cast<char>(kUtf8ContinuationPrefix |
                                        (code_point & kUtf8ContinuationPayloadMask)));
    }
}

} // namespace

bool is_pure_ansi(std::string_view bytes) noexcept {
    for (char value : bytes) {
        const unsigned char byte = static_cast<unsigned char>(value);
        if (byte >= kAsciiUpperBound) {
            return false;
        }
    }
    return true;
}

std::size_t serialized_fstring_size(const FString& value) noexcept {
    if (value.encoded_as_zero_length || value.is_semantically_empty()) {
        if (!value.encoded_as_zero_length && value.is_semantically_empty()) {
            return value.encoding == FString::Encoding::utf16
                       ? kFstringLengthPrefixSize + kUtf16CodeUnitSize
                       : kFstringLengthPrefixSize + kAnsiTerminatorSize;
        }
        return kFstringLengthPrefixSize;
    }
    if (value.encoding == FString::Encoding::utf16) {
        return kFstringLengthPrefixSize +
               (value.utf16.size() + kAnsiTerminatorSize) * kUtf16CodeUnitSize;
    }
    return kFstringLengthPrefixSize + value.ansi.size() + kAnsiTerminatorSize;
}

std::string utf16_to_utf8(std::u16string_view units) {
    std::string out;
    out.reserve(units.size());
    for (std::size_t index = 0; index < units.size(); ++index) {
        const std::uint16_t unit = static_cast<std::uint16_t>(units[index]);
        if (unit == kLegacyUtf16Terminator) {
            // Specifications/01-Binary-Encoding.md section 4.1: code unit
            // 0xFFFF terminates decoded UTF-16 strings for legacy Windows
            // compatibility.
            break;
        }
        if (unit >= kHighSurrogateMin && unit <= kHighSurrogateMax) {
            if (index + 1 < units.size()) {
                const std::uint16_t low = static_cast<std::uint16_t>(units[index + 1]);
                if (low >= kLowSurrogateMin && low <= kLowSurrogateMax) {
                    const std::uint32_t code_point =
                        kAstralPlaneBase +
                        ((static_cast<std::uint32_t>(unit) - kHighSurrogateMin)
                         << kSurrogateShift) +
                        (static_cast<std::uint32_t>(low) - kLowSurrogateMin);
                    append_utf8_code_point(out, code_point);
                    ++index;
                    continue;
                }
            }
            append_utf8_code_point(out, kReplacementCharacter);
            continue;
        }
        if (unit >= kLowSurrogateMin && unit <= kLowSurrogateMax) {
            append_utf8_code_point(out, kReplacementCharacter);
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
        if (first < kAsciiUpperBound) {
            code_point = first;
        } else if ((first & kUtf8TwoByteLeadingMask) == kUtf8TwoBytePrefix) {
            code_point = first & kUtf8TwoBytePayloadMask;
            extra_bytes = kUtf8TwoByteExtraBytes;
        } else if ((first & kUtf8ThreeByteLeadingMask) == kUtf8ThreeBytePrefix) {
            code_point = first & kUtf8ThreeBytePayloadMask;
            extra_bytes = kUtf8ThreeByteExtraBytes;
        } else if ((first & kUtf8FourByteLeadingMask) == kUtf8FourBytePrefix) {
            code_point = first & kUtf8FourBytePayloadMask;
            extra_bytes = kUtf8FourByteExtraBytes;
        } else {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 leading byte"));
        }
        if (index + extra_bytes >= bytes.size()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Truncated UTF-8 sequence"));
        }
        for (std::size_t offset = 1; offset <= extra_bytes; ++offset) {
            const unsigned char continuation =
                static_cast<unsigned char>(bytes[index + offset]);
            if ((continuation & kUtf8ContinuationMask) != kUtf8ContinuationPrefix) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 continuation byte"));
            }
            code_point = (code_point << kUtf8ContinuationBits) |
                         (continuation & kUtf8ContinuationPayloadMask);
        }
        const std::uint32_t minimum_code_point =
            extra_bytes == 0 ? 0U
                             : (extra_bytes == kUtf8TwoByteExtraBytes
                                    ? kMinTwoByteCodePoint
                                    : (extra_bytes == kUtf8ThreeByteExtraBytes
                                           ? kMinThreeByteCodePoint
                                           : kAstralPlaneBase));
        if (code_point < minimum_code_point || code_point > kMaxUnicodeCodePoint ||
            (code_point >= kHighSurrogateMin && code_point <= kLowSurrogateMax)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 code point"));
        }
        if (code_point <= kMaxThreeByteCodePoint) {
            out.push_back(static_cast<char16_t>(code_point));
        } else {
            const std::uint32_t adjusted = code_point - kAstralPlaneBase;
            out.push_back(
                static_cast<char16_t>(kHighSurrogateMin + (adjusted >> kSurrogateShift)));
            out.push_back(
                static_cast<char16_t>(kLowSurrogateMin + (adjusted & kSurrogatePayloadMask)));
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
    out.reserve(kGuidFormattedLength);
    const auto append_nibbles = [&](std::uint32_t value, int count) {
        for (int shift = (count - 1) * kHexDigitBits; shift >= 0; shift -= kHexDigitBits) {
            out.push_back(kHexDigits[(value >> shift) & kHexDigitMask]);
        }
    };
    // Unreal's FGuid::ToString(EGuidFormats::DigitsWithHyphens) layout:
    // AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE over the four uint32 words.
    append_nibbles(a, kWideFieldNibbles);
    out.push_back('-');
    append_nibbles(b >> kGuidWordHighShift, kNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(b & kGuidLowWordMask, kNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(c >> kGuidWordHighShift, kNarrowFieldNibbles);
    out.push_back('-');
    append_nibbles(c & kGuidLowWordMask, kNarrowFieldNibbles);
    append_nibbles(d, kWideFieldNibbles);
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
    return major == 0 && minor == 0 && patch == 0 && changelist == 0 && branch.is_semantically_empty();
}

} // namespace libuasset

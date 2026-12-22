#include "binary_types.h"

#include <cstddef>
#include <limits>

namespace libuasset {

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

} // namespace

bool is_pure_ansi(std::string_view bytes) noexcept {
    for (char value : bytes) {
        const unsigned char byte = static_cast<unsigned char>(value);
        if (byte >= 0x80U) {
            return false;
        }
    }
    return true;
}

std::size_t serialized_fstring_size(const FString& value) noexcept {
    if (value.encoded_as_zero_length || value.is_semantically_empty()) {
        if (!value.encoded_as_zero_length && value.is_semantically_empty()) {
            return value.encoding == FString::Encoding::utf16 ? 6U : 5U;
        }
        return 4U;
    }
    if (value.encoding == FString::Encoding::utf16) {
        return 4U + (value.utf16.size() + 1U) * 2U;
    }
    return 4U + value.ansi.size() + 1U;
}

std::string utf16_to_utf8(std::u16string_view units) {
    std::string out;
    out.reserve(units.size());
    for (std::size_t index = 0; index < units.size(); ++index) {
        const std::uint16_t unit = static_cast<std::uint16_t>(units[index]);
        if (unit == 0xFFFFU) {
            // Specifications/01-Binary-Encoding.md section 4.1: code unit
            // 0xFFFF terminates decoded UTF-16 strings for legacy Windows
            // compatibility.
            break;
        }
        if (unit >= 0xD800U && unit <= 0xDBFFU) {
            if (index + 1 < units.size()) {
                const std::uint16_t low = static_cast<std::uint16_t>(units[index + 1]);
                if (low >= 0xDC00U && low <= 0xDFFFU) {
                    const std::uint32_t code_point =
                        0x10000U + ((static_cast<std::uint32_t>(unit) - 0xD800U) << 10) +
                        (static_cast<std::uint32_t>(low) - 0xDC00U);
                    append_utf8_code_point(out, code_point);
                    ++index;
                    continue;
                }
            }
            append_utf8_code_point(out, 0xFFFDU);
            continue;
        }
        if (unit >= 0xDC00U && unit <= 0xDFFFU) {
            append_utf8_code_point(out, 0xFFFDU);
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
        if (first < 0x80U) {
            code_point = first;
        } else if ((first & 0xE0U) == 0xC0U) {
            code_point = first & 0x1FU;
            extra_bytes = 1;
        } else if ((first & 0xF0U) == 0xE0U) {
            code_point = first & 0x0FU;
            extra_bytes = 2;
        } else if ((first & 0xF8U) == 0xF0U) {
            code_point = first & 0x07U;
            extra_bytes = 3;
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
            if ((continuation & 0xC0U) != 0x80U) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 continuation byte"));
            }
            code_point = (code_point << 6) | (continuation & 0x3FU);
        }
        const std::uint32_t minimum_code_point =
            extra_bytes == 0 ? 0U
                             : (extra_bytes == 1 ? 0x80U
                                                 : (extra_bytes == 2 ? 0x800U : 0x10000U));
        if (code_point < minimum_code_point || code_point > 0x10FFFFU ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, "Invalid UTF-8 code point"));
        }
        if (code_point <= 0xFFFFU) {
            out.push_back(static_cast<char16_t>(code_point));
        } else {
            const std::uint32_t adjusted = code_point - 0x10000U;
            out.push_back(static_cast<char16_t>(0xD800U + (adjusted >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00U + (adjusted & 0x3FFU)));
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
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(36);
    const std::uint32_t words[4] = {a, b, c, d};
    for (std::size_t word_index = 0; word_index < 4; ++word_index) {
        if (word_index == 1 || word_index == 2 || word_index == 3) {
            out.push_back('-');
        }
        if (word_index == 3) {
            // Text form DDDD-EEEEEEEEFFFF splits the fourth word into 16-bit
            // and 16-bit halves only for the first group, and EEEEEEEEFFFF is
            // formed from the lower 16 bits of the final word and its upper
            // 16 bits? Keep canonical grouping of four 32-bit words as
            // AAAAAAAA-BBBBBBBB-CCCCCCCC-DDDDDDDD; see Guid tests.
            for (int shift = 28; shift >= 0; shift -= 4) {
                out.push_back(kHexDigits[(d >> shift) & 0xFU]);
            }
            continue;
        }
        for (int shift = 28; shift >= 0; shift -= 4) {
            out.push_back(kHexDigits[(words[word_index] >> shift) & 0xFU]);
        }
    }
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

#include "format.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace cli {

namespace {

constexpr int kDefaultWidth = 80;
constexpr int kMinWidth = 40;
constexpr int kMaxWidth = 100;
constexpr std::uint64_t kBytesPerKiB = 1024ULL;
constexpr std::size_t kEllipsisWidth = 3U;
constexpr std::uint8_t kAsciiUpperBound = 0x80U;
constexpr std::uint32_t kReplacementCharacter = 0xFFFDU;
constexpr int kSizeDecimals = 2;
constexpr int kSizeBufferSize = 64;

const char* ansi_sequence(TextStyle role) {
    switch (role) {
    case TextStyle::normal:
    case TextStyle::value:
        return "";
    case TextStyle::dim:
    case TextStyle::label:
        return "\x1b[2m";
    case TextStyle::title:
        return "\x1b[1m";
    case TextStyle::heading:
        return "\x1b[1;34m";
    case TextStyle::success:
        return "\x1b[32m";
    case TextStyle::warning:
        return "\x1b[33m";
    case TextStyle::error:
        return "\x1b[31m";
    }
    return "";
}

bool is_continuation(unsigned char byte) {
    return (byte & 0xC0U) == 0x80U;
}

/**
 * Decodes one valid UTF-8 code point from input at index.
 *
 * @param input Input bytes.
 * @param index Byte index to inspect.
 * @param out_code_point Receives decoded code point.
 * @return Sequence length in bytes, or 0 when invalid.
 */
std::size_t decode_utf8(std::string_view input, std::size_t index, std::uint32_t& out_code_point) {
    const unsigned char first = static_cast<unsigned char>(input[index]);
    if (first < kAsciiUpperBound) {
        out_code_point = first;
        return 1U;
    }
    std::size_t length = 0U;
    std::uint32_t value = 0U;
    if (first >= 0xC2U && first <= 0xDFU) {
        length = 2U;
        value = static_cast<std::uint32_t>(first & 0x1FU);
    } else if (first >= 0xE0U && first <= 0xEFU) {
        length = 3U;
        value = static_cast<std::uint32_t>(first & 0x0FU);
    } else if (first >= 0xF0U && first <= 0xF4U) {
        length = 4U;
        value = static_cast<std::uint32_t>(first & 0x07U);
    } else {
        return 0U;
    }
    if (index + length > input.size()) {
        return 0U;
    }
    for (std::size_t offset = 1U; offset < length; ++offset) {
        const unsigned char continuation =
            static_cast<unsigned char>(input[index + offset]);
        if (!is_continuation(continuation)) {
            return 0U;
        }
        value = (value << 6U) | static_cast<std::uint32_t>(continuation & 0x3FU);
    }
    if ((length == 2U && value < 0x80U) || (length == 3U && value < 0x800U) ||
        (length == 4U && value < 0x10000U) || value > 0x10FFFFU ||
        (value >= 0xD800U && value <= 0xDFFFU)) {
        return 0U;
    }
    out_code_point = value;
    return length;
}

} // namespace

TerminalStyle detect_terminal_style() {
    TerminalStyle style;
    const char* no_color = std::getenv("NO_COLOR");
    const bool no_color_set = no_color != nullptr && no_color[0] != '\0';
    const char* term = std::getenv("TERM");
    const bool dumb_terminal = term != nullptr && std::string_view(term) == "dumb";
#if defined(_WIN32)
    style.interactive = _isatty(_fileno(stdout)) != 0;
#else
    style.interactive = ::isatty(STDOUT_FILENO) != 0;
#endif
    style.color = style.interactive && !no_color_set && !dumb_terminal;
    style.unicode = style.interactive && !dumb_terminal;

    int width = 0;
    const char* columns = std::getenv("COLUMNS");
    if (columns != nullptr) {
        char* end = nullptr;
        const long parsed = std::strtol(columns, &end, 10);
        if (end != columns && *end == '\0' && parsed > 0) {
            width = static_cast<int>(parsed);
        }
    }
    if (width <= 0 && style.interactive) {
#if !defined(_WIN32)
        struct winsize window_size;
        std::memset(&window_size, 0, sizeof(window_size));
        if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &window_size) == 0 &&
            window_size.ws_col > 0) {
            width = static_cast<int>(window_size.ws_col);
        }
#else
        CONSOLE_SCREEN_BUFFER_INFO console_info;
        std::memset(&console_info, 0, sizeof(console_info));
        if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &console_info) != 0) {
            width = static_cast<int>(console_info.srWindow.Right - console_info.srWindow.Left + 1);
        }
#endif
    }
    if (width <= 0) {
        width = kDefaultWidth;
    }
    width = std::max(kMinWidth, std::min(width, kMaxWidth));
    style.width = width;
    return style;
}

const BoxChars& box_chars(const TerminalStyle& style) {
    static const BoxChars kUnicode = {"\u2500", "\u2502", "\u250c", "\u2510",
                                      "\u2514", "\u2518", "\u251c", "\u2524"};
    static const BoxChars kAscii = {"-", "|", "+", "+", "+", "+", "+", "+"};
    return style.unicode ? kUnicode : kAscii;
}

std::string apply_style(const TerminalStyle& style, TextStyle role, std::string_view text) {
    if (!style.color || text.empty()) {
        return std::string(text);
    }
    const char* sequence = ansi_sequence(role);
    if (sequence[0] == '\0') {
        return std::string(text);
    }
    std::string result;
    result.reserve(std::strlen(sequence) + text.size() + 4U);
    result += sequence;
    result.append(text.data(), text.size());
    result += "\x1b[0m";
    return result;
}

std::string format_uint_with_commas(std::uint64_t value) {
    const std::string digits = std::to_string(value);
    const std::size_t first_group = digits.size() % 3U == 0U ? 3U : digits.size() % 3U;
    std::string out;
    out.reserve(digits.size() + digits.size() / 3U);
    for (std::size_t index = 0U; index < digits.size(); ++index) {
        if (index > 0U && (index == first_group ||
                           (index > first_group && (index - first_group) % 3U == 0U))) {
            out.push_back(',');
        }
        out.push_back(digits[index]);
    }
    return out;
}

std::string format_size_human(std::uint64_t bytes) {
    static const char* const kUnits[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    constexpr std::size_t kUnitCount = sizeof(kUnits) / sizeof(kUnits[0]);
    if (bytes < kBytesPerKiB) {
        return std::to_string(bytes) + " B";
    }
    double value = static_cast<double>(bytes);
    std::size_t unit_index = 0U;
    while (value >= static_cast<double>(kBytesPerKiB) && unit_index + 1U < kUnitCount) {
        value /= static_cast<double>(kBytesPerKiB);
        ++unit_index;
    }
    char buffer[kSizeBufferSize];
    std::snprintf(buffer, sizeof(buffer), "%.*f %s", kSizeDecimals, value, kUnits[unit_index]);
    return std::string(buffer);
}

std::string format_size_both(std::uint64_t bytes) {
    return format_uint_with_commas(bytes) + " bytes (" + format_size_human(bytes) + ")";
}

std::size_t display_width(std::string_view text) {
    std::size_t width = 0U;
    std::size_t index = 0U;
    while (index < text.size()) {
        std::uint32_t code_point = 0U;
        const std::size_t length = decode_utf8(text, index, code_point);
        if (length == 0U) {
            index += 1U;
        } else {
            index += length;
        }
        ++width;
    }
    return width;
}

std::string ellipsize(std::string_view text, std::size_t max_width) {
    if (display_width(text) <= max_width) {
        return std::string(text);
    }
    if (max_width <= kEllipsisWidth) {
        return std::string(max_width, '.');
    }
    const std::size_t target = max_width - kEllipsisWidth;
    std::string out;
    std::size_t width = 0U;
    std::size_t index = 0U;
    while (index < text.size() && width < target) {
        std::uint32_t code_point = 0U;
        const std::size_t length = decode_utf8(text, index, code_point);
        const std::size_t step = length == 0U ? 1U : length;
        out.append(text.data() + index, step);
        index += step;
        ++width;
    }
    out += "...";
    return out;
}

std::string pad_to_width(std::string_view text, std::size_t width) {
    std::string out = ellipsize(text, width);
    const std::size_t current = display_width(out);
    if (current < width) {
        out.append(width - current, ' ');
    }
    return out;
}

std::string json_escape(std::string_view input) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8U);
    std::size_t index = 0U;
    while (index < input.size()) {
        const unsigned char byte = static_cast<unsigned char>(input[index]);
        switch (byte) {
        case '"':
            out += "\\\"";
            ++index;
            continue;
        case '\\':
            out += "\\\\";
            ++index;
            continue;
        case '\b':
            out += "\\b";
            ++index;
            continue;
        case '\f':
            out += "\\f";
            ++index;
            continue;
        case '\n':
            out += "\\n";
            ++index;
            continue;
        case '\r':
            out += "\\r";
            ++index;
            continue;
        case '\t':
            out += "\\t";
            ++index;
            continue;
        default:
            break;
        }
        if (byte < 0x20U) {
            out += "\\u00";
            out.push_back(kHex[(byte >> 4U) & 0x0FU]);
            out.push_back(kHex[byte & 0x0FU]);
            ++index;
            continue;
        }
        if (byte < kAsciiUpperBound) {
            out.push_back(static_cast<char>(byte));
            ++index;
            continue;
        }
        std::uint32_t code_point = 0U;
        const std::size_t length = decode_utf8(input, index, code_point);
        if (length == 0U) {
            out += "\\ufffd";
            ++index;
        } else {
            out.append(input.data() + index, length);
            index += length;
        }
    }
    (void)kReplacementCharacter;
    return out;
}

std::string hex_encode(const std::uint8_t* data, std::size_t size) {
    static constexpr char kHex[] = "0123456789abcdef";
    if (data == nullptr || size == 0U) {
        return {};
    }
    std::string out;
    out.reserve(size * 2U);
    for (std::size_t index = 0U; index < size; ++index) {
        out.push_back(kHex[(data[index] >> 4U) & 0x0FU]);
        out.push_back(kHex[data[index] & 0x0FU]);
    }
    return out;
}

} // namespace cli

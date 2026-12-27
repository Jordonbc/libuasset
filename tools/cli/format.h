// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace cli {

/** Visual style roles used by dashboard and verbose output. */
enum class TextStyle { normal, dim, title, heading, label, value, success, warning, error };

/** Terminal capabilities detected for standard output. */
struct TerminalStyle {
    /** Nonzero when stdout is attached to a terminal. */
    bool interactive = false;
    /** Nonzero when ANSI colour sequences may be emitted. */
    bool color = false;
    /** Nonzero when Unicode box-drawing characters may be emitted. */
    bool unicode = false;
    /** Target output width in columns. */
    int width = 80;
};

/** Restrained box-drawing characters for dashboard framing. */
struct BoxChars {
    const char* horizontal;
    const char* vertical;
    const char* top_left;
    const char* top_right;
    const char* bottom_left;
    const char* bottom_right;
    const char* tee_left;
    const char* tee_right;
};

/**
 * Detects terminal interactivity, width, colour and Unicode support.
 *
 * Honours NO_COLOR, TERM=dumb and COLUMNS; redirected output falls back to
 * plain ASCII without ANSI decoration.
 *
 * @return Detected terminal style.
 */
TerminalStyle detect_terminal_style();

/**
 * Returns box-drawing characters for the detected style.
 *
 * @param style Terminal style.
 * @return Unicode or ASCII box-character set.
 */
const BoxChars& box_chars(const TerminalStyle& style);

/**
 * Wraps text in an ANSI style sequence when colour output is enabled.
 *
 * @param style Terminal style.
 * @param role Visual role.
 * @param text Text to style.
 * @return Styled or plain text.
 */
std::string apply_style(const TerminalStyle& style, TextStyle role, std::string_view text);

/**
 * Formats a byte count with exact bytes and human-readable units.
 *
 * @param bytes Byte count.
 * @return Display string such as "664 bytes (664 B)" or "1.23 MiB (1,290,000 bytes)".
 */
std::string format_size_both(std::uint64_t bytes);

/**
 * Formats a byte count in human-readable binary units.
 *
 * @param bytes Byte count.
 * @return Display string such as "664 B" or "1.23 MiB".
 */
std::string format_size_human(std::uint64_t bytes);

/**
 * Formats an unsigned byte count with thousands separators.
 *
 * @param value Value to format.
 * @return Decimal string with comma separators.
 */
std::string format_uint_with_commas(std::uint64_t value);

/**
 * Returns the approximate terminal display width of UTF-8 text.
 *
 * @param text UTF-8 text.
 * @return Number of decoded code points.
 */
std::size_t display_width(std::string_view text);

/**
 * Truncates UTF-8 text to a maximum display width, appending an ellipsis.
 *
 * @param text Input text.
 * @param max_width Maximum display width in columns.
 * @return Truncated text.
 */
std::string ellipsize(std::string_view text, std::size_t max_width);

/**
 * Pads UTF-8 text with trailing spaces to a target display width.
 *
 * @param text Input text.
 * @param width Target display width.
 * @return Padded text, truncated with ellipsis when wider than width.
 */
std::string pad_to_width(std::string_view text, std::size_t width);

/**
 * Escapes arbitrary bytes as a JSON string body without surrounding quotes.
 *
 * Invalid UTF-8 bytes are replaced with U+FFFD escapes so JSON stays valid.
 *
 * @param input Raw input bytes.
 * @return Escaped JSON string body.
 */
std::string json_escape(std::string_view input);

/**
 * Formats bytes as lowercase hexadecimal.
 *
 * @param data Byte array.
 * @param size Byte count.
 * @return Hexadecimal string.
 */
std::string hex_encode(const std::uint8_t* data, std::size_t size);

} // namespace cli

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <string>
#include <string_view>

namespace libuasset {

/**
 * Folds one ASCII letter to lowercase without consulting any locale.
 *
 * @param value Byte to inspect.
 * @return Matching lowercase letter for 'A'..'Z', otherwise value unchanged.
 */
inline constexpr char ascii_lower(char value) noexcept {
    return (value >= 'A' && value <= 'Z') ? static_cast<char>(value + ('a' - 'A')) : value;
}

/**
 * Compares two strings using ASCII case-insensitive folding.
 *
 * @param left First string to compare.
 * @param right Second string to compare.
 * @return True when both have equal length and equal folded bytes.
 */
inline constexpr bool ascii_equals_fold(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (ascii_lower(left[index]) != ascii_lower(right[index])) {
            return false;
        }
    }
    return true;
}

/**
 * Returns a copy with ASCII letters folded to lowercase.
 *
 * @param text Source string to copy and fold.
 * @return New string with 'A'..'Z' folded and all other bytes preserved.
 */
inline std::string ascii_lower_copy(std::string_view text) {
    std::string result(text);
    for (char& character : result) {
        character = ascii_lower(character);
    }
    return result;
}

/**
 * Folds ASCII letters to lowercase in place.
 *
 * @param text String to modify; non-ASCII bytes are left unchanged.
 */
inline void ascii_lower_in_place(std::string& text) noexcept {
    for (char& character : text) {
        character = ascii_lower(character);
    }
}

} // namespace libuasset

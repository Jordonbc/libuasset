// SPDX-License-Identifier: MPL-2.0

#include "core/base64.h"

#include <simdutf.h>

namespace libuasset {
namespace {

constexpr const char* GSection = "base64";
constexpr std::size_t GGroupOutputChars = 4U;
constexpr unsigned GMinimumPrintableByte = 0x20U;

/** Builds a malformed-structure Base64 error at an input offset. */
ValueResult<std::string> base64_error(const char* message, std::uint64_t offset) {
    return std::unexpected(
        make_error(ErrorCategory::malformed_structure, message, GSection, offset));
}

} // namespace

ValueResult<std::string> decode_base64(std::string_view text) {
    if (text.empty()) {
        return std::string();
    }
    if (text.size() % GGroupOutputChars != 0U) {
        return base64_error("Base64 length is not a multiple of four", 0U);
    }
    // Preserve the strict Unreal-facing validation semantics: unlike the
    // WHATWG-forgiving mode, ASCII whitespace and control characters are not
    // silently skipped.
    for (std::size_t index = 0U; index < text.size(); ++index) {
        const unsigned char value = static_cast<unsigned char>(text[index]);
        if (value <= GMinimumPrintableByte) {
            return base64_error("Invalid Base64 character", static_cast<std::uint64_t>(index));
        }
    }
    const std::size_t capacity =
        simdutf::maximal_binary_length_from_base64(text.data(), text.size());
    std::string output(capacity, '\0');
    char* destination = capacity == 0U ? nullptr : output.data();
    const simdutf::result result =
        simdutf::base64_to_binary(text.data(), text.size(), destination, simdutf::base64_default,
                                  simdutf::last_chunk_handling_options::loose);
    if (result.error != simdutf::error_code::SUCCESS) {
        std::uint64_t offset = 0U;
        if (result.error == simdutf::error_code::INVALID_BASE64_CHARACTER) {
            offset = static_cast<std::uint64_t>(result.count);
        }
        return base64_error("Invalid Base64 input", offset);
    }
    output.resize(result.count);
    return output;
}

std::string encode_base64(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return std::string();
    }
    const std::size_t length = simdutf::base64_length_from_binary(bytes.size());
    std::string output(length, '\0');
    simdutf::binary_to_base64(reinterpret_cast<const char*>(bytes.data()), bytes.size(),
                              output.data(), simdutf::base64_default);
    return output;
}

} // namespace libuasset

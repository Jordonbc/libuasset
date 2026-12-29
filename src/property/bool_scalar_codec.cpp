// SPDX-License-Identifier: MPL-2.0

#include "property/bool_scalar_codec.h"

#include "format/wire_bits.h"

namespace libuasset {

namespace {

constexpr const char* GBoolSection = "bool-property";
constexpr std::uint8_t GTrue = 1U;
constexpr std::size_t GBool32Width = sizeof(std::uint32_t);

} // namespace

ValueResult<std::uint8_t> decode_bool_scalar(std::span<const std::uint8_t> wire) {
    if (wire.size() != 1U || wire.front() > GTrue) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Expected exactly one byte of 0 or 1", GBoolSection));
    }
    return wire.front();
}

Status encode_bool_scalar(std::uint8_t value, std::span<std::uint8_t> wire) {
    if (wire.size() != 1U || value > GTrue) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Expected 0 or 1 and one output byte", GBoolSection));
    }
    wire.front() = value;
    return {};
}

ValueResult<std::uint8_t> decode_archive_bool32(bool swapped, std::span<const std::uint8_t> wire) {
    if (wire.size() != GBool32Width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Generic archive bool requires exactly four bytes",
                                          GBoolSection));
    }
    const std::uint32_t bits = read_wire_word<std::uint32_t>(wire.data(), swapped);
    if (bits > GTrue) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Generic archive bool must be 0 or 1", GBoolSection));
    }
    return static_cast<std::uint8_t>(bits);
}

Status encode_archive_bool32(std::uint8_t value, bool swapped, std::span<std::uint8_t> wire) {
    if (value > GTrue || wire.size() != GBool32Width) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Expected 0 or 1, a byte order and four output bytes",
                                          GBoolSection));
    }
    write_wire_word<std::uint32_t>(wire.data(), value, swapped);
    return {};
}

} // namespace libuasset

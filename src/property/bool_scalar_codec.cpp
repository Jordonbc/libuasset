#include "property/bool_scalar_codec.h"

namespace libuasset {

namespace {

constexpr const char* GBoolSection = "bool-property";
constexpr std::uint8_t GTrue = 1U;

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

} // namespace libuasset

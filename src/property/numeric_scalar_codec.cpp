#include "property/numeric_scalar_codec.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace libuasset {

namespace {

constexpr const char* kNumericSection = "numeric-property";

void transfer_scalar(const void* src, void* dst, std::size_t width, bool swapped) {
    std::array<std::uint8_t, sizeof(std::uint64_t)> bytes{};
    std::memcpy(bytes.data(), src, width);
    if (swapped != (std::endian::native == std::endian::big)) {
        std::reverse(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(width));
    }
    std::memcpy(dst, bytes.data(), width);
}

void select_member(uasset_numeric_value& result, uasset_numeric_kind kind) {
    result.kind = static_cast<std::uint32_t>(kind);
    switch (kind) {
    case UASSET_NUMERIC_INT8:
        result.value.i8 = 0;
        break;
    case UASSET_NUMERIC_INT16:
        result.value.i16 = 0;
        break;
    case UASSET_NUMERIC_INT32:
        result.value.i32 = 0;
        break;
    case UASSET_NUMERIC_INT64:
        result.value.i64 = 0;
        break;
    case UASSET_NUMERIC_UINT16:
        result.value.u16 = 0;
        break;
    case UASSET_NUMERIC_UINT32:
        result.value.u32 = 0;
        break;
    case UASSET_NUMERIC_UINT64:
        result.value.u64 = 0;
        break;
    case UASSET_NUMERIC_FLOAT:
        result.value.f32 = 0;
        break;
    case UASSET_NUMERIC_DOUBLE:
        result.value.f64 = 0;
        break;
    }
}

} // namespace

ValueResult<uasset_numeric_value> decode_numeric_scalar(const c_api_detail::NumericType& type,
                                                    bool swapped,
                                                    std::span<const std::uint8_t> wire) {
    if (wire.size() != type.width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Wrong scalar wire width", kNumericSection));
    }
    uasset_numeric_value result{};
    select_member(result, type.kind);
    transfer_scalar(wire.data(), &result.value, type.width, swapped);
    return result;
}

Status encode_numeric_scalar(const c_api_detail::NumericType& type, bool swapped,
                             const uasset_numeric_value& value, std::span<std::uint8_t> wire) {
    if (value.kind != type.kind) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Replacement numeric kind does not match the tag",
                                          kNumericSection));
    }
    if (wire.size() != type.width) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Wrong scalar output width", kNumericSection));
    }
    transfer_scalar(&value.value, wire.data(), type.width, swapped);
    return {};
}

} // namespace libuasset

#include <libuasset/advanced/property/native_shapes.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr int32_t GUE4 = 522;
constexpr int32_t GUE5_LWC = 1018;
constexpr int32_t GUE5_PRE = 1003;

lu_native_shape_format format(uint32_t kind, int32_t ue5, bool swapped = false) {
    return {kind, GUE4, ue5, swapped ? 1U : 0U};
}

void append_u32(std::vector<uint8_t>& bytes, uint32_t value, bool swapped) {
    for (size_t i = 0U; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        bytes.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_u64(std::vector<uint8_t>& bytes, uint64_t value, bool swapped) {
    for (size_t i = 0U; i < 8U; ++i) {
        const size_t shift = swapped ? (7U - i) * 8U : i * 8U;
        bytes.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
    }
}

void plane_current(bool swapped) {
    const lu_native_shape_format fmt = format(LU_NATIVE_SHAPE_PLANE, GUE5_LWC, swapped);
    size_t size = 0U;
    CHECK(lu_native_shape_wire_size(&fmt, &size, nullptr) == LU_OK && size == 32U);
    std::vector<uint8_t> expected;
    const std::array<uint64_t, 4> bits = {0x3FF0000000000000ULL, 0x4000000000000000ULL,
                                          0x4008000000000000ULL, 0x4010000000000000ULL};
    for (const uint64_t bit : bits) {
        append_u64(expected, bit, swapped);
    }
    lu_native_shape_value decoded{};
    CHECK(lu_native_shape_decode(&fmt, expected.data(), expected.size(), &decoded, nullptr) ==
          LU_OK);
    CHECK(decoded.kind == LU_NATIVE_SHAPE_PLANE && decoded.component_width == 8U);
    for (size_t i = 0U; i < 4U; ++i) {
        CHECK(decoded.component_bits[i] == bits[i]);
    }
    std::vector<uint8_t> encoded(expected.size());
    CHECK(lu_native_shape_encode(&fmt, &decoded, encoded.data(), encoded.size(), nullptr) == LU_OK);
    CHECK(encoded == expected);

    lu_native_shape_value bad = decoded;
    bad.kind = LU_NATIVE_SHAPE_PLANE4F;
    std::vector<uint8_t> untouched(expected.size(), 0xAAU);
    CHECK(lu_native_shape_encode(&fmt, &bad, untouched.data(), untouched.size(), nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched[0] == 0xAAU && untouched.back() == 0xAAU);
}

void plane_pre_lwc_and_promotion(bool swapped) {
    const lu_native_shape_format fmt = format(LU_NATIVE_SHAPE_PLANE, GUE5_PRE, swapped);
    size_t size = 0U;
    CHECK(lu_native_shape_wire_size(&fmt, &size, nullptr) == LU_OK && size == 16U);
    std::vector<uint8_t> expected;
    const std::array<uint32_t, 4> bits = {0x3F800000U, 0x40000000U, 0x40400000U, 0x40800000U};
    for (const uint32_t bit : bits) {
        append_u32(expected, bit, swapped);
    }
    lu_native_shape_value decoded{};
    CHECK(lu_native_shape_decode(&fmt, expected.data(), expected.size(), &decoded, nullptr) ==
          LU_OK);
    CHECK(decoded.component_width == 4U);
    lu_native_shape_value promoted{};
    CHECK(lu_lwc_promote_native_shape(&fmt, &decoded, &promoted, nullptr) == LU_OK);
    CHECK(promoted.component_width == 8U);
    const std::array<uint64_t, 4> wide = {0x3FF0000000000000ULL, 0x4000000000000000ULL,
                                          0x4008000000000000ULL, 0x4010000000000000ULL};
    for (size_t i = 0U; i < 4U; ++i) {
        CHECK(promoted.component_bits[i] == wide[i]);
    }
    lu_native_shape_value high = decoded;
    high.component_bits[2] = 1ULL << 32U;
    std::vector<uint8_t> untouched_wire(expected.size(), 0xAAU);
    CHECK(lu_native_shape_encode(&fmt, &high, untouched_wire.data(), untouched_wire.size(),
                                 nullptr) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched_wire[0] == 0xAAU && untouched_wire.back() == 0xAAU);
    // Current-version wide input is not a pre-LWC promotion source.
    const lu_native_shape_format current = format(LU_NATIVE_SHAPE_PLANE, GUE5_LWC, swapped);
    lu_native_shape_value current_value{};
    current_value.kind = LU_NATIVE_SHAPE_PLANE;
    current_value.component_width = 8U;
    CHECK(lu_lwc_promote_native_shape(&current, &current_value, &promoted, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    // NaN payload is refused, infinity is preserved.
    lu_native_shape_value nan = decoded;
    nan.component_bits[0] = 0x7FC00001U;
    CHECK(lu_lwc_promote_native_shape(&fmt, &nan, &promoted, nullptr) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    lu_native_shape_value infinity = decoded;
    infinity.component_bits[1] = 0xFF800000U;
    lu_native_shape_value promoted_inf{};
    CHECK(lu_lwc_promote_native_shape(&fmt, &infinity, &promoted_inf, nullptr) == LU_OK);
    CHECK(promoted_inf.component_bits[1] == 0xFFF0000000000000ULL);
    // Explicit float variant never promotes.
    const lu_native_shape_format float_fmt = format(LU_NATIVE_SHAPE_PLANE4F, GUE5_PRE, swapped);
    lu_native_shape_value float_value = decoded;
    float_value.kind = LU_NATIVE_SHAPE_PLANE4F;
    CHECK(lu_lwc_promote_native_shape(&float_fmt, &float_value, &promoted, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_native_shape_format bad_order = fmt;
    bad_order.swapped = 2U;
    CHECK(lu_lwc_promote_native_shape(&bad_order, &decoded, &promoted, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
}

void ray_and_sphere_variants() {
    const lu_native_shape_format ray = format(LU_NATIVE_SHAPE_RAY, GUE5_LWC, false);
    size_t size = 0U;
    CHECK(lu_native_shape_wire_size(&ray, &size, nullptr) == LU_OK && size == 56U);
    const lu_native_shape_format ray3f = format(LU_NATIVE_SHAPE_RAY3F, GUE5_LWC, true);
    CHECK(lu_native_shape_wire_size(&ray3f, &size, nullptr) == LU_OK && size == 28U);
    std::vector<uint8_t> bytes;
    const std::array<uint32_t, 7> lanes = {0x3F800000U, 0U, 0U, 0x3F800000U, 0U, 0U, 0x40A00000U};
    for (const uint32_t lane : lanes) {
        append_u32(bytes, lane, true);
    }
    lu_native_shape_value decoded{};
    CHECK(lu_native_shape_decode(&ray3f, bytes.data(), bytes.size(), &decoded, nullptr) == LU_OK);
    CHECK(decoded.kind == LU_NATIVE_SHAPE_RAY3F && decoded.component_width == 4U);
    for (size_t i = 0U; i < lanes.size(); ++i) {
        CHECK(decoded.component_bits[i] == lanes[i]);
    }
    CHECK(lu_native_shape_decode(&ray3f, bytes.data(), bytes.size() - 1U, &decoded, nullptr) ==
          LU_ERROR_MALFORMED_PROPERTY);

    const lu_native_shape_format sphere3f = format(LU_NATIVE_SHAPE_SPHERE3F, GUE5_LWC, false);
    CHECK(lu_native_shape_wire_size(&sphere3f, &size, nullptr) == LU_OK && size == 16U);
    const lu_native_shape_format sphere = format(LU_NATIVE_SHAPE_SPHERE, GUE5_PRE, false);
    CHECK(lu_native_shape_wire_size(&sphere, &size, nullptr) == LU_OK && size == 16U);
    const lu_native_shape_format two = format(LU_NATIVE_SHAPE_TWO_VECTORS, GUE5_LWC, false);
    CHECK(lu_native_shape_wire_size(&two, &size, nullptr) == LU_OK && size == 48U);
    const lu_native_shape_format two_pre = format(LU_NATIVE_SHAPE_TWO_VECTORS, GUE5_PRE, false);
    CHECK(lu_native_shape_wire_size(&two_pre, &size, nullptr) == LU_OK && size == 24U);

    const lu_native_shape_format unsupported = format(LU_NATIVE_SHAPE_PLANE, 9999, false);
    CHECK(lu_native_shape_wire_size(&unsupported, &size, nullptr) == LU_ERROR_UNSUPPORTED_VERSION);
}

} // namespace

int main() {
    plane_current(false);
    plane_current(true);
    plane_pre_lwc_and_promotion(false);
    plane_pre_lwc_and_promotion(true);
    ray_and_sphere_variants();
    return GFailures != 0 ? 1 : 0;
}

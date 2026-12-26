#include <libuasset/advanced/property/core_struct.h>

#include <array>
#include <bit>
#include <cstring>
#include <string_view>
#include <type_traits>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

namespace {

/** Public API section name for core struct diagnostics. */
constexpr const char* GSection = "core-struct";

/** All supported layouts have at most four 32-bit words or one 64-bit word. */
constexpr std::size_t GMaxWireSize = sizeof(uasset_core_struct_value::value.guid_words);
static_assert(std::endian::native == std::endian::little ||
              std::endian::native == std::endian::big);

/** The input is already known to be exactly wide enough. Copying through a
 * local unsigned integer avoids alignment/aliasing assumptions about the wire. */
template <typename T> T wire_word(T word, bool swapped) noexcept {
    static_assert(std::is_unsigned_v<T>);
    return (swapped != (std::endian::native == std::endian::big)) ? std::byteswap(word) : word;
}

/** Read one packed field, preserving the complete signed/unsigned bit pattern. */
template <typename T> T read_word(const uint8_t* data, bool swapped) noexcept {
    std::make_unsigned_t<T> bits;
    std::memcpy(&bits, data, sizeof(bits));
    return std::bit_cast<T>(wire_word(bits, swapped));
}

/** Write one packed field; in particular, a GUID is four words, not one
 * byte-swapped 16-byte integer. */
template <typename T> void write_word(uint8_t* out, T word, bool swapped) noexcept {
    const std::make_unsigned_t<T> bits =
        wire_word(std::bit_cast<std::make_unsigned_t<T>>(word), swapped);
    std::memcpy(out, &bits, sizeof(bits));
}

/** Report errors without allocating, even through the public C boundary. */
uasset_status core_error(uasset_error* error, uasset_status status, std::string_view message) {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

} // namespace

size_t uasset_core_struct_wire_size(uint32_t kind) {
    switch (kind) {
    case UASSET_CORE_GUID:
    case UASSET_CORE_INT_VECTOR4:
        return 4 * sizeof(uint32_t);
    case UASSET_CORE_COLOR:
    case UASSET_CORE_FRAME_NUMBER:
        return sizeof(uint32_t);
    case UASSET_CORE_INT_POINT:
        return 2 * sizeof(int32_t);
    case UASSET_CORE_INT_VECTOR:
        return 3 * sizeof(int32_t);
    case UASSET_CORE_DATETIME:
    case UASSET_CORE_TIMESPAN:
        return sizeof(int64_t);
    default:
        return 0;
    }
}

uasset_status uasset_core_struct_decode(uint32_t kind, uint8_t swapped, const uint8_t* data,
                                        size_t size, uasset_core_struct_value* out,
                                        uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected core struct decode failure", [&]() -> uasset_status {
            const size_t expected = uasset_core_struct_wire_size(kind);
            if (expected == 0 || swapped > 1 || data == nullptr || out == nullptr)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                  "Unknown kind or invalid decode argument");
            if (size != expected)
                return core_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                  "Incorrect core struct value length");
            uasset_core_struct_value result{};
            result.kind = kind;
            switch (kind) {
            case UASSET_CORE_GUID:
                for (size_t i = 0; i < size / sizeof(uint32_t); ++i)
                    result.value.guid_words[i] =
                        read_word<uint32_t>(data + i * sizeof(uint32_t), swapped);
                break;
            case UASSET_CORE_COLOR:
                result.value.packed_color = read_word<uint32_t>(data, swapped);
                break;
            case UASSET_CORE_FRAME_NUMBER:
                result.value.frame_number = read_word<int32_t>(data, swapped);
                break;
            case UASSET_CORE_DATETIME:
            case UASSET_CORE_TIMESPAN:
                result.value.ticks = read_word<int64_t>(data, swapped);
                break;
            case UASSET_CORE_INT_POINT:
            case UASSET_CORE_INT_VECTOR:
            case UASSET_CORE_INT_VECTOR4:
                for (size_t i = 0; i < std::size(result.value.coordinates); ++i)
                    result.value.coordinates[i] =
                        i < size / sizeof(int32_t)
                            ? read_word<int32_t>(data + i * sizeof(int32_t), swapped)
                            : 0;
                break;
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_core_struct_encode(const uasset_core_struct_value* value, uint8_t swapped,
                                        uint8_t* out, size_t size, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected core struct encode failure", [&]() -> uasset_status {
            if (value == nullptr || swapped > 1 || out == nullptr)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid encode argument");
            const size_t expected = uasset_core_struct_wire_size(value->kind);
            if (expected == 0 || size != expected)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                  "Unknown kind or incorrect output length");
            std::array<uint8_t, GMaxWireSize> buffer{};
            switch (value->kind) {
            case UASSET_CORE_GUID:
                for (size_t i = 0; i < size / sizeof(uint32_t); ++i)
                    write_word(buffer.data() + i * sizeof(uint32_t), value->value.guid_words[i],
                               swapped);
                break;
            case UASSET_CORE_COLOR:
                write_word(buffer.data(), value->value.packed_color, swapped);
                break;
            case UASSET_CORE_FRAME_NUMBER:
                write_word(buffer.data(), value->value.frame_number, swapped);
                break;
            case UASSET_CORE_DATETIME:
            case UASSET_CORE_TIMESPAN:
                write_word(buffer.data(), value->value.ticks, swapped);
                break;
            case UASSET_CORE_INT_POINT:
            case UASSET_CORE_INT_VECTOR:
            case UASSET_CORE_INT_VECTOR4:
                for (size_t i = 0; i < size / sizeof(int32_t); ++i)
                    write_word(buffer.data() + i * sizeof(int32_t), value->value.coordinates[i],
                               swapped);
                break;
            }
            std::memcpy(out, buffer.data(), size);
            return UASSET_OK;
        });
}

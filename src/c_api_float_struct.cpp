#include "libuasset/libuasset_float_struct.h"

#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <string_view>

#include "c_api_error_guard.h"
#include "c_api_internal.h"
#include "versioning.h"

namespace {

/** Public API section name for float struct diagnostics. */
constexpr const char* GSection = "float-struct";

constexpr size_t GTwoLanes = 2;
constexpr size_t GThreeLanes = 3;
constexpr size_t GFourLanes = 4;
constexpr size_t GMaxWireSize = sizeof(lu_float_struct_value::component_bits);

/** The stored kind determines component count and whether LWC alters width. */
struct TypeLayout {
    lu_float_struct_kind kind;
    size_t lanes;
    bool lwc;
};

constexpr TypeLayout GTypeLayouts[] = {{LU_FLOAT_STRUCT_VECTOR, GThreeLanes, true},
                                       {LU_FLOAT_STRUCT_VECTOR3F, GThreeLanes, false},
                                       {LU_FLOAT_STRUCT_QUAT, GFourLanes, true},
                                       {LU_FLOAT_STRUCT_QUAT4F, GFourLanes, false},
                                       {LU_FLOAT_STRUCT_VECTOR2D, GTwoLanes, true},
                                       {LU_FLOAT_STRUCT_VECTOR2F, GTwoLanes, false},
                                       {LU_FLOAT_STRUCT_VECTOR4, GFourLanes, true},
                                       {LU_FLOAT_STRUCT_VECTOR4F, GFourLanes, false},
                                       {LU_FLOAT_STRUCT_ROTATOR, GThreeLanes, true},
                                       {LU_FLOAT_STRUCT_ROTATOR3F, GThreeLanes, false},
                                       {LU_FLOAT_STRUCT_LINEAR_COLOR, GFourLanes, false}};

/** Look up a recognized type only; never infer a type from field count. */
const TypeLayout* type_layout(uint32_t kind) noexcept {
    for (const TypeLayout& candidate : GTypeLayouts) {
        if (kind == candidate.kind)
            return &candidate;
    }
    return nullptr;
}

static_assert(sizeof(uint32_t) == LU_FLOAT_STRUCT_BINARY32);
static_assert(sizeof(uint64_t) == LU_FLOAT_STRUCT_BINARY64);
static_assert(std::endian::native == std::endian::little ||
              std::endian::native == std::endian::big);

/** Established exact component count and width for a caller-known value. */
struct Layout {
    size_t lanes;
    size_t width;

    /** Number of bytes with no alignment padding. */
    size_t size() const noexcept {
        return lanes * width;
    }
};

/** Populate the library's bounded C diagnostic without allocation. */
lu_status float_struct_error(lu_error* error, lu_status status, std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

/** Resolve the actual wire layout from type and object versions, never data length. */
lu_status layout_for(const lu_float_struct_format* format, Layout& out, lu_error* error) noexcept {
    using namespace libuasset;
    if (format == nullptr || format->swapped > 1)
        return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid format or byte order");

    const TypeLayout* type = type_layout(format->kind);
    if (type == nullptr)
        return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT, "Unknown native float kind");

    const int32_t ue4 = format->file_version_ue4;
    const int32_t ue5 = format->file_version_ue5;
    if (ue4 < kOldestLoadableUE4Version || ue4 > kMaxSupportedUE4Version ||
        (ue5 != 0 && ue5 < kFirstUE5Version) || ue5 > kMaxSupportedUE5Version)
        return float_struct_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                                  "Native float codec object version outside supported bounds");

    PackageFileVersion versions;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    out.lanes = type->lanes;
    out.width = type->lwc && versions.ue5_at_least(ue5_version::kLargeWorldCoordinates)
                    ? LU_FLOAT_STRUCT_BINARY64
                    : LU_FLOAT_STRUCT_BINARY32;
    return LU_OK;
}

/** Transfer a whole word between wire and host byte order, with no arithmetic
 * on a float value even when a lane stores a signaling NaN. */
template <typename Word> Word swap_wire_word(Word word, bool swapped) noexcept {
    return swapped != (std::endian::native == std::endian::big) ? std::byteswap(word) : word;
}

/** Copy an unaligned packed word into its unsigned host representation. */
template <typename Word> Word read_word(const uint8_t* data, bool swapped) noexcept {
    Word word;
    std::memcpy(&word, data, sizeof(word));
    return swap_wire_word(word, swapped);
}

/** Write a packed word in the requested byte order. */
template <typename Word> void write_word(uint8_t* out, Word word, bool swapped) noexcept {
    const Word ordered = swap_wire_word(word, swapped);
    std::memcpy(out, &ordered, sizeof(ordered));
}

} // namespace

lu_status lu_float_struct_wire_size(const lu_float_struct_format* format, size_t* out_size,
                                    lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected float struct size failure", [&]() -> lu_status {
            if (out_size == nullptr)
                return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT, "Missing size output");
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK)
                return status;
            *out_size = layout.size();
            return LU_OK;
        });
}

lu_status lu_float_struct_decode(const lu_float_struct_format* format, const uint8_t* data,
                                 size_t size, lu_float_struct_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected float struct decode failure", [&]() -> lu_status {
            if (data == nullptr || out == nullptr)
                return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT,
                                          "Missing input bytes or value output");
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK)
                return status;
            if (size != layout.size())
                return float_struct_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                          "Incorrect value length");

            lu_float_struct_value value{};
            value.kind = format->kind;
            value.component_width = static_cast<uint32_t>(layout.width);
            for (size_t lane = 0; lane < layout.lanes; ++lane) {
                const uint8_t* word = data + lane * layout.width;
                value.component_bits[lane] = layout.width == LU_FLOAT_STRUCT_BINARY64
                                                 ? read_word<uint64_t>(word, format->swapped != 0)
                                                 : read_word<uint32_t>(word, format->swapped != 0);
            }
            *out = value;
            return LU_OK;
        });
}

lu_status lu_float_struct_encode(const lu_float_struct_format* format,
                                 const lu_float_struct_value* value, uint8_t* out, size_t size,
                                 lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected float struct encode failure", [&]() -> lu_status {
            if (value == nullptr || out == nullptr)
                return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT,
                                          "Missing input or output");
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK)
                return status;
            if (size != layout.size() || value->kind != format->kind ||
                value->component_width != layout.width)
                return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT,
                                          "Output size, kind or IEEE-754 component width mismatch");

            std::array<uint8_t, GMaxWireSize> buffer{};
            for (size_t lane = 0; lane < layout.lanes; ++lane) {
                uint8_t* word = buffer.data() + lane * layout.width;
                const uint64_t bits = value->component_bits[lane];
                if (layout.width == LU_FLOAT_STRUCT_BINARY64) {
                    write_word(word, bits, format->swapped != 0);
                } else {
                    if (bits > std::numeric_limits<uint32_t>::max())
                        return float_struct_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                  "Binary32 component has nonzero high bits");
                    write_word(word, static_cast<uint32_t>(bits), format->swapped != 0);
                }
            }
            std::memcpy(out, buffer.data(), size);
            return LU_OK;
        });
}

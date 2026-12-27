// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/string_validation.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace {

using libuasset::BinaryReader;
using libuasset::FString;
using libuasset::FUtf8String;
using libuasset::ParseLimits;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for dedicated string wire validation. */
constexpr const char* GSection = "string-validation";
/** Size of the signed int32 count prefix. */
constexpr std::size_t GCountPrefixBytes = 4U;
/** Number of bytes in one mandatory ANSI NUL terminator. */
constexpr std::size_t GAnsiTerminatorBytes = 1U;
/** Number of bytes in one mandatory UTF-16 0x0000 terminator unit. */
constexpr std::size_t GUtf16TerminatorBytes = 2U;
/** Documented legacy UTF-16 stop code unit. */
constexpr std::uint16_t GUtf16StopUnit = 0xFFFFU;
/** UTF-16 high surrogate range. */
constexpr std::uint16_t GHighSurrogateMin = 0xD800U;
constexpr std::uint16_t GHighSurrogateMax = 0xDBFFU;
/** UTF-16 low surrogate range. */
constexpr std::uint16_t GLowSurrogateMin = 0xDC00U;
constexpr std::uint16_t GLowSurrogateMax = 0xDFFFU;

/** Validates and installs a caller maximum into ParseLimits. */
Status configure_limit(std::uint64_t max_payload_units, ParseLimits& limits) {
    if (max_payload_units == 0U) {
        return {};
    }
    if (max_payload_units > std::numeric_limits<std::size_t>::max()) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                  "String payload limit exceeds host size_t range", GSection));
    }
    limits.max_string_characters = static_cast<std::size_t>(max_payload_units);
    return {};
}

/** Returns true when a unit is a UTF-16 high surrogate. */
bool is_high_surrogate(std::uint16_t unit) noexcept {
    return unit >= GHighSurrogateMin && unit <= GHighSurrogateMax;
}

/** Returns true when a unit is a UTF-16 low surrogate. */
bool is_low_surrogate(std::uint16_t unit) noexcept {
    return unit >= GLowSurrogateMin && unit <= GLowSurrogateMax;
}

/** Scans raw retained UTF-16 units before any legacy U+FFFF stop. */
void scan_utf16_units(const std::u16string& units,
                      uasset_string_wire_validation_info& info) noexcept {
    std::size_t decoded_units = 0U;
    for (std::size_t index = 0U; index < units.size(); ++index) {
        if (static_cast<std::uint16_t>(units[index]) == GUtf16StopUnit) {
            info.has_utf16_stop_unit = 1U;
            info.utf16_stop_unit_index = static_cast<std::uint64_t>(index);
            info.utf16_units_after_stop = static_cast<std::uint64_t>(units.size() - index - 1U);
            break;
        }
        decoded_units = index + 1U;
    }
    for (std::size_t index = 0U; index < decoded_units; ++index) {
        const std::uint16_t unit = static_cast<std::uint16_t>(units[index]);
        if (is_high_surrogate(unit)) {
            if (index + 1U < decoded_units &&
                is_low_surrogate(static_cast<std::uint16_t>(units[index + 1U]))) {
                ++info.surrogate_pair_count;
                ++index;
            } else {
                ++info.unpaired_high_surrogate_count;
            }
        } else if (is_low_surrogate(unit)) {
            ++info.unpaired_low_surrogate_count;
        }
    }
    info.utf16_decoded_unit_count = static_cast<std::uint64_t>(decoded_units);
    info.has_unpaired_surrogates =
        (info.unpaired_high_surrogate_count != 0U || info.unpaired_low_surrogate_count != 0U) ? 1U
                                                                                              : 0U;
}

/** Fills validation metadata from an already validated standard FString. */
void fill_fstring_info(const FString& value, size_t consumed,
                       uasset_string_wire_validation_info& info) noexcept {
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.wire_size = static_cast<std::uint64_t>(consumed);
    info.payload_offset = static_cast<std::uint64_t>(GCountPrefixBytes);
    if (value.encoded_as_zero_length) {
        info.kind = UASSET_STRING_WIRE_FSTRING_EMPTY;
        info.declared_count = 0;
        return;
    }
    if (value.is_wide()) {
        info.kind = UASSET_STRING_WIRE_FSTRING_UTF16;
        info.is_utf16 = 1U;
        info.declared_count = -static_cast<std::int32_t>(value.utf16.size() + 1U);
        info.payload_size = static_cast<std::uint64_t>(value.utf16.size() * GUtf16TerminatorBytes +
                                                       GUtf16TerminatorBytes);
        info.raw_unit_count = static_cast<std::uint64_t>(value.utf16.size());
        info.has_terminator = 1U;
        info.terminator_offset = info.wire_size - GUtf16TerminatorBytes;
        scan_utf16_units(value.utf16, info);
    } else {
        info.kind = UASSET_STRING_WIRE_FSTRING_ANSI;
        info.declared_count = static_cast<std::int32_t>(value.ansi.size() + 1U);
        info.payload_size = static_cast<std::uint64_t>(value.ansi.size() + GAnsiTerminatorBytes);
        info.raw_unit_count = static_cast<std::uint64_t>(value.ansi.size());
        info.has_terminator = 1U;
        info.terminator_offset = info.wire_size - GAnsiTerminatorBytes;
    }
    info.is_legacy_empty = value.is_legacy_empty_nul() ? 1U : 0U;
}

/** Counts valid UTF-8 code points and astral surrogate pairs from converted units. */
void scan_utf8_code_points(const std::u16string& units,
                           uasset_string_wire_validation_info& info) noexcept {
    std::size_t index = 0U;
    while (index < units.size()) {
        const std::uint16_t unit = static_cast<std::uint16_t>(units[index]);
        if (is_high_surrogate(unit) && index + 1U < units.size() &&
            is_low_surrogate(static_cast<std::uint16_t>(units[index + 1U]))) {
            ++info.surrogate_pair_count;
            ++info.utf8_code_point_count;
            index += 2U;
        } else {
            ++info.utf8_code_point_count;
            ++index;
        }
    }
}

/** Fills validation metadata from an already validated FUtf8String. */
Status fill_utf8_info(const FUtf8String& value, size_t consumed,
                      uasset_string_wire_validation_info& info) {
    const ValueResult<std::u16string> validated = libuasset::utf8_to_utf16(value.bytes);
    if (!validated) {
        return std::unexpected(validated.error());
    }
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.kind = UASSET_STRING_WIRE_UTF8;
    info.declared_count = static_cast<std::int32_t>(value.bytes.size());
    info.utf8_valid = 1U;
    info.wire_size = static_cast<std::uint64_t>(consumed);
    info.payload_offset = static_cast<std::uint64_t>(GCountPrefixBytes);
    info.payload_size = static_cast<std::uint64_t>(value.bytes.size());
    info.raw_unit_count = static_cast<std::uint64_t>(value.bytes.size());
    scan_utf8_code_points(*validated, info);
    return {};
}

} // namespace

uasset_status uasset_fstring_validate_wire(uint8_t swapped, const uint8_t* data, size_t size,
                                           uint64_t max_payload_units,
                                           uasset_string_wire_validation_info* out,
                                           size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || data == nullptr || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Byte order, input, output and consumed count are required",
                                    GSection);
            }
            ParseLimits limits;
            const Status configured = configure_limit(max_payload_units, limits);
            if (!configured) {
                return set_error(error, configured.error());
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped != 0U);
            const ValueResult<FString> parsed = reader.read_fstring(limits);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            uasset_string_wire_validation_info result;
            std::memset(&result, 0, sizeof(result));
            fill_fstring_info(*parsed, static_cast<size_t>(reader.position()), result);
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected FString wire validation failure");
}

uasset_status uasset_utf8_string_validate_wire(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint64_t max_payload_units,
                                               uasset_string_wire_validation_info* out,
                                               size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || data == nullptr || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Byte order, input, output and consumed count are required",
                                    GSection);
            }
            ParseLimits limits;
            const Status configured = configure_limit(max_payload_units, limits);
            if (!configured) {
                return set_error(error, configured.error());
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped != 0U);
            const ValueResult<FUtf8String> parsed = reader.read_utf8_string(limits);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            uasset_string_wire_validation_info result;
            std::memset(&result, 0, sizeof(result));
            const Status filled =
                fill_utf8_info(*parsed, static_cast<size_t>(reader.position()), result);
            if (!filled) {
                return set_error(error, filled.error());
            }
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected FUtf8String wire validation failure");
}

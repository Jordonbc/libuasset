// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/binary_primitives.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr unsigned int GBitsPerByte = 8U;
constexpr std::uint16_t GByteMask16 = 0xFFU;
constexpr std::uint32_t GByteMask32 = 0xFFU;
constexpr std::uint32_t GEngineMajor = 5U;
constexpr std::uint32_t GEngineMinor = 9U;
constexpr std::uint32_t GEnginePatch = 1U;
constexpr std::uint32_t GLicenseeFlagBit = 0x80000000U;
constexpr std::uint32_t GChangelistNumber = 0x2AU;

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> GBitsPerByte) & GByteMask16));
        out.push_back(static_cast<std::uint8_t>(value & GByteMask16));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & GByteMask16));
        out.push_back(static_cast<std::uint8_t>((value >> GBitsPerByte) & GByteMask16));
    }
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & GByteMask32));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & GByteMask32));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & GByteMask32));
        out.push_back(static_cast<std::uint8_t>(value & GByteMask32));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & GByteMask32));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & GByteMask32));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & GByteMask32));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & GByteMask32));
    }
}

void append_ascii_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    if (length == 0U) {
        append_u32(out, 0U, swapped);
        return;
    }
    append_u32(out, static_cast<std::uint32_t>(length + 1U), swapped);
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

std::vector<std::uint8_t> make_engine_version_bytes(std::uint16_t major, std::uint16_t minor,
                                                    std::uint16_t patch, std::uint32_t changelist,
                                                    const char* branch, bool swapped) {
    std::vector<std::uint8_t> out;
    append_u16(out, major, swapped);
    append_u16(out, minor, swapped);
    append_u16(out, patch, swapped);
    append_u32(out, changelist, swapped);
    append_ascii_fstring(out, branch, swapped);
    return out;
}

void test_engine_version_decode_both_endian() {
    for (const bool swapped : {false, true}) {
        const std::uint8_t order = swapped ? 1U : 0U;
        const std::vector<std::uint8_t> base = make_engine_version_bytes(
            static_cast<std::uint16_t>(GEngineMajor), static_cast<std::uint16_t>(GEngineMinor),
            static_cast<std::uint16_t>(GEnginePatch), GLicenseeFlagBit | GChangelistNumber, "Main",
            swapped);
        CHECK(base.size() == 19U);
        std::vector<std::uint8_t> input = base;
        input.push_back(0xEEU); // Trailing data is permitted and not consumed.

        uasset_engine_version_info info;
        std::memset(&info, 0x5A, sizeof(info));
        uasset_string branch;
        branch.data = nullptr;
        branch.length = 123U;
        std::size_t consumed = 77U;
        uasset_error error = {};
        CHECK(uasset_engine_version_decode(order, input.data(), input.size(), &info, &branch,
                                           &consumed, &error) == UASSET_OK);
        CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
        CHECK(info.present == 1U);
        CHECK(info.major == GEngineMajor && info.minor == GEngineMinor &&
              info.patch == GEnginePatch);
        CHECK(info.is_licensee_build == 1U);
        CHECK(info.changelist == (GLicenseeFlagBit | GChangelistNumber));
        CHECK(info.changelist_number == GChangelistNumber);
        CHECK(branch.data != nullptr);
        if (branch.data != nullptr) {
            CHECK(branch.length == 4U && std::string(branch.data, branch.length) == "Main");
        }
        CHECK(consumed == base.size());
        uasset_string_release(&branch);

        const std::vector<std::uint8_t> plain = make_engine_version_bytes(
            static_cast<std::uint16_t>(GEngineMajor), static_cast<std::uint16_t>(GEngineMinor), 0U,
            static_cast<std::uint32_t>(GChangelistNumber), "", swapped);
        CHECK(plain.size() == 14U);
        std::memset(&info, 0, sizeof(info));
        branch = uasset_string{};
        consumed = 0U;
        CHECK(uasset_engine_version_decode(order, plain.data(), plain.size(), &info, &branch,
                                           &consumed, nullptr) == UASSET_OK);
        CHECK(info.major == GEngineMajor && info.minor == GEngineMinor && info.patch == 0U);
        CHECK(info.is_licensee_build == 0U);
        CHECK(info.changelist == GChangelistNumber);
        CHECK(info.changelist_number == GChangelistNumber);
        CHECK(branch.data != nullptr && branch.length == 0U);
        CHECK(consumed == plain.size());
        uasset_string_release(&branch);

        // Truncation, missing terminator and malformed UTF-16-free branch fail atomically.
        std::vector<std::uint8_t> truncated = base;
        truncated.pop_back();
        std::vector<std::uint8_t> missing_terminator = base;
        missing_terminator.back() = static_cast<std::uint8_t>('X');
        for (const std::vector<std::uint8_t>& bad : {truncated, missing_terminator}) {
            uasset_engine_version_info bad_info;
            std::memset(&bad_info, 0x5A, sizeof(bad_info));
            const uasset_engine_version_info before_info = bad_info;
            uasset_string bad_branch;
            bad_branch.data = nullptr;
            bad_branch.length = 9U;
            const uasset_string before_branch = bad_branch;
            std::size_t bad_consumed = 55U;
            CHECK(uasset_engine_version_decode(order, bad.data(), bad.size(), &bad_info,
                                               &bad_branch, &bad_consumed,
                                               nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(std::memcmp(&bad_info, &before_info, sizeof(bad_info)) == 0);
            CHECK(bad_branch.data == before_branch.data &&
                  bad_branch.length == before_branch.length);
            CHECK(bad_consumed == 55U);
        }
    }

    // Argument validation leaves outputs unchanged.
    const std::uint8_t tiny = 0U;
    uasset_engine_version_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_engine_version_info before_info = info;
    uasset_string branch;
    branch.data = nullptr;
    branch.length = 3U;
    std::size_t consumed = 44U;
    CHECK(uasset_engine_version_decode(2U, &tiny, 1U, &info, &branch, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_engine_version_decode(0U, nullptr, 1U, &info, &branch, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_engine_version_decode(0U, &tiny, 1U, nullptr, &branch, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_engine_version_decode(0U, &tiny, 1U, &info, nullptr, &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_engine_version_decode(0U, &tiny, 1U, &info, &branch, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(branch.data == nullptr && branch.length == 3U && consumed == 44U);
    CHECK(uasset_engine_version_decode(0U, &tiny, 0U, &info, &branch, &consumed, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
}

void test_packed_integer_decode() {
    {
        const std::vector<std::uint8_t> bytes = {0x59U, 0x04U, 0xEEU};
        std::uint32_t value32 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u32_decode(bytes.data(), bytes.size(), &value32, &consumed, nullptr) ==
              UASSET_OK);
        CHECK(value32 == 300U && consumed == 2U);
        std::uint64_t value64 = 0U;
        consumed = 0U;
        CHECK(uasset_packed_u64_decode(bytes.data(), bytes.size(), &value64, &consumed, nullptr) ==
              UASSET_OK);
        CHECK(value64 == 300U && consumed == 2U);
    }
    {
        const std::vector<std::uint8_t> bytes = {0x00U};
        std::uint32_t value32 = 7U;
        std::size_t consumed = 9U;
        CHECK(uasset_packed_u32_decode(bytes.data(), bytes.size(), &value32, &consumed, nullptr) ==
              UASSET_OK);
        CHECK(value32 == 0U && consumed == 1U);
    }
    {
        const std::vector<std::uint8_t> max_u32 = {0xFFU, 0xFFU, 0xFFU, 0xFFU, 0x1EU};
        std::uint32_t value32 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u32_decode(max_u32.data(), max_u32.size(), &value32, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value32 == 0xFFFFFFFFU && consumed == max_u32.size());
        std::uint64_t value64 = 0U;
        CHECK(uasset_packed_u64_decode(max_u32.data(), max_u32.size(), &value64, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value64 == 0xFFFFFFFFULL && consumed == max_u32.size());
    }
    {
        const std::vector<std::uint8_t> max_u64 = {0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU,
                                                   0xFFU, 0xFFU, 0xFFU, 0xFFU, 0x02U};
        std::uint64_t value64 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u64_decode(max_u64.data(), max_u64.size(), &value64, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value64 == 0xFFFFFFFFFFFFFFFFULL && consumed == max_u64.size());
    }
    {
        // 10-byte legacy widened encodings: value 1 with trailing zero groups.
        std::vector<std::uint8_t> widened(10U, 0x01U);
        widened[0] = 0x03U;
        widened[9] = 0x00U;
        std::uint32_t value32 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u32_decode(widened.data(), widened.size(), &value32, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value32 == 1U && consumed == 10U);
        std::uint64_t value64 = 0U;
        CHECK(uasset_packed_u64_decode(widened.data(), widened.size(), &value64, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value64 == 1U && consumed == 10U);
    }
    {
        // 10-byte encoding of bit 63 is valid for u64 but outside u32.
        std::vector<std::uint8_t> high_bit(10U, 0x01U);
        high_bit[9] = 0x02U;
        std::uint64_t value64 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u64_decode(high_bit.data(), high_bit.size(), &value64, &consumed,
                                       nullptr) == UASSET_OK);
        CHECK(value64 == 0x8000000000000000ULL && consumed == 10U);
        std::uint32_t value32 = 0xDEADBEEFU;
        consumed = 33U;
        CHECK(uasset_packed_u32_decode(high_bit.data(), high_bit.size(), &value32, &consumed,
                                       nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(value32 == 0xDEADBEEFU && consumed == 33U);
    }
    {
        // 64-bit value outside uint32 is valid for u64 and rejected for u32.
        const std::vector<std::uint8_t> wide = {0x01U, 0x01U, 0x01U, 0x01U, 0x20U};
        std::uint64_t value64 = 0U;
        std::size_t consumed = 0U;
        CHECK(uasset_packed_u64_decode(wide.data(), wide.size(), &value64, &consumed, nullptr) ==
              UASSET_OK);
        CHECK(value64 == 0x100000000ULL && consumed == wide.size());
        std::uint32_t value32 = 5U;
        CHECK(uasset_packed_u32_decode(wide.data(), wide.size(), &value32, &consumed, nullptr) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(value32 == 5U);
    }
    {
        // Overlong (11 bytes) and 64-bit overflow are rejected atomically.
        std::vector<std::uint8_t> overlong(11U, 0x01U);
        overlong[10] = 0x00U;
        std::vector<std::uint8_t> overflow(10U, 0x01U);
        overflow[9] = 0x04U;
        for (const std::vector<std::uint8_t>& bad : {overlong, overflow}) {
            std::uint32_t value32 = 0x12345678U;
            std::size_t consumed32 = 22U;
            CHECK(uasset_packed_u32_decode(bad.data(), bad.size(), &value32, &consumed32,
                                           nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(value32 == 0x12345678U && consumed32 == 22U);
            std::uint64_t value64 = 0x123456789ABCDEF0ULL;
            std::size_t consumed64 = 23U;
            CHECK(uasset_packed_u64_decode(bad.data(), bad.size(), &value64, &consumed64,
                                           nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(value64 == 0x123456789ABCDEF0ULL && consumed64 == 23U);
        }
    }
    {
        const std::uint8_t byte = 0U;
        std::uint32_t value32 = 4U;
        std::size_t consumed = 5U;
        CHECK(uasset_packed_u32_decode(nullptr, 1U, &value32, &consumed, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_packed_u32_decode(&byte, 1U, nullptr, &consumed, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_packed_u32_decode(&byte, 1U, &value32, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_packed_u32_decode(&byte, 0U, &value32, &consumed, nullptr) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(value32 == 4U && consumed == 5U);
        std::uint64_t value64 = 6U;
        CHECK(uasset_packed_u64_decode(nullptr, 1U, &value64, &consumed, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_packed_u64_decode(&byte, 0U, &value64, &consumed, nullptr) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(value64 == 6U && consumed == 5U);
    }
}

void apply_current_summary(uasset_package& handle) {
    libuasset::PackageSummary& summary = handle.package.summary;
    summary.versions.legacy_file_version = -9;
    summary.versions.legacy_ue3_field_present = true;
    summary.versions.ue4 = libuasset::kCurrentUE4Version;
    summary.versions.ue5 = libuasset::kCurrentUE5Version;
    summary.versions.ue5_field_present = true;
    summary.versions.licensee = 0;
    summary.has_saved_hash = true;
    summary.has_legacy_guid = false;
    summary.has_persistent_guid = true;
    summary.has_owner_persistent_guid = false;
    summary.has_saved_by_engine_version = true;
    summary.has_compatible_with_engine_version = true;
    summary.has_legacy_engine_changelist = false;
}

void test_version_layout_both_byte_orders() {
    for (const bool swapped : {false, true}) {
        uasset_package handle{};
        apply_current_summary(handle);
        handle.package.byte_swapped = swapped;
        uasset_package_version_layout layout;
        std::memset(&layout, 0x5A, sizeof(layout));
        CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) == UASSET_OK);
        CHECK(layout.struct_size == static_cast<std::uint32_t>(sizeof(layout)));
        CHECK(layout.legacy_file_version == -9);
        CHECK(layout.has_legacy_ue3_version_field == 1U);
        CHECK(layout.has_file_version_ue5_field == 1U);
        CHECK(layout.has_saved_hash_field == 1U);
        CHECK(layout.has_legacy_package_guid_field == 0U);
        CHECK(layout.has_persistent_package_guid_field == 1U);
        CHECK(layout.has_owner_persistent_package_guid_field == 0U);
        CHECK(layout.has_saved_by_engine_version_field == 1U);
        CHECK(layout.has_compatible_with_engine_version_field == 1U);
        CHECK(layout.has_legacy_engine_changelist_field == 0U);
        CHECK(layout.exports_use_64bit_sizes == 1U);
        CHECK(layout.custom_version_wire_format == UASSET_CUSTOM_VERSION_WIRE_OPTIMIZED);
        CHECK(layout.reserved == 0U);

        handle.package.summary.versions.ue4 = libuasset::ue4_version::k64BitExportMapSizes - 1;
        CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) == UASSET_OK);
        CHECK(layout.exports_use_64bit_sizes == 0U);
        handle.package.summary.versions.ue4 = libuasset::ue4_version::k64BitExportMapSizes;
        CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) == UASSET_OK);
        CHECK(layout.exports_use_64bit_sizes == 1U);
    }
}

void test_version_layout_gates() {
    {
        uasset_package handle{};
        apply_current_summary(handle);
        libuasset::PackageSummary& summary = handle.package.summary;
        summary.versions.legacy_file_version = -4;
        summary.versions.legacy_ue3_field_present = false;
        summary.versions.ue4 = 214;
        summary.versions.ue5 = 0;
        summary.versions.ue5_field_present = false;
        summary.has_saved_hash = false;
        summary.has_legacy_guid = true;
        summary.has_persistent_guid = false;
        summary.has_owner_persistent_guid = false;
        summary.has_saved_by_engine_version = false;
        summary.has_compatible_with_engine_version = false;
        summary.has_legacy_engine_changelist = true;
        uasset_package_version_layout layout{};
        CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) == UASSET_OK);
        CHECK(layout.legacy_file_version == -4);
        CHECK(layout.has_legacy_ue3_version_field == 0U);
        CHECK(layout.has_file_version_ue5_field == 0U);
        CHECK(layout.has_saved_hash_field == 0U);
        CHECK(layout.has_legacy_package_guid_field == 1U);
        CHECK(layout.has_persistent_package_guid_field == 0U);
        CHECK(layout.has_owner_persistent_package_guid_field == 0U);
        CHECK(layout.has_saved_by_engine_version_field == 0U);
        CHECK(layout.has_compatible_with_engine_version_field == 0U);
        CHECK(layout.has_legacy_engine_changelist_field == 1U);
        CHECK(layout.exports_use_64bit_sizes == 0U);
        CHECK(layout.custom_version_wire_format == UASSET_CUSTOM_VERSION_WIRE_GUID_FRIENDLY);
    }
    for (const std::int32_t legacy : {-9, -8, -6, -5, -4, -3, -2, -1}) {
        uasset_package handle{};
        apply_current_summary(handle);
        handle.package.summary.versions.legacy_file_version = legacy;
        handle.package.summary.versions.legacy_ue3_field_present = legacy != -4;
        handle.package.summary.versions.ue5_field_present = legacy <= -8;
        uasset_package_version_layout layout{};
        CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) == UASSET_OK);
        CHECK(layout.has_legacy_ue3_version_field == (legacy != -4 ? 1U : 0U));
        CHECK(layout.has_file_version_ue5_field == (legacy <= -8 ? 1U : 0U));
        const std::uint8_t expected_format = legacy == -1   ? UASSET_CUSTOM_VERSION_WIRE_NONE
                                             : legacy == -2 ? UASSET_CUSTOM_VERSION_WIRE_ENUM_TAG
                                             : legacy <= -3 && legacy >= -5
                                                 ? UASSET_CUSTOM_VERSION_WIRE_GUID_FRIENDLY
                                                 : UASSET_CUSTOM_VERSION_WIRE_OPTIMIZED;
        CHECK(layout.custom_version_wire_format == expected_format);
    }
    {
        uasset_package handle{};
        apply_current_summary(handle);
        for (const std::int32_t bad : {0, -10}) {
            handle.package.summary.versions.legacy_file_version = bad;
            uasset_package_version_layout layout;
            std::memset(&layout, 0x5A, sizeof(layout));
            const uasset_package_version_layout before = layout;
            CHECK(uasset_package_get_version_layout(&handle, &layout, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_VERSION);
            CHECK(std::memcmp(&layout, &before, sizeof(layout)) == 0);
        }
        uasset_package_version_layout layout;
        std::memset(&layout, 0x5A, sizeof(layout));
        const uasset_package_version_layout before = layout;
        CHECK(uasset_package_get_version_layout(nullptr, &layout, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_get_version_layout(&handle, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&layout, &before, sizeof(layout)) == 0);
    }
}

} // namespace

int main() {
    test_engine_version_decode_both_endian();
    test_packed_integer_decode();
    test_version_layout_both_byte_orders();
    test_version_layout_gates();
    if (GFailures == 0) {
        std::printf("[PASS] unit.binary_primitives\n");
        return 0;
    }
    std::fprintf(stderr, "%d binary primitive check(s) failed\n", GFailures);
    return 1;
}

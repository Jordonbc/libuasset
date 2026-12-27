// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace version_gate_test {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

inline constexpr std::uint32_t kWordBytes = 4U;
inline constexpr std::uint32_t kGuidWords = 4U;
inline constexpr std::uint32_t kBitsPerByte = 8U;
inline constexpr std::uint32_t kBytesPerWideWord = 8U;
inline constexpr std::uint8_t kPayloadSentinelByte = 0xE5U;
inline constexpr std::uint32_t kStandardNameCount = 6U;
inline constexpr std::uint32_t kCoreNameIndex = 1U;
inline constexpr std::uint32_t kPackageNameIndex = 2U;
inline constexpr std::uint32_t kClassNameIndex = 3U;
inline constexpr std::uint32_t kObjectNameIndex = 4U;
inline constexpr std::uint32_t kAssetNameIndex = 5U;

/** Appends one little-endian or byte-swapped 32-bit word. */
inline void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    std::array<std::uint8_t, kWordBytes> bytes{};
    for (std::uint32_t index = 0U; index < kWordBytes; ++index) {
        const std::uint32_t shift_index = swapped ? kWordBytes - 1U - index : index;
        bytes[index] = static_cast<std::uint8_t>((value >> (kBitsPerByte * shift_index)) & 0xFFU);
    }
    out.insert(out.end(), bytes.begin(), bytes.end());
}

/** Appends one signed 32-bit word. */
inline void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends one little-endian or byte-swapped 64-bit word. */
inline void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    std::array<std::uint8_t, kBytesPerWideWord> bytes{};
    for (std::uint32_t index = 0U; index < kBytesPerWideWord; ++index) {
        const std::uint32_t shift_index = swapped ? kBytesPerWideWord - 1U - index : index;
        bytes[index] = static_cast<std::uint8_t>((value >> (kBitsPerByte * shift_index)) & 0xFFULL);
    }
    out.insert(out.end(), bytes.begin(), bytes.end());
}

/** Appends one signed 64-bit word. */
inline void put_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    put_u64(out, static_cast<std::uint64_t>(value), swapped);
}

/** Appends an FName reference as index and number words. */
inline void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
                     std::uint32_t number = 0U) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

/** Appends an FGuid in four native word orderings. */
inline void put_guid(std::vector<std::uint8_t>& out, const std::uint32_t words[kGuidWords],
                     bool swapped) {
    for (std::uint32_t index = 0U; index < kGuidWords; ++index) {
        put_u32(out, words[index], swapped);
    }
}

/** Appends an ANSI FString including its length and NUL terminator. */
inline void put_fstring_ansi(std::vector<std::uint8_t>& out, const std::string& text,
                             bool swapped) {
    put_i32(out, static_cast<std::int32_t>(text.size() + 1U), swapped);
    for (const char character : text) {
        out.push_back(static_cast<std::uint8_t>(character));
    }
    out.push_back(0U);
}

/** True for statuses reported for truncated or malformed wire fields. */
inline bool status_is_malformed(uasset_status status) {
    return status == UASSET_ERROR_MALFORMED_STRUCTURE || status == UASSET_ERROR_MALFORMED_PROPERTY;
}

/**
 * Creates a programmatic package with the standard package/object imports.
 *
 * The first six names must be None, /Script/CoreUObject, Package, Class,
 * Object and Asset in that order, matching the indices used by the imports.
 */
inline PackageOwner make_package(const std::vector<std::string>& names, std::int32_t ue4,
                                 std::int32_t ue5, bool swapped) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    if (owner == nullptr) {
        return owner;
    }
    owner->package.summary.versions.ue4 = ue4;
    owner->package.summary.versions.ue5 = ue5;
    owner->package.summary.byte_swapped = swapped;
    owner->package.byte_swapped = swapped;
    std::uint32_t index = 0U;
    for (const std::string& name : names) {
        if (uasset_package_add_name(owner.get(), name.c_str(), &index, nullptr) != UASSET_OK) {
            owner.reset();
            return owner;
        }
    }
    if (names.size() < kStandardNameCount) {
        owner.reset();
        return owner;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(kCoreNameIndex);
    import.class_name.index = static_cast<std::int32_t>(kPackageNameIndex);
    import.object_name.index = static_cast<std::int32_t>(kCoreNameIndex);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    import.class_name.index = static_cast<std::int32_t>(kClassNameIndex);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(kObjectNameIndex);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    return owner;
}

/** A package with one export whose script range encloses the supplied stream. */
struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

/**
 * Builds a package and export containing stream as the tagged property range.
 *
 * The export payload appends one sentinel byte after the declared script
 * range so range-bounded decoding cannot read through the end of the payload.
 */
inline Fixture make_fixture(const std::vector<std::string>& names,
                            const std::vector<std::uint8_t>& stream, std::int32_t ue4,
                            std::int32_t ue5, bool swapped) {
    Fixture fixture;
    fixture.owner = make_package(names, ue4, ue5, swapped);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    fixture.payload = stream;
    const std::int64_t stream_length = static_cast<std::int64_t>(stream.size());
    fixture.payload.push_back(kPayloadSentinelByte);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(kAssetNameIndex);
    entry.first_export_dependency = -1;
    if (ue5 >= libuasset::ue5_version::kScriptSerializationOffset) {
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = stream_length;
    }
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &export_index, nullptr) != UASSET_OK) {
        fixture.owner.reset();
        return fixture;
    }
    fixture.range.offset = 0U;
    fixture.range.length = static_cast<std::uint64_t>(stream.size());
    fixture.range.export_index = export_index;
    fixture.range.class_stream = 0U;
    return fixture;
}

} // namespace version_gate_test

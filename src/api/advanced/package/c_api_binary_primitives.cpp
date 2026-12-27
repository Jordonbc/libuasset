// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/binary_primitives.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace {

using libuasset::BinaryReader;
using libuasset::EngineVersion;
using libuasset::PackageFileVersion;
using libuasset::PackageSummary;
using libuasset::ParseLimits;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for primitive wire and version-layout helpers. */
constexpr const char* GSection = "binary-primitives";
/** Byte-order selector value for canonical little-endian wire reads. */
constexpr std::uint8_t GLittleEndian = 0U;
/** Byte-order selector value for byte-swapped wire reads. */
constexpr std::uint8_t GBigEndian = 1U;
/** Legacy file version selecting the container-absent format. */
constexpr std::int32_t GLegacyNoCustomVersions = -1;
/** Legacy file version selecting enum-tag custom-version entries. */
constexpr std::int32_t GLegacyTaggedCustomVersions = -2;
/** Oldest legacy version using GUID plus friendly-name entries. */
constexpr std::int32_t GLegacyGuidFriendlyMinimum = -5;
/** Newest legacy version using GUID plus friendly-name entries. */
constexpr std::int32_t GLegacyGuidFriendlyMaximum = -3;
/** Newest legacy version using optimized GUID plus int32 entries. */
constexpr std::int32_t GLegacyOptimizedMaximum = -6;
/** First non-negative legacy value; these are unsupported UE3 generations. */
constexpr std::int32_t GFirstUnsupportedLegacy = 0;

/** Classifies one stored legacy format generation into a wire container form. */
bool classify_custom_version_format(std::int32_t legacy_file_version,
                                    std::uint8_t& out_format) noexcept {
    if (legacy_file_version >= GFirstUnsupportedLegacy ||
        legacy_file_version < libuasset::kOldestSupportedLegacyFileVersion) {
        return false;
    }
    if (legacy_file_version == GLegacyNoCustomVersions) {
        out_format = UASSET_CUSTOM_VERSION_WIRE_NONE;
    } else if (legacy_file_version == GLegacyTaggedCustomVersions) {
        out_format = UASSET_CUSTOM_VERSION_WIRE_ENUM_TAG;
    } else if (legacy_file_version >= GLegacyGuidFriendlyMinimum &&
               legacy_file_version <= GLegacyGuidFriendlyMaximum) {
        out_format = UASSET_CUSTOM_VERSION_WIRE_GUID_FRIENDLY;
    } else if (legacy_file_version <= GLegacyOptimizedMaximum) {
        out_format = UASSET_CUSTOM_VERSION_WIRE_OPTIMIZED;
    } else {
        return false;
    }
    return true;
}

/** Builds public engine-version metadata from one decoded wire value. */
uasset_engine_version_info engine_version_info(const EngineVersion& version) noexcept {
    uasset_engine_version_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.major = version.major;
    info.minor = version.minor;
    info.patch = version.patch;
    info.present = 1U;
    info.is_licensee_build = version.is_licensee_build() ? 1U : 0U;
    info.changelist = version.changelist;
    info.changelist_number = version.changelist_number();
    return info;
}

} // namespace

uasset_status uasset_engine_version_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                           uasset_engine_version_info* out_info,
                                           uasset_string* out_branch, size_t* out_consumed,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((swapped != GLittleEndian && swapped != GBigEndian) || data == nullptr ||
                out_info == nullptr || out_branch == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Byte order, input, metadata, branch and consumed outputs "
                                    "are required",
                                    GSection);
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped == GBigEndian);
            const ValueResult<EngineVersion> parsed = reader.read_engine_version(ParseLimits{});
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            uasset_string branch{};
            const uasset_status branch_status =
                make_uasset_string(parsed->branch.to_utf8(), &branch, error);
            if (branch_status != UASSET_OK) {
                return branch_status;
            }
            const uasset_engine_version_info info = engine_version_info(*parsed);
            const size_t consumed = static_cast<size_t>(reader.position());
            *out_info = info;
            *out_branch = branch;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected binary primitive decode error");
}

uasset_status uasset_packed_u32_decode(const uint8_t* data, size_t size, uint32_t* out_value,
                                       size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_value == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input, value and consumed outputs are required", GSection);
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size));
            const ValueResult<std::uint32_t> value = reader.read_packed_u32();
            if (!value) {
                return set_error(error, value.error());
            }
            const uint32_t decoded = *value;
            const size_t consumed = static_cast<size_t>(reader.position());
            *out_value = decoded;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected packed 32-bit integer decode error");
}

uasset_status uasset_packed_u64_decode(const uint8_t* data, size_t size, uint64_t* out_value,
                                       size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_value == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input, value and consumed outputs are required", GSection);
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size));
            const ValueResult<std::uint64_t> value = reader.read_packed_u64();
            if (!value) {
                return set_error(error, value.error());
            }
            const uint64_t decoded = *value;
            const size_t consumed = static_cast<size_t>(reader.position());
            *out_value = decoded;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected packed 64-bit integer decode error");
}

uasset_status uasset_package_get_version_layout(const uasset_package* package,
                                                uasset_package_version_layout* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and layout output are required", GSection);
            }
            const PackageSummary& summary = package->package.summary;
            const PackageFileVersion& versions = summary.versions;
            std::uint8_t custom_version_wire_format = UASSET_CUSTOM_VERSION_WIRE_NONE;
            if (!classify_custom_version_format(versions.legacy_file_version,
                                                custom_version_wire_format)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_VERSION,
                    "LegacyFileVersion is outside the supported -9..-1 format range", GSection);
            }
            uasset_package_version_layout layout{};
            layout.struct_size = static_cast<std::uint32_t>(sizeof(layout));
            layout.legacy_file_version = versions.legacy_file_version;
            layout.has_legacy_ue3_version_field = versions.legacy_ue3_field_present ? 1U : 0U;
            layout.has_file_version_ue5_field = versions.ue5_field_present ? 1U : 0U;
            layout.has_saved_hash_field = summary.has_saved_hash ? 1U : 0U;
            layout.has_legacy_package_guid_field = summary.has_legacy_guid ? 1U : 0U;
            layout.has_persistent_package_guid_field = summary.has_persistent_guid ? 1U : 0U;
            layout.has_owner_persistent_package_guid_field =
                summary.has_owner_persistent_guid ? 1U : 0U;
            layout.has_saved_by_engine_version_field =
                summary.has_saved_by_engine_version ? 1U : 0U;
            layout.has_compatible_with_engine_version_field =
                summary.has_compatible_with_engine_version ? 1U : 0U;
            layout.has_legacy_engine_changelist_field =
                summary.has_legacy_engine_changelist ? 1U : 0U;
            layout.exports_use_64bit_sizes =
                versions.ue4_at_least(libuasset::ue4_version::k64BitExportMapSizes) ? 1U : 0U;
            layout.custom_version_wire_format = custom_version_wire_format;
            *out = layout;
            return UASSET_OK;
        },
        GSection, "Unexpected package version layout error");
}

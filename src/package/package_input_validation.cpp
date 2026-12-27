// SPDX-License-Identifier: MPL-2.0

#include "package/package_input_validation.h"

#include <cstddef>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"

namespace libuasset {

namespace {

/** Serialized size of the 32-bit package file tag in bytes. */
constexpr std::size_t kPackageTagSizeBytes = 4U;
/** Legacy format value that omits the LegacyUE3Version field. */
constexpr std::int32_t kLegacyVersionWithoutUE3Field = -4;
/** Legacy format value at or below which the UE5 version field is present. */
constexpr std::int32_t kFirstLegacyVersionWithUE5Field = -8;
/** Serialized SavedHash byte count. */
constexpr std::uint64_t kSavedHashBytes = 20U;

} // namespace

Status validate_early_custom_versions(std::span<const std::uint8_t> bytes,
                                      const ParseLimits& limits) {
    if (bytes.size() < kPackageTagSizeBytes) {
        return {};
    }
    BinaryReader reader(bytes);
    std::uint32_t raw_tag = 0U;
    if (!reader.read_u32(raw_tag)) {
        return {};
    }
    if (raw_tag == kPackageFileTagSwapped) {
        reader.set_byte_swapped(true);
    } else if (raw_tag != kPackageFileTag) {
        return {};
    }

    std::int32_t raw_legacy_version = 0;
    if (!reader.read_i32(raw_legacy_version)) {
        return {};
    }
    ValueResult<LegacyFileVersionUnpacked> unpacked =
        unpack_legacy_file_version(raw_legacy_version);
    if (!unpacked) {
        return {};
    }
    const std::int32_t legacy_version = unpacked->legacy_file_version;
    if (legacy_version >= 0 || legacy_version < kOldestSupportedLegacyFileVersion) {
        return {};
    }
    if (legacy_version != kLegacyVersionWithoutUE3Field) {
        std::int32_t legacy_ue3_version = 0;
        if (!reader.read_i32(legacy_ue3_version)) {
            return {};
        }
    }

    std::int32_t ue4_version = 0;
    if (!reader.read_i32(ue4_version)) {
        return {};
    }
    const bool ue5_field_present = legacy_version <= kFirstLegacyVersionWithUE5Field;
    std::int32_t ue5_version = 0;
    if (ue5_field_present && !reader.read_i32(ue5_version)) {
        return {};
    }
    std::int32_t licensee_version = 0;
    if (!reader.read_i32(licensee_version)) {
        return {};
    }
    if (ue4_version == 0 && ue5_version == 0 && licensee_version == 0) {
        return {};
    }
    if (ue4_version < ue4_version::kOldestLoadable || ue4_version > kMaxSupportedUE4Version) {
        return {};
    }
    if (ue5_field_present && ((ue5_version != 0 && ue5_version < kFirstUE5Version) ||
                              ue5_version > kMaxSupportedUE5Version)) {
        return {};
    }
    if (licensee_version > kMaxSupportedLicenseeVersion) {
        return {};
    }

    if (ue5_version >= ue5_version::kPackageSavedHash) {
        if (!reader.skip(kSavedHashBytes)) {
            return {};
        }
        std::int32_t total_header_size = 0;
        if (!reader.read_i32(total_header_size)) {
            return {};
        }
    }

    CustomVersionContainer custom_versions;
    if (!custom_versions.read(reader, legacy_version, limits)) {
        return {};
    }
    Diagnostics diagnostics;
    const Status status = validate_custom_version_container(custom_versions, diagnostics);
    if (!status) {
        return std::unexpected(status.error());
    }
    return {};
}

} // namespace libuasset

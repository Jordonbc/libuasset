// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_spot_authoring.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

#include "core/versioning.h"
#include "format/binary_io.h"

namespace libuasset {

namespace {

/** Compact primary layout specified by 02 §5; there is no overflow chain. */
constexpr std::uint8_t kPrimarySpotVersion = 1;
constexpr std::uint8_t kPrimarySpotEntryBytes = 16;
constexpr std::uint32_t kPrimarySpotRows = 16;
constexpr std::uint32_t kPrimarySpotBytes = (kPrimarySpotRows + 1U) * kPrimarySpotEntryBytes;
constexpr std::uint64_t kPrimarySpotAlignmentMask = 3U;
constexpr unsigned int kSpotLowBits = 32U;
constexpr std::uint64_t kSpotLargestValue = (std::uint64_t{1} << 40U) - 1U;
/** First and only object version for which this authoring slice is qualified. */
constexpr std::int32_t kPrimarySpotUe5Version = ue5_version::kImportTypeHierarchies;
constexpr std::array<std::uint8_t, 4> kSpotMagic{'S', 'P', 'O', 'T'};

/** A fixed-name span with final absolute coordinates. */
struct Row {
    std::array<std::uint8_t, 4> name;
    std::uint64_t offset;
    std::uint64_t size;
};

/** For serialization, existing byte order applies to the low words, never to FourCCs. */
void write_bounds(BinaryWriter& writer, std::uint64_t offset, std::uint64_t size) {
    writer.write_u8(static_cast<std::uint8_t>(offset >> kSpotLowBits));
    writer.write_u8(static_cast<std::uint8_t>(size >> kSpotLowBits));
    writer.write_u32(static_cast<std::uint32_t>(offset));
    writer.write_u32(static_cast<std::uint32_t>(size));
}

} // namespace

Status validate_primary_spot_authoring(const Package& package) {
    if (package.loaded_from_source || !package.programmatic) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Primary SPOT can only be authored on new packages",
                                          "offset-table"));
    }
    const PackageSummary& summary = package.summary;
    if (summary.versions.is_unversioned_native() ||
        (summary.package_flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_unversioned,
                                          "Cannot author SPOT for an unversioned package",
                                          "offset-table"));
    }
    if ((summary.package_flags & package_flags::kForbiddenMask) != 0U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_cooked,
                                          "Cannot author SPOT for a cooked or filtered package",
                                          "offset-table"));
    }
    if (summary.versions.legacy_file_version != kCurrentLegacyFileVersion ||
        summary.versions.ue4 != kCurrentUE4Version ||
        summary.versions.ue5 != kPrimarySpotUe5Version ||
        summary.versions.licensee != kCurrentLicenseeVersion) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Primary SPOT authoring requires stock UE5.9 versions",
                                          "offset-table"));
    }
    if (package.offset_table.present || summary.legacy_unpacked.offset_table_offset != 0 ||
        package.has_trailer || summary.payload_toc_offset > 0) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Cannot synthesize SPOT for a noncanonical package",
                                          "offset-table"));
    }
    return {};
}

ValueResult<std::uint64_t> plan_primary_spot(const Package& package, PackageSummary& summary,
                                             std::uint64_t summary_length) {
    if (!package.write_primary_spot) {
        return summary_length;
    }
    const Status allowed = validate_primary_spot_authoring(package);
    if (!allowed) {
        return std::unexpected(allowed.error());
    }
    if (summary_length == 0U ||
        summary_length > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) -
                             kPrimarySpotAlignmentMask) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Cannot align the primary offset table location",
                                          "offset-table"));
    }
    const std::uint64_t offset =
        (summary_length + kPrimarySpotAlignmentMask) & ~kPrimarySpotAlignmentMask;
    const ValueResult<std::int32_t> packed = pack_legacy_file_version(
        summary.versions.legacy_file_version, static_cast<std::int64_t>(offset));
    if (!packed) {
        return std::unexpected(packed.error());
    }
    summary.legacy_unpacked.offset_table_offset = static_cast<std::int64_t>(offset);
    summary.legacy_unpacked.had_packed_offset = true;
    return offset + kPrimarySpotBytes;
}

Status emit_primary_spot(const PackageSummary& summary, const HeaderOffsets& offsets,
                         const HeaderBlobs& blobs, std::uint64_t exports_end, bool swapped,
                         std::span<std::uint8_t> header) {
    const std::int64_t packed_offset = summary.legacy_unpacked.offset_table_offset;
    if (packed_offset <= 0 || offsets.total_header_size != header.size() ||
        exports_end < offsets.total_header_size) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Invalid primary offset table writer plan",
                                          "offset-table"));
    }
    const std::uint64_t offset = static_cast<std::uint64_t>(packed_offset);
    if ((offset & kPrimarySpotAlignmentMask) != 0U || offset > header.size() ||
        kPrimarySpotBytes > header.size() - offset) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Primary offset table exceeds its header reservation",
                                          "offset-table", offset));
    }
    const std::array<Row, 8> rows{{
        {{'n', 'm', 'a', 'p'}, offsets.name_offset, blobs.names.size()},
        {{'s', 'o', 'b', 'j'}, offsets.soft_path_offset, blobs.soft_paths.size()},
        {{'t', 'e', 'x', 't'}, offsets.gatherable_offset, blobs.gatherable.size()},
        {{'i', 'm', 'a', 'p'}, offsets.import_offset, blobs.imports.size()},
        {{'e', 'm', 'a', 'p'}, offsets.export_offset, blobs.exports_placeholder.size()},
        {{'d', 'm', 'a', 'p'}, offsets.depends_offset, blobs.depends.size()},
        {{'s', 'r', 'e', 'f'}, offsets.soft_ref_offset, blobs.soft_refs.size()},
        {{'u', 'e', 'x', 'p'}, offsets.total_header_size, exports_end - offsets.total_header_size},
    }};

    BinaryWriter writer(swapped);
    writer.write_bytes(kSpotMagic);
    writer.write_u8(kPrimarySpotVersion);
    writer.write_u8(kPrimarySpotEntryBytes);
    write_bounds(writer, 0U, kPrimarySpotBytes);
    std::uint64_t previous_end = offset + kPrimarySpotBytes;
    std::uint32_t written = 0;
    for (const Row& row : rows) {
        if (row.size == 0U) {
            continue;
        }
        const bool export_payloads = row.name == rows.back().name;
        const std::uint64_t limit = export_payloads ? exports_end : offsets.total_header_size;
        if ((export_payloads && row.offset != offsets.total_header_size) ||
            row.offset < previous_end || row.offset > limit || row.size > limit - row.offset ||
            row.offset > kSpotLargestValue || row.size > kSpotLargestValue) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Primary offset table row is not a proved span",
                                              "offset-table", row.offset));
        }
        writer.write_bytes(row.name);
        writer.write_u16(0U);
        write_bounds(writer, row.offset, row.size);
        previous_end = row.offset + row.size;
        ++written;
    }
    constexpr std::array<std::uint8_t, kPrimarySpotEntryBytes> empty{};
    while (written < kPrimarySpotRows) {
        writer.write_bytes(empty);
        ++written;
    }
    std::ranges::copy(writer.view(), header.begin() + static_cast<std::ptrdiff_t>(offset));
    return {};
}

} // namespace libuasset

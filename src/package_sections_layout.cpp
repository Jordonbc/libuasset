#include "package_sections.h"

#include <limits>
#include <string_view>
#include <utility>

#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t kInt32Size = 4U;
/** Minimum fixed bytes of a world tile info section before variable strings. */
constexpr std::uint64_t kWorldTileMinSize = 76U;
/** Serialized size of one world tile LOD info entry. */
constexpr std::uint64_t kWorldTileLodEntrySize = 20U;
/** Serialized size of one type resource: four name references. */
constexpr std::uint64_t kTypeResourceSize = 32U;
/** Maximum number of tables allowed in an offset table overflow chain. */
constexpr std::size_t kMaxOffsetTableChain = 64U;
/** Mask used to verify 4-byte alignment of offset table offsets. */
constexpr std::uint64_t kOffsetTableAlignmentMask = 3U;
/** Serialized size of a FourCC field. */
constexpr std::uint64_t kFourCCSize = 4U;
/** Serialized size of the trailing package file tag. */
constexpr std::uint64_t kPackageEndTagSize = 4U;
/** Supported offset table format version. */
constexpr std::uint8_t kOffsetTableVersion = 1U;
/** Minimum serialized size of one offset table entry. */
constexpr std::uint8_t kOffsetTableMinEntrySize = 16U;
/** Number of header-sized slots preceding offset table rows. */
constexpr std::uint64_t kOffsetTableHeaderSlots = 1U;
/** Size of the trailer footer: two uint64 tags and one uint32 package tag. */
constexpr std::uint64_t kTrailerFooterSize = 20U;
/** Fixed trailer header size through the NumPayloads field. */
constexpr std::uint64_t kTrailerHeaderSize = 28U;
/** Minimum total trailer size: fixed header plus footer. */
constexpr std::uint64_t kTrailerMinSize = kTrailerHeaderSize + kTrailerFooterSize;
/** Magic value at the start of the package trailer footer. */
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
/** Magic value at the start of the package trailer header. */
constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
/** Trailer layout version identifying the unverified legacy layout. */
constexpr std::int32_t kTrailerVersionZero = 0;
/** Supported trailer layout versions. */
constexpr std::int32_t kTrailerVersionOne = 1;
constexpr std::int32_t kTrailerVersionTwo = 2;
/** Footer field offsets relative to the start of the trailer footer. */
constexpr std::uint64_t kTrailerFooterPackageTagOffset = 16U;
constexpr std::uint64_t kTrailerFooterTrailerLengthOffset = 8U;
/** Trailer header field offsets relative to the start of the trailer. */
constexpr std::uint64_t kTrailerHeaderLengthOffset = 12U;
constexpr std::uint64_t kTrailerNumPayloadsOffset = 24U;
/** Serialized size of one trailer lookup entry for version 1 and version 2. */
constexpr std::uint64_t kTrailerEntrySizeV1 = 45U;
constexpr std::uint64_t kTrailerEntrySizeV2 = 49U;
/** Serialized size of the trailer payload identifier. */
constexpr std::uint64_t kTrailerIdentifierSize = 20U;
/** Access mode value for an inline local payload. */
constexpr std::uint8_t kTrailerAccessModeInline = 0U;
/** Access mode value for a virtualized payload. */
constexpr std::uint8_t kTrailerAccessModeVirtualized = 2U;
/** Highest valid trailer payload access mode value. */
constexpr std::uint8_t kTrailerAccessModeMax = 2U;
/** Fixed header size of a serialized FCompressedBuffer. */
constexpr std::uint64_t kCompressedBufferHeaderSize = 64U;
/** Big-endian magic value at the start of an FCompressedBuffer header. */
constexpr std::uint32_t kCompressedBufferMagic = 0xB7756362U;
/** Offset of the magic field in an FCompressedBuffer header. */
constexpr std::size_t kCompressedBufferMagicOffset = 0U;
/** Offset of TotalCompressedSize in an FCompressedBuffer header. */
constexpr std::size_t kCompressedBufferTotalCompressedOffset = 24U;
/** Shift defining the maximum plausible FCompressedBuffer payload size (2^48). */
constexpr unsigned kCompressedBufferMaxSizeShift = 48U;
/** Maximum plausible TotalCompressedSize value. */
constexpr std::uint64_t kCompressedBufferMaxSize = 1ULL << kCompressedBufferMaxSizeShift;

} // namespace

Status WorldTileInfoSection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::uint64_t header_limit,
                                  const ParseLimits& limits, Diagnostics& diagnostics) {
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        return {};
    }
    if (versions.ue4 < kCurrentUE4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "World tile info is present for UE4 version " + std::to_string(versions.ue4) +
                ", but the sub-gates for world tile field presence are not enumerated in the "
                "specification (only current UE4=522 layout is specified)",
            "world-tile-info", offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(reader, offset, header_limit, "world-tile-info",
                                                    kWorldTileMinSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    Status status = section_reader.read_i32(info.position_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.position_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.position_z);
    if (!status) {
        return status;
    }
    for (float& value : info.bounds) {
        status = section_reader.read_f32(value);
        if (!status) {
            return status;
        }
    }
    ValueResult<FString> layer_name = section_reader.read_fstring(limits);
    if (!layer_name) {
        return std::unexpected(layer_name.error());
    }
    info.layer.name = std::move(*layer_name);
    status = section_reader.read_i32(info.layer.reserved0);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.reserved1_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.reserved1_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.streaming_distance);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(info.layer.distance_streaming_enabled);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(info.hide_in_tile_view);
    if (!status) {
        return status;
    }
    ValueResult<FString> parent_name = section_reader.read_fstring(limits);
    if (!parent_name) {
        return std::unexpected(parent_name.error());
    }
    info.parent_tile_package_name = std::move(*parent_name);
    std::int32_t lod_count = 0;
    status = read_limited_count(section_reader, lod_count, "world-tile-info", limits);
    if (!status) {
        return status;
    }
    if (static_cast<std::uint64_t>(lod_count) >
        section_reader.remaining() / kWorldTileLodEntrySize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "World tile LOD list exceeds remaining input",
                                          "world-tile-info", section_reader.position()));
    }
    info.lod_info.resize(static_cast<std::size_t>(lod_count));
    for (WorldTileLodInfo& lod : info.lod_info) {
        status = section_reader.read_i32(lod.relative_streaming_distance);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved0);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved1);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved2);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved3);
        if (!status) {
            return status;
        }
    }
    status = section_reader.read_i32(info.z_order);
    if (!status) {
        return status;
    }
    end_offset = offset + section_reader.position();
    return {};
}

Status ImportTypeHierarchySection::read(BinaryReader& reader, std::int32_t section_offset,
                                        std::int32_t expected_count, std::int32_t export_count,
                                        std::int32_t import_count, const NameTable& names,
                                        std::uint64_t header_limit, const ParseLimits& limits,
                                        Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        if (expected_count != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Nonzero ImportTypeHierarchiesCount with zero offset",
                                              "import-type-hierarchies"));
        }
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportTypeHierarchiesOffset is negative",
                                          "import-type-hierarchies"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "import-type-hierarchies", kInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t entry_count = 0;
    Status status =
        read_limited_count(section_reader, entry_count, "import-type-hierarchies", limits);
    if (!status) {
        return status;
    }
    if (entry_count != expected_count) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Import type hierarchy section entry count " + std::to_string(entry_count) +
                           " does not match summary count " + std::to_string(expected_count),
                       "import-type-hierarchies", section_reader.position() - kInt32Size));
    }
    entries.reserve(static_cast<std::size_t>(entry_count));
    for (std::int32_t index = 0; index < entry_count; ++index) {
        ImportTypeHierarchyEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "import-type-hierarchies",
                                        section_reader.position() - kInt32Size);
        if (!status) {
            return status;
        }
        std::int32_t super_count = 0;
        status = read_limited_count(section_reader, super_count, "import-type-hierarchies", limits);
        if (!status) {
            return status;
        }
        if (static_cast<std::uint64_t>(super_count) >
            section_reader.remaining() / kTypeResourceSize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import type supertype list exceeds remaining input",
                                              "import-type-hierarchies",
                                              section_reader.position()));
        }
        entry.super_types.resize(static_cast<std::size_t>(super_count));
        for (TypeResource& resource : entry.super_types) {
            status = section_reader.read_name_ref(resource.type_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.package_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_package_name);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.type_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.package_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.class_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.class_package_name, limits);
            if (!status) {
                return status;
            }
        }
        entries.push_back(std::move(entry));
    }
    end_offset = offset + section_reader.position();
    return {};
}

Status ImportTypeHierarchySection::write(BinaryWriter& writer) const {
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Import type hierarchy section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const ImportTypeHierarchyEntry& entry : entries) {
        writer.write_i32(entry.package_index);
        if (entry.super_types.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Import type supertype list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.super_types.size()));
        for (const TypeResource& resource : entry.super_types) {
            writer.write_name_ref(resource.type_name);
            writer.write_name_ref(resource.package_name);
            writer.write_name_ref(resource.class_name);
            writer.write_name_ref(resource.class_package_name);
        }
    }
    return {};
}

Status OffsetTable::read(BinaryReader& reader, std::uint64_t table_offset,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics) {
    rows.clear();
    table_offsets.clear();
    present = false;
    offset = table_offset;
    if (table_offset == 0) {
        return {};
    }
    if (table_offset >= reader.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Offset table offset is outside file", "offset-table",
                                          table_offset));
    }
    std::vector<std::uint64_t> visited;
    std::uint64_t current = table_offset;
    bool primary = true;
    std::uint8_t table_version = 0;
    std::uint8_t table_entry_size = 0;
    std::uint64_t next_overflow = 0;
    std::uint64_t primary_end = table_offset;
    while (current != 0) {
        if (visited.size() >= kMaxOffsetTableChain) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table overflow chain is too long",
                                              "offset-table", current));
        }
        if ((current & kOffsetTableAlignmentMask) != 0U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table is not 4-byte aligned", "offset-table",
                                              current));
        }
        for (std::uint64_t seen : visited) {
            if (seen == current) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Offset table overflow chain cycles",
                                                  "offset-table", current));
            }
        }
        if (current >= reader.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table offset is outside file", "offset-table",
                                              current));
        }
        visited.push_back(current);
        BinaryReader table_reader;
        const Status status =
            make_reader_at(reader, current, reader.size() - current, "offset-table", table_reader);
        if (!status) {
            return status;
        }
        std::span<const std::uint8_t> fourcc;
        const ValueResult<std::span<const std::uint8_t>> fourcc_result =
            table_reader.read_span(kFourCCSize);
        if (!fourcc_result) {
            return std::unexpected(fourcc_result.error());
        }
        fourcc = *fourcc_result;
        if (fourcc[0] != 'S' || fourcc[1] != 'P' || fourcc[2] != 'O' || fourcc[3] != 'T') {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header FourCC is not 'SPOT'",
                                              "offset-table", current));
        }
        std::uint8_t version = 0;
        std::uint8_t entry_size = 0;
        std::uint8_t offset_high = 0;
        std::uint8_t size_high = 0;
        std::uint32_t offset_low = 0;
        std::uint32_t size_low = 0;
        Status read_status = table_reader.read_u8(version);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(entry_size);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(offset_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(size_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(offset_low);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(size_low);
        if (!read_status) {
            return read_status;
        }
        if (version != kOffsetTableVersion) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              "Offset table format version " +
                                                  std::to_string(version) + " is unsupported",
                                              "offset-table", current));
        }
        if (entry_size < kOffsetTableMinEntrySize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table entry size is below 16", "offset-table",
                                              current));
        }
        if (entry_size != kOffsetTableMinEntrySize) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_version,
                           "Offset table entry size " + std::to_string(entry_size) +
                               " is unsupported; only 16-byte entries are specified",
                           "offset-table", current));
        }
        if (primary) {
            table_version = version;
            table_entry_size = entry_size;
            next_overflow = combine_40(offset_high, offset_low);
        }
        if (size_low < entry_size || (size_low % entry_size) != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header size is invalid", "offset-table",
                                              current));
        }
        const std::uint64_t row_count =
            static_cast<std::uint64_t>(size_low / entry_size) - kOffsetTableHeaderSlots;
        if (row_count > limits.max_section_entries) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table row count exceeds limit",
                                              "offset-table", current));
        }
        const std::uint64_t table_bytes = static_cast<std::uint64_t>(size_low);
        if (table_bytes > reader.size() - current) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table extends beyond file", "offset-table",
                                              current));
        }
        const std::uint64_t tail_limit =
            reader.size() >= kPackageEndTagSize ? reader.size() - kPackageEndTagSize : 0U;
        if (primary) {
            if (current > header_limit || table_bytes > header_limit - current) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Primary offset table extends beyond TotalHeaderSize", "offset-table",
                    current));
            }
        } else if (current > tail_limit || table_bytes > tail_limit - current) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Overflow offset table extends into the package end tag", "offset-table", current));
        }
        table_offsets.push_back(current);
        for (std::uint64_t row_index = 0; row_index < row_count; ++row_index) {
            std::span<const std::uint8_t> row_fourcc;
            const ValueResult<std::span<const std::uint8_t>> row_fourcc_result =
                table_reader.read_span(kFourCCSize);
            if (!row_fourcc_result) {
                return std::unexpected(row_fourcc_result.error());
            }
            row_fourcc = *row_fourcc_result;
            std::uint16_t reserved = 0;
            std::uint8_t row_offset_high = 0;
            std::uint8_t row_size_high = 0;
            std::uint32_t row_offset_low = 0;
            std::uint32_t row_size_low = 0;
            read_status = table_reader.read_u16(reserved);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_offset_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_size_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_offset_low);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_size_low);
            if (!read_status) {
                return read_status;
            }
            const bool empty_fourcc = row_fourcc[0] == 0 && row_fourcc[1] == 0 &&
                                      row_fourcc[2] == 0 && row_fourcc[3] == 0;
            if (empty_fourcc) {
                continue;
            }
            OffsetTableRow row;
            row.fourcc = {static_cast<char>(row_fourcc[0]), static_cast<char>(row_fourcc[1]),
                          static_cast<char>(row_fourcc[2]), static_cast<char>(row_fourcc[3])};
            row.reserved = reserved;
            row.offset = combine_40(row_offset_high, row_offset_low);
            row.size = combine_40(row_size_high, row_size_low);
            if (row.offset > reader.size() ||
                row.size > reader.size() - std::min(row.offset, reader.size())) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Offset table row span exceeds file bounds",
                                                  "offset-table", current));
            }
            rows.push_back(row);
        }
        if (primary) {
            primary_end = current + table_bytes;
        }
        if (!primary) {
            current = combine_40(offset_high, offset_low);
        } else {
            primary = false;
            current = next_overflow;
        }
    }
    present = true;
    version = table_version;
    entry_size = table_entry_size;
    overflow_offset = next_overflow;
    end_offset = primary_end;
    (void)diagnostics;
    return {};
}

Status PackageTrailerInfo::read(BinaryReader& reader, std::uint64_t trailer_offset,
                                std::uint64_t file_size, const ParseLimits& limits,
                                Diagnostics& diagnostics) {
    entries.clear();
    present = true;
    offset = trailer_offset;
    if (trailer_offset >= file_size || file_size - trailer_offset < kTrailerMinSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer is too short or outside file bounds",
                                          "trailer", trailer_offset));
    }
    const std::uint64_t footer_start = file_size - kTrailerFooterSize;
    BinaryReader footer_reader;
    const Status footer_status =
        make_reader_at(reader, footer_start, kTrailerFooterSize, "trailer-footer", footer_reader);
    if (!footer_status) {
        return footer_status;
    }
    std::uint64_t footer_tag = 0;
    std::uint64_t footer_trailer_length = 0;
    std::uint32_t footer_package_tag = 0;
    Status status = footer_reader.read_u64(footer_tag);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u64(footer_trailer_length);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u32(footer_package_tag);
    if (!status) {
        return status;
    }
    if (footer_tag != kTrailerFooterMagic) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer footer magic mismatch", "trailer-footer",
                                          footer_start));
    }
    if (footer_package_tag != kPackageFileTag) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer footer package tag mismatch",
            "trailer-footer", footer_start + kTrailerFooterPackageTagOffset));
    }
    if (footer_trailer_length != file_size - trailer_offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package trailer footer TrailerLength " + std::to_string(footer_trailer_length) +
                " does not match file size minus PayloadTocOffset " +
                std::to_string(file_size - trailer_offset),
            "trailer-footer", footer_start + kTrailerFooterTrailerLengthOffset));
    }
    trailer_length = footer_trailer_length;

    BinaryReader header_reader;
    const Status header_status =
        make_reader_at(reader, trailer_offset, file_size - trailer_offset - kTrailerFooterSize,
                       "trailer-header", header_reader);
    if (!header_status) {
        return header_status;
    }
    std::uint64_t header_tag = 0;
    status = header_reader.read_u64(header_tag);
    if (!status) {
        return status;
    }
    if (header_tag != kTrailerHeaderMagic) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer header magic mismatch", "trailer-header",
                                          trailer_offset));
    }
    status = header_reader.read_i32(version);
    if (!status) {
        return status;
    }
    status = header_reader.read_u32(header_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_u64(payloads_data_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_i32(num_payloads);
    if (!status) {
        return status;
    }
    if (version == kTrailerVersionZero) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Package trailer version 0 layout is not fully verified in the specification; "
            "declining to parse rather than applying version 2 layout",
            "trailer-header", trailer_offset));
    }
    if (version != kTrailerVersionOne && version != kTrailerVersionTwo) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_version,
                       "Package trailer version " + std::to_string(version) + " is unsupported",
                       "trailer-header", trailer_offset));
    }
    if (num_payloads < 0) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer NumPayloads is negative",
            "trailer-header", trailer_offset + kTrailerNumPayloadsOffset));
    }
    if (static_cast<std::uint64_t>(num_payloads) > limits.max_section_entries) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer NumPayloads exceeds limit",
            "trailer-header", trailer_offset + kTrailerNumPayloadsOffset));
    }
    const std::uint64_t entry_width =
        version == kTrailerVersionTwo ? kTrailerEntrySizeV2 : kTrailerEntrySizeV1;
    if (header_length < kTrailerHeaderSize ||
        static_cast<std::uint64_t>(num_payloads) >
            (header_length - kTrailerHeaderSize) / entry_width) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer HeaderLength cannot contain entries",
                                          "trailer-header",
                                          trailer_offset + kTrailerHeaderLengthOffset));
    }
    if (trailer_length < kTrailerFooterSize ||
        static_cast<std::uint64_t>(header_length) > trailer_length - kTrailerFooterSize ||
        payloads_data_length !=
            trailer_length - kTrailerFooterSize - static_cast<std::uint64_t>(header_length)) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Package trailer HeaderLength + PayloadsDataLength + footer does not equal "
                       "TrailerLength",
                       "trailer-header", trailer_offset + kTrailerHeaderLengthOffset));
    }
    entries.resize(static_cast<std::size_t>(num_payloads));
    std::vector<std::pair<std::uint64_t, std::uint64_t>> local_ranges;
    for (TrailerLookupEntry& entry : entries) {
        const ValueResult<std::span<const std::uint8_t>> identifier =
            header_reader.read_span(kTrailerIdentifierSize);
        if (!identifier) {
            return std::unexpected(identifier.error());
        }
        for (std::size_t index = 0; index < kTrailerIdentifierSize; ++index) {
            entry.identifier[index] = (*identifier)[index];
        }
        status = header_reader.read_i64(entry.offset_in_file);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.compressed_size);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.raw_size);
        if (!status) {
            return status;
        }
        if (version == kTrailerVersionTwo) {
            status = header_reader.read_u16(entry.flags);
            if (!status) {
                return status;
            }
            status = header_reader.read_u16(entry.filter_flags);
            if (!status) {
                return status;
            }
        }
        status = header_reader.read_u8(entry.access_mode);
        if (!status) {
            return status;
        }
        if (entry.access_mode > kTrailerAccessModeMax) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Package trailer entry has invalid AccessMode " +
                                                  std::to_string(entry.access_mode),
                                              "trailer-entry", trailer_offset));
        }
        if (entry.access_mode != kTrailerAccessModeVirtualized && entry.offset_in_file < 0) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Package trailer non-virtualized entry has negative OffsetInFile",
                           "trailer-entry", trailer_offset));
        }
        if (entry.access_mode == kTrailerAccessModeInline) {
            if (entry.offset_in_file < 0 ||
                static_cast<std::uint64_t>(entry.offset_in_file) > payloads_data_length ||
                entry.compressed_size >
                    payloads_data_length - static_cast<std::uint64_t>(entry.offset_in_file)) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Package trailer local payload range exceeds PayloadsDataLength",
                               "trailer-entry", trailer_offset));
            }
            if (entry.compressed_size < kCompressedBufferHeaderSize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package trailer local payload CompressedSize is smaller than the 64-byte "
                    "FCompressedBuffer header",
                    "trailer-entry", trailer_offset));
            }
            const std::uint64_t local_start = static_cast<std::uint64_t>(entry.offset_in_file);
            const std::uint64_t local_end = local_start + entry.compressed_size;
            if (entry.compressed_size > 0U) {
                for (const std::pair<std::uint64_t, std::uint64_t>& range : local_ranges) {
                    if (local_start < range.second && range.first < local_end) {
                        return std::unexpected(
                            make_error(ErrorCategory::malformed_structure,
                                       "Package trailer local payload ranges overlap",
                                       "trailer-entry", trailer_offset));
                    }
                }
                local_ranges.emplace_back(local_start, local_end);
            }
            const std::uint64_t header_length_u64 = static_cast<std::uint64_t>(header_length);
            const std::uint64_t payload_file_offset =
                trailer_offset + header_length_u64 + local_start;
            if (payload_file_offset > file_size ||
                kCompressedBufferHeaderSize > file_size - payload_file_offset) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Package trailer local payload exceeds file bounds",
                               "trailer-payload", trailer_offset));
            }
            BinaryReader buffer_reader;
            const Status buffer_status =
                make_reader_at(reader, payload_file_offset, kCompressedBufferHeaderSize,
                               "compressed-buffer", buffer_reader);
            if (!buffer_status) {
                return buffer_status;
            }
            const ValueResult<std::span<const std::uint8_t>> header_bytes =
                buffer_reader.read_span(kCompressedBufferHeaderSize);
            if (!header_bytes) {
                return std::unexpected(header_bytes.error());
            }
            const std::uint32_t magic = read_big_u32(*header_bytes, kCompressedBufferMagicOffset);
            if (magic != kCompressedBufferMagic) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Trailer local payload FCompressedBuffer magic mismatch",
                               "trailer-payload", payload_file_offset));
            }
            const std::uint64_t total_compressed =
                read_big_u64(*header_bytes, kCompressedBufferTotalCompressedOffset);
            if (total_compressed != entry.compressed_size ||
                total_compressed < kCompressedBufferHeaderSize ||
                total_compressed > kCompressedBufferMaxSize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Trailer local payload TotalCompressedSize inconsistent with lookup entry",
                    "trailer-payload", payload_file_offset));
            }
        } else if (entry.access_mode == kTrailerAccessModeVirtualized) {
            if (entry.offset_in_file != -1 ||
                entry.compressed_size != std::numeric_limits<std::uint64_t>::max()) {
                diagnostics.warning(ErrorCategory::none,
                                    "Virtualized trailer entry does not use INDEX_NONE sentinels",
                                    "trailer-entry");
            }
        }
    }
    if (header_reader.position() > header_length) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer entries exceed HeaderLength",
                                          "trailer-header", trailer_offset));
    }
    return {};
}

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::uint32_t GSeekTableMagic = 0x4B454553U; /* 'KEES' -> LE bytes S,E,E,K */
constexpr std::size_t GMaxAudioEntries = 1U << 20;

SerializationContext conformance_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(PackageFileVersion{}, limits);
}

Error fail(ErrorCategory category, std::string message, const char* section = GSection) {
    return make_error(category, std::move(message), section);
}

std::size_t max_entries(const ParseLimits& limits) {
    return effective_max_entries(limits, GMaxAudioEntries);
}

template <typename Archive>
Status transfer_count(Archive& archive, std::int32_t& count, std::uint64_t min_element_bytes,
                      std::size_t max, const char* section) {
    if constexpr (Archive::is_loading) {
        return archive.bounded_count(count, min_element_bytes, max, section);
    } else {
        return archive.bounded_count(count, max, section);
    }
}

template <std::size_t N> Status read_fourcc(BinaryReader& reader, std::array<char, N>& out) {
    return reader.read_into(
        std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(out.data()), N));
}

template <std::size_t N> void write_fourcc(BinaryWriter& writer, const std::array<char, N>& value) {
    writer.write_bytes(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(value.data()), N));
}

template <typename Archive>
Status transfer_wave_format(Archive& archive, WaveFormatHeader& header) {
    Status status = archive.u16(header.format_tag);
    if (status)
        status = archive.u16(header.channels);
    if (status)
        status = archive.u32(header.samples_per_sec);
    if (status)
        status = archive.u32(header.avg_bytes_per_sec);
    if (status)
        status = archive.u16(header.block_align);
    if (status)
        status = archive.u16(header.bits_per_sample);
    return status ? archive.u16(header.cb_size) : status;
}

ValueResult<std::vector<std::uint8_t>> encode_deltas(std::span<const std::uint16_t> values,
                                                     std::uint16_t initial, bool swapped,
                                                     const ParseLimits& limits,
                                                     const char* section) {
    std::vector<std::uint16_t> deltas;
    deltas.reserve(values.size());
    std::uint32_t previous = initial;
    for (std::uint16_t value : values) {
        if (value < previous) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Chunk seek table values are not monotonic", section));
        }
        const std::uint32_t delta = static_cast<std::uint32_t>(value) - previous;
        if (delta > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Chunk seek table delta exceeds uint16", section));
        }
        deltas.push_back(static_cast<std::uint16_t>(delta));
        previous = value;
    }
    BinaryWriter writer(swapped);
    std::int32_t count = static_cast<std::int32_t>(deltas.size());
    if (count < 0 || static_cast<std::size_t>(count) > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Chunk seek table entry count is out of bounds", section));
    }
    writer.write_i32(count);
    for (std::uint16_t delta : deltas) {
        writer.write_u16(delta);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint16_t>> read_deltas(LoadArchive& archive, std::uint16_t initial,
                                                    const ParseLimits& limits,
                                                    const char* section) {
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 2U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    std::vector<std::uint16_t> values;
    values.reserve(static_cast<std::size_t>(count));
    std::uint32_t previous = initial;
    for (std::int32_t index = 0; index < count; ++index) {
        std::uint16_t delta = 0U;
        const Status status = archive.u16(delta);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (index == 0 && delta != 0U) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Chunk seek table first delta is nonzero", section));
        }
        const std::uint64_t value = static_cast<std::uint64_t>(previous) + delta;
        if (value > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Chunk seek table cumulative value exceeds uint16",
                                        section));
        }
        values.push_back(static_cast<std::uint16_t>(value));
        previous = static_cast<std::uint32_t>(value);
    }
    return values;
}

} // namespace

AudioUmgInputGates audio_umg_input_gates_from_versions(const VersionView& versions) noexcept {
    AudioUmgInputGates gates;
    const std::optional<std::int32_t> framework =
        versions.custom_version(kFrameworkObjectVersionKey);
    /* shortcut: UE4 SOUND_COMPRESSION_TYPE_ADDED has no pinned ordinal; caller owns that lower
     * bound, upgrade when 04 pins it. */
    gates.sound_wave_legacy_compression_name =
        !framework || *framework < custom_version::kFrameworkRemoveSoundWaveCompressionName;
    gates.sound_wave_editor_bulk_data = versions.custom_at_least(
        kUe5MainStreamObjectVersionKey, custom_version::kUe5MainSoundWaveVirtualizationUpdate);
    gates.widget_bgc_legacy_named_slots =
        !versions.custom_at_least(kFortniteMainBranchObjectVersionKey,
                                  conformance_ordinal::kFortniteMainWidgetInheritedNamedSlots);
    gates.input_mapping_context_legacy_mappings = !versions.custom_at_least(
        kFortniteSeasonBranchObjectVersionKey,
        custom_version::kFortniteSeasonEnhancedInputMappingContextProfileMappingsUpdate);
    gates.string_table_read_dev_notes = versions.custom_at_least(
        kFortniteMainBranchObjectVersionKey, custom_version::kFortniteMainAddDevNotesToFText);
    gates.sound_node_cooked_assets_in_editor =
        versions.ue4_at_least(ue4_version::kCookedAssetsInEditor);
    return gates;
}

static Status skip_fstring_noalloc(LoadArchive& archive, const char* section) {
    std::int32_t length = 0;
    const Status length_status = archive.i32(length);
    if (!length_status) {
        return length_status;
    }
    if (length == 0) {
        return {};
    }
    if (length == std::numeric_limits<std::int32_t>::min()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString length INT32_MIN cannot be negated", section));
    }
    const std::size_t limit = archive.limits().max_string_characters;
    if (length > 0) {
        const std::uint64_t count = static_cast<std::uint64_t>(length);
        if (count - 1U > limit) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FString ANSI length exceeds limit", section));
        }
        std::span<const std::uint8_t> bytes;
        const Status read_status = archive.bytes(bytes, count);
        if (!read_status) {
            return read_status;
        }
        if (bytes.back() != 0U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FString ANSI payload is missing NUL terminator",
                                              section));
        }
        return {};
    }
    const std::uint64_t units = static_cast<std::uint64_t>(-static_cast<std::int64_t>(length));
    if (units - 1U > limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString UTF-16 length exceeds limit", section));
    }
    std::span<const std::uint8_t> bytes;
    const Status read_status = archive.bytes(bytes, units * 2U);
    if (!read_status) {
        return read_status;
    }
    if (bytes[bytes.size() - 2U] != 0U || bytes[bytes.size() - 1U] != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString UTF-16 payload is missing NUL terminator",
                                          section));
    }
    return {};
}

template <bool Store>
ValueResult<SoundWaveCuePointsInfo>
decode_sound_wave_cue_points_impl(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    std::int32_t count = 0;
    const Status count_status =
        transfer_count(archive, count, 4U + 4U + 8U + 8U + 4U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    SoundWaveCuePointsInfo result;
    if constexpr (Store) {
        result.points.reserve(static_cast<std::size_t>(count));
    }
    for (std::int32_t index = 0; index < count; ++index) {
        SoundWaveCuePoint point;
        Status status = archive.i32(point.cue_point_id);
        if (status) {
            if constexpr (Store) {
                status = archive.fstring(point.label);
            } else {
                status = skip_fstring_noalloc(archive, section);
            }
        }
        if (status)
            status = archive.i64(point.frame_position);
        if (status)
            status = archive.i64(point.frame_length);
        if (status)
            status = archive.bool32(point.is_loop_region);
        if (!status) {
            return std::unexpected(status.error());
        }
        if constexpr (Store) {
            result.points.push_back(std::move(point));
        }
    }
    result.count = static_cast<std::uint64_t>(count);
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<SoundWaveCuePointsInfo>
decode_sound_wave_cue_points(bool swapped, std::span<const std::uint8_t> bytes,
                             const ParseLimits& limits, const char* section) {
    return decode_sound_wave_cue_points_impl<true>(swapped, bytes, limits, section);
}

ValueResult<SoundWaveCuePointsInfo> scan_sound_wave_cue_points(bool swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const ParseLimits& limits,
                                                               const char* section) {
    return decode_sound_wave_cue_points_impl<false>(swapped, bytes, limits, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_cue_points(bool swapped, std::span<const SoundWaveCuePoint> points,
                             const ParseLimits& limits, const char* section) {
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    std::int32_t count = static_cast<std::int32_t>(points.size());
    Status status = transfer_count(archive, count, 0U, max_entries(limits), section);
    for (const SoundWaveCuePoint& point : points) {
        if (status)
            status = archive.i32(point.cue_point_id);
        if (status)
            status = archive.fstring(point.label);
        if (status)
            status = archive.i64(point.frame_position);
        if (status)
            status = archive.i64(point.frame_length);
        if (status)
            status = archive.bool32(point.is_loop_region);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

template <bool Store>
ValueResult<StreamedAudioChunk>
decode_streamed_audio_chunk_impl(bool swapped, std::span<const std::uint8_t> bytes,
                                 const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    StreamedAudioChunk chunk;
    Status status = archive.u32(chunk.packed_flags);
    chunk.unknown_flags = chunk.packed_flags & ~streamed_chunk_flags::kKnownMask;
    const std::span<const std::uint8_t> remaining =
        bytes.subspan(static_cast<std::size_t>(reader.position()));
    std::size_t bulk_consumed = 0U;
    if (status) {
        const ValueResult<std::size_t> decoded = decode_bulk_record(remaining, swapped, chunk.bulk);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        bulk_consumed = *decoded;
        status = reader.skip(bulk_consumed);
    }
    const bool inline_payload =
        (chunk.bulk.flags & bulk_flags::kForceInlinePayload) != 0U && chunk.bulk.size_on_disk > 0;
    if (status && inline_payload) {
        if (static_cast<std::uint64_t>(chunk.bulk.size_on_disk) > reader.remaining()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Streamed audio chunk inline payload is truncated",
                                        section));
        }
        chunk.has_inline_payload = true;
        chunk.inline_payload_offset = reader.position();
        chunk.inline_payload_size = static_cast<std::uint64_t>(chunk.bulk.size_on_disk);
        status = reader.skip(chunk.inline_payload_size);
    }
    if (status)
        status = archive.i32(chunk.data_size);
    if (status)
        status = archive.i32(chunk.audio_data_size);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (chunk.data_size <= 0 || chunk.audio_data_size <= 0 ||
        chunk.audio_data_size > chunk.data_size) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Streamed audio chunk sizes fail load sanity checks", section));
    }
    chunk.has_seek_offset = (chunk.packed_flags & streamed_chunk_flags::kHasSeekOffset) != 0U;
    if (chunk.has_seek_offset) {
        status = archive.i32(chunk.seek_offset_in_audio_frames);
    }
    if ((chunk.packed_flags & streamed_chunk_flags::kCooked) == 0U) {
        chunk.has_derived_data_key = true;
        if constexpr (Store) {
            status = archive.fstring(chunk.derived_data_key);
        } else {
            status = skip_fstring_noalloc(archive, section);
        }
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    chunk.consumed = static_cast<std::size_t>(reader.position());
    return chunk;
}

ValueResult<StreamedAudioChunk> decode_streamed_audio_chunk(bool swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const ParseLimits& limits,
                                                            const char* section) {
    return decode_streamed_audio_chunk_impl<true>(swapped, bytes, limits, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_chunk(bool swapped, const StreamedAudioChunkWrite& chunk, const ParseLimits&,
                            const char* section) {
    const bool cooked = (chunk.packed_flags & streamed_chunk_flags::kCooked) != 0U;
    const bool seek_flag = (chunk.packed_flags & streamed_chunk_flags::kHasSeekOffset) != 0U;
    if (seek_flag != chunk.has_seek_offset) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Streamed audio chunk seek flag disagrees with seek offset",
                                    section));
    }
    if (cooked && chunk.has_derived_data_key) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Cooked streamed audio chunk forbids DerivedDataKey", section));
    }
    if (!cooked && !chunk.has_derived_data_key) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Uncooked streamed audio chunk requires DerivedDataKey",
                                    section));
    }
    if (chunk.data_size <= 0 || chunk.audio_data_size <= 0 ||
        chunk.audio_data_size > chunk.data_size) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Streamed audio chunk sizes are invalid", section));
    }
    const bool inline_payload =
        (chunk.bulk.flags & bulk_flags::kForceInlinePayload) != 0U && chunk.bulk.size_on_disk > 0;
    if (inline_payload) {
        if (static_cast<std::uint64_t>(chunk.inline_payload.size()) !=
            static_cast<std::uint64_t>(chunk.bulk.size_on_disk)) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Streamed audio chunk inline payload size disagrees with "
                                        "bulk record",
                                        section));
        }
    } else if (!chunk.inline_payload.empty()) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Non-inline streamed audio chunk forbids inline payload",
                                    section));
    }
    BinaryWriter writer(swapped);
    writer.write_u32(chunk.packed_flags);
    const ValueResult<std::vector<std::uint8_t>> bulk = encode_bulk_record(chunk.bulk, swapped);
    if (!bulk) {
        return std::unexpected(bulk.error());
    }
    writer.write_bytes(*bulk);
    if (inline_payload) {
        writer.write_bytes(chunk.inline_payload);
    }
    writer.write_i32(chunk.data_size);
    writer.write_i32(chunk.audio_data_size);
    if (chunk.has_seek_offset) {
        writer.write_i32(chunk.seek_offset_in_audio_frames);
    }
    if (!cooked) {
        const Status status = writer.write_fstring(chunk.derived_data_key);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

template <bool Store>
ValueResult<StreamedAudioPlatformData>
decode_streamed_audio_platform_data_impl(bool swapped, std::span<const std::uint8_t> bytes,
                                         const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    std::int32_t count = 0;
    NameRef audio_format{};
    if (!reader.read_i32(count) || count < 0 ||
        static_cast<std::size_t>(count) > max_entries(limits) ||
        !reader.read_name_ref(audio_format)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "FStreamedAudioPlatformData header is invalid", section));
    }
    StreamedAudioPlatformData result;
    result.num_chunks = count;
    result.audio_format = audio_format;
    if constexpr (Store) {
        result.chunks.reserve(static_cast<std::size_t>(count));
    }
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        ValueResult<StreamedAudioChunk> chunk =
            decode_streamed_audio_chunk_impl<Store>(swapped, remaining, limits, section);
        if (!chunk) {
            return std::unexpected(chunk.error());
        }
        const Status skipped = reader.skip(chunk->consumed);
        if (!skipped) {
            return std::unexpected(skipped.error());
        }
        if constexpr (Store) {
            result.chunks.push_back(std::move(*chunk));
        }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<StreamedAudioPlatformData>
decode_streamed_audio_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                                    const ParseLimits& limits, const char* section) {
    return decode_streamed_audio_platform_data_impl<true>(swapped, bytes, limits, section);
}

ValueResult<StreamedAudioPlatformData>
scan_streamed_audio_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits, const char* section) {
    return decode_streamed_audio_platform_data_impl<false>(swapped, bytes, limits, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_platform_data(bool swapped, const StreamedAudioPlatformDataWrite& data,
                                    const ParseLimits& limits, const char* section) {
    const std::size_t count = data.chunks.size();
    if (count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        count > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "FStreamedAudioPlatformData chunk count exceeds limits",
                                    section));
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(count));
    writer.write_name_ref(data.audio_format);
    for (const StreamedAudioChunkWrite& chunk : data.chunks) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_streamed_audio_chunk(swapped, chunk, limits, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    return writer.take_bytes();
}

ValueResult<StreamedAudioChunkSeekTable>
decode_streamed_audio_chunk_seek_table(bool swapped, std::span<const std::uint8_t> bytes,
                                       const ParseLimits& limits, const char* section) {
    StreamedAudioChunkSeekTable table;
    if (bytes.empty()) {
        return table;
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    std::uint32_t magic = 0U;
    std::uint8_t mode = 0U;
    Status status = archive.u32(magic);
    if (status)
        status = archive.u8(mode);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (magic != GSeekTableMagic || (mode != 0U && mode != 1U)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Chunk seek table magic or mode is invalid", section));
    }
    table.empty = false;
    table.mode = mode == 0U ? ChunkSeekTableMode::constant_samples_per_entry
                            : ChunkSeekTableMode::variable_samples_per_entry;
    if (table.mode == ChunkSeekTableMode::constant_samples_per_entry) {
        status = archive.u16(table.audio_frames_per_entry);
        if (status)
            status = archive.u32(table.start_time_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<std::vector<std::uint16_t>> values = read_deltas(archive, 0U, limits, section);
        if (!values) {
            return std::unexpected(values.error());
        }
        if (values->empty()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Nonempty chunk seek table has zero entries", section));
        }
        table.values = std::move(*values);
    } else {
        ValueResult<std::vector<std::uint16_t>> offsets = read_deltas(archive, 0U, limits, section);
        if (!offsets) {
            return std::unexpected(offsets.error());
        }
        if (offsets->empty()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Variable chunk seek offsets are empty", section));
        }
        status = archive.u32(table.first_time_item);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (table.first_time_item > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Variable chunk seek FirstTimeItem exceeds uint16",
                                        section));
        }
        ValueResult<std::vector<std::uint16_t>> times = read_deltas(
            archive, static_cast<std::uint16_t>(table.first_time_item), limits, section);
        if (!times) {
            return std::unexpected(times.error());
        }
        if (times->empty()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Variable chunk seek times are empty", section));
        }
        table.offset_values = std::move(*offsets);
        table.time_values = std::move(*times);
    }
    table.consumed = static_cast<std::size_t>(reader.position());
    return table;
}

ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_chunk_seek_table(bool swapped, const StreamedAudioChunkSeekTable& table,
                                       const ParseLimits& limits, const char* section) {
    if (table.empty) {
        if (!table.values.empty() || !table.offset_values.empty() || !table.time_values.empty()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Empty chunk seek table must have no entries", section));
        }
        return std::vector<std::uint8_t>{};
    }
    BinaryWriter writer(swapped);
    writer.write_u32(GSeekTableMagic);
    writer.write_u8(static_cast<std::uint8_t>(table.mode));
    if (table.mode == ChunkSeekTableMode::constant_samples_per_entry) {
        writer.write_u16(table.audio_frames_per_entry);
        writer.write_u32(table.start_time_offset);
        if (table.values.empty() || table.values.front() != 0U) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Constant seek table values must start at zero", section));
        }
        ValueResult<std::vector<std::uint8_t>> deltas =
            encode_deltas(table.values, 0U, swapped, limits, section);
        if (!deltas) {
            return std::unexpected(deltas.error());
        }
        writer.write_bytes(*deltas);
    } else {
        if (table.offset_values.empty() || table.offset_values.front() != 0U) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Variable seek offsets must start at zero", section));
        }
        if (table.first_time_item > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Variable seek FirstTimeItem exceeds uint16", section));
        }
        if (table.time_values.empty() ||
            table.time_values.front() != static_cast<std::uint16_t>(table.first_time_item)) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Variable seek times must start at FirstTimeItem",
                                        section));
        }
        ValueResult<std::vector<std::uint8_t>> offsets =
            encode_deltas(table.offset_values, 0U, swapped, limits, section);
        if (!offsets) {
            return std::unexpected(offsets.error());
        }
        writer.write_bytes(*offsets);
        writer.write_u32(table.first_time_item);
        ValueResult<std::vector<std::uint8_t>> times =
            encode_deltas(table.time_values, static_cast<std::uint16_t>(table.first_time_item),
                          swapped, limits, section);
        if (!times) {
            return std::unexpected(times.error());
        }
        writer.write_bytes(*times);
    }
    return writer.take_bytes();
}

std::uint64_t chunk_seek_table_constant_find_offset(const StreamedAudioChunkSeekTable& table,
                                                    std::uint32_t time) noexcept {
    if (table.mode != ChunkSeekTableMode::constant_samples_per_entry ||
        table.audio_frames_per_entry == 0U || time < table.start_time_offset) {
        return 0U;
    }
    return (static_cast<std::uint64_t>(time) - table.start_time_offset) /
           table.audio_frames_per_entry;
}

std::uint32_t chunk_seek_table_constant_get_at(const StreamedAudioChunkSeekTable& table,
                                               std::uint64_t index) noexcept {
    if (table.mode != ChunkSeekTableMode::constant_samples_per_entry) {
        return 0U;
    }
    return static_cast<std::uint32_t>(table.audio_frames_per_entry * index);
}

ValueResult<WaveFormatHeader>
decode_wave_format_header(bool swapped, std::span<const std::uint8_t> bytes, const char* section) {
    if (bytes.size() < GWaveFormatHeaderBytes) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "WaveFormatHeader is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context());
    WaveFormatHeader header;
    const Status status = transfer_wave_format(archive, header);
    if (!status) {
        return std::unexpected(status.error());
    }
    return header;
}

std::vector<std::uint8_t> encode_wave_format_header(bool swapped, const WaveFormatHeader& header) {
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context());
    WaveFormatHeader copy = header;
    (void)transfer_wave_format(archive, copy);
    return writer.take_bytes();
}

WaveFormatHeader make_lpcm_wave_format_header(std::uint16_t channels,
                                              std::uint32_t samples_per_sec) {
    WaveFormatHeader header;
    header.format_tag = GWaveFormatTagPcm;
    header.channels = channels;
    header.samples_per_sec = samples_per_sec;
    header.block_align = static_cast<std::uint16_t>(channels * 2U);
    header.avg_bytes_per_sec = static_cast<std::uint32_t>(header.block_align) * samples_per_sec;
    header.bits_per_sample = 16U;
    header.cb_size = 0U;
    return header;
}

ValueResult<AdpcmWaveFormat>
decode_adpcm_wave_format(bool swapped, std::span<const std::uint8_t> bytes, const char* section) {
    if (bytes.size() < GAdpcmWaveFormatBytes) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "ADPCM WaveFormatHeader is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context());
    AdpcmWaveFormat format;
    Status status = transfer_wave_format(archive, format.base);
    if (status)
        status = archive.u16(format.samples_per_block);
    if (status)
        status = archive.u16(format.num_coef);
    for (std::int16_t& coefficient : format.coef) {
        if (status)
            status = archive.i16(coefficient);
    }
    if (status)
        status = archive.u32(format.samples_per_channel);
    if (!status) {
        return std::unexpected(status.error());
    }
    return format;
}

ValueResult<std::vector<std::uint8_t>>
encode_adpcm_wave_format(bool swapped, const AdpcmWaveFormat& format, const char* section) {
    if (format.base.format_tag != GWaveFormatTagAdpcm || format.base.bits_per_sample != 4U ||
        format.base.block_align != GAdpcmBlockAlign ||
        format.samples_per_block != GAdpcmSamplesPerBlock ||
        format.num_coef != static_cast<std::uint16_t>(GAdpcmCoefficientPairs * 2U) ||
        format.base.cb_size != GAdpcmWaveFormatBytes - GWaveFormatHeaderBytes ||
        format.base.avg_bytes_per_sec !=
            (format.base.samples_per_sec / GAdpcmSamplesPerBlock) * GAdpcmBlockAlign) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "ADPCM WaveFormatHeader constants are inconsistent", section));
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context());
    AdpcmWaveFormat copy = format;
    Status status = transfer_wave_format(archive, copy.base);
    if (status)
        status = archive.u16(copy.samples_per_block);
    if (status)
        status = archive.u16(copy.num_coef);
    for (std::int16_t coefficient : copy.coef) {
        if (status)
            status = archive.i16(coefficient);
    }
    if (status)
        status = archive.u32(copy.samples_per_channel);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<AdpcmWaveFormat> make_adpcm_wave_format(std::uint16_t channels,
                                                    std::uint32_t samples_per_sec,
                                                    std::uint32_t samples_per_channel,
                                                    std::array<std::int16_t, 14> coef) {
    if (channels == 0U || samples_per_sec < GAdpcmSamplesPerBlock) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "ADPCM channel or sample-rate arguments are invalid"));
    }
    AdpcmWaveFormat format;
    format.base.format_tag = GWaveFormatTagAdpcm;
    format.base.channels = channels;
    format.base.samples_per_sec = samples_per_sec;
    format.base.avg_bytes_per_sec = (samples_per_sec / GAdpcmSamplesPerBlock) * GAdpcmBlockAlign;
    format.base.block_align = GAdpcmBlockAlign;
    format.base.bits_per_sample = 4U;
    format.base.cb_size =
        static_cast<std::uint16_t>(GAdpcmWaveFormatBytes - GWaveFormatHeaderBytes);
    format.coef = coef;
    format.samples_per_channel = samples_per_channel;
    return format;
}

ValueResult<AdpcmBlockPreamble> decode_adpcm_block_preamble(bool swapped,
                                                            std::span<const std::uint8_t> block,
                                                            const char* section) {
    if (block.size() != GAdpcmBlockBytes) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "ADPCM block must be exactly 512 bytes", section));
    }
    BinaryReader reader(block, swapped);
    LoadArchive archive(reader, conformance_context());
    AdpcmBlockPreamble preamble;
    Status status = archive.u8(preamble.predictor_index);
    if (status)
        status = archive.i16(preamble.initial_delta);
    if (status)
        status = archive.i16(preamble.sample1);
    if (status)
        status = archive.i16(preamble.sample2);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (preamble.predictor_index >= GAdpcmCoefficientPairs) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "ADPCM predictor index exceeds coefficient pair count",
                                    section));
    }
    return preamble;
}

ValueResult<RiffWave> decode_riff_wave(bool swapped, std::span<const std::uint8_t> bytes,
                                       const ParseLimits& limits, const char* section) {
    constexpr std::size_t GChunkHeaderBytes = 8U;
    BinaryReader reader(bytes, swapped);
    std::array<char, 4> riff_id{};
    std::uint32_t riff_data_size = 0U;
    std::array<char, 4> wave_id{};
    if (!read_fourcc(reader, riff_id) || !reader.read_u32(riff_data_size) ||
        !read_fourcc(reader, wave_id)) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "RIFF/WAVE header is truncated", section));
    }
    if (riff_id != std::array<char, 4>{'R', 'I', 'F', 'F'} ||
        wave_id != std::array<char, 4>{'W', 'A', 'V', 'E'}) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "RIFF/WAVE signature is invalid", section));
    }
    if (riff_data_size < 4U || static_cast<std::uint64_t>(riff_data_size) + 8U > bytes.size()) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "RIFF data size exceeds input", section));
    }
    const std::uint64_t expected_end = 8U + static_cast<std::uint64_t>(riff_data_size);
    RiffWave wave;
    wave.riff_id = riff_id;
    wave.riff_data_size = riff_data_size;
    wave.wave_id = wave_id;
    const std::size_t max = max_entries(limits);
    while (reader.position() < expected_end) {
        if (expected_end - reader.position() < GChunkHeaderBytes) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "RIFF/WAVE chunk header is truncated", section));
        }
        RiffChunk chunk;
        std::uint32_t data_size = 0U;
        if (!read_fourcc(reader, chunk.id) || !reader.read_u32(data_size)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "RIFF/WAVE chunk header is invalid", section));
        }
        if (wave.chunks.size() >= max ||
            static_cast<std::uint64_t>(data_size) > expected_end - reader.position()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "RIFF/WAVE chunk payload exceeds framing", section));
        }
        const ValueResult<std::span<const std::uint8_t>> payload = reader.read_span(data_size);
        if (!payload) {
            return std::unexpected(payload.error());
        }
        chunk.data.assign(payload->begin(), payload->end());
        wave.chunks.push_back(std::move(chunk));
    }
    if (reader.position() != expected_end) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "RIFF/WAVE chunks overshoot riffDataSize", section));
    }
    wave.consumed = expected_end;
    return wave;
}

ValueResult<std::vector<std::uint8_t>> encode_riff_wave(bool swapped, const RiffWave& wave,
                                                        const ParseLimits& limits,
                                                        const char* section) {
    if (wave.riff_id != std::array<char, 4>{'R', 'I', 'F', 'F'} ||
        wave.wave_id != std::array<char, 4>{'W', 'A', 'V', 'E'}) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "RIFF/WAVE signatures must be RIFF and WAVE", section));
    }
    if (wave.chunks.size() > max_entries(limits)) {
        return std::unexpected(
            fail(ErrorCategory::invalid_argument, "RIFF/WAVE chunk count exceeds limits", section));
    }
    std::uint64_t data_size = 4U;
    for (const RiffChunk& chunk : wave.chunks) {
        if (chunk.data.size() > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "RIFF/WAVE chunk payload exceeds uint32", section));
        }
        data_size += 8U + chunk.data.size();
    }
    if (data_size > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "RIFF/WAVE riffDataSize exceeds uint32", section));
    }
    BinaryWriter writer(swapped);
    write_fourcc(writer, wave.riff_id);
    writer.write_u32(static_cast<std::uint32_t>(data_size));
    write_fourcc(writer, wave.wave_id);
    for (const RiffChunk& chunk : wave.chunks) {
        write_fourcc(writer, chunk.id);
        writer.write_u32(static_cast<std::uint32_t>(chunk.data.size()));
        writer.write_bytes(chunk.data);
    }
    return writer.take_bytes();
}

ValueResult<OpusContainer> decode_opus_container(bool swapped, std::span<const std::uint8_t> bytes,
                                                 const ParseLimits& limits, const char* section) {
    constexpr std::size_t GOpusHeaderBytes = 42U;
    if (bytes.size() < GOpusHeaderBytes) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "Opus FHeader is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    OpusContainer container;
    OpusFileHeader& header = container.header;
    Status status = read_fourcc(reader, header.identifier);
    if (status)
        status = archive.u8(header.version);
    if (status)
        status = archive.u8(header.num_channels);
    if (status)
        status = archive.u32(header.sample_rate);
    if (status)
        status = archive.u32(header.encoded_sample_rate);
    if (status)
        status = archive.u64(header.active_sample_count);
    if (status)
        status = archive.u32(header.num_encoded_frames);
    if (status)
        status = archive.i32(header.num_pre_skip_samples);
    if (status)
        status = archive.i32(header.num_silent_samples_at_beginning);
    if (status)
        status = archive.i32(header.num_silent_samples_at_end);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (header.identifier != std::array<char, 8>{'U', 'E', 'O', 'P', 'U', 'S', '\0', '\0'} ||
        header.version != 0U) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Opus FHeader identifier or version is invalid", section));
    }
    if (header.num_encoded_frames > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Opus encoded frame count exceeds limits", section));
    }
    container.frames.reserve(header.num_encoded_frames);
    for (std::uint32_t index = 0U; index < header.num_encoded_frames; ++index) {
        std::uint16_t frame_size = 0U;
        status = archive.u16(frame_size);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (frame_size > reader.remaining()) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "Opus packet is truncated", section));
        }
        container.frames.push_back(OpusFrameRange{reader.position(), frame_size});
        status = reader.skip(frame_size);
    }
    if (!reader.at_end()) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "Opus container has trailing bytes", section));
    }
    container.consumed = static_cast<std::size_t>(reader.position());
    return container;
}

ValueResult<std::vector<std::uint8_t>> encode_opus_container(bool swapped,
                                                             const OpusContainerWrite& container,
                                                             const ParseLimits& limits,
                                                             const char* section) {
    if (container.header.identifier !=
            std::array<char, 8>{'U', 'E', 'O', 'P', 'U', 'S', '\0', '\0'} ||
        container.header.version != 0U) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Opus FHeader identifier or version is invalid", section));
    }
    if (container.packets.size() != container.header.num_encoded_frames ||
        container.packets.size() > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Opus frame count disagrees with header", section));
    }
    BinaryWriter writer(swapped);
    const OpusFileHeader& header = container.header;
    write_fourcc(writer, header.identifier);
    writer.write_u8(header.version);
    writer.write_u8(header.num_channels);
    writer.write_u32(header.sample_rate);
    writer.write_u32(header.encoded_sample_rate);
    writer.write_u64(header.active_sample_count);
    writer.write_u32(header.num_encoded_frames);
    writer.write_i32(header.num_pre_skip_samples);
    writer.write_i32(header.num_silent_samples_at_beginning);
    writer.write_i32(header.num_silent_samples_at_end);
    for (std::span<const std::uint8_t> packet : container.packets) {
        if (packet.size() > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Opus packet exceeds uint16 frame size", section));
        }
        writer.write_u16(static_cast<std::uint16_t>(packet.size()));
        writer.write_bytes(packet);
    }
    return writer.take_bytes();
}

ValueResult<BinkContainer> decode_bink_container(bool swapped, std::span<const std::uint8_t> bytes,
                                                 const ParseLimits& limits, const char* section) {
    constexpr std::uint32_t GBinkTag = 0x55454241U; /* 'UEBA' -> LE bytes A,B,E,U */
    constexpr std::uint16_t GBinkFrameMagic = 0x9999U;
    constexpr std::uint16_t GBinkTrimSentinel = 0xFFFFU;
    constexpr std::size_t GBinkHeaderBytes = 28U;
    if (bytes.size() < GBinkHeaderBytes) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "BinkAudioFileHeader is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    BinkContainer container;
    BinkAudioFileHeader& header = container.header;
    Status status = archive.u32(header.tag);
    if (status)
        status = archive.u8(header.version);
    if (status)
        status = archive.u8(header.channels);
    if (status)
        status = archive.u16(header.padding);
    if (status)
        status = archive.u32(header.rate);
    if (status)
        status = archive.u32(header.sample_count);
    if (status)
        status = archive.u16(header.max_comp_space_needed);
    if (status)
        status = archive.u16(header.flags);
    if (status)
        status = archive.u32(header.output_file_size);
    if (status)
        status = archive.u16(header.seek_table_entry_count);
    if (status)
        status = archive.u16(header.blocks_per_seek_table_entry);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (header.tag != GBinkTag) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "BinkAudioFileHeader tag is invalid", section));
    }
    const std::size_t max = max_entries(limits);
    if (header.seek_table_entry_count > max) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Bink seek table entry count exceeds limits", section));
    }
    container.seek_entries.reserve(header.seek_table_entry_count);
    for (std::uint16_t index = 0U; index < header.seek_table_entry_count; ++index) {
        std::uint16_t entry = 0U;
        status = archive.u16(entry);
        if (!status) {
            return std::unexpected(status.error());
        }
        container.seek_entries.push_back(entry);
    }
    while (reader.remaining() > 0U) {
        if (reader.remaining() < 4U) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Bink block FrameCheck is truncated", section));
        }
        BinkBlockRange block;
        status = archive.u32(block.frame_check);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::uint16_t magic = static_cast<std::uint16_t>(block.frame_check & 0xFFFFU);
        const std::uint16_t high = static_cast<std::uint16_t>(block.frame_check >> 16);
        if (magic != GBinkFrameMagic) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Bink block FrameCheck magic is invalid", section));
        }
        if (high == GBinkTrimSentinel) {
            if (reader.remaining() < 4U) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "Bink trim word is truncated", section));
            }
            block.has_trim_word = true;
            status = archive.u32(block.trim_word);
            if (!status) {
                return std::unexpected(status.error());
            }
            block.frame_size = block.trim_word & 0xFFFFU;
            block.trim_to_sample_count = block.trim_word >> 16;
        } else {
            block.frame_size = high;
        }
        if (block.frame_size > header.max_comp_space_needed ||
            block.frame_size > reader.remaining()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Bink block frame size is invalid", section));
        }
        block.payload_offset = reader.position();
        block.payload_size = block.frame_size;
        status = reader.skip(block.frame_size);
        if (!status) {
            return std::unexpected(status.error());
        }
        container.blocks.push_back(block);
        if (container.blocks.size() > max) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Bink block count exceeds limits", section));
        }
    }
    container.consumed = static_cast<std::size_t>(reader.position());
    return container;
}

ValueResult<RadContainerHeader> decode_rad_container_header(bool swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const ParseLimits& limits,
                                                            const char* section) {
    constexpr std::uint32_t GRadTag = 0x52414441U; /* 'RADA' -> LE bytes A,D,A,R */
    constexpr std::uint64_t GRadSeekHeaderBytes = GRadASeekTableHeaderBytes;
    if (bytes.size() < GRadAFileHeaderBytes) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "RadAFileHeader is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    RadContainerHeader result;
    RadAFileHeader& header = result.header;
    Status status = archive.u32(header.tag);
    if (status)
        status = archive.u32(header.bytes_for_first_decode);
    if (status)
        status = archive.u8(header.version);
    if (status)
        status = archive.u8(header.channels);
    if (status)
        status = archive.u16(header.rada_header_bytes);
    if (status)
        status = archive.u8(header.shift_bits_for_seek_table_samples);
    if (status)
        status = archive.u8(header.bits_for_seek_table_bytes);
    if (status)
        status = archive.u8(header.bits_for_seek_table_samples);
    if (status)
        status = archive.u8(header.sample_rate);
    if (status)
        status = archive.u64(header.frame_count);
    if (status)
        status = archive.u64(header.file_size);
    if (status)
        status = archive.u16(header.seek_table_entry_count);
    if (status)
        status = archive.u16(header.max_block_size);
    if (status)
        status = archive.u16(header.padding[0]);
    if (status)
        status = archive.u16(header.padding[1]);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (header.tag != GRadTag || header.channels > GRadAMaxChannels ||
        header.sample_rate > GRadASampleRateCount) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "RadAFileHeader tag, channels or sample rate is invalid",
                                    section));
    }
    result.has_seek_table_header = header.seek_table_entry_count != 0U;
    if (result.has_seek_table_header) {
        if (reader.remaining() < GRadSeekHeaderBytes) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "RadASeekTableHeader is truncated", section));
        }
        for (std::int64_t& word : result.seek_table_header.words) {
            status = archive.i64(word);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        const std::uint64_t bits = static_cast<std::uint64_t>(header.bits_for_seek_table_samples) +
                                   header.bits_for_seek_table_bytes;
        const std::uint64_t numerator = bits * header.seek_table_entry_count;
        result.seek_table_bytes = 8U * ((numerator + 63U) / 64U);
    }
    result.stream_headers_offset = reader.position();
    result.seek_table_offset = result.stream_headers_offset + header.rada_header_bytes;
    result.blocks_offset = result.seek_table_offset + result.seek_table_bytes;
    if (result.blocks_offset > bytes.size() ||
        (header.file_size != 0U && result.blocks_offset > header.file_size)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "RAD header derived offsets exceed input bounds", section));
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_rad_container_header(bool swapped, const RadContainerHeader& header, const char* section) {
    constexpr std::uint32_t GRadTag = 0x52414441U;
    const RadAFileHeader& value = header.header;
    const bool has_seek_header = value.seek_table_entry_count != 0U;
    if (value.tag != GRadTag || value.channels > GRadAMaxChannels ||
        value.sample_rate > GRadASampleRateCount ||
        header.has_seek_table_header != has_seek_header) {
        return std::unexpected(
            fail(ErrorCategory::invalid_argument, "RadAFileHeader fields are invalid", section));
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context());
    Status status = archive.u32(value.tag);
    if (status)
        status = archive.u32(value.bytes_for_first_decode);
    if (status)
        status = archive.u8(value.version);
    if (status)
        status = archive.u8(value.channels);
    if (status)
        status = archive.u16(value.rada_header_bytes);
    if (status)
        status = archive.u8(value.shift_bits_for_seek_table_samples);
    if (status)
        status = archive.u8(value.bits_for_seek_table_bytes);
    if (status)
        status = archive.u8(value.bits_for_seek_table_samples);
    if (status)
        status = archive.u8(value.sample_rate);
    if (status)
        status = archive.u64(value.frame_count);
    if (status)
        status = archive.u64(value.file_size);
    if (status)
        status = archive.u16(value.seek_table_entry_count);
    if (status)
        status = archive.u16(value.max_block_size);
    if (status)
        status = archive.u16(value.padding[0]);
    if (status)
        status = archive.u16(value.padding[1]);
    if (has_seek_header) {
        for (std::int64_t word : header.seek_table_header.words) {
            if (status)
                status = archive.i64(word);
        }
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<OggStreamInfo> decode_ogg_stream(std::span<const std::uint8_t> bytes,
                                             const ParseLimits& limits, const char* section) {
    constexpr std::size_t GOggBaseHeaderBytes = 27U;
    constexpr std::array<char, 4> GOggCapture{'O', 'g', 'g', 'S'};
    BinaryReader reader(bytes, false);
    OggStreamInfo result;
    const std::size_t max = max_entries(limits);
    while (reader.remaining() > 0U) {
        if (reader.remaining() < GOggBaseHeaderBytes) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "Ogg page header is truncated", section));
        }
        OggPageRange page;
        page.header_offset = reader.position();
        std::array<char, 4> capture{};
        std::uint8_t version = 0U;
        std::uint8_t page_segments = 0U;
        if (!read_fourcc(reader, capture) || !reader.read_u8(version)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Ogg page capture pattern is truncated", section));
        }
        if (capture != GOggCapture || version != 0U) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Ogg page capture pattern or version is invalid", section));
        }
        Status status = reader.read_u8(page.header_type);
        if (status)
            status = reader.read_i64(page.granule_position);
        if (status)
            status = reader.read_u32(page.bitstream_serial);
        if (status)
            status = reader.read_u32(page.page_sequence);
        if (status)
            status = reader.read_u32(page.crc);
        if (status)
            status = reader.read_u8(page_segments);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::uint64_t lacing_bytes = page_segments;
        if (lacing_bytes > reader.remaining()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Ogg page lacing table is truncated", section));
        }
        std::uint32_t body_size = 0U;
        for (std::uint8_t index = 0U; index < page_segments; ++index) {
            std::uint8_t segment = 0U;
            status = reader.read_u8(segment);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (static_cast<std::uint64_t>(body_size) + segment >
                std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "Ogg page body size exceeds uint32", section));
            }
            body_size += segment;
        }
        if (body_size > reader.remaining()) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "Ogg page body is truncated", section));
        }
        page.page_segments = page_segments;
        page.body_offset = reader.position();
        page.body_size = body_size;
        status = reader.skip(body_size);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.pages.push_back(page);
        if (result.pages.size() > max) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "Ogg page count exceeds limits", section));
        }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<SoundNodePrefix> decode_sound_node_prefix(bool swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      bool cooked_assets_in_editor_gate,
                                                      const char* section) {
    (void)section;
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context());
    SoundNodePrefix prefix;
    Status status{};
    if (cooked_assets_in_editor_gate) {
        prefix.has_strip_flags = true;
        status = archive.u8(prefix.global_strip_flags);
        if (status)
            status = archive.u8(prefix.class_strip_flags);
    } else {
        prefix.has_legacy_graph_node = true;
    }
    if (status)
        status = archive.i32(prefix.graph_node_ref);
    if (!status) {
        return std::unexpected(status.error());
    }
    prefix.consumed = static_cast<std::size_t>(reader.position());
    return prefix;
}

ValueResult<std::vector<std::uint8_t>> encode_sound_node_prefix(bool swapped,
                                                                const SoundNodePrefix& prefix,
                                                                bool cooked_assets_in_editor_gate,
                                                                const char* section) {
    if (prefix.has_strip_flags != cooked_assets_in_editor_gate ||
        prefix.has_legacy_graph_node == cooked_assets_in_editor_gate) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "SoundNode prefix disagrees with the version gate", section));
    }
    BinaryWriter writer(swapped);
    if (cooked_assets_in_editor_gate) {
        writer.write_u8(prefix.global_strip_flags);
        writer.write_u8(prefix.class_strip_flags);
    }
    writer.write_i32(prefix.graph_node_ref);
    return writer.take_bytes();
}

ValueResult<SoundNodeWavePlayerRef>
decode_sound_node_wave_player_ref(bool swapped, std::span<const std::uint8_t> bytes,
                                  bool hard_sound_references_gate, const char* section) {
    (void)section;
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context());
    SoundNodeWavePlayerRef ref;
    Status status{};
    /* FArchive bool serialization is the 4-byte uint32 bool32 form. */
    if (hard_sound_references_gate) {
        ref.has_hard_reference_flag = true;
        status = archive.bool32(ref.hard_reference);
    }
    if (status)
        status = archive.i32(ref.sound_wave_ref);
    if (!status) {
        return std::unexpected(status.error());
    }
    ref.consumed = static_cast<std::size_t>(reader.position());
    return ref;
}

ValueResult<std::vector<std::uint8_t>>
encode_sound_node_wave_player_ref(bool swapped, const SoundNodeWavePlayerRef& ref,
                                  bool hard_sound_references_gate, const char* section) {
    if (ref.has_hard_reference_flag != hard_sound_references_gate) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "SoundNodeWavePlayer HardSoundReferences gate disagrees",
                                    section));
    }
    BinaryWriter writer(swapped);
    if (hard_sound_references_gate) {
        writer.write_bool32(ref.hard_reference);
    }
    writer.write_i32(ref.sound_wave_ref);
    return writer.take_bytes();
}

void migrate_widget_bgc_named_slots(bool version_before_inherited_named_slots,
                                    std::vector<std::int32_t>& named_slots,
                                    std::vector<std::int32_t>& available_named_slots,
                                    std::vector<std::int32_t>& instance_named_slots) noexcept {
    if (!version_before_inherited_named_slots) {
        return;
    }
    available_named_slots = named_slots;
    instance_named_slots = named_slots;
}

void migrate_input_mapping_context(
    bool version_before_profile_mappings_update,
    std::vector<EnhancedActionKeyMappingDescriptor>& legacy_mappings,
    std::vector<EnhancedActionKeyMappingDescriptor>& default_key_mappings) noexcept {
    if (!version_before_profile_mappings_update) {
        return;
    }
    default_key_mappings = std::move(legacy_mappings);
    legacy_mappings.clear();
}

ValueResult<ActorCookedLabel>
decode_actor_cooked_label(bool swapped, std::span<const std::uint8_t> bytes, bool gate_applies,
                          const ParseLimits& limits, const char* section) {
    ActorCookedLabel label;
    if (!gate_applies) {
        return label;
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    const Status status = archive.bool32(label.is_cooked);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (label.is_cooked) {
        if (!archive.fstring(label.actor_label)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "ActorLabel FString is truncated", section));
        }
    }
    label.consumed = static_cast<std::size_t>(reader.position());
    return label;
}

ValueResult<std::vector<std::uint8_t>> encode_actor_cooked_label(bool swapped,
                                                                 const ActorCookedLabel& label,
                                                                 bool gate_applies,
                                                                 const char* section) {
    if (!gate_applies) {
        if (label.is_cooked) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "Actor cooked label requires the version gate", section));
        }
        return std::vector<std::uint8_t>{};
    }
    BinaryWriter writer(swapped);
    writer.write_bool32(label.is_cooked);
    if (label.is_cooked) {
        const Status status = writer.write_fstring(label.actor_label);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

ActorComponentRemoteFlags classify_actor_component_remote_flags(std::uint8_t flags) noexcept {
    ActorComponentRemoteFlags result;
    result.flags = flags;
    result.unknown_flags = static_cast<std::uint8_t>(flags & ~0x3FU);
    result.registered = (flags & 0x01U) != 0U;
    result.initialized = (flags & 0x02U) != 0U;
    result.tick_functions = (flags & 0x04U) != 0U;
    result.begun_play = (flags & 0x08U) != 0U;
    result.physics_state = (flags & 0x10U) != 0U;
    result.tick_enabled = (flags & 0x20U) != 0U;
    return result;
}

ValueResult<ActorComponentRemoteFlags>
decode_actor_component_remote_flags(std::span<const std::uint8_t> bytes, const char* section) {
    if (bytes.empty()) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "ActorComponent remote flags byte is truncated", section));
    }
    return classify_actor_component_remote_flags(bytes.front());
}

std::vector<std::uint8_t>
encode_actor_component_remote_flags(const ActorComponentRemoteFlags& flags) {
    return {flags.flags};
}

} // namespace libuasset

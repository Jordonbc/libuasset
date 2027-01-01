// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <array>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::uint32_t GEditorBulkFlagVirtualized = 0x0001U;
constexpr std::uint32_t GEditorBulkFlagTrailer = 0x0200U;
constexpr std::uint32_t GEditorBulkFlagCooked = 0x0400U;
constexpr std::uint32_t GEditorBulkFlagTransientMask = 0x0040U | 0x0080U | 0x0800U;
constexpr std::uint32_t GCompressedBufferMagic = 0xB7756362U;
constexpr std::uint64_t GCompressedBufferHeaderBytes = 64U;
constexpr std::uint64_t GCompressedBufferMaxSize = 1ULL << 48U;

SerializationContext conformance_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(PackageFileVersion{}, limits);
}

std::unexpected<Error> fail(ErrorCategory category, std::string message,
                            const char* section = GSection) {
    return std::unexpected(make_error(category, std::move(message), section));
}

std::uint32_t read_be_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 8U) |
           static_cast<std::uint32_t>(bytes[offset + 3U]);
}

std::uint64_t read_be_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint64_t value = 0U;
    for (std::size_t index = 0U; index < 8U; ++index) {
        value = (value << 8U) | bytes[offset + index];
    }
    return value;
}

ValueResult<std::uint64_t> compressed_buffer_size(std::span<const std::uint8_t> bytes,
                                                  const char* section) {
    if (bytes.size() < 4U || read_be_u32(bytes, 0U) != GCompressedBufferMagic) {
        return 0U;
    }
    if (bytes.size() < GCompressedBufferHeaderBytes) {
        return fail(ErrorCategory::malformed_structure,
                    "Inline FCompressedBuffer header is truncated", section);
    }
    const std::uint64_t total = read_be_u64(bytes, 24U);
    if (total < GCompressedBufferHeaderBytes || total > GCompressedBufferMaxSize ||
        total > bytes.size()) {
        return fail(ErrorCategory::malformed_structure,
                    "Inline FCompressedBuffer TotalCompressedSize is invalid", section);
    }
    return total;
}

} // namespace

ValueResult<SoundWaveRawEditorPayload>
decode_sound_wave_raw_editor_payload(bool swapped, std::span<const std::uint8_t> bytes,
                                     bool use_editor_bulk_data, const ParseLimits& limits,
                                     const char* section) {
    (void)limits;
    SoundWaveRawEditorPayload result;
    result.is_editor_bulk_data = use_editor_bulk_data;
    result.record_offset = 0U;
    if (!use_editor_bulk_data) {
        if (bytes.empty()) {
            return fail(ErrorCategory::malformed_structure,
                        "USoundWave legacy bulk record is truncated", section);
        }
        result.has_legacy_bulk = true;
        const ValueResult<std::size_t> consumed =
            decode_bulk_record(bytes, swapped, result.legacy_bulk);
        if (!consumed) {
            return std::unexpected(consumed.error());
        }
        result.record_size = *consumed;
        std::uint64_t position = *consumed;
        const bool inline_payload =
            (result.legacy_bulk.flags & bulk_flags::kForceInlinePayload) != 0U &&
            result.legacy_bulk.size_on_disk > 0;
        if (inline_payload) {
            if (static_cast<std::uint64_t>(result.legacy_bulk.size_on_disk) >
                bytes.size() - position) {
                return fail(ErrorCategory::malformed_structure,
                            "USoundWave legacy bulk inline payload is truncated", section);
            }
            result.has_inline_legacy_payload = true;
            result.inline_legacy_payload_offset = position;
            result.inline_legacy_payload_size =
                static_cast<std::uint64_t>(result.legacy_bulk.size_on_disk);
            position += result.inline_legacy_payload_size;
        }
        result.opaque_payload_offset = position;
        result.opaque_payload_size = 0U;
        result.consumed = position;
        return result;
    }
    if (bytes.empty()) {
        return fail(ErrorCategory::malformed_structure,
                    "USoundWave FEditorBulkData record is truncated", section);
    }
    result.has_editor_bulk = true;
    const ValueResult<std::size_t> consumed =
        decode_editor_bulk_data(bytes, swapped, result.editor_bulk);
    if (!consumed) {
        return std::unexpected(consumed.error());
    }
    result.record_size = *consumed;
    std::uint64_t position = *consumed;
    const ValueResult<std::uint64_t> inline_size =
        compressed_buffer_size(bytes.subspan(static_cast<std::size_t>(position)), section);
    if (!inline_size) {
        return std::unexpected(inline_size.error());
    }
    if (*inline_size != 0U) {
        result.opaque_payload_offset = position;
        result.opaque_payload_size = *inline_size;
        position += *inline_size;
    } else {
        result.opaque_payload_offset = position;
        result.opaque_payload_size = 0U;
    }
    result.consumed = position;
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_raw_editor_payload(bool swapped, const SoundWaveRawEditorPayloadWrite& payload,
                                     const ParseLimits& limits, const char* section) {
    (void)limits;
    if (!payload.is_editor_bulk_data) {
        ValueResult<std::vector<std::uint8_t>> record =
            encode_bulk_record(payload.legacy_bulk, swapped);
        if (!record) {
            return std::unexpected(record.error());
        }
        const bool inline_payload =
            (payload.legacy_bulk.flags & bulk_flags::kForceInlinePayload) != 0U &&
            payload.legacy_bulk.size_on_disk > 0;
        if (inline_payload) {
            if (static_cast<std::uint64_t>(payload.inline_legacy_payload.size()) !=
                static_cast<std::uint64_t>(payload.legacy_bulk.size_on_disk)) {
                return fail(ErrorCategory::invalid_argument,
                            "USoundWave legacy inline payload size disagrees with bulk record",
                            section);
            }
        } else if (!payload.inline_legacy_payload.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "USoundWave non-inline legacy bulk forbids inline payload", section);
        }
        if (!payload.opaque_payload.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "USoundWave legacy raw branch forbids editor inline payload", section);
        }
        record->insert(record->end(), payload.inline_legacy_payload.begin(),
                       payload.inline_legacy_payload.end());
        return record;
    }
    const EditorBulkDataInfo& info = payload.editor_bulk;
    if (info.flags & GEditorBulkFlagTransientMask) {
        return fail(ErrorCategory::invalid_argument,
                    "Transient FEditorBulkData flags must not be persisted", section);
    }
    if ((info.flags & GEditorBulkFlagTrailer) != 0U &&
        (info.flags & GEditorBulkFlagVirtualized) != 0U) {
        return fail(ErrorCategory::invalid_argument,
                    "FEditorBulkData cannot persist trailer and virtualized bits together",
                    section);
    }
    if (info.payload_size < 0) {
        return fail(ErrorCategory::invalid_argument,
                    "FEditorBulkData PayloadSize must be nonnegative", section);
    }
    if (info.is_transient_flags_present) {
        return fail(ErrorCategory::invalid_argument,
                    "Transient FEditorBulkData state is not serializable", section);
    }
    const bool needs_offset = (info.flags & GEditorBulkFlagTrailer) == 0U &&
                              (info.flags & GEditorBulkFlagVirtualized) == 0U &&
                              (info.flags & GEditorBulkFlagCooked) == 0U;
    if (needs_offset && !payload.has_editor_offset_in_file) {
        return fail(ErrorCategory::invalid_argument,
                    "FEditorBulkData ordinary record requires OffsetInFile", section);
    }
    if (!needs_offset && payload.has_editor_offset_in_file) {
        return fail(ErrorCategory::invalid_argument,
                    "FEditorBulkData virtualized/trailer/cooked record forbids OffsetInFile",
                    section);
    }
    BinaryWriter writer(swapped);
    writer.write_u32(info.flags);
    for (std::uint32_t word : info.bulk_data_id_words) {
        writer.write_u32(word);
    }
    writer.write_bytes(std::span<const std::uint8_t>(info.payload_content_id.data(),
                                                     info.payload_content_id.size()));
    writer.write_i64(info.payload_size);
    if (needs_offset) {
        writer.write_i64(payload.editor_offset_in_file);
    }
    if (!payload.opaque_payload.empty()) {
        const ValueResult<std::uint64_t> inline_size =
            compressed_buffer_size(payload.opaque_payload, section);
        if (!inline_size) {
            return std::unexpected(inline_size.error());
        }
        if (*inline_size != payload.opaque_payload.size()) {
            return fail(ErrorCategory::invalid_argument,
                        "FEditorBulkData inline FCompressedBuffer size disagrees with header",
                        section);
        }
    }
    std::vector<std::uint8_t> result = writer.take_bytes();
    result.insert(result.end(), payload.opaque_payload.begin(), payload.opaque_payload.end());
    /* Validate the emitted prefix through the shared decoder. */
    EditorBulkDataInfo check;
    const ValueResult<std::size_t> consumed = decode_editor_bulk_data(result, swapped, check);
    if (!consumed) {
        return std::unexpected(consumed.error());
    }
    return result;
}

namespace {

constexpr std::uint32_t GMaxFormatContainerEntries = 1U << 20;

struct FormatContainerParse {
    FormatContainerInfo info;
    std::uint64_t count = 0U;
};

template <bool Store>
ValueResult<FormatContainerParse>
parse_format_container_impl(bool swapped, std::span<const std::uint8_t> data,
                            const ParseLimits& limits, const char* section) {
    (void)limits;
    BinaryReader reader(data, swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count) || count < 0 ||
        static_cast<std::uint32_t>(count) > GMaxFormatContainerEntries) {
        return fail(ErrorCategory::malformed_structure, "FFormatContainer NumFormats is invalid",
                    section);
    }
    FormatContainerParse result;
    result.count = static_cast<std::uint64_t>(count);
    if constexpr (Store) {
        result.info.entries.reserve(static_cast<std::size_t>(count));
    }
    for (std::int32_t ordinal = 0; ordinal < count; ++ordinal) {
        FormatContainerEntry entry;
        if (!reader.read_name_ref(entry.format_name)) {
            return fail(ErrorCategory::malformed_structure,
                        "FFormatContainer format FName is truncated", section);
        }
        const std::span<const std::uint8_t> remaining =
            data.subspan(static_cast<std::size_t>(reader.position()));
        const ValueResult<std::size_t> consumed =
            decode_bulk_record(remaining, swapped, entry.record);
        if (!consumed) {
            return std::unexpected(consumed.error());
        }
        Status status = reader.skip(*consumed);
        const bool inline_payload = (entry.record.flags & bulk_flags::kForceInlinePayload) != 0U &&
                                    entry.record.size_on_disk > 0;
        if (status && inline_payload) {
            if (static_cast<std::uint64_t>(entry.record.size_on_disk) > reader.remaining()) {
                return fail(ErrorCategory::malformed_structure,
                            "FFormatContainer inline bulk payload is truncated", section);
            }
            entry.inline_payload_offset = reader.position();
            entry.inline_payload_size = static_cast<std::uint64_t>(entry.record.size_on_disk);
            status = reader.skip(entry.inline_payload_size);
        }
        if (!status) {
            return std::unexpected(status.error());
        }
        if constexpr (Store) {
            result.info.entries.push_back(std::move(entry));
        }
    }
    result.info.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

template <bool Store>
ValueResult<SoundWaveSequence>
decode_sound_wave_sequence_impl(bool swapped, std::span<const std::uint8_t> bytes,
                                const SoundWaveSequenceOptions& options, const ParseLimits& limits,
                                const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    SoundWaveSequence result;
    std::uint32_t flags = 0U;
    Status status = archive.u32(flags);
    if (!status) {
        return fail(ErrorCategory::malformed_structure, "USoundWave Flags is truncated", section);
    }
    result.flags = asset_wire::classify_sound_wave_flags(flags);
    const bool cooked = result.flags.is_cooked;
    if (options.has_legacy_compression_name) {
        result.has_legacy_compression_name = true;
        status = archive.name_ref(result.legacy_compression_name);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    result.cue_points_offset = reader.position();
    if (options.serialize_cue_points) {
        result.has_cue_points = true;
        ValueResult<SoundWaveCuePointsInfo> cues =
            Store ? decode_sound_wave_cue_points(
                        swapped, bytes.subspan(static_cast<std::size_t>(reader.position())), limits,
                        section)
                  : scan_sound_wave_cue_points(
                        swapped, bytes.subspan(static_cast<std::size_t>(reader.position())), limits,
                        section);
        if (!cues) {
            return std::unexpected(cues.error());
        }
        result.cue_point_count = cues->count;
        result.cue_points_size = cues->consumed;
        if constexpr (Store) {
            result.cue_points = std::move(cues->points);
        }
        status = reader.skip(cues->consumed);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const bool streaming = cooked && options.is_streaming_sound && options.should_stream_sound &&
                           options.supports_streaming;
    if (cooked && (options.streaming_disabled || !options.supports_streaming)) {
        result.has_cooked_format_container = true;
        result.cooked_format_container_offset = reader.position();
        ValueResult<FormatContainerParse> container = parse_format_container_impl<Store>(
            swapped, bytes.subspan(static_cast<std::size_t>(reader.position())), limits, section);
        if (!container) {
            return std::unexpected(container.error());
        }
        result.format_count = container->count;
        result.cooked_format_container_size = container->info.consumed;
        if constexpr (Store) {
            result.cooked_format_container = std::move(container->info);
        }
        status = reader.skip(container->info.consumed);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else if (!cooked && !options.object_reference_collector) {
        result.has_raw_payload = true;
        result.raw_payload_offset = reader.position();
        ValueResult<SoundWaveRawEditorPayload> raw = decode_sound_wave_raw_editor_payload(
            swapped, bytes.subspan(static_cast<std::size_t>(reader.position())),
            options.use_editor_bulk_data, limits, section);
        if (!raw) {
            return std::unexpected(raw.error());
        }
        result.raw_payload = std::move(*raw);
        result.raw_payload_size = result.raw_payload.consumed;
        status = reader.skip(result.raw_payload_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    result.compressed_data_guid_offset = reader.position();
    status = archive.guid(result.compressed_data_guid);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "USoundWave CompressedDataGuid is truncated", section);
    }
    if (streaming) {
        result.has_streamed_platform_data = true;
        result.streamed_platform_data_offset = reader.position();
        ValueResult<StreamedAudioPlatformData> platform =
            Store ? decode_streamed_audio_platform_data(
                        swapped, bytes.subspan(static_cast<std::size_t>(reader.position())), limits,
                        section)
                  : scan_streamed_audio_platform_data(
                        swapped, bytes.subspan(static_cast<std::size_t>(reader.position())), limits,
                        section);
        if (!platform) {
            return std::unexpected(platform.error());
        }
        result.streamed_chunk_count = static_cast<std::uint64_t>(platform->num_chunks);
        result.streamed_platform_data_size = platform->consumed;
        if constexpr (Store) {
            result.streamed_platform_data = std::move(*platform);
        }
        status = reader.skip(platform->consumed);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reader.position() != bytes.size()) {
        return fail(ErrorCategory::malformed_structure, "USoundWave sequence has trailing bytes",
                    section);
    }
    result.consumed = bytes.size();
    return result;
}

} // namespace

ValueResult<SoundWaveSequence> decode_sound_wave_sequence(bool swapped,
                                                          std::span<const std::uint8_t> bytes,
                                                          const SoundWaveSequenceOptions& options,
                                                          const ParseLimits& limits,
                                                          const char* section) {
    return decode_sound_wave_sequence_impl<true>(swapped, bytes, options, limits, section);
}

ValueResult<SoundWaveSequence> scan_sound_wave_sequence(bool swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        const SoundWaveSequenceOptions& options,
                                                        const ParseLimits& limits,
                                                        const char* section) {
    return decode_sound_wave_sequence_impl<false>(swapped, bytes, options, limits, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_sequence(bool swapped, const SoundWaveSequenceWrite& sequence,
                           const SoundWaveSequenceOptions& options, const ParseLimits& limits,
                           const char* section) {
    if (sequence.has_legacy_compression_name != options.has_legacy_compression_name) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave legacy compression name disagrees with the gate", section);
    }
    if (!options.serialize_cue_points && !sequence.cue_points.empty()) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave cue points require the cooking/cooked-archive gate", section);
    }
    const bool cooked = (sequence.flags & 0x1U) != 0U;
    const bool streaming = cooked && options.is_streaming_sound && options.should_stream_sound &&
                           options.supports_streaming;
    const bool wants_cooked_formats =
        cooked && (options.streaming_disabled || !options.supports_streaming);
    const bool wants_raw = !cooked && !options.object_reference_collector;
    if (wants_cooked_formats && sequence.has_raw_payload) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave cooked format branch forbids raw payload", section);
    }
    if (wants_raw && !sequence.has_raw_payload) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave uncooked raw branch requires a raw payload", section);
    }
    if (!wants_raw && sequence.has_raw_payload) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave raw payload is not serialized in this branch", section);
    }
    if (sequence.has_streamed_platform_data != streaming) {
        return fail(ErrorCategory::invalid_argument,
                    "USoundWave streamed block disagrees with streaming branch", section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    Status status = archive.u32(sequence.flags);
    if (options.has_legacy_compression_name) {
        status = archive.name_ref(sequence.legacy_compression_name);
    }
    if (status && options.serialize_cue_points) {
        ValueResult<std::vector<std::uint8_t>> cues =
            encode_sound_wave_cue_points(swapped, sequence.cue_points, limits, section);
        if (!cues) {
            return std::unexpected(cues.error());
        }
        writer.write_bytes(*cues);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    if (wants_cooked_formats) {
        ValueResult<std::vector<std::uint8_t>> container =
            encode_format_container(swapped, sequence.cooked_formats, section);
        if (!container) {
            return std::unexpected(container.error());
        }
        writer.write_bytes(*container);
    } else if (wants_raw) {
        ValueResult<std::vector<std::uint8_t>> raw =
            encode_sound_wave_raw_editor_payload(swapped, sequence.raw_payload, limits, section);
        if (!raw) {
            return std::unexpected(raw.error());
        }
        writer.write_bytes(*raw);
    }
    writer.write_guid(sequence.compressed_data_guid);
    if (streaming) {
        ValueResult<std::vector<std::uint8_t>> platform = encode_streamed_audio_platform_data(
            swapped, sequence.streamed_platform_data, limits, section);
        if (!platform) {
            return std::unexpected(platform.error());
        }
        writer.write_bytes(*platform);
    }
    return writer.take_bytes();
}

} // namespace libuasset

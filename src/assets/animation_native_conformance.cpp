// SPDX-License-Identifier: MPL-2.0

#include "assets/animation_native_conformance.h"

#include <algorithm>
#include <cstring>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {
namespace {

constexpr std::size_t GHashBytes = 20U;
constexpr std::int32_t GDefaultScaleStripSize = 2;
constexpr std::uint32_t GMaxListEntries = 1U << 20;
constexpr std::uint8_t GRichCurveMaxFormat = 5U;
constexpr std::uint8_t GRichCurveMaxKeyTimeFormat = 1U;
constexpr std::uint8_t GRichCurveMaxExtrapolation = 5U;
constexpr std::uint16_t GAclFailurePaddingLo = 0xCDCDU;
constexpr std::uint16_t GAclFailurePaddingHi = 0xFAFAU;

std::unexpected<Error> malformed(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, section));
}

std::unexpected<Error> invalid(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
}

std::unexpected<Error> unsupported(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::unsupported_operation, message, section));
}

std::size_t max_entries(const ParseLimits& limits) noexcept {
    return std::min(effective_max_entries(limits), static_cast<std::size_t>(GMaxListEntries));
}

bool valid_count(std::int32_t count, const ParseLimits& limits) {
    return count >= 0 && static_cast<std::size_t>(count) <= max_entries(limits);
}

ValueResult<std::string> read_text(BinaryReader& reader, const ParseLimits& limits,
                                   const char* message, const char* section) {
    ValueResult<FString> text = reader.read_fstring(limits);
    if (!text) {
        return malformed(message, section);
    }
    return text->to_utf8();
}

Status write_text(BinaryWriter& writer, const std::string& text, const char* what,
                  const char* section) {
    ValueResult<FString> value = FString::from_utf8(text);
    if (!value) {
        return invalid(what, section);
    }
    return writer.write_fstring(*value);
}

template <typename Enum> bool in_range(Enum value, std::uint8_t max_value) noexcept {
    return static_cast<std::uint8_t>(value) <= max_value;
}

template <typename Enum> bool read_enum8(BinaryReader& reader, Enum& out) {
    std::uint8_t raw = 0U;
    if (!reader.read_u8(raw)) {
        return false;
    }
    out = static_cast<Enum>(raw);
    return true;
}

template <typename Enum> void write_enum8(BinaryWriter& writer, Enum value) {
    writer.write_u8(static_cast<std::uint8_t>(value));
}

void write_i32_array(BinaryWriter& writer, const std::vector<std::int32_t>& values) {
    writer.write_i32(static_cast<std::int32_t>(values.size()));
    for (const std::int32_t value : values) {
        writer.write_i32(value);
    }
}

ValueResult<void> read_base(BinaryReader& reader, std::int32_t& compressed_number_of_keys,
                            std::uint32_t& error_stats_count,
                            const AnimCompressedDataOptions& options, const char* section) {
    if (!reader.read_i32(compressed_number_of_keys) || compressed_number_of_keys < 0) {
        return malformed("CompressedNumberOfKeys is invalid", section);
    }
    error_stats_count = 0U;
    if (!options.editor_non_filtered) {
        return {};
    }
    std::int32_t count = 0;
    if (!reader.read_i32(count) || !valid_count(count, options.limits)) {
        return malformed("Bone compression error stats count is invalid", section);
    }
    error_stats_count = static_cast<std::uint32_t>(count);
    if (count != 0) {
        // shortcut: FPerBoneCompressionErrorStats entry layout is unspecified, fail closed.
        return unsupported("Non-empty BoneCompressionErrorStats is not statically specified",
                           section);
    }
    return {};
}

void write_base(BinaryWriter& writer, std::int32_t compressed_number_of_keys,
                std::uint32_t error_stats_count, const AnimCompressedDataOptions& options) {
    writer.write_i32(compressed_number_of_keys);
    if (options.editor_non_filtered) {
        writer.write_i32(static_cast<std::int32_t>(error_stats_count));
    }
}

ValueResult<void> validate_ue_header(const AnimCompressedDataHeader& header, const char* section) {
    if (header.compressed_number_of_keys < 0) {
        return invalid("CompressedNumberOfKeys must be nonnegative", section);
    }
    if (!in_range(header.key_encoding_format, 2U) || !in_range(header.translation_format, 6U) ||
        !in_range(header.rotation_format, 6U) || !in_range(header.scale_format, 6U)) {
        return invalid("FUECompressedAnimData format enum is invalid", section);
    }
    if (header.scale_strip_size != GDefaultScaleStripSize) {
        return invalid("CompressedScaleOffsets StripSize must be two", section);
    }
    return {};
}

ValueResult<void> decode_ue(BinaryReader& reader, const AnimCompressedDataOptions& options,
                            const char* section, AnimCompressedDataHeader& out) {
    const Status base =
        read_base(reader, out.compressed_number_of_keys, out.error_stats_count, options, section);
    if (!base) {
        return base;
    }
    if (!read_enum8(reader, out.key_encoding_format) ||
        !read_enum8(reader, out.translation_format) || !read_enum8(reader, out.rotation_format) ||
        !read_enum8(reader, out.scale_format)) {
        return malformed("FUECompressedAnimData formats are truncated", section);
    }
    if (!in_range(out.key_encoding_format, 2U) || !in_range(out.translation_format, 6U) ||
        !in_range(out.rotation_format, 6U) || !in_range(out.scale_format, 6U)) {
        return malformed("FUECompressedAnimData format enum is invalid", section);
    }
    std::int32_t stream_size = 0;
    if (!reader.read_i32(stream_size) || stream_size < 0 ||
        static_cast<std::uint64_t>(stream_size) > reader.remaining()) {
        return malformed("CompressedByteStream is truncated or invalid", section);
    }
    ValueResult<std::span<const std::uint8_t>> stream =
        reader.read_span(static_cast<std::uint64_t>(stream_size));
    if (!stream) {
        return malformed("CompressedByteStream is truncated", section);
    }
    out.compressed_byte_stream.assign(stream->begin(), stream->end());
    std::int32_t count = 0;
    if (!reader.read_i32(count) || !valid_count(count, options.limits)) {
        return malformed("CompressedTrackOffsets is truncated", section);
    }
    out.compressed_track_offsets.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t value = 0;
        if (!reader.read_i32(value)) {
            return malformed("CompressedTrackOffsets is truncated", section);
        }
        out.compressed_track_offsets.push_back(value);
    }
    if (!reader.read_i32(count) || !valid_count(count, options.limits)) {
        return malformed("CompressedScaleOffsets OffsetData is truncated", section);
    }
    out.compressed_scale_offsets.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t value = 0;
        if (!reader.read_i32(value)) {
            return malformed("CompressedScaleOffsets OffsetData is truncated", section);
        }
        out.compressed_scale_offsets.push_back(value);
    }
    if (!reader.read_i32(out.scale_strip_size) || out.scale_strip_size != GDefaultScaleStripSize) {
        return malformed("CompressedScaleOffsets StripSize is invalid", section);
    }
    out.consumed = static_cast<std::size_t>(reader.position());
    return validate_anim_compressed_data_header_bounds(out, section);
}

std::vector<std::uint8_t> encode_ue(bool swapped, const AnimCompressedDataHeader& header,
                                    const AnimCompressedDataOptions& options, const char* section,
                                    Status& status) {
    status = validate_ue_header(header, section);
    if (!status) {
        return {};
    }
    BinaryWriter writer(swapped);
    write_base(writer, header.compressed_number_of_keys, header.error_stats_count, options);
    write_enum8(writer, header.key_encoding_format);
    write_enum8(writer, header.translation_format);
    write_enum8(writer, header.rotation_format);
    write_enum8(writer, header.scale_format);
    writer.write_i32(static_cast<std::int32_t>(header.compressed_byte_stream.size()));
    writer.write_bytes(header.compressed_byte_stream);
    write_i32_array(writer, header.compressed_track_offsets);
    write_i32_array(writer, header.compressed_scale_offsets);
    writer.write_i32(header.scale_strip_size);
    return writer.take_bytes();
}

ValueResult<void> decode_acl(BinaryReader& reader, bool database_variant,
                             const AnimCompressedDataOptions& options, const char* section,
                             AnimAclCompressedData& out) {
    const Status base =
        read_base(reader, out.compressed_number_of_keys, out.error_stats_count, options, section);
    if (!base) {
        return base;
    }
    bool failed = false;
    if (!reader.read_bool32(failed)) {
        return malformed("bCompressionFailed bool is truncated or invalid", section);
    }
    out.b_compression_failed = failed;
    out.database_variant = database_variant;
    if (database_variant) {
        if (!reader.read_u32(out.sequence_name_hash)) {
            return malformed("SequenceNameHash is truncated", section);
        }
        if (options.editor_non_filtered) {
            std::int32_t clip_size = 0;
            if (!reader.read_i32(clip_size) || clip_size < 0 ||
                static_cast<std::uint64_t>(clip_size) > reader.remaining()) {
                return malformed("CompressedClip is truncated or invalid", section);
            }
            ValueResult<std::span<const std::uint8_t>> clip =
                reader.read_span(static_cast<std::uint64_t>(clip_size));
            if (!clip) {
                return malformed("CompressedClip is truncated", section);
            }
            out.has_compressed_clip = true;
            out.compressed_clip.assign(clip->begin(), clip->end());
        }
    }
    out.consumed = static_cast<std::size_t>(reader.position());
    return {};
}

std::vector<std::uint8_t> encode_acl(bool swapped, const AnimAclCompressedData& data,
                                     bool database_variant,
                                     const AnimCompressedDataOptions& options, const char* section,
                                     Status& status) {
    if (data.compressed_number_of_keys < 0) {
        status = invalid("CompressedNumberOfKeys must be nonnegative", section);
        return {};
    }
    BinaryWriter writer(swapped);
    write_base(writer, data.compressed_number_of_keys, data.error_stats_count, options);
    writer.write_bool32(data.b_compression_failed);
    if (database_variant) {
        writer.write_u32(data.sequence_name_hash);
        if (options.editor_non_filtered) {
            writer.write_i32(static_cast<std::int32_t>(data.compressed_clip.size()));
            writer.write_bytes(data.compressed_clip);
        }
    }
    status = {};
    return writer.take_bytes();
}

ValueResult<AnimCompressedSequence> decode_sequence(BinaryReader& reader,
                                                    std::span<const std::uint8_t> bytes,
                                                    const AnimCompressedSequenceOptions& options,
                                                    const char* section) {
    AnimCompressedSequence result;
    result.ddc_curve_names = options.ddc_curve_names;
    result.has_bulk_flag_gate = options.has_bulk_flag_gate;
    if (!reader.read_i32(result.compressed_raw_data_size) || result.compressed_raw_data_size < 0) {
        return malformed("CompressedRawDataSize is invalid", section);
    }
    std::int32_t track_count = 0;
    if (!reader.read_i32(track_count) || !valid_count(track_count, options.limits)) {
        return malformed("CompressedTrackToSkeletonMapTable count is invalid", section);
    }
    result.track_map_offset = reader.position();
    result.track_map_bone_tree_indices.reserve(static_cast<std::size_t>(track_count));
    for (std::int32_t index = 0; index < track_count; ++index) {
        std::int32_t bone_tree_index = 0;
        if (!reader.read_i32(bone_tree_index)) {
            return malformed("CompressedTrackToSkeletonMapTable entry is truncated", section);
        }
        result.track_map_bone_tree_indices.push_back(bone_tree_index);
    }
    result.track_map_size = reader.position() - result.track_map_offset;

    result.curve_names_offset = reader.position();
    std::int32_t curve_count = 0;
    if (!reader.read_i32(curve_count) || !valid_count(curve_count, options.limits)) {
        return malformed("Curve name count is invalid", section);
    }
    if (options.ddc_curve_names) {
        result.curve_strings.reserve(static_cast<std::size_t>(curve_count));
        for (std::int32_t index = 0; index < curve_count; ++index) {
            ValueResult<std::string> text =
                read_text(reader, options.limits, "Curve name FString is truncated", section);
            if (!text) {
                return std::unexpected(text.error());
            }
            result.curve_strings.push_back(std::move(*text));
        }
    } else {
        result.curve_name_refs.reserve(static_cast<std::size_t>(curve_count));
        for (std::int32_t index = 0; index < curve_count; ++index) {
            NameRef ref;
            if (!reader.read_name_ref(ref)) {
                return malformed("Curve name FName is truncated", section);
            }
            result.curve_name_refs.push_back(ref);
        }
    }
    result.curve_names_size = reader.position() - result.curve_names_offset;

    if (!reader.read_i32(result.num_bytes) || result.num_bytes < 0) {
        return malformed("Compressed NumBytes is invalid", section);
    }
    if (options.has_bulk_flag_gate) {
        bool use_bulk = false;
        if (!reader.read_bool32(use_bulk)) {
            return malformed("bUseBulkDataForLoad bool is truncated or invalid", section);
        }
        result.uses_bulk_data = use_bulk;
    }
    if (!result.uses_bulk_data) {
        result.byte_stream_offset = reader.position();
        result.byte_stream_size = static_cast<std::uint64_t>(result.num_bytes);
        if (result.byte_stream_size > reader.remaining()) {
            return malformed("Inline compressed animation bytes are truncated", section);
        }
        ValueResult<std::span<const std::uint8_t>> stream =
            reader.read_span(result.byte_stream_size);
        if (!stream) {
            return malformed("Inline compressed animation bytes are truncated", section);
        }
        result.inline_bytes.assign(stream->begin(), stream->end());
    } else {
        result.bulk_record_offset = reader.position();
        result.has_bulk_record = true;
        const std::span<const std::uint8_t> rest =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        ValueResult<std::size_t> record_size =
            decode_bulk_record(rest, options.swapped, result.bulk_record);
        if (!record_size) {
            return malformed("Bulk compressed animation record is malformed", section);
        }
        result.bulk_record_size = *record_size;
        if (!reader.skip(*record_size)) {
            return malformed("Bulk compressed animation record is truncated", section);
        }
        if (result.bulk_record.placement == BulkPlacement::inline_payload) {
            if (result.bulk_record.size_on_disk < 0 ||
                static_cast<std::uint64_t>(result.bulk_record.size_on_disk) > reader.remaining()) {
                return malformed("Bulk compressed animation payload is truncated", section);
            }
            ValueResult<std::span<const std::uint8_t>> payload =
                reader.read_span(static_cast<std::uint64_t>(result.bulk_record.size_on_disk));
            if (!payload) {
                return malformed("Bulk compressed animation payload is truncated", section);
            }
            result.bulk_inline_payload.assign(payload->begin(), payload->end());
        }
    }

    result.bone_handle_offset = reader.position();
    ValueResult<std::string> handle =
        read_text(reader, options.limits, "BoneCodecDDCHandle is truncated", section);
    if (!handle) {
        return std::unexpected(handle.error());
    }
    result.bone_codec_ddc_handle = std::move(*handle);
    result.bone_handle_size = reader.position() - result.bone_handle_offset;

    result.curve_path_offset = reader.position();
    ValueResult<std::string> path =
        read_text(reader, options.limits, "CurveCodecPath is truncated", section);
    if (!path) {
        return std::unexpected(path.error());
    }
    result.curve_codec_path = std::move(*path);
    result.curve_path_size = reader.position() - result.curve_path_offset;

    result.curve_bytes_offset = reader.position();
    std::int32_t curve_bytes = 0;
    if (!reader.read_i32(curve_bytes) || curve_bytes < 0) {
        return malformed("NumCurveBytes is invalid", section);
    }
    result.curve_bytes_size = static_cast<std::uint64_t>(curve_bytes);
    if (result.curve_bytes_size > reader.remaining()) {
        return malformed("Compressed curve bytes are truncated", section);
    }
    ValueResult<std::span<const std::uint8_t>> curve_payload =
        reader.read_span(result.curve_bytes_size);
    if (!curve_payload) {
        return malformed("Compressed curve bytes are truncated", section);
    }
    result.curve_bytes.assign(curve_payload->begin(), curve_payload->end());

    result.codec_kind = options.codec_kind;
    result.codec_offset = reader.position();
    AnimCompressedDataOptions data_options;
    data_options.editor_non_filtered = options.editor_non_filtered;
    data_options.limits = options.limits;
    if (options.codec_kind == AnimCodecKind::ue_compressed) {
        const Status decoded = decode_ue(reader, data_options, section, result.ue_header);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.has_codec_data = true;
    } else if (options.codec_kind == AnimCodecKind::acl_base ||
               options.codec_kind == AnimCodecKind::acl_database) {
        const Status decoded = decode_acl(reader, options.codec_kind == AnimCodecKind::acl_database,
                                          data_options, section, result.acl_header);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.has_codec_data = true;
    } else {
        result.has_codec_data = false;
    }
    result.codec_size = reader.position() - result.codec_offset;
    if (options.codec_kind == AnimCodecKind::none && reader.remaining() != 0U) {
        ValueResult<std::span<const std::uint8_t>> tail = reader.read_span(reader.remaining());
        if (!tail) {
            return malformed("Codec opaque tail is truncated", section);
        }
        result.opaque_codec_tail.assign(tail->begin(), tail->end());
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_sequence(const AnimCompressedSequence& sequence,
                                                       const AnimCompressedSequenceOptions& options,
                                                       const char* section) {
    if (sequence.compressed_raw_data_size < 0) {
        return invalid("CompressedRawDataSize must be nonnegative", section);
    }
    if (sequence.num_bytes < 0) {
        return invalid("Compressed NumBytes must be nonnegative", section);
    }
    BinaryWriter writer(options.swapped);
    writer.write_i32(sequence.compressed_raw_data_size);
    write_i32_array(writer, sequence.track_map_bone_tree_indices);
    if (options.ddc_curve_names) {
        writer.write_i32(static_cast<std::int32_t>(sequence.curve_strings.size()));
        for (const std::string& name : sequence.curve_strings) {
            const Status status =
                write_text(writer, name, "Curve name is not valid UTF-8", section);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    } else {
        writer.write_i32(static_cast<std::int32_t>(sequence.curve_name_refs.size()));
        for (const NameRef& ref : sequence.curve_name_refs) {
            writer.write_name_ref(ref);
        }
    }
    writer.write_i32(sequence.num_bytes);
    const bool bulk = options.has_bulk_flag_gate && sequence.uses_bulk_data;
    if (options.has_bulk_flag_gate) {
        writer.write_bool32(bulk);
    }
    if (!bulk) {
        if (sequence.num_bytes != static_cast<std::int32_t>(sequence.inline_bytes.size())) {
            return invalid("NumBytes disagrees with inline byte stream size", section);
        }
        writer.write_bytes(sequence.inline_bytes);
    } else {
        ValueResult<std::vector<std::uint8_t>> record =
            encode_bulk_record(sequence.bulk_record, options.swapped);
        if (!record) {
            return std::unexpected(record.error());
        }
        writer.write_bytes(*record);
        if (sequence.bulk_record.placement == BulkPlacement::inline_payload) {
            if (sequence.bulk_record.size_on_disk !=
                static_cast<std::int64_t>(sequence.bulk_inline_payload.size())) {
                return invalid("Bulk inline payload size disagrees with record", section);
            }
            writer.write_bytes(sequence.bulk_inline_payload);
        }
    }
    Status status =
        write_text(writer, sequence.bone_codec_ddc_handle, "BoneCodecDDCHandle UTF-8", section);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = write_text(writer, sequence.curve_codec_path, "CurveCodecPath UTF-8", section);
    if (!status) {
        return std::unexpected(status.error());
    }
    writer.write_i32(static_cast<std::int32_t>(sequence.curve_bytes.size()));
    writer.write_bytes(sequence.curve_bytes);
    AnimCompressedDataOptions data_options;
    data_options.editor_non_filtered = options.editor_non_filtered;
    data_options.limits = options.limits;
    if (options.codec_kind == AnimCodecKind::ue_compressed) {
        status = {};
        const std::vector<std::uint8_t> header =
            encode_ue(options.swapped, sequence.ue_header, data_options, section, status);
        if (!status) {
            return std::unexpected(status.error());
        }
        writer.write_bytes(header);
    } else if (options.codec_kind == AnimCodecKind::acl_base ||
               options.codec_kind == AnimCodecKind::acl_database) {
        status = {};
        const std::vector<std::uint8_t> header = encode_acl(
            options.swapped, sequence.acl_header, options.codec_kind == AnimCodecKind::acl_database,
            data_options, section, status);
        if (!status) {
            return std::unexpected(status.error());
        }
        writer.write_bytes(header);
    }
    if (!sequence.opaque_codec_tail.empty()) {
        writer.write_bytes(sequence.opaque_codec_tail);
    }
    return writer.take_bytes();
}

} // namespace

ValueResult<AnimCompressedDataHeader>
decode_anim_compressed_data_header(bool swapped, std::span<const std::uint8_t> bytes,
                                   const AnimCompressedDataOptions& options, const char* section) {
    BinaryReader reader(bytes, swapped);
    AnimCompressedDataHeader result;
    const Status status = decode_ue(reader, options, section, result);
    if (!status) {
        return std::unexpected(status.error());
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_data_header(bool swapped, const AnimCompressedDataHeader& header,
                                   const AnimCompressedDataOptions& options, const char* section) {
    Status status;
    std::vector<std::uint8_t> bytes = encode_ue(swapped, header, options, section, status);
    if (!status) {
        return std::unexpected(status.error());
    }
    return bytes;
}

ValueResult<AnimAclCompressedData>
decode_anim_acl_compressed_data(bool swapped, std::span<const std::uint8_t> bytes,
                                bool database_variant, const AnimCompressedDataOptions& options,
                                const char* section) {
    BinaryReader reader(bytes, swapped);
    AnimAclCompressedData result;
    const Status status = decode_acl(reader, database_variant, options, section, result);
    if (!status) {
        return std::unexpected(status.error());
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_acl_compressed_data(bool swapped, const AnimAclCompressedData& data,
                                bool database_variant, const AnimCompressedDataOptions& options,
                                const char* section) {
    Status status;
    std::vector<std::uint8_t> bytes =
        encode_acl(swapped, data, database_variant, options, section, status);
    if (!status) {
        return std::unexpected(status.error());
    }
    return bytes;
}

ValueResult<AnimCompressedSequence>
decode_anim_compressed_sequence(std::span<const std::uint8_t> bytes,
                                const AnimCompressedSequenceOptions& options, const char* section) {
    BinaryReader reader(bytes, options.swapped);
    return decode_sequence(reader, bytes, options, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_sequence(const AnimCompressedSequence& sequence,
                                const AnimCompressedSequenceOptions& options, const char* section) {
    return encode_sequence(sequence, options, section);
}

ValueResult<void>
validate_anim_compressed_data_header_bounds(const AnimCompressedDataHeader& header,
                                            const char* section) {
    const std::int64_t stream_bytes =
        static_cast<std::int64_t>(header.compressed_byte_stream.size());
    for (const std::int32_t offset : header.compressed_track_offsets) {
        if (offset == -1) {
            continue;
        }
        if (offset < 0 || static_cast<std::int64_t>(offset) > stream_bytes) {
            return malformed("CompressedTrackOffsets entry is out of range", section);
        }
    }
    if (header.compressed_scale_offsets.size() % 2U != 0U) {
        return malformed("CompressedScaleOffsets OffsetData stride is not two", section);
    }
    for (std::size_t index = 0U; index < header.compressed_scale_offsets.size(); index += 2U) {
        const std::int32_t offset = header.compressed_scale_offsets[index];
        const std::int32_t num_keys = header.compressed_scale_offsets[index + 1U];
        if (offset == -1) {
            continue;
        }
        if (offset < 0 || static_cast<std::int64_t>(offset) > stream_bytes || num_keys < 0) {
            return malformed("CompressedScaleOffsets entry is out of range", section);
        }
    }
    return {};
}

ValueResult<AnimSequenceCompressedTail>
decode_anim_sequence_compressed_tail(std::span<const std::uint8_t> bytes,
                                     const AnimSequenceCompressedTailOptions& options,
                                     const char* section) {
    BinaryReader reader(bytes, options.swapped);
    AnimSequenceCompressedTail result;
    result.branch = options.branch;
    if (options.branch == AnimSequenceBranch::legacy_framework_blob) {
        result.old_framework_legacy_blob = true;
        if (!reader.read_i32(result.legacy_num_bytes) || result.legacy_num_bytes < 0 ||
            static_cast<std::uint64_t>(result.legacy_num_bytes) > reader.remaining()) {
            return malformed("Legacy compressed animation blob is truncated or invalid", section);
        }
        ValueResult<std::span<const std::uint8_t>> blob =
            reader.read_span(static_cast<std::uint64_t>(result.legacy_num_bytes));
        if (!blob) {
            return malformed("Legacy compressed animation blob is truncated", section);
        }
        result.legacy_bytes.assign(blob->begin(), blob->end());
        if (options.legacy_raw_data_only_flag) {
            bool trailing = false;
            if (!reader.read_bool32(trailing)) {
                return malformed("Legacy raw-data-only trailing bool is invalid", section);
            }
        }
        result.consumed = static_cast<std::size_t>(reader.position());
        return result;
    }
    result.has_compressed_flag = true;
    bool serialize_compressed = false;
    if (!reader.read_bool32(serialize_compressed)) {
        return malformed("bSerializeCompressedData bool is truncated or invalid", section);
    }
    result.serialize_compressed_data = serialize_compressed;
    if (options.branch == AnimSequenceBranch::transacting || !serialize_compressed) {
        result.consumed = static_cast<std::size_t>(reader.position());
        return result;
    }
    AnimCompressedSequenceOptions sequence_options;
    sequence_options.swapped = options.swapped;
    sequence_options.ddc_curve_names = options.ddc_curve_names;
    sequence_options.has_bulk_flag_gate = options.has_bulk_flag_gate;
    sequence_options.editor_non_filtered = options.editor_non_filtered;
    sequence_options.codec_kind = options.codec_kind;
    sequence_options.limits = options.limits;
    if (options.branch == AnimSequenceBranch::platform_map) {
        const std::span<const std::uint8_t> rest =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        BinaryReader map_reader(rest, options.swapped);
        std::uint32_t count = 0U;
        if (!map_reader.read_u32(count) || count > max_entries(options.limits)) {
            return malformed("Animation platform-map count is invalid", section);
        }
        result.platform_map.platform_count = count;
        for (std::uint32_t index = 0U; index < count; ++index) {
            AnimPlatformCompressedEntry entry;
            entry.entry_offset = static_cast<std::uint64_t>(map_reader.position());
            if (!map_reader.read_into(entry.platform_hash)) {
                return malformed("Animation platform-map hash is truncated", section);
            }
            const std::uint64_t entry_start = map_reader.position();
            const std::int64_t entry_size = static_cast<std::int64_t>(map_reader.remaining());
            ValueResult<AnimCompressedSequence> decoded =
                decode_sequence(map_reader, rest, sequence_options, section);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            entry.sequence = std::move(*decoded);
            entry.entry_size = static_cast<std::uint64_t>(map_reader.position()) - entry_start;
            result.platform_map.entries.push_back(std::move(entry));
            (void)entry_size;
        }
        std::array<std::uint8_t, GHashBytes> trailing{};
        if (!map_reader.read_into(trailing)) {
            return malformed("Animation platform-map trailing hash is truncated", section);
        }
        result.platform_map.current_platform_hash = trailing;
        result.platform_map.consumed = static_cast<std::size_t>(map_reader.position());
        (void)reader.skip(static_cast<std::uint64_t>(result.platform_map.consumed));
    } else {
        const std::uint64_t start = reader.position();
        ValueResult<AnimCompressedSequence> decoded =
            decode_sequence(reader, bytes, sequence_options, section);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.compressed = std::move(*decoded);
        (void)start;
    }
    if (options.has_ddc_debug_tail && options.branch == AnimSequenceBranch::editor_single) {
        const std::span<const std::uint8_t> rest =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        ValueResult<AnimDdcDebugTail> debug =
            decode_anim_ddc_debug_tail(options.swapped, rest, options.limits, section);
        if (!debug) {
            return std::unexpected(debug.error());
        }
        result.has_ddc_debug_tail = true;
        result.ddc_debug = std::move(*debug);
        (void)reader.skip(debug->consumed);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_sequence_compressed_tail(const AnimSequenceCompressedTail& tail,
                                     const AnimSequenceCompressedTailOptions& options,
                                     const char* section) {
    BinaryWriter writer(options.swapped);
    if (options.branch == AnimSequenceBranch::legacy_framework_blob) {
        if (tail.legacy_num_bytes < 0 ||
            static_cast<std::size_t>(tail.legacy_num_bytes) != tail.legacy_bytes.size()) {
            return invalid("Legacy compressed animation size disagrees with bytes", section);
        }
        writer.write_i32(tail.legacy_num_bytes);
        writer.write_bytes(tail.legacy_bytes);
        if (options.legacy_raw_data_only_flag) {
            writer.write_bool32(false);
        }
        return writer.take_bytes();
    }
    const bool write_payload =
        tail.serialize_compressed_data && options.branch != AnimSequenceBranch::transacting;
    writer.write_bool32(write_payload);
    if (!write_payload) {
        return writer.take_bytes();
    }
    AnimCompressedSequenceOptions sequence_options;
    sequence_options.swapped = options.swapped;
    sequence_options.ddc_curve_names = options.ddc_curve_names;
    sequence_options.has_bulk_flag_gate = options.has_bulk_flag_gate;
    sequence_options.editor_non_filtered = options.editor_non_filtered;
    sequence_options.codec_kind = options.codec_kind;
    sequence_options.limits = options.limits;
    if (options.branch == AnimSequenceBranch::platform_map) {
        writer.write_u32(tail.platform_map.platform_count);
        if (tail.platform_map.platform_count != tail.platform_map.entries.size()) {
            return invalid("Platform-map count disagrees with entries", section);
        }
        for (const AnimPlatformCompressedEntry& entry : tail.platform_map.entries) {
            writer.write_bytes(entry.platform_hash);
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_sequence(entry.sequence, sequence_options, section);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            writer.write_bytes(*encoded);
        }
        writer.write_bytes(tail.platform_map.current_platform_hash);
    } else {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_sequence(tail.compressed, sequence_options, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    if (options.has_ddc_debug_tail && options.branch == AnimSequenceBranch::editor_single &&
        tail.has_ddc_debug_tail) {
        ValueResult<std::vector<std::uint8_t>> debug =
            encode_anim_ddc_debug_tail(options.swapped, tail.ddc_debug, options.limits, section);
        if (!debug) {
            return std::unexpected(debug.error());
        }
        writer.write_bytes(*debug);
    }
    return writer.take_bytes();
}

ValueResult<AnimDdcDebugTail> decode_anim_ddc_debug_tail(bool swapped,
                                                         std::span<const std::uint8_t> bytes,
                                                         const ParseLimits& limits,
                                                         const char* section) {
    BinaryReader reader(bytes, swapped);
    AnimDdcDebugTail result;
    if (!reader.read_name_ref(result.owner_name)) {
        return malformed("FAnimDDCDebugData OwnerName is truncated", section);
    }
    ValueResult<std::string> machine =
        read_text(reader, limits, "FAnimDDCDebugData MachineName is truncated", section);
    if (!machine) {
        return std::unexpected(machine.error());
    }
    result.machine_name = std::move(*machine);
    ValueResult<std::string> build =
        read_text(reader, limits, "FAnimDDCDebugData BuildTime is truncated", section);
    if (!build) {
        return std::unexpected(build.error());
    }
    result.build_time = std::move(*build);
    ValueResult<std::string> exe =
        read_text(reader, limits, "FAnimDDCDebugData ExeName is truncated", section);
    if (!exe) {
        return std::unexpected(exe.error());
    }
    result.exe_name = std::move(*exe);
    ValueResult<std::string> cmd =
        read_text(reader, limits, "FAnimDDCDebugData CmdLine is truncated", section);
    if (!cmd) {
        return std::unexpected(cmd.error());
    }
    result.cmd_line = std::move(*cmd);
    if (reader.remaining() != 0U) {
        std::int32_t track_count = 0;
        if (!reader.read_i32(track_count) || !valid_count(track_count, limits)) {
            return malformed("FAnimDDCDebugData track array count is invalid", section);
        }
        result.has_track_array_count = true;
        result.track_count = static_cast<std::uint32_t>(track_count);
        if (reader.remaining() != 0U) {
            ValueResult<std::span<const std::uint8_t>> opaque =
                reader.read_span(reader.remaining());
            if (!opaque) {
                return malformed("FAnimDDCDebugData tracks are truncated", section);
            }
            result.opaque_tracks.assign(opaque->begin(), opaque->end());
        }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_anim_ddc_debug_tail(bool swapped,
                                                                  const AnimDdcDebugTail& tail,
                                                                  const ParseLimits& limits,
                                                                  const char* section) {
    (void)limits;
    BinaryWriter writer(swapped);
    writer.write_name_ref(tail.owner_name);
    Status status = write_text(writer, tail.machine_name, "MachineName UTF-8", section);
    if (status) {
        status = write_text(writer, tail.build_time, "BuildTime UTF-8", section);
    }
    if (status) {
        status = write_text(writer, tail.exe_name, "ExeName UTF-8", section);
    }
    if (status) {
        status = write_text(writer, tail.cmd_line, "CmdLine UTF-8", section);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    if (tail.has_track_array_count) {
        writer.write_i32(static_cast<std::int32_t>(tail.track_count));
    }
    writer.write_bytes(tail.opaque_tracks);
    return writer.take_bytes();
}

ValueResult<AnimStreamableTail> decode_anim_streamable_tail(bool swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            bool preserve_tail,
                                                            const char* section) {
    BinaryReader reader(bytes, swapped);
    AnimStreamableTail result;
    bool cooked = false;
    if (!reader.read_bool32(cooked)) {
        return malformed("UAnimStreamable bCooked bool is truncated or invalid", section);
    }
    result.b_cooked = cooked;
    if (cooked) {
        ValueResult<std::span<const std::uint8_t>> tail = reader.read_span(reader.remaining());
        if (!tail) {
            return malformed("UAnimStreamable cooked data is truncated", section);
        }
        if (preserve_tail) {
            result.opaque_cooked_data.assign(tail->begin(), tail->end());
        }
        result.consumed = static_cast<std::size_t>(reader.position());
        return result;
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_streamable_tail(bool swapped, const AnimStreamableTail& tail, const char* section) {
    if (!tail.b_cooked && !tail.opaque_cooked_data.empty()) {
        return invalid("Uncooked UAnimStreamable cannot carry cooked data", section);
    }
    BinaryWriter writer(swapped);
    writer.write_bool32(tail.b_cooked);
    if (tail.b_cooked) {
        writer.write_bytes(tail.opaque_cooked_data);
    }
    return writer.take_bytes();
}

ValueResult<AnimCompressedRichCurve>
decode_anim_compressed_rich_curve(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits, const char* section) {
    (void)limits;
    BinaryReader reader(bytes, swapped);
    AnimCompressedRichCurve result;
    if (!reader.read_u8(result.compression_format) || !reader.read_u8(result.key_time_format) ||
        !reader.read_u8(result.pre_infinity_extrap) ||
        !reader.read_u8(result.post_infinity_extrap)) {
        return malformed("FCompressedRichCurve header is truncated", section);
    }
    if (result.compression_format > GRichCurveMaxFormat ||
        result.key_time_format > GRichCurveMaxKeyTimeFormat ||
        result.pre_infinity_extrap > GRichCurveMaxExtrapolation ||
        result.post_infinity_extrap > GRichCurveMaxExtrapolation) {
        return malformed("FCompressedRichCurve enum value is invalid", section);
    }
    if (!reader.read_i32(result.num_keys_or_constant)) {
        return malformed("FCompressedRichCurve NumKeysOrConstant is truncated", section);
    }
    std::int32_t num_bytes = 0;
    if (!reader.read_i32(num_bytes) || num_bytes < 0 ||
        static_cast<std::uint64_t>(num_bytes) > reader.remaining()) {
        return malformed("FCompressedRichCurve key bytes are truncated or invalid", section);
    }
    const bool empty_or_constant =
        result.compression_format == 0U || result.compression_format == 1U;
    if (empty_or_constant && num_bytes != 0) {
        return malformed("FCompressedRichCurve empty/constant curve must carry no key bytes",
                         section);
    }
    if (!empty_or_constant && result.num_keys_or_constant < 0) {
        return malformed("FCompressedRichCurve NumKeys is negative", section);
    }
    ValueResult<std::span<const std::uint8_t>> keys =
        reader.read_span(static_cast<std::uint64_t>(num_bytes));
    if (!keys) {
        return malformed("FCompressedRichCurve key bytes are truncated", section);
    }
    result.compressed_keys.assign(keys->begin(), keys->end());
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_rich_curve(bool swapped, const AnimCompressedRichCurve& curve,
                                  const ParseLimits& limits, const char* section) {
    (void)limits;
    if (curve.compression_format > GRichCurveMaxFormat ||
        curve.key_time_format > GRichCurveMaxKeyTimeFormat ||
        curve.pre_infinity_extrap > GRichCurveMaxExtrapolation ||
        curve.post_infinity_extrap > GRichCurveMaxExtrapolation) {
        return invalid("FCompressedRichCurve enum value is invalid", section);
    }
    const bool empty_or_constant = curve.compression_format == 0U || curve.compression_format == 1U;
    if (empty_or_constant && !curve.compressed_keys.empty()) {
        return invalid("FCompressedRichCurve empty/constant curve cannot carry key bytes", section);
    }
    if (!empty_or_constant && curve.num_keys_or_constant < 0) {
        return invalid("FCompressedRichCurve NumKeys is negative", section);
    }
    BinaryWriter writer(swapped);
    writer.write_u8(curve.compression_format);
    writer.write_u8(curve.key_time_format);
    writer.write_u8(curve.pre_infinity_extrap);
    writer.write_u8(curve.post_infinity_extrap);
    writer.write_i32(curve.num_keys_or_constant);
    writer.write_i32(static_cast<std::int32_t>(curve.compressed_keys.size()));
    writer.write_bytes(curve.compressed_keys);
    return writer.take_bytes();
}

ValueResult<AnimCurveCodecStream>
decode_anim_curve_codec_stream(AnimCurveCodecKind kind, std::span<const std::uint8_t> bytes,
                               const AnimCurveCodecOptions& options, const char* section) {
    BinaryReader reader(bytes, options.swapped);
    AnimCurveCodecStream result;
    result.kind = kind;
    result.num_curves = options.num_curves;
    if (options.num_curves < 0) {
        return invalid("Curve codec NumCurves must be nonnegative", section);
    }
    const std::size_t num_curves = static_cast<std::size_t>(options.num_curves);
    switch (kind) {
    case AnimCurveCodecKind::uniform_indexable: {
        std::int32_t num_samples = 0;
        if (!reader.read_i32(num_samples) || !valid_count(num_samples, options.limits) ||
            !reader.read_f32(result.sample_rate)) {
            return malformed("UniformIndexable curve header is truncated or invalid", section);
        }
        result.num_samples = num_samples;
        const std::uint64_t total =
            static_cast<std::uint64_t>(num_curves) * static_cast<std::uint64_t>(num_samples);
        if (total > reader.remaining() / sizeof(float)) {
            return malformed("UniformIndexable samples are truncated", section);
        }
        result.samples.reserve(static_cast<std::size_t>(total));
        for (std::uint64_t index = 0U; index < total; ++index) {
            float value = 0.0F;
            if (!reader.read_f32(value)) {
                return malformed("UniformIndexable samples are truncated", section);
            }
            result.samples.push_back(value);
        }
        break;
    }
    case AnimCurveCodecKind::uniformly_sampled: {
        std::int32_t constant_curves = 0;
        std::int32_t num_samples = 0;
        if (!reader.read_i32(constant_curves) || !valid_count(constant_curves, options.limits) ||
            constant_curves > options.num_curves || !reader.read_i32(num_samples) ||
            !valid_count(num_samples, options.limits) || !reader.read_f32(result.sample_rate)) {
            return malformed("UniformlySampled curve header is truncated or invalid", section);
        }
        result.num_constant_curves = constant_curves;
        result.num_samples = num_samples;
        const std::size_t words = (num_curves + 31U) / 32U;
        result.constant_bitset.reserve(words);
        for (std::size_t index = 0U; index < words; ++index) {
            std::uint32_t word = 0U;
            if (!reader.read_u32(word)) {
                return malformed("UniformlySampled constant bitset is truncated", section);
            }
            result.constant_bitset.push_back(word);
        }
        result.constant_samples.reserve(static_cast<std::size_t>(constant_curves));
        for (std::int32_t index = 0; index < constant_curves; ++index) {
            float value = 0.0F;
            if (!reader.read_f32(value)) {
                return malformed("UniformlySampled constant samples are truncated", section);
            }
            result.constant_samples.push_back(value);
        }
        const std::size_t animated = num_curves - static_cast<std::size_t>(constant_curves);
        const std::uint64_t animated_count =
            static_cast<std::uint64_t>(animated) * static_cast<std::uint64_t>(num_samples);
        if (animated_count > reader.remaining() / sizeof(float)) {
            return malformed("UniformlySampled animated samples are truncated", section);
        }
        result.animated_samples.reserve(static_cast<std::size_t>(animated_count));
        for (std::uint64_t index = 0U; index < animated_count; ++index) {
            float value = 0.0F;
            if (!reader.read_f32(value)) {
                return malformed("UniformlySampled animated samples are truncated", section);
            }
            result.animated_samples.push_back(value);
        }
        break;
    }
    case AnimCurveCodecKind::compressed_rich_curve: {
        const std::size_t desc_bytes = num_curves * 12U;
        if (num_curves > max_entries(options.limits) || desc_bytes > reader.remaining()) {
            return malformed("CompressedRichCurve descriptor table is truncated", section);
        }
        result.curve_descs.reserve(num_curves);
        for (std::size_t index = 0U; index < num_curves; ++index) {
            AnimRichCurveDesc desc;
            if (!reader.read_u8(desc.compression_format) || !reader.read_u8(desc.key_time_format) ||
                !reader.read_u8(desc.pre_infinity_extrap) ||
                !reader.read_u8(desc.post_infinity_extrap) ||
                !reader.read_i32(desc.constant_value_num_keys) ||
                !reader.read_i32(desc.key_data_offset)) {
                return malformed("CompressedRichCurve descriptor is truncated", section);
            }
            result.curve_descs.push_back(desc);
        }
        if (reader.remaining() > 0U) {
            ValueResult<std::span<const std::uint8_t>> keys = reader.read_span(reader.remaining());
            if (!keys) {
                return malformed("CompressedRichCurve key bytes are truncated", section);
            }
            result.key_bytes.assign(keys->begin(), keys->end());
        }
        break;
    }
    case AnimCurveCodecKind::acl_curve: {
        ValueResult<std::span<const std::uint8_t>> blob = reader.read_span(reader.remaining());
        if (!blob) {
            return malformed("ACL curve blob is truncated", section);
        }
        result.acl_blob.assign(blob->begin(), blob->end());
        if (result.acl_blob.size() >= sizeof(std::uint32_t)) {
            const std::size_t offset = result.acl_blob.size() - sizeof(std::uint32_t);
            const std::uint16_t lo = static_cast<std::uint16_t>(
                result.acl_blob[offset] | (result.acl_blob[offset + 1U] << 8U));
            const std::uint16_t hi = static_cast<std::uint16_t>(
                result.acl_blob[offset + 2U] | (result.acl_blob[offset + 3U] << 8U));
            result.has_acl_failure_padding =
                lo == GAclFailurePaddingLo && hi == GAclFailurePaddingHi;
            if (result.has_acl_failure_padding) {
                result.acl_blob.resize(offset);
            }
        }
        break;
    }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_curve_codec_stream(const AnimCurveCodecStream& stream,
                               const AnimCurveCodecOptions& options, const char* section) {
    if (options.num_curves < 0) {
        return invalid("Curve codec NumCurves must be nonnegative", section);
    }
    const std::size_t num_curves = static_cast<std::size_t>(options.num_curves);
    BinaryWriter writer(options.swapped);
    switch (stream.kind) {
    case AnimCurveCodecKind::uniform_indexable: {
        const std::uint64_t expected =
            static_cast<std::uint64_t>(num_curves) * static_cast<std::uint64_t>(stream.num_samples);
        if (stream.num_samples < 0 || expected != stream.samples.size()) {
            return invalid("UniformIndexable sample count disagrees with curves", section);
        }
        writer.write_i32(stream.num_samples);
        writer.write_f32(stream.sample_rate);
        for (const float value : stream.samples) {
            writer.write_f32(value);
        }
        break;
    }
    case AnimCurveCodecKind::uniformly_sampled: {
        if (stream.num_constant_curves < 0 ||
            static_cast<std::size_t>(stream.num_constant_curves) > num_curves) {
            return invalid("UniformlySampled constant count is out of range", section);
        }
        const std::size_t words = (num_curves + 31U) / 32U;
        if (stream.constant_bitset.size() != words ||
            stream.constant_samples.size() !=
                static_cast<std::size_t>(stream.num_constant_curves)) {
            return invalid("UniformlySampled constant metadata disagrees with curves", section);
        }
        const std::size_t animated =
            num_curves - static_cast<std::size_t>(stream.num_constant_curves);
        const std::uint64_t expected =
            static_cast<std::uint64_t>(animated) * static_cast<std::uint64_t>(stream.num_samples);
        if (stream.num_samples < 0 || expected != stream.animated_samples.size()) {
            return invalid("UniformlySampled animated sample count is out of range", section);
        }
        writer.write_i32(stream.num_constant_curves);
        writer.write_i32(stream.num_samples);
        writer.write_f32(stream.sample_rate);
        for (const std::uint32_t word : stream.constant_bitset) {
            writer.write_u32(word);
        }
        for (const float value : stream.constant_samples) {
            writer.write_f32(value);
        }
        for (const float value : stream.animated_samples) {
            writer.write_f32(value);
        }
        break;
    }
    case AnimCurveCodecKind::compressed_rich_curve: {
        if (stream.curve_descs.size() != num_curves) {
            return invalid("CompressedRichCurve descriptor count disagrees with curves", section);
        }
        for (const AnimRichCurveDesc& desc : stream.curve_descs) {
            writer.write_u8(desc.compression_format);
            writer.write_u8(desc.key_time_format);
            writer.write_u8(desc.pre_infinity_extrap);
            writer.write_u8(desc.post_infinity_extrap);
            writer.write_i32(desc.constant_value_num_keys);
            writer.write_i32(desc.key_data_offset);
        }
        writer.write_bytes(stream.key_bytes);
        break;
    }
    case AnimCurveCodecKind::acl_curve: {
        writer.write_bytes(stream.acl_blob);
        if (stream.has_acl_failure_padding) {
            writer.write_u16(GAclFailurePaddingLo);
            writer.write_u16(GAclFailurePaddingHi);
        }
        break;
    }
    }
    return writer.take_bytes();
}

ValueResult<AnimInstanceRemoteFlags>
decode_anim_instance_remote_flags(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section) {
    (void)swapped;
    if (bytes.empty()) {
        return malformed("UAnimInstance remote-migration flags byte is missing", section);
    }
    AnimInstanceRemoteFlags flags;
    flags.update_animation_enabled = (bytes[0] & 0x01U) != 0U;
    flags.uninitialized = (bytes[0] & 0x02U) != 0U;
    flags.dispatched_anim_graph_notifies = (bytes[0] & 0x04U) != 0U;
    flags.dispatched_montage_notifies = (bytes[0] & 0x08U) != 0U;
    flags.unknown_bits = static_cast<std::uint8_t>(bytes[0] & 0xF0U);
    return flags;
}

ValueResult<std::vector<std::uint8_t>>
encode_anim_instance_remote_flags(const AnimInstanceRemoteFlags& flags, const char* section) {
    (void)section;
    std::uint8_t byte = flags.unknown_bits;
    byte |= flags.update_animation_enabled ? 0x01U : 0U;
    byte |= flags.uninitialized ? 0x02U : 0U;
    byte |= flags.dispatched_anim_graph_notifies ? 0x04U : 0U;
    byte |= flags.dispatched_montage_notifies ? 0x08U : 0U;
    return std::vector<std::uint8_t>{byte};
}

ValueResult<AnimRuntimeBlockInfo>
describe_anim_runtime_provider_block(AnimRuntimeBlockKind kind, std::span<const std::uint8_t> bytes,
                                     const AnimRuntimeGateOptions& options, const char* section) {
    (void)section;
    AnimRuntimeBlockInfo info;
    info.blocking = kind;
    const bool cooking_editor = options.editor_only_data_filtered &&
                                !options.reference_collecting && !options.bulk_data_skipped;
    switch (kind) {
    case AnimRuntimeBlockKind::none:
        info.consumed = 0U;
        return info;
    case AnimRuntimeBlockKind::anim_bank_payload:
    case AnimRuntimeBlockKind::sequence_transform_cached_data:
        info.has_opaque_payload = !bytes.empty();
        info.opaque_offset = 0U;
        info.opaque_size = bytes.size();
        (void)cooking_editor;
        break;
    case AnimRuntimeBlockKind::anim_instance_required_bones:
        info.has_opaque_payload = !bytes.empty();
        info.opaque_size = bytes.size();
        break;
    case AnimRuntimeBlockKind::runtime_transform_tracks:
    case AnimRuntimeBlockKind::sequence_transform_instance_layers:
        if (!options.transacting) {
            info.has_opaque_payload = !bytes.empty();
            info.opaque_size = bytes.size();
        }
        break;
    }
    info.consumed = 0U;
    return info;
}

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {

/** AnimationKeyFormat enum values from specification 21.2 section 3.1. */
enum class AnimKeyFormat : std::uint8_t {
    constant_key_lerp = 0,
    variable_key_lerp = 1,
    per_track_compression = 2,
};

/** AnimationCompressionFormat enum values used by FUECompressedAnimData. */
enum class AnimCompressionFormat : std::uint8_t {
    none = 0,
    float96_no_w = 1,
    fixed48_no_w = 2,
    interval_fixed32_no_w = 3,
    fixed32_no_w = 4,
    float32_no_w = 5,
    identity = 6,
};

/** Compressed-codec structure selected for FCompressedAnimSequence::Serialize. */
enum class AnimCodecKind : std::uint32_t {
    none = 0,
    ue_compressed = 1,
    acl_base = 2,
    acl_database = 3,
};

/** Decoded ICompressedAnimData plus FUECompressedAnimData header fields. */
struct AnimCompressedDataHeader {
    std::int32_t compressed_number_of_keys = 0;
    std::uint32_t error_stats_count = 0;
    AnimKeyFormat key_encoding_format = AnimKeyFormat::constant_key_lerp;
    AnimCompressionFormat translation_format = AnimCompressionFormat::none;
    AnimCompressionFormat rotation_format = AnimCompressionFormat::float96_no_w;
    AnimCompressionFormat scale_format = AnimCompressionFormat::none;
    std::vector<std::uint8_t> compressed_byte_stream;
    std::vector<std::int32_t> compressed_track_offsets;
    std::vector<std::int32_t> compressed_scale_offsets;
    std::int32_t scale_strip_size = 2;
    std::size_t consumed = 0U;
};

/** Options for ICompressedAnimData editor-only error-stats serialization. */
struct AnimCompressedDataOptions {
    bool editor_non_filtered = false;
    ParseLimits limits{};
};

/**
 * Decodes FUECompressedAnimData::SerializeCompressedData fields in documented
 * order. The key payload bitstream is preserved only as opaque header bytes.
 * A non-empty FPerBoneCompressionErrorStats array fails closed because its
 * per-entry layout is not statically specified.
 */
ValueResult<AnimCompressedDataHeader>
decode_anim_compressed_data_header(bool swapped, std::span<const std::uint8_t> bytes,
                                   const AnimCompressedDataOptions& options = {},
                                   const char* section = "animation-conformance");

/** Encodes FUECompressedAnimData header fields in documented order. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_data_header(bool swapped, const AnimCompressedDataHeader& header,
                                   const AnimCompressedDataOptions& options = {},
                                   const char* section = "animation-conformance");

/** Decoded FACLCompressedAnimDataBase / FACLDatabaseCompressedAnimData header. */
struct AnimAclCompressedData {
    std::int32_t compressed_number_of_keys = 0;
    std::uint32_t error_stats_count = 0;
    bool b_compression_failed = false;
    bool database_variant = false;
    std::uint32_t sequence_name_hash = 0;
    bool has_compressed_clip = false;
    std::vector<std::uint8_t> compressed_clip;
    std::size_t consumed = 0U;
};

/** Decodes ACL compressed animation data wrapper fields. */
ValueResult<AnimAclCompressedData> decode_anim_acl_compressed_data(
    bool swapped, std::span<const std::uint8_t> bytes, bool database_variant,
    const AnimCompressedDataOptions& options = {}, const char* section = "animation-conformance");

/** Encodes ACL compressed animation data wrapper fields. */
ValueResult<std::vector<std::uint8_t>> encode_anim_acl_compressed_data(
    bool swapped, const AnimAclCompressedData& data, bool database_variant,
    const AnimCompressedDataOptions& options = {}, const char* section = "animation-conformance");

/** Decoded FCompressedAnimSequence::SerializeCompressedData record. */
struct AnimCompressedSequence {
    std::int32_t compressed_raw_data_size = 0;
    std::vector<std::int32_t> track_map_bone_tree_indices;
    bool ddc_curve_names = false;
    std::vector<std::string> curve_strings;
    std::vector<NameRef> curve_name_refs;
    std::int32_t num_bytes = 0;
    bool has_bulk_flag_gate = false;
    bool uses_bulk_data = false;
    bool has_bulk_record = false;
    BulkRecordInfo bulk_record;
    std::vector<std::uint8_t> bulk_inline_payload;
    std::vector<std::uint8_t> inline_bytes;
    std::string bone_codec_ddc_handle;
    std::string curve_codec_path;
    std::vector<std::uint8_t> curve_bytes;
    AnimCodecKind codec_kind = AnimCodecKind::ue_compressed;
    bool has_codec_data = false;
    AnimCompressedDataHeader ue_header;
    AnimAclCompressedData acl_header;
    std::vector<std::uint8_t> opaque_codec_tail;
    // Absolute input offsets reported by decode; ignored by encode.
    std::uint64_t track_map_offset = 0U;
    std::uint64_t track_map_size = 0U;
    std::uint64_t curve_names_offset = 0U;
    std::uint64_t curve_names_size = 0U;
    std::uint64_t byte_stream_offset = 0U;
    std::uint64_t byte_stream_size = 0U;
    std::uint64_t bulk_record_offset = 0U;
    std::uint64_t bulk_record_size = 0U;
    std::uint64_t bone_handle_offset = 0U;
    std::uint64_t bone_handle_size = 0U;
    std::uint64_t curve_path_offset = 0U;
    std::uint64_t curve_path_size = 0U;
    std::uint64_t curve_bytes_offset = 0U;
    std::uint64_t curve_bytes_size = 0U;
    std::uint64_t codec_offset = 0U;
    std::uint64_t codec_size = 0U;
    std::size_t consumed = 0U;
};

/** Options controlling FCompressedAnimSequence decoding/encoding branches. */
struct AnimCompressedSequenceOptions {
    bool swapped = false;
    bool ddc_curve_names = false;
    bool has_bulk_flag_gate = false;
    bool editor_non_filtered = false;
    AnimCodecKind codec_kind = AnimCodecKind::ue_compressed;
    ParseLimits limits{};
};

/**
 * Decodes FCompressedAnimSequence compressed data in documented field order.
 * Codec bitstreams and compressed track/curve payload internals stay opaque.
 */
ValueResult<AnimCompressedSequence>
decode_anim_compressed_sequence(std::span<const std::uint8_t> bytes,
                                const AnimCompressedSequenceOptions& options = {},
                                const char* section = "animation-conformance");

/** Encodes FCompressedAnimSequence compressed data in documented field order. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_sequence(const AnimCompressedSequence& sequence,
                                const AnimCompressedSequenceOptions& options = {},
                                const char* section = "animation-conformance");

/** Decoded legacy FAnimDDCDebugData tail prefix; its track array stays opaque. */
struct AnimDdcDebugTail {
    NameRef owner_name{};
    std::string machine_name;
    std::string build_time;
    std::string exe_name;
    std::string cmd_line;
    bool has_track_array_count = false;
    std::uint32_t track_count = 0U;
    std::vector<std::uint8_t> opaque_tracks;
    std::size_t consumed = 0U;
};

/** Decodes the legacy FAnimDDCDebugData tail fields with opaque tracks. */
ValueResult<AnimDdcDebugTail>
decode_anim_ddc_debug_tail(bool swapped, std::span<const std::uint8_t> bytes,
                           const ParseLimits& limits = ParseLimits{},
                           const char* section = "animation-conformance");

/** Encodes the legacy FAnimDDCDebugData tail fields with opaque tracks. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_ddc_debug_tail(bool swapped, const AnimDdcDebugTail& tail,
                           const ParseLimits& limits = ParseLimits{},
                           const char* section = "animation-conformance");

/** One FIoHash platform-map key plus one compressed sequence entry. */
struct AnimPlatformCompressedEntry {
    std::array<std::uint8_t, 20> platform_hash{};
    AnimCompressedSequence sequence;
    std::uint64_t entry_offset = 0U;
    std::uint64_t entry_size = 0U;
};

/** Decoded platform-map compressed animation branch. */
struct AnimSequencePlatformMap {
    std::uint32_t platform_count = 0U;
    std::vector<AnimPlatformCompressedEntry> entries;
    std::array<std::uint8_t, 20> current_platform_hash{};
    std::size_t consumed = 0U;
};

/** Branch selected for the UAnimSequence compressed-data block. */
enum class AnimSequenceBranch : std::uint32_t {
    legacy_framework_blob = 0,
    editor_single = 1,
    cooked_single = 2,
    platform_map = 3,
    transacting = 4,
};

/** Options for the UAnimSequence post-raw-fields compressed-data block. */
struct AnimSequenceCompressedTailOptions {
    bool swapped = false;
    AnimSequenceBranch branch = AnimSequenceBranch::editor_single;
    bool legacy_raw_data_only_flag = false;
    bool ddc_curve_names = false;
    bool has_bulk_flag_gate = false;
    bool editor_non_filtered = false;
    AnimCodecKind codec_kind = AnimCodecKind::ue_compressed;
    bool has_ddc_debug_tail = false;
    ParseLimits limits{};
};

/** Decoded UAnimSequence compressed-data selection and payload branches. */
struct AnimSequenceCompressedTail {
    bool old_framework_legacy_blob = false;
    std::int32_t legacy_num_bytes = 0;
    std::vector<std::uint8_t> legacy_bytes;
    bool has_compressed_flag = false;
    bool serialize_compressed_data = false;
    AnimSequenceBranch branch = AnimSequenceBranch::editor_single;
    AnimCompressedSequence compressed;
    AnimSequencePlatformMap platform_map;
    bool has_ddc_debug_tail = false;
    AnimDdcDebugTail ddc_debug;
    std::size_t consumed = 0U;
};

/** Decodes the UAnimSequence compressed-data selection and payload block. */
ValueResult<AnimSequenceCompressedTail>
decode_anim_sequence_compressed_tail(std::span<const std::uint8_t> bytes,
                                     const AnimSequenceCompressedTailOptions& options = {},
                                     const char* section = "animation-conformance");

/** Encodes the UAnimSequence compressed-data selection and payload block. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_sequence_compressed_tail(const AnimSequenceCompressedTail& tail,
                                     const AnimSequenceCompressedTailOptions& options = {},
                                     const char* section = "animation-conformance");

/** Decoded UAnimStreamable tail framing; cooked streamed data stays opaque. */
struct AnimStreamableTail {
    bool b_cooked = false;
    std::vector<std::uint8_t> opaque_cooked_data;
    std::size_t consumed = 0U;
};

/** Decodes UAnimStreamable bCooked and opaque cooked running/streaming data. */
ValueResult<AnimStreamableTail>
decode_anim_streamable_tail(bool swapped, std::span<const std::uint8_t> bytes,
                            bool preserve_tail = true,
                            const char* section = "animation-conformance");

/** Encodes UAnimStreamable bCooked and opaque cooked running/streaming data. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_streamable_tail(bool swapped, const AnimStreamableTail& tail,
                            const char* section = "animation-conformance");

/** Decoded FCompressedRichCurve container. */
struct AnimCompressedRichCurve {
    std::uint8_t compression_format = 0U;
    std::uint8_t key_time_format = 0U;
    std::uint8_t pre_infinity_extrap = 0U;
    std::uint8_t post_infinity_extrap = 0U;
    std::int32_t num_keys_or_constant = 0;
    std::vector<std::uint8_t> compressed_keys;
    std::size_t consumed = 0U;
};

/** Decodes one FCompressedRichCurve container value. */
ValueResult<AnimCompressedRichCurve>
decode_anim_compressed_rich_curve(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits = ParseLimits{},
                                  const char* section = "animation-conformance");

/** Encodes one FCompressedRichCurve container value. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_compressed_rich_curve(bool swapped, const AnimCompressedRichCurve& curve,
                                  const ParseLimits& limits = ParseLimits{},
                                  const char* section = "animation-conformance");

/** One FCompressedRichCurve FCurveDesc entry in a compressed curve stream. */
struct AnimRichCurveDesc {
    std::uint8_t compression_format = 0U;
    std::uint8_t key_time_format = 0U;
    std::uint8_t pre_infinity_extrap = 0U;
    std::uint8_t post_infinity_extrap = 0U;
    std::int32_t constant_value_num_keys = 0;
    std::int32_t key_data_offset = 0;
};

/** Curve codec selector for compressed curve byte streams. */
enum class AnimCurveCodecKind : std::uint32_t {
    uniform_indexable = 1,
    uniformly_sampled = 2,
    compressed_rich_curve = 3,
    acl_curve = 4,
};

/** Decoded compressed curve byte-stream outer framing. */
struct AnimCurveCodecStream {
    AnimCurveCodecKind kind = AnimCurveCodecKind::uniform_indexable;
    std::int32_t num_curves = 0;
    std::int32_t num_samples = 0;
    float sample_rate = 0.0F;
    std::vector<float> samples;
    std::int32_t num_constant_curves = 0;
    std::vector<std::uint32_t> constant_bitset;
    std::vector<float> constant_samples;
    std::vector<float> animated_samples;
    std::vector<AnimRichCurveDesc> curve_descs;
    std::vector<std::uint8_t> key_bytes;
    std::vector<std::uint8_t> acl_blob;
    bool has_acl_failure_padding = false;
    std::size_t consumed = 0U;
};

/** Options for curve codec outer framing; num_curves comes from curve names. */
struct AnimCurveCodecOptions {
    bool swapped = false;
    std::int32_t num_curves = 0;
    ParseLimits limits{};
};

/** Decodes curve codec outer framing; ACL clip internals remain opaque. */
ValueResult<AnimCurveCodecStream>
decode_anim_curve_codec_stream(AnimCurveCodecKind kind, std::span<const std::uint8_t> bytes,
                               const AnimCurveCodecOptions& options = {},
                               const char* section = "animation-conformance");

/** Encodes curve codec outer framing; ACL clip internals remain opaque. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_curve_codec_stream(const AnimCurveCodecStream& stream,
                               const AnimCurveCodecOptions& options = {},
                               const char* section = "animation-conformance");

/** UAnimInstance remote-object-migration packed flag byte. */
struct AnimInstanceRemoteFlags {
    bool update_animation_enabled = false;
    bool uninitialized = false;
    bool dispatched_anim_graph_notifies = false;
    bool dispatched_montage_notifies = false;
    std::uint8_t unknown_bits = 0U;
};

/** Decodes the UAnimInstance remote-migration uint8 bitfield. */
ValueResult<AnimInstanceRemoteFlags>
decode_anim_instance_remote_flags(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section = "animation-conformance");

/** Encodes the UAnimInstance remote-migration uint8 bitfield. */
ValueResult<std::vector<std::uint8_t>>
encode_anim_instance_remote_flags(const AnimInstanceRemoteFlags& flags,
                                  const char* section = "animation-conformance");

/** Blocking classification for animation runtime/provider serializers. */
enum class AnimRuntimeBlockKind : std::uint32_t {
    none = 0,
    anim_bank_payload = 1,
    anim_instance_required_bones = 2,
    runtime_transform_tracks = 3,
    sequence_transform_cached_data = 4,
    sequence_transform_instance_layers = 5,
};

/** Decoded gate decision and opaque boundary for one §3.3 serializer. */
struct AnimRuntimeBlockInfo {
    AnimRuntimeBlockKind blocking = AnimRuntimeBlockKind::none;
    bool has_opaque_payload = false;
    std::uint64_t opaque_offset = 0U;
    std::uint64_t opaque_size = 0U;
    std::size_t consumed = 0U;
};

/** Options/gates for the §3.3 runtime and transform provider serializers. */
struct AnimRuntimeGateOptions {
    bool editor_only_data_filtered = false;
    bool reference_collecting = false;
    bool bulk_data_skipped = false;
    bool transacting = false;
    bool has_layers_gate = true;
    bool has_sequence_slots_gate = true;
    bool legacy_transform_instance = false;
};

/** Builds the fail-closed opaque block descriptor for a §3.3 serializer. */
ValueResult<AnimRuntimeBlockInfo>
describe_anim_runtime_provider_block(AnimRuntimeBlockKind kind, std::span<const std::uint8_t> bytes,
                                     const AnimRuntimeGateOptions& options = {},
                                     const char* section = "animation-conformance");

/**
 * Validates FUECompressedAnimData track/scale offset and strip framing bounds.
 * Offset arrays may reference identity (-1) or positions inside the opaque
 * compressed byte stream; key payloads are not parsed.
 */
Status validate_anim_compressed_data_header_bounds(const AnimCompressedDataHeader& header,
                                                   const char* section = "animation-conformance");

} // namespace libuasset

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "assets/asset_wire_codecs.h"
#include "assets/audio_assets.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {

/** Verified ordinals referenced by 21.2 §4–§7 that are absent from core versioning. */
namespace conformance_ordinal {
inline constexpr std::int32_t kFortniteMainWidgetInheritedNamedSlots = 70;
inline constexpr std::int32_t kFortniteMainLandscapePhysicalMaterialRenderData = 37;
inline constexpr std::int32_t kFortniteMainVolumetricLightMapGridDescSupport = 139;
inline constexpr std::int32_t kRenderingVolumetricLightmaps = 48;
inline constexpr std::int32_t kRenderingSkyAtmosphereStaticLightingVersioning = 77;
inline constexpr std::int32_t kReflectionCaptureMoveReflectionCaptureDataToMapBuildData = 1;
inline constexpr std::int32_t kEnterpriseAddedParametricSurfaceData = 11;
} // namespace conformance_ordinal

/** Version-derived native gates for 21.2 §4–§7. */
struct AudioUmgInputGates {
    /** UE4 >= SOUND_COMPRESSION_TYPE_ADDED and Framework < RemoveSoundWaveCompressionName. */
    bool sound_wave_legacy_compression_name = false;
    /** UE5Main >= SoundWaveVirtualizationUpdate (66) selects FEditorBulkData for raw audio. */
    bool sound_wave_editor_bulk_data = true;
    /** FortniteMain < WidgetInheritedNamedSlots (70). */
    bool widget_bgc_legacy_named_slots = false;
    /** FortniteSeason < EnhancedInputMappingContextProfileMappingsUpdate (14). */
    bool input_mapping_context_legacy_mappings = false;
    /** FortniteMain >= AddDevNotesToFText (260). */
    bool string_table_read_dev_notes = true;
    /** UE4 >= VER_UE4_COOKED_ASSETS_IN_EDITOR_SUPPORT (485). */
    bool sound_node_cooked_assets_in_editor = true;
};

/** Derives gates that are fully determined by package versions. */
AudioUmgInputGates audio_umg_input_gates_from_versions(const VersionView& versions) noexcept;

/** One FSoundWaveCuePoint record. */
struct SoundWaveCuePoint {
    std::int32_t cue_point_id = 0;
    FString label = FString::empty();
    std::int64_t frame_position = 0;
    std::int64_t frame_length = 0;
    bool is_loop_region = false;
};

/** Decoded FSoundWaveCuePoint array. */
struct SoundWaveCuePointsInfo {
    std::vector<SoundWaveCuePoint> points;
    std::uint64_t count = 0U;
    std::size_t consumed = 0U;
};

/** Decodes the count-framed FSoundWaveCuePoint array. */
ValueResult<SoundWaveCuePointsInfo>
decode_sound_wave_cue_points(bool swapped, std::span<const std::uint8_t> bytes,
                             const ParseLimits& limits = ParseLimits{},
                             const char* section = "audio-umg-conformance");

/** Validates the count-framed FSoundWaveCuePoint array without retaining entries. */
ValueResult<SoundWaveCuePointsInfo>
scan_sound_wave_cue_points(bool swapped, std::span<const std::uint8_t> bytes,
                           const ParseLimits& limits = ParseLimits{},
                           const char* section = "audio-umg-conformance");

/** Encodes the count-framed FSoundWaveCuePoint array. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_cue_points(bool swapped, std::span<const SoundWaveCuePoint> points,
                             const ParseLimits& limits = ParseLimits{},
                             const char* section = "audio-umg-conformance");

/** FStreamedAudioChunk packed flag bits. */
namespace streamed_chunk_flags {
inline constexpr std::uint32_t kCooked = 0x00000001U;
inline constexpr std::uint32_t kHasSeekOffset = 0x00000002U;
inline constexpr std::uint32_t kInlined = 0x00000004U;
inline constexpr std::uint32_t kKnownMask = kCooked | kHasSeekOffset | kInlined;
} // namespace streamed_chunk_flags

/** Decoded FStreamedAudioChunk record. Inline bulk payload bytes remain opaque. */
struct StreamedAudioChunk {
    std::uint32_t packed_flags = 0U;
    std::uint32_t unknown_flags = 0U;
    BulkRecordInfo bulk;
    bool has_inline_payload = false;
    std::uint64_t inline_payload_offset = 0U;
    std::uint64_t inline_payload_size = 0U;
    std::int32_t data_size = 0;
    std::int32_t audio_data_size = 0;
    bool has_seek_offset = false;
    std::int32_t seek_offset_in_audio_frames = 0;
    bool has_derived_data_key = false;
    FString derived_data_key = FString::empty();
    std::size_t consumed = 0U;
};

/** Description of one FStreamedAudioChunk to encode. */
struct StreamedAudioChunkWrite {
    std::uint32_t packed_flags = 0U;
    BulkRecordInfo bulk;
    std::span<const std::uint8_t> inline_payload;
    std::int32_t data_size = 0;
    std::int32_t audio_data_size = 0;
    bool has_seek_offset = false;
    std::int32_t seek_offset_in_audio_frames = 0;
    bool has_derived_data_key = false;
    FString derived_data_key = FString::empty();
};

/** Decodes one FStreamedAudioChunk (packed flags, bulk record, sizes, seek, derived key). */
ValueResult<StreamedAudioChunk>
decode_streamed_audio_chunk(bool swapped, std::span<const std::uint8_t> bytes,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Encodes one FStreamedAudioChunk. */
ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_chunk(bool swapped, const StreamedAudioChunkWrite& chunk,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Decoded FStreamedAudioPlatformData (no cook side-channel bytes between format and chunks). */
struct StreamedAudioPlatformData {
    std::int32_t num_chunks = 0;
    NameRef audio_format{};
    std::vector<StreamedAudioChunk> chunks;
    std::size_t consumed = 0U;
};

/** Description of FStreamedAudioPlatformData to encode. */
struct StreamedAudioPlatformDataWrite {
    NameRef audio_format{};
    std::vector<StreamedAudioChunkWrite> chunks;
};

/** Decodes FStreamedAudioPlatformData framing and all chunk records. */
ValueResult<StreamedAudioPlatformData>
decode_streamed_audio_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                                    const ParseLimits& limits = ParseLimits{},
                                    const char* section = "audio-umg-conformance");

/** Validates FStreamedAudioPlatformData framing and chunk records without retaining chunks. */
ValueResult<StreamedAudioPlatformData>
scan_streamed_audio_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits = ParseLimits{},
                                  const char* section = "audio-umg-conformance");

/** Encodes FStreamedAudioPlatformData framing and chunk records. */
ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_platform_data(bool swapped, const StreamedAudioPlatformDataWrite& data,
                                    const ParseLimits& limits = ParseLimits{},
                                    const char* section = "audio-umg-conformance");

/** EChunkSeekTableMode wire values. */
enum class ChunkSeekTableMode : std::uint8_t {
    constant_samples_per_entry = 0,
    variable_samples_per_entry = 1,
};

/**
 * Decoded FStreamedAudioChunkSeekTable.
 *
 * Values are cumulative: constant values start at zero, variable offset values
 * start at zero, and variable time values start at first_time_item. An empty
 * table consumes zero bytes and has no magic.
 */
struct StreamedAudioChunkSeekTable {
    bool empty = true;
    ChunkSeekTableMode mode = ChunkSeekTableMode::constant_samples_per_entry;
    std::uint16_t audio_frames_per_entry = 0U;
    std::uint32_t start_time_offset = 0U;
    std::vector<std::uint16_t> values;
    std::vector<std::uint16_t> offset_values;
    std::uint32_t first_time_item = 0U;
    std::vector<std::uint16_t> time_values;
    std::size_t consumed = 0U;
};

/** Decodes one FStreamedAudioChunkSeekTable from a bounded reader view. */
ValueResult<StreamedAudioChunkSeekTable>
decode_streamed_audio_chunk_seek_table(bool swapped, std::span<const std::uint8_t> bytes,
                                       const ParseLimits& limits = ParseLimits{},
                                       const char* section = "audio-umg-conformance");

/** Encodes one FStreamedAudioChunkSeekTable; an empty table emits zero bytes. */
ValueResult<std::vector<std::uint8_t>>
encode_streamed_audio_chunk_seek_table(bool swapped, const StreamedAudioChunkSeekTable& table,
                                       const ParseLimits& limits = ParseLimits{},
                                       const char* section = "audio-umg-conformance");

/** Constant-mode FindOffset index from a time value using integer division. */
std::uint64_t chunk_seek_table_constant_find_offset(const StreamedAudioChunkSeekTable& table,
                                                    std::uint32_t time) noexcept;

/** Constant-mode GetAt value; deliberately omits StartTimeOffset as observed. */
std::uint32_t chunk_seek_table_constant_get_at(const StreamedAudioChunkSeekTable& table,
                                               std::uint64_t index) noexcept;

/** Packed 18-byte WaveFormatHeader (WAVE_FORMAT_PCM/ADPCM base). */
struct WaveFormatHeader {
    std::uint16_t format_tag = 0U;
    std::uint16_t channels = 0U;
    std::uint32_t samples_per_sec = 0U;
    std::uint32_t avg_bytes_per_sec = 0U;
    std::uint16_t block_align = 0U;
    std::uint16_t bits_per_sample = 0U;
    std::uint16_t cb_size = 0U;
};

inline constexpr std::size_t GWaveFormatHeaderBytes = 18U;
inline constexpr std::uint16_t GWaveFormatTagPcm = 1U;
inline constexpr std::uint16_t GWaveFormatTagAdpcm = 2U;
inline constexpr std::uint16_t GAdpcmSamplesPerBlock = 1012U;
inline constexpr std::uint16_t GAdpcmBlockAlign = 512U;
inline constexpr std::size_t GAdpcmBlockBytes = 512U;
inline constexpr std::size_t GAdpcmPreambleBytes = 7U;
inline constexpr std::size_t GAdpcmSamplesPerBlockData = 1010U;
inline constexpr std::size_t GAdpcmCoefficientPairs = 7U;

/** Decodes the 18-byte WaveFormatHeader. */
ValueResult<WaveFormatHeader>
decode_wave_format_header(bool swapped, std::span<const std::uint8_t> bytes,
                          const char* section = "audio-umg-conformance");

/** Encodes the 18-byte WaveFormatHeader. */
std::vector<std::uint8_t> encode_wave_format_header(bool swapped, const WaveFormatHeader& header);

/** Builds the verified LPCM WaveFormatHeader (tag 1, 16-bit, blockAlign = channels*2). */
WaveFormatHeader make_lpcm_wave_format_header(std::uint16_t channels,
                                              std::uint32_t samples_per_sec);

/** Full in-tree ADPCM WaveFormatHeader (18-byte base plus 36-byte extension). */
struct AdpcmWaveFormat {
    WaveFormatHeader base;
    std::uint16_t samples_per_block = GAdpcmSamplesPerBlock;
    std::uint16_t num_coef = static_cast<std::uint16_t>(GAdpcmCoefficientPairs * 2U);
    std::array<std::int16_t, 14> coef{};
    std::uint32_t samples_per_channel = 0U;
};

inline constexpr std::size_t GAdpcmWaveFormatBytes = 54U;

/** Decodes the 54-byte ADPCM WaveFormatHeader. */
ValueResult<AdpcmWaveFormat>
decode_adpcm_wave_format(bool swapped, std::span<const std::uint8_t> bytes,
                         const char* section = "audio-umg-conformance");

/** Encodes the 54-byte ADPCM WaveFormatHeader, rejecting inconsistent fixed constants. */
ValueResult<std::vector<std::uint8_t>>
encode_adpcm_wave_format(bool swapped, const AdpcmWaveFormat& format,
                         const char* section = "audio-umg-conformance");

/** Builds the verified ADPCM WaveFormatHeader (tag 2, 4-bit, 512-byte blocks, 1012 samples). */
ValueResult<AdpcmWaveFormat> make_adpcm_wave_format(std::uint16_t channels,
                                                    std::uint32_t samples_per_sec,
                                                    std::uint32_t samples_per_channel,
                                                    std::array<std::int16_t, 14> coef);

/** 7-byte ADPCM block preamble. */
struct AdpcmBlockPreamble {
    std::uint8_t predictor_index = 0U;
    std::int16_t initial_delta = 0;
    std::int16_t sample1 = 0;
    std::int16_t sample2 = 0;
};

/** Validates one 512-byte ADPCM block and decodes its 7-byte preamble. */
ValueResult<AdpcmBlockPreamble>
decode_adpcm_block_preamble(bool swapped, std::span<const std::uint8_t> block,
                            const char* section = "audio-umg-conformance");

/** One RIFF/WAVE chunk. */
struct RiffChunk {
    std::array<char, 4> id{'f', 'm', 't', ' '};
    std::vector<std::uint8_t> data;
};

/** Decoded RIFF/WAVE container with verified riffDataSize. */
struct RiffWave {
    std::array<char, 4> riff_id{'R', 'I', 'F', 'F'};
    std::uint32_t riff_data_size = 0U;
    std::array<char, 4> wave_id{'W', 'A', 'V', 'E'};
    std::vector<RiffChunk> chunks;
    std::size_t consumed = 0U;
};

/** Decodes RIFF/WAVE framing; chunk payloads stay opaque. */
ValueResult<RiffWave> decode_riff_wave(bool swapped, std::span<const std::uint8_t> bytes,
                                       const ParseLimits& limits = ParseLimits{},
                                       const char* section = "audio-umg-conformance");

/** Encodes RIFF/WAVE framing, computing riffDataSize from chunk sizes. */
ValueResult<std::vector<std::uint8_t>>
encode_riff_wave(bool swapped, const RiffWave& wave, const ParseLimits& limits = ParseLimits{},
                 const char* section = "audio-umg-conformance");

/** Verified 42-byte Opus FHeader. */
struct OpusFileHeader {
    std::array<char, 8> identifier{'U', 'E', 'O', 'P', 'U', 'S', '\0', '\0'};
    std::uint8_t version = 0U;
    std::uint8_t num_channels = 0U;
    std::uint32_t sample_rate = 0U;
    std::uint32_t encoded_sample_rate = 0U;
    std::uint64_t active_sample_count = 0U;
    std::uint32_t num_encoded_frames = 0U;
    std::int32_t num_pre_skip_samples = 0;
    std::int32_t num_silent_samples_at_beginning = 0;
    std::int32_t num_silent_samples_at_end = 0;
};

/** Byte offset and length of one Opus packet in the container input. */
struct OpusFrameRange {
    std::uint64_t offset = 0U;
    std::uint32_t size = 0U;
};

/** Decoded Opus wrapper framing; packet internals stay opaque. */
struct OpusContainer {
    OpusFileHeader header;
    std::vector<OpusFrameRange> frames;
    std::size_t consumed = 0U;
};

/** Description of one Opus wrapper to encode. */
struct OpusContainerWrite {
    OpusFileHeader header;
    std::vector<std::span<const std::uint8_t>> packets;
};

/** Decodes and validates the Opus UE header and framed packet boundaries. */
ValueResult<OpusContainer> decode_opus_container(bool swapped, std::span<const std::uint8_t> bytes,
                                                 const ParseLimits& limits = ParseLimits{},
                                                 const char* section = "audio-umg-conformance");

/** Encodes the Opus UE header and packet framing without running libopus. */
ValueResult<std::vector<std::uint8_t>>
encode_opus_container(bool swapped, const OpusContainerWrite& container,
                      const ParseLimits& limits = ParseLimits{},
                      const char* section = "audio-umg-conformance");

/** Verified 28-byte BinkAudioFileHeader. */
struct BinkAudioFileHeader {
    std::uint32_t tag = 0U;
    std::uint8_t version = 0U;
    std::uint8_t channels = 0U;
    std::uint16_t padding = 0U;
    std::uint32_t rate = 0U;
    std::uint32_t sample_count = 0U;
    std::uint16_t max_comp_space_needed = 0U;
    std::uint16_t flags = 0U;
    std::uint32_t output_file_size = 0U;
    std::uint16_t seek_table_entry_count = 0U;
    std::uint16_t blocks_per_seek_table_entry = 0U;
};

/** One verified Bink block boundary. */
struct BinkBlockRange {
    std::uint32_t frame_check = 0U;
    std::uint32_t frame_size = 0U;
    bool has_trim_word = false;
    std::uint32_t trim_word = 0U;
    std::uint32_t trim_to_sample_count = 0U;
    std::uint64_t payload_offset = 0U;
    std::uint32_t payload_size = 0U;
};

/** Decoded Bink wrapper framing; compressed block bytes stay opaque. */
struct BinkContainer {
    BinkAudioFileHeader header;
    std::vector<std::uint16_t> seek_entries;
    std::vector<BinkBlockRange> blocks;
    std::size_t consumed = 0U;
};

/** Decodes and validates the Bink UE header, seek entries and block framing. */
ValueResult<BinkContainer> decode_bink_container(bool swapped, std::span<const std::uint8_t> bytes,
                                                 const ParseLimits& limits = ParseLimits{},
                                                 const char* section = "audio-umg-conformance");

/** Verified 40-byte natural-layout RadAFileHeader. */
struct RadAFileHeader {
    std::uint32_t tag = 0U;
    std::uint32_t bytes_for_first_decode = 0U;
    std::uint8_t version = 0U;
    std::uint8_t channels = 0U;
    std::uint16_t rada_header_bytes = 0U;
    std::uint8_t shift_bits_for_seek_table_samples = 0U;
    std::uint8_t bits_for_seek_table_bytes = 0U;
    std::uint8_t bits_for_seek_table_samples = 0U;
    std::uint8_t sample_rate = 0U;
    std::uint64_t frame_count = 0U;
    std::uint64_t file_size = 0U;
    std::uint16_t seek_table_entry_count = 0U;
    std::uint16_t max_block_size = 0U;
    std::array<std::uint16_t, 2> padding{};
};

inline constexpr std::size_t GRadAFileHeaderBytes = 40U;
inline constexpr std::size_t GRadASeekTableHeaderBytes = 64U;
inline constexpr std::uint8_t GRadASampleRateCount = 4U;
inline constexpr std::uint8_t GRadAMaxChannels = 32U;
inline constexpr std::uint8_t GRadaSyncByte = 0x55U;

/** Eight int64 words of RadASeekTableHeader. */
struct RadASeekTableHeader {
    std::array<std::int64_t, 8> words{};
};

/** Decoded RAD wrapper header and derived byte offsets; encoded blocks stay opaque. */
struct RadContainerHeader {
    RadAFileHeader header;
    bool has_seek_table_header = false;
    RadASeekTableHeader seek_table_header;
    std::uint64_t seek_table_bytes = 0U;
    std::uint64_t stream_headers_offset = 0U;
    std::uint64_t seek_table_offset = 0U;
    std::uint64_t blocks_offset = 0U;
    std::size_t consumed = 0U;
};

/** Decodes the RAD file header and optional 64-byte seek table header. */
ValueResult<RadContainerHeader>
decode_rad_container_header(bool swapped, std::span<const std::uint8_t> bytes,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Encodes the RAD file header and optional 64-byte seek table header. */
ValueResult<std::vector<std::uint8_t>>
encode_rad_container_header(bool swapped, const RadContainerHeader& header,
                            const char* section = "audio-umg-conformance");

/** One validated Ogg page boundary. */
struct OggPageRange {
    std::uint64_t header_offset = 0U;
    std::uint64_t body_offset = 0U;
    std::uint32_t body_size = 0U;
    std::uint8_t header_type = 0U;
    std::int64_t granule_position = 0;
    std::uint32_t bitstream_serial = 0U;
    std::uint32_t page_sequence = 0U;
    std::uint32_t crc = 0U;
    std::uint8_t page_segments = 0U;
};

/** Decoded Ogg page framing; Vorbis packet internals stay opaque. */
struct OggStreamInfo {
    std::vector<OggPageRange> pages;
    std::size_t consumed = 0U;
};

/** Validates OggS page framing and lacing-derived body sizes. */
ValueResult<OggStreamInfo> decode_ogg_stream(std::span<const std::uint8_t> bytes,
                                             const ParseLimits& limits = ParseLimits{},
                                             const char* section = "audio-umg-conformance");

/** Decoded USoundNode derived prefix. */
struct SoundNodePrefix {
    bool has_strip_flags = false;
    std::uint8_t global_strip_flags = 0U;
    std::uint8_t class_strip_flags = 0U;
    bool has_legacy_graph_node = false;
    std::int32_t graph_node_ref = 0;
    std::size_t consumed = 0U;
};

/** Decodes USoundNode strip flags + GraphNode or the older legacy GraphNode field. */
ValueResult<SoundNodePrefix>
decode_sound_node_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                         bool cooked_assets_in_editor_gate,
                         const char* section = "audio-umg-conformance");

/** Encodes USoundNode derived prefix. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_node_prefix(bool swapped, const SoundNodePrefix& prefix,
                         bool cooked_assets_in_editor_gate,
                         const char* section = "audio-umg-conformance");

/** Decoded USoundNodeWavePlayer HardSoundReferences branch. */
struct SoundNodeWavePlayerRef {
    bool has_hard_reference_flag = false;
    bool hard_reference = false;
    std::int32_t sound_wave_ref = 0;
    std::size_t consumed = 0U;
};

/** Decodes the HardSoundReferences-gated SoundWave reference. */
ValueResult<SoundNodeWavePlayerRef>
decode_sound_node_wave_player_ref(bool swapped, std::span<const std::uint8_t> bytes,
                                  bool hard_sound_references_gate,
                                  const char* section = "audio-umg-conformance");

/** Encodes the HardSoundReferences-gated SoundWave reference. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_node_wave_player_ref(bool swapped, const SoundNodeWavePlayerRef& ref,
                                  bool hard_sound_references_gate,
                                  const char* section = "audio-umg-conformance");

/**
 * Applies the FortniteMain < WidgetInheritedNamedSlots (70) load migration.
 *
 * The legacy NamedSlots array is copied into both modern named-slot arrays.
 */
void migrate_widget_bgc_named_slots(bool version_before_inherited_named_slots,
                                    std::vector<std::int32_t>& named_slots,
                                    std::vector<std::int32_t>& available_named_slots,
                                    std::vector<std::int32_t>& instance_named_slots) noexcept;

/** Logical FEnhancedActionKeyMapping descriptor (tagged-property serialization is shared). */
struct EnhancedActionKeyMappingDescriptor {
    std::vector<std::int32_t> trigger_refs;
    std::vector<std::int32_t> modifier_refs;
    std::int32_t action_ref = 0;
    std::string key_name;
    std::uint8_t setting_behavior = 0U;
    std::int32_t player_mappable_key_settings_ref = 0;
};

/**
 * Applies the FortniteSeason < EnhancedInputMappingContextProfileMappingsUpdate (14)
 * post-load migration from Mappings into DefaultKeyMappings.Mappings.
 */
void migrate_input_mapping_context(
    bool version_before_profile_mappings_update,
    std::vector<EnhancedActionKeyMappingDescriptor>& legacy_mappings,
    std::vector<EnhancedActionKeyMappingDescriptor>& default_key_mappings) noexcept;

/** AActor cooked-label native branch (UE5SpecialProject >= SerializeActorLabelInCookedBuilds). */
struct ActorCookedLabel {
    bool is_cooked = false;
    FString actor_label = FString::empty();
    std::size_t consumed = 0U;
};

/** Decodes the AActor persistent cooked label branch, or zero bytes below the gate. */
ValueResult<ActorCookedLabel>
decode_actor_cooked_label(bool swapped, std::span<const std::uint8_t> bytes, bool gate_applies,
                          const ParseLimits& limits = ParseLimits{},
                          const char* section = "audio-umg-conformance");

/** Encodes the AActor persistent cooked label branch. */
ValueResult<std::vector<std::uint8_t>>
encode_actor_cooked_label(bool swapped, const ActorCookedLabel& label, bool gate_applies,
                          const char* section = "audio-umg-conformance");

/** UActorComponent remote-object migration uint8 flags (bits 0..5 documented). */
struct ActorComponentRemoteFlags {
    std::uint8_t flags = 0U;
    std::uint8_t unknown_flags = 0U;
    bool registered = false;
    bool initialized = false;
    bool tick_functions = false;
    bool begun_play = false;
    bool physics_state = false;
    bool tick_enabled = false;
};

/** Classifies one UActorComponent remote migration flags byte. */
ActorComponentRemoteFlags classify_actor_component_remote_flags(std::uint8_t flags) noexcept;

/** Decodes one UActorComponent remote migration flags byte. */
ValueResult<ActorComponentRemoteFlags>
decode_actor_component_remote_flags(std::span<const std::uint8_t> bytes,
                                    const char* section = "audio-umg-conformance");

/** Encodes one UActorComponent remote migration flags byte. */
std::vector<std::uint8_t>
encode_actor_component_remote_flags(const ActorComponentRemoteFlags& flags);

/** One UNNEModelData runtime-name to byte-buffer item. */
struct NneModelDataItem {
    std::string runtime_name;
    std::uint32_t memory_alignment = 0U;
    std::vector<std::uint8_t> data;
};

/** Decoded UNNEModelData custom-version V0..V5 record. */
struct NneModelData {
    std::int32_t version = 5;
    bool cooked = false;
    std::vector<std::string> target_runtimes;
    std::string file_type;
    std::vector<std::uint8_t> file_data;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> additional_file_data;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> runtime_settings;
    bool has_import_data_ref = false;
    std::int32_t import_data_ref = 0;
    Guid file_id{};
    std::vector<NneModelDataItem> model_data;
    std::size_t consumed = 0U;
};

/** Decodes one UNNEModelData version V0..V5; unknown versions perform no reads. */
ValueResult<NneModelData> decode_nne_model_data(bool swapped, std::span<const std::uint8_t> bytes,
                                                std::int32_t version, bool cooked,
                                                bool from_cooked_package,
                                                const ParseLimits& limits = ParseLimits{},
                                                const char* section = "audio-umg-conformance");

/**
 * Encodes UNNEModelData in the canonical V5 wire layout.
 *
 * Cooked saves emit placeholder source fields plus the model-data block;
 * non-cooked editor saves emit source fields and a zero model-data count.
 */
ValueResult<std::vector<std::uint8_t>>
encode_nne_model_data(bool swapped, const NneModelData& data, bool cooked,
                      const ParseLimits& limits = ParseLimits{},
                      const char* section = "audio-umg-conformance");

/** One FStringTable key serialized through SerializeAsString (sign selects encoding). */
struct SerializedAsString {
    std::string text;
    bool utf16 = false;
};

/** Decodes a SerializeAsString value including its terminating NUL unit. */
ValueResult<SerializedAsString>
decode_serialized_as_string(bool swapped, std::span<const std::uint8_t> bytes,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Encodes a SerializeAsString value, appending the required NUL unit. */
ValueResult<std::vector<std::uint8_t>>
encode_serialized_as_string(bool swapped, const SerializedAsString& value,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** One FStringTable entry. */
struct StringTableEntry {
    SerializedAsString key;
    FString source_string = FString::empty();
    bool has_dev_notes = false;
    FString dev_notes = FString::empty();
    std::vector<std::pair<NameRef, FString>> metadata;
};

/** Decoded FStringTable::Serialize payload after Super. */
struct StringTableData {
    SerializedAsString table_namespace;
    bool has_editor_data = false;
    std::int32_t editor_data_version = 0;
    std::vector<StringTableEntry> entries;
    std::vector<std::pair<std::string, std::vector<std::pair<NameRef, FString>>>> metadata_map;
    std::size_t consumed = 0U;
};

/** Decodes FStringTable::Serialize entries and metadata maps. */
ValueResult<StringTableData> decode_string_table(bool swapped, std::span<const std::uint8_t> bytes,
                                                 bool editor_data_present, bool read_dev_notes,
                                                 const ParseLimits& limits = ParseLimits{},
                                                 const char* section = "audio-umg-conformance");

/** Encodes FStringTable::Serialize entries and metadata maps. */
ValueResult<std::vector<std::uint8_t>>
encode_string_table(bool swapped, const StringTableData& data, bool write_dev_notes,
                    const ParseLimits& limits = ParseLimits{},
                    const char* section = "audio-umg-conformance");

/** Decoded UMapBuildDataRegistry outer framing; inner build-data maps stay opaque. */
struct MapBuildDataRegistryOuter {
    std::uint8_t strip_flags = 0U;
    bool audio_visual_stripped = false;
    bool has_opaque_payload = false;
    std::uint64_t opaque_payload_offset = 0U;
    std::uint64_t opaque_payload_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes the single FStripDataFlags byte and opaque non-stripped build-data payload. */
ValueResult<MapBuildDataRegistryOuter>
decode_map_build_data_registry_outer(std::span<const std::uint8_t> bytes,
                                     const char* section = "audio-umg-conformance");

/** Encodes the single FStripDataFlags byte plus preserved opaque payload. */
ValueResult<std::vector<std::uint8_t>>
encode_map_build_data_registry_outer(const MapBuildDataRegistryOuter& outer,
                                     std::span<const std::uint8_t> opaque_payload,
                                     const char* section = "audio-umg-conformance");

/** Decoded UFont CharRemap TMap<uint16,uint16>. */
struct FontCharRemap {
    std::vector<std::pair<std::uint16_t, std::uint16_t>> entries;
    std::size_t consumed = 0U;
};

/** Decodes UFont CharRemap. */
ValueResult<FontCharRemap> decode_font_char_remap(bool swapped, std::span<const std::uint8_t> bytes,
                                                  const ParseLimits& limits = ParseLimits{},
                                                  const char* section = "audio-umg-conformance");

/** Encodes UFont CharRemap. */
ValueResult<std::vector<std::uint8_t>>
encode_font_char_remap(bool swapped, const FontCharRemap& remap,
                       const ParseLimits& limits = ParseLimits{},
                       const char* section = "audio-umg-conformance");

/** Decoded UNavCollision header through FFormatContainer and AreaClass. */
struct NavCollisionHeader {
    bool magic_matched = false;
    std::int32_t magic = 0;
    std::int64_t start_pos = 0;
    std::int32_t my_magic = 0;
    std::int32_t version = 1;
    Guid dummy_guid{};
    bool cooked = false;
    FormatContainerInfo cooked_format_data;
    bool has_area_class = false;
    std::int32_t area_class_ref = 0;
    std::size_t consumed = 0U;
};

/** Description of UNavCollision header to encode. */
struct NavCollisionHeaderWrite {
    bool use_magic_preamble = true;
    std::int32_t version = 4;
    Guid dummy_guid{};
    bool cooked = false;
    std::span<const FormatContainerWriteEntry> format_entries;
    bool has_area_class = false;
    std::int32_t area_class_ref = 0;
};

/** Decodes the UNavCollision magic/version/GUID/bCooked/FFormatContainer/AreaClass prefix. */
ValueResult<NavCollisionHeader>
decode_nav_collision_header(bool swapped, std::span<const std::uint8_t> bytes,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Encodes the UNavCollision header prefix. */
ValueResult<std::vector<std::uint8_t>>
encode_nav_collision_header(bool swapped, const NavCollisionHeaderWrite& header,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = "audio-umg-conformance");

/** Decoded UParametricSurfaceData array pair. */
struct ParametricSurfaceData {
    std::vector<std::uint8_t> cad_kernel_raw_data;
    std::vector<std::uint8_t> tech_soft_raw_data;
    std::size_t consumed = 0U;
};

/**
 * Decodes UParametricSurfaceData byte arrays; a pre-AddedParametricSurfaceData
 * load returns zero consumed bytes.
 */
ValueResult<ParametricSurfaceData>
decode_parametric_surface_data(bool swapped, std::span<const std::uint8_t> bytes,
                               bool legacy_early_return, const ParseLimits& limits = ParseLimits{},
                               const char* section = "audio-umg-conformance");

/** Encodes UParametricSurfaceData byte arrays. */
ValueResult<std::vector<std::uint8_t>>
encode_parametric_surface_data(bool swapped, const ParametricSurfaceData& data,
                               const ParseLimits& limits = ParseLimits{},
                               const char* section = "audio-umg-conformance");

/** Decodes the UDialogueWave bCooked bool32 and rejects uncooked cooked-required loads. */
ValueResult<bool> decode_dialogue_wave_cooked(bool swapped, std::span<const std::uint8_t> bytes,
                                              bool cooked_required_platform,
                                              const char* section = "audio-umg-conformance");

/** Encodes the UDialogueWave bCooked bool32. */
std::vector<std::uint8_t> encode_dialogue_wave_cooked(bool swapped, bool cooked);

/** Decoded USkyAtmosphereComponent conditional static-lighting GUID. */
struct SkyAtmosphereStaticLightingGuid {
    bool present = false;
    Guid value{};
    std::size_t consumed = 0U;
};

/** Decodes the USkyAtmosphereComponent conditional FGuid. */
ValueResult<SkyAtmosphereStaticLightingGuid> decode_sky_atmosphere_static_lighting_guid(
    bool swapped, std::span<const std::uint8_t> bytes, bool is_loading,
    bool version_at_least_removed_atmospheric_fog, bool is_atmospheric_fog,
    const char* section = "audio-umg-conformance");

/** Encodes the USkyAtmosphereComponent conditional FGuid. */
ValueResult<std::vector<std::uint8_t>> encode_sky_atmosphere_static_lighting_guid(
    bool swapped, const SkyAtmosphereStaticLightingGuid& value, bool is_loading,
    bool version_at_least_removed_atmospheric_fog, bool is_atmospheric_fog,
    const char* section = "audio-umg-conformance");

/** Decoded UStaticMeshComponent mesh-paint native tail under FortniteMain gate. */
struct StaticMeshComponentMeshPaintTail {
    bool serialize_as_cooked_data = false;
    std::int32_t texture_ref = 0;
    std::size_t consumed = 0U;
};

/** Decodes the gated UStaticMeshComponent mesh-paint bool + object reference. */
ValueResult<StaticMeshComponentMeshPaintTail>
decode_static_mesh_component_mesh_paint_tail(bool swapped, std::span<const std::uint8_t> bytes,
                                             const char* section = "audio-umg-conformance");

/** Encodes the gated UStaticMeshComponent mesh-paint bool + object reference. */
std::vector<std::uint8_t>
encode_static_mesh_component_mesh_paint_tail(bool swapped,
                                             const StaticMeshComponentMeshPaintTail& tail);

/** One UFbxSceneImportData option record in the §6.6 writer order. */
struct FbxSceneImportOption {
    std::string option_name;
    bool import_scene = false;
    bool import_materials = false;
    bool invert_normal_map = false;
    bool import_textures = false;
    bool import_lod = false;
    bool used_as_full_name = false;
    bool convert_scene = false;
    bool force_front_x_axis = false;
    bool convert_scene_unit = false;
    bool remove_name_space = false;
    std::array<float, 3> import_translation{};
    std::array<float, 3> import_rotation{};
    float import_uniform_scale = 1.0F;
    std::int32_t normal_import_method = 0;
    std::int32_t normal_generation_method = 0;
    bool transform_vertex_to_absolute = false;
    bool bake_pivot_in_vertex = false;
    bool combine_to_single = false;
    std::int32_t vertex_color_import_option = 0;
    std::array<std::uint8_t, 4> vertex_override_color{};
    bool remove_degenerates = false;
    bool build_reversed_index_buffer = false;
    bool generate_lightmap_uvs = false;
    bool one_convex_hull_per_ucx = false;
    bool auto_generate_collision = false;
    std::string static_mesh_lod_group;
    bool import_static_mesh_lods = false;
    bool update_skeleton_reference_pose = false;
    bool use_t0_as_ref_pose = false;
    bool preserve_smoothing_groups = false;
    bool keep_sections_separate = false;
    bool import_meshes_in_bone_hierarchy = false;
    bool import_morph_targets = false;
    bool import_vertex_attributes = false;
    std::array<float, 4> overlapping_thresholds{};
    std::string material_base_path;
};

/** One UFbxSceneImportData MeshInfo record. */
struct FbxMeshInfo {
    std::string name;
    std::uint64_t unique_id = 0U;
    bool import_attribute = false;
    std::string option_name;
    bool is_skel_mesh = false;
    std::string original_import_path;
    std::string original_full_import_name;
    bool override_path = false;
    std::string override_import_path;
    std::string override_full_import_name;
    std::uint64_t pivot_node_uid = 0U;
    std::string lod_group;
    std::int32_t lod_level = 0;
    bool is_lod = false;
};

/** One material entry inside a UFbxSceneImportData hierarchy node. */
struct FbxHierarchyMaterialInfo {
    std::string name;
    std::string hierarchy_path;
    std::uint64_t unique_id = 0U;
    bool import_attribute = false;
    std::string original_import_path;
    std::string original_full_import_name;
    bool override_path = false;
    std::string override_import_path;
    std::string override_full_import_name;
};

/** One UFbxSceneImportData Hierarchy node. */
struct FbxHierarchyNode {
    std::string node_name;
    std::uint64_t unique_id = 0U;
    std::string node_hierarchy_path;
    bool import_node = false;
    std::uint64_t parent_unique_id = 0U;
    std::string attribute_type;
    std::uint64_t attribute_unique_id = 0U;
    std::vector<FbxHierarchyMaterialInfo> materials;
};

/** Decoded UFbxSceneImportData JSON scene record. */
struct FbxSceneImportData {
    bool import_scene = false;
    bool create_folder_hierarchy = false;
    std::int32_t hierarchy_type = 0;
    std::string blueprint_full_name;
    bool force_front_x_axis = false;
    std::vector<FbxSceneImportOption> options;
    std::vector<FbxMeshInfo> mesh_info;
    std::vector<FbxHierarchyNode> hierarchy;
};

/** Parses the exact one-element JSON array written by UFbxSceneImportData::Serialize. */
ValueResult<FbxSceneImportData>
decode_fbx_scene_import_json(std::string_view json, const ParseLimits& limits = ParseLimits{},
                             const char* section = "audio-umg-conformance");

/** Writes the exact UFbxSceneImportData JSON array (empty string when absent). */
std::string encode_fbx_scene_import_json(const FbxSceneImportData& data);

/** Decoded USoundWave raw editor payload branch (legacy FByteBulkData or FEditorBulkData). */
struct SoundWaveRawEditorPayload {
    bool is_editor_bulk_data = false;
    bool has_legacy_bulk = false;
    BulkRecordInfo legacy_bulk;
    bool has_inline_legacy_payload = false;
    std::uint64_t inline_legacy_payload_offset = 0U;
    std::uint64_t inline_legacy_payload_size = 0U;
    bool has_editor_bulk = false;
    EditorBulkDataInfo editor_bulk;
    std::uint64_t record_offset = 0U;
    std::uint64_t record_size = 0U;
    std::uint64_t opaque_payload_offset = 0U;
    std::uint64_t opaque_payload_size = 0U;
    std::size_t consumed = 0U;
};

/** Description of the USoundWave raw editor payload branch to encode. */
struct SoundWaveRawEditorPayloadWrite {
    bool is_editor_bulk_data = false;
    BulkRecordInfo legacy_bulk;
    std::span<const std::uint8_t> inline_legacy_payload;
    EditorBulkDataInfo editor_bulk;
    bool has_editor_offset_in_file = false;
    std::int64_t editor_offset_in_file = 0;
    std::span<const std::uint8_t> opaque_payload;
};

/** Decodes the USoundWave raw payload branch (legacy bulk below UE5Main 66, editor bulk at/after).
 */
ValueResult<SoundWaveRawEditorPayload> decode_sound_wave_raw_editor_payload(
    bool swapped, std::span<const std::uint8_t> bytes, bool use_editor_bulk_data,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the USoundWave raw payload branch. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_raw_editor_payload(bool swapped, const SoundWaveRawEditorPayloadWrite& payload,
                                     const ParseLimits& limits = ParseLimits{},
                                     const char* section = "audio-umg-conformance");

/** Options controlling the full USoundWave native sequence after Super. */
struct SoundWaveSequenceOptions {
    bool has_legacy_compression_name = false;
    bool serialize_cue_points = false;
    bool use_editor_bulk_data = true;
    bool streaming_disabled = false;
    bool supports_streaming = true;
    bool object_reference_collector = false;
    bool is_streaming_sound = false;
    bool should_stream_sound = false;
    bool cooking_save = false;
};

/** Decoded full USoundWave native sequence (flags through streamed platform block). */
struct SoundWaveSequence {
    asset_wire::SoundWaveFlagsInfo flags;
    bool has_legacy_compression_name = false;
    NameRef legacy_compression_name{};
    bool has_cue_points = false;
    std::vector<SoundWaveCuePoint> cue_points;
    std::uint64_t cue_points_offset = 0U;
    std::uint64_t cue_points_size = 0U;
    std::uint64_t cue_point_count = 0U;
    bool has_cooked_format_container = false;
    FormatContainerInfo cooked_format_container;
    std::uint64_t cooked_format_container_offset = 0U;
    std::uint64_t cooked_format_container_size = 0U;
    std::uint64_t format_count = 0U;
    bool has_raw_payload = false;
    SoundWaveRawEditorPayload raw_payload;
    std::uint64_t raw_payload_offset = 0U;
    std::uint64_t raw_payload_size = 0U;
    Guid compressed_data_guid{};
    std::uint64_t compressed_data_guid_offset = 0U;
    bool has_streamed_platform_data = false;
    StreamedAudioPlatformData streamed_platform_data;
    std::uint64_t streamed_platform_data_offset = 0U;
    std::uint64_t streamed_platform_data_size = 0U;
    std::uint64_t streamed_chunk_count = 0U;
    std::size_t consumed = 0U;
};

/** Description of the full USoundWave native sequence to encode. */
struct SoundWaveSequenceWrite {
    std::uint32_t flags = 0U;
    bool has_legacy_compression_name = false;
    NameRef legacy_compression_name{};
    std::span<const SoundWaveCuePoint> cue_points;
    std::span<const FormatContainerWriteEntry> cooked_formats;
    bool has_raw_payload = false;
    SoundWaveRawEditorPayloadWrite raw_payload;
    Guid compressed_data_guid{};
    bool has_streamed_platform_data = false;
    StreamedAudioPlatformDataWrite streamed_platform_data;
};

/** Decodes the full documented USoundWave native field sequence after Super. */
ValueResult<SoundWaveSequence> decode_sound_wave_sequence(
    bool swapped, std::span<const std::uint8_t> bytes, const SoundWaveSequenceOptions& options,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Validates the full USoundWave sequence without retaining variable-length contents. */
ValueResult<SoundWaveSequence> scan_sound_wave_sequence(
    bool swapped, std::span<const std::uint8_t> bytes, const SoundWaveSequenceOptions& options,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the full documented USoundWave native field sequence after Super. */
ValueResult<std::vector<std::uint8_t>> encode_sound_wave_sequence(
    bool swapped, const SoundWaveSequenceWrite& sequence, const SoundWaveSequenceOptions& options,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/**
 * Decodes UEnhancedInputUserSettings SaveVersion and clean profile headers.
 *
 * Non-empty DirtyMappings and legacy pre-ConvertProfileIdFromTagToString
 * headers are outside pinned field widths and fail closed.
 */
struct EnhancedInputSettingsHeader {
    std::string profile_identifier_string;
    std::string class_path;
    std::string object_path;
};

/** Decoded UEnhancedInputUserSettings version/header prefix; profile UObject data stays opaque. */
struct EnhancedInputSettingsPrefix {
    std::int32_t save_version = 0;
    std::vector<EnhancedInputSettingsHeader> headers;
    std::uint64_t opaque_profile_data_offset = 0U;
    std::uint64_t opaque_profile_data_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes SaveVersion and modern clean header records. */
ValueResult<EnhancedInputSettingsPrefix> decode_enhanced_input_settings_prefix(
    bool swapped, std::span<const std::uint8_t> bytes, std::int32_t current_save_version,
    bool legacy_save_version, bool has_dirty_mappings, const ParseLimits& limits = ParseLimits{},
    const char* section = "audio-umg-conformance");

/** Encodes SaveVersion and modern clean header records. */
ValueResult<std::vector<std::uint8_t>> encode_enhanced_input_settings_prefix(
    bool swapped, const EnhancedInputSettingsPrefix& prefix, bool has_dirty_mappings,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Decodes the exact FString "ObjectEnd" per-profile terminator at the span start. */
ValueResult<std::size_t>
decode_enhanced_input_object_end_terminator(bool swapped, std::span<const std::uint8_t> bytes,
                                            const ParseLimits& limits = ParseLimits{},
                                            const char* section = "audio-umg-conformance");

/** Encodes the exact FString "ObjectEnd" per-profile terminator. */
ValueResult<std::vector<std::uint8_t>>
encode_enhanced_input_object_end_terminator(bool swapped,
                                            const char* section = "audio-umg-conformance");

/** Logical FEnhancedActionKeyMapping field contract (tagged USTRUCT, no native payload). */
struct EnhancedActionKeyMappingShape {
    bool has_tagged_properties = true;
    bool triggers_and_modifiers_instanced_arrays = true;
    bool has_action_object_reference = true;
    bool has_f_key = true;
    bool has_setting_behavior = true;
    bool has_player_mappable_key_settings = true;
    bool has_native_payload = false;
    bool should_be_ignored_serialized = false;
    bool always_tick_trigger_persisted = false;
};

/** Returns the documented Enhanced Input mapping/action shape contract. */
EnhancedActionKeyMappingShape enhanced_action_key_mapping_shape() noexcept;

/** Logical UMG native-schema contract (tagged/Blueprint-governed fields, no native payload). */
struct UmgNativeSchemaShape {
    bool widget_bgc_legacy_named_slots_gate = true;
    bool widget_bgc_has_native_fields = false;
    bool widget_blueprint_has_native_payload = false;
    bool widget_tree_has_native_override = false;
    bool widget_or_panel_slot_has_native_override = false;
    bool uses_blueprint_instanced_graph_and_delegate_serialization = true;
};

/** Returns the documented UMG native-schema contract. */
UmgNativeSchemaShape umg_native_schema_shape() noexcept;

/** One FSimpleMemberReference record (28 bytes). */
struct SimpleMemberReference {
    std::int32_t member_parent_ref = 0;
    NameRef member_name{};
    Guid member_guid{};
};

/** Decoded UActorComponent UCSModifiedProperties storage. */
struct ActorComponentUcsProperties {
    bool has_storage = false;
    std::vector<SimpleMemberReference> properties;
    std::size_t consumed = 0U;
};

/** Decodes the FortniteRelease >= 4 UCSModifiedProperties array (legacy gate consumes zero bytes).
 */
ValueResult<ActorComponentUcsProperties> decode_actor_component_ucs_properties(
    bool swapped, std::span<const std::uint8_t> bytes, bool sparse_storage_gate,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the UActorComponent UCSModifiedProperties array. */
ValueResult<std::vector<std::uint8_t>> encode_actor_component_ucs_properties(
    bool swapped, const ActorComponentUcsProperties& properties, bool sparse_storage_gate,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Decoded AActor PIE-duplicate owned component array branch. */
struct ActorPieDuplicateComponents {
    bool active = false;
    std::vector<std::int32_t> component_refs;
    std::size_t consumed = 0U;
};

/** Decodes the PPF_DuplicateForPIE pre-Super owned component array (absent when flag clear). */
ValueResult<ActorPieDuplicateComponents> decode_actor_pie_duplicate_components(
    bool swapped, std::span<const std::uint8_t> bytes, bool duplicate_for_pie,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the PPF_DuplicateForPIE pre-Super owned component array. */
ValueResult<std::vector<std::uint8_t>> encode_actor_pie_duplicate_components(
    bool swapped, const ActorPieDuplicateComponents& components, bool duplicate_for_pie,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Decoded UInstancedSkinnedMeshComponent native bool prefix. */
struct InstancedSkinnedMeshPrefix {
    bool cooked = false;
    bool has_skip_serialization_properties_data = false;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes bCooked and bHasSkipSerializationPropertiesData; per-instance arrays stay opaque. */
ValueResult<InstancedSkinnedMeshPrefix>
decode_instanced_skinned_mesh_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section = "audio-umg-conformance");

/** Encodes the UInstancedSkinnedMeshComponent bool prefix plus opaque tail. */
ValueResult<std::vector<std::uint8_t>>
encode_instanced_skinned_mesh_prefix(bool swapped, const InstancedSkinnedMeshPrefix& prefix,
                                     std::span<const std::uint8_t> opaque_tail,
                                     const char* section = "audio-umg-conformance");

/** ECurveTableMode wire values. */
enum class CurveTableMode : std::uint8_t {
    empty = 0,
    simple_curves = 1,
    rich_curves = 2,
};

/** Decoded UCurveTable prefix; row curve payloads remain opaque. */
struct CurveTablePrefix {
    std::int32_t num_rows = 0;
    CurveTableMode mode = CurveTableMode::empty;
    bool mode_byte_present = false;
    bool legacy_mode_inferred = false;
    std::uint64_t rows_offset = 0U;
    std::uint64_t rows_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes NumRows and optional CurveTableMode byte; rows remain opaque bytes. */
ValueResult<CurveTablePrefix> decode_curve_table_prefix(
    bool swapped, std::span<const std::uint8_t> bytes, bool shrink_curve_table_size_gate,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes NumRows and optional CurveTableMode byte. */
ValueResult<std::vector<std::uint8_t>>
encode_curve_table_prefix(bool swapped, const CurveTablePrefix& prefix,
                          bool shrink_curve_table_size_gate,
                          const char* section = "audio-umg-conformance");

/** Decoded URecastNavMeshDataChunk outer size frame; tile bytes stay opaque. */
struct RecastNavMeshDataChunkFrame {
    std::int32_t nav_mesh_version = 0;
    std::int64_t size_bytes = 0;
    std::uint64_t payload_offset = 0U;
    std::uint64_t payload_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes NavMeshVersion and int64 size frame; payload bytes stay opaque. */
ValueResult<RecastNavMeshDataChunkFrame>
decode_recast_nav_mesh_data_chunk_frame(bool swapped, std::span<const std::uint8_t> bytes,
                                        const ParseLimits& limits = ParseLimits{},
                                        const char* section = "audio-umg-conformance");

/** Encodes NavMeshVersion and computed int64 size frame plus opaque payload. */
ValueResult<std::vector<std::uint8_t>> encode_recast_nav_mesh_data_chunk_frame(
    bool swapped, std::int32_t nav_mesh_version, std::span<const std::uint8_t> payload,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Decoded ARecastNavMesh outer size frame; recast payload stays opaque. */
struct RecastNavMeshFrame {
    std::uint32_t nav_mesh_version = 0U;
    std::uint32_t size_bytes = 0U;
    std::uint64_t payload_offset = 0U;
    std::uint64_t payload_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes uint32 NavMeshVersion and uint32 size frame. */
ValueResult<RecastNavMeshFrame>
decode_recast_nav_mesh_frame(bool swapped, std::span<const std::uint8_t> bytes,
                             const ParseLimits& limits = ParseLimits{},
                             const char* section = "audio-umg-conformance");

/** Encodes uint32 NavMeshVersion and computed uint32 size frame plus opaque payload. */
ValueResult<std::vector<std::uint8_t>> encode_recast_nav_mesh_frame(
    bool swapped, std::uint32_t nav_mesh_version, std::span<const std::uint8_t> payload,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Decoded ULandscapeHeightfieldCollisionComponent modern cooked tail. */
struct LandscapeHeightfieldCollisionTail {
    bool cooked = false;
    bool has_bulk = false;
    BulkRecordInfo bulk;
    bool has_inline_payload = false;
    std::uint64_t inline_payload_offset = 0U;
    std::uint64_t inline_payload_size = 0U;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes the modern bCooked + cooked bulk / opaque editor tail branch. */
ValueResult<LandscapeHeightfieldCollisionTail> decode_landscape_heightfield_collision_tail(
    bool swapped, std::span<const std::uint8_t> bytes, bool old_ue4_collision_gate,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the modern bCooked + cooked bulk / opaque editor tail branch. */
ValueResult<std::vector<std::uint8_t>> encode_landscape_heightfield_collision_tail(
    bool swapped, const LandscapeHeightfieldCollisionTail& tail,
    std::span<const std::uint8_t> inline_payload, std::span<const std::uint8_t> opaque_tail,
    bool old_ue4_collision_gate, const ParseLimits& limits = ParseLimits{},
    const char* section = "audio-umg-conformance");

/** Decoded UFontFace cooked prefix. */
struct FontFaceCookedPrefix {
    bool has_cooked_bool = false;
    bool cooked = false;
    bool has_source_filename = false;
    FString source_filename = FString::empty();
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes the UE5Main >= AddedCookedBoolFontFaceAssets bCooked/source-filename branch. */
ValueResult<FontFaceCookedPrefix> decode_font_face_cooked_prefix(
    bool swapped, std::span<const std::uint8_t> bytes, bool added_cooked_bool_gate,
    const ParseLimits& limits = ParseLimits{}, const char* section = "audio-umg-conformance");

/** Encodes the UFontFace bCooked/source-filename prefix plus opaque tail. */
ValueResult<std::vector<std::uint8_t>> encode_font_face_cooked_prefix(
    bool swapped, const FontFaceCookedPrefix& prefix, std::span<const std::uint8_t> opaque_tail,
    bool added_cooked_bool_gate, const ParseLimits& limits = ParseLimits{},
    const char* section = "audio-umg-conformance");

/** Decoded UFbxSceneImportData FString wrapper branch. */
struct FbxSceneImportRecord {
    bool has_json_string = false;
    bool has_scene_info = false;
    FbxSceneImportData data;
    std::size_t consumed = 0U;
};

/** Decodes the editor-only FString-wrapped UFbxSceneImportData JSON record. */
ValueResult<FbxSceneImportRecord>
decode_fbx_scene_import_record(bool swapped, std::span<const std::uint8_t> bytes,
                               bool editor_data_present, bool editor_filtered,
                               const ParseLimits& limits = ParseLimits{},
                               const char* section = "audio-umg-conformance");

/** Encodes the editor-only FString-wrapped UFbxSceneImportData JSON record. */
ValueResult<std::vector<std::uint8_t>>
encode_fbx_scene_import_record(bool swapped, const FbxSceneImportRecord& record,
                               bool editor_data_present, bool editor_filtered,
                               const ParseLimits& limits = ParseLimits{},
                               const char* section = "audio-umg-conformance");

} // namespace libuasset

#include <libuasset/advanced/assets/audio_assets.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::BinaryReader;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for dedicated audio asset inspection. */
constexpr const char* kAudioSection = "audio-assets";
/** Bit 0 marks cooked USoundWave data. */
constexpr std::uint32_t kSoundWaveFlagCooked = 0x00000001U;
/** Bit 1 marks presence of an owner loading behavior. */
constexpr std::uint32_t kSoundWaveFlagOwnerLoading = 0x00000002U;
/** Shift of the 3-bit LoadingBehavior field. */
constexpr unsigned kSoundWaveLoadingShift = 2U;
/** Mask of the 3-bit LoadingBehavior field. */
constexpr std::uint32_t kSoundWaveLoadingMask = 0x00000007U;
/** Mask of documented USoundWave flag bits 0 through 4. */
constexpr std::uint32_t kSoundWaveKnownFlagsMask = 0x0000001FU;
/** Serialized FGuid byte size. */
constexpr std::uint64_t kGuidSize = 16U;

} // namespace

uasset_status uasset_sound_wave_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_legacy_compression_name,
                                              uasset_sound_wave_native_info* out,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input bytes and outputs are required", kAudioSection);
            }
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped != 0U);
            std::uint32_t flags = 0U;
            libuasset::Status status = reader.read_u32(flags);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "USoundWave Flags is truncated", kAudioSection);
            }
            uasset_sound_wave_native_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.flags = flags;
            result.is_cooked = (flags & kSoundWaveFlagCooked) != 0U ? 1U : 0U;
            result.has_owner_loading_behavior =
                (flags & kSoundWaveFlagOwnerLoading) != 0U ? 1U : 0U;
            result.loading_behavior = static_cast<std::uint8_t>((flags >> kSoundWaveLoadingShift) &
                                                                kSoundWaveLoadingMask);
            result.unknown_flags = flags & ~kSoundWaveKnownFlagsMask;
            result.has_unknown_flags = result.unknown_flags != 0U ? 1U : 0U;
            if (has_legacy_compression_name != 0U) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "USoundWave legacy compression FName is truncated",
                                        kAudioSection);
                }
                result.has_legacy_compression_name = 1U;
                result.legacy_compression_index = name.index;
                result.legacy_compression_number = name.number;
            }
            const std::uint64_t cue_points_offset = reader.position();
            const std::uint64_t input_size = static_cast<std::uint64_t>(size);
            if (input_size < cue_points_offset || input_size - cue_points_offset < kGuidSize) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "USoundWave native tail is shorter than CompressedDataGuid",
                                    kAudioSection);
            }
            const std::uint64_t guid_offset = input_size - kGuidSize;
            status = reader.seek(guid_offset);
            if (!status) {
                return set_error(error, status.error());
            }
            libuasset::Guid guid;
            status = reader.read_guid(guid);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "USoundWave CompressedDataGuid is truncated", kAudioSection);
            }
            result.cue_points_offset = cue_points_offset;
            result.opaque_payload_size = guid_offset - cue_points_offset;
            result.has_opaque_payload = result.opaque_payload_size != 0U ? 1U : 0U;
            result.compressed_data_guid_offset = guid_offset;
            result.compressed_data_guid_words[0] = guid.a;
            result.compressed_data_guid_words[1] = guid.b;
            result.compressed_data_guid_words[2] = guid.c;
            result.compressed_data_guid_words[3] = guid.d;
            *out = result;
            *out_consumed = size;
            return UASSET_OK;
        },
        kAudioSection, "Unexpected USoundWave native decode failure");
}

uasset_status uasset_sound_wave_validate_uncooked(const uasset_sound_wave_native_info* info,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "SoundWave info is required", kAudioSection);
            }
            if (info->is_cooked != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                                    "Cooked USoundWave native data is outside uncooked scope",
                                    kAudioSection);
            }
            return UASSET_OK;
        },
        kAudioSection, "Unexpected USoundWave uncooked validation failure");
}

uasset_status uasset_sound_cue_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_strip_and_graph_gate,
                                             uasset_sound_cue_native_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input bytes and outputs are required", kAudioSection);
            }
            uasset_sound_cue_prefix_info prefix;
            std::memset(&prefix, 0, sizeof(prefix));
            size_t consumed = 0U;
            const uasset_status status = uasset_sound_cue_prefix_decode(
                swapped, data, size, has_strip_and_graph_gate, &prefix, &consumed, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_sound_cue_native_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_strip_and_graph = prefix.has_strip_and_graph;
            result.global_strip_flags = prefix.global_strip_flags;
            result.class_strip_flags = prefix.class_strip_flags;
            result.sound_cue_graph_ref = prefix.sound_cue_graph_ref;
            result.opaque_tail_offset = static_cast<std::uint64_t>(consumed);
            result.opaque_tail_size = static_cast<std::uint64_t>(size - consumed);
            result.has_opaque_tail = result.opaque_tail_size != 0U ? 1U : 0U;
            *out = result;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        kAudioSection, "Unexpected sound cue native decode failure");
}

uasset_status uasset_audio_asset_classify(const char* class_path,
                                          uasset_audio_asset_composition* out,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", kAudioSection);
            }
            uasset_asset_class_info base;
            std::memset(&base, 0, sizeof(base));
            const uasset_status status = uasset_asset_classify_class_path(class_path, &base, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (base.family != UASSET_ASSET_FAMILY_SOUND_WAVE &&
                base.family != UASSET_ASSET_FAMILY_SOUND_CUE &&
                base.family != UASSET_ASSET_FAMILY_SOUND_BASE) {
                return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         libuasset::ErrorCategory::unsupported_operation,
                                         "Class is not a documented audio asset type",
                                         kAudioSection);
            }
            uasset_audio_asset_composition result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.family = base.family;
            result.has_native_prefix = base.has_native_prefix;
            result.has_tagged_properties = base.has_tagged_properties;
            result.reject_if_cooked = base.reject_if_cooked;
            if (base.family == UASSET_ASSET_FAMILY_SOUND_WAVE) {
                result.has_cue_points_boundary = 1U;
                result.has_editor_bulk_payload = 1U;
                result.has_compressed_data_guid = 1U;
            } else if (base.family == UASSET_ASSET_FAMILY_SOUND_CUE) {
                result.requires_sound_cue_gate = 1U;
            }
            *out = result;
            return UASSET_OK;
        },
        kAudioSection, "Unexpected audio asset classification failure");
}

uasset_status uasset_package_inspect_audio_export(const uasset_package* package,
                                                  uint32_t export_index,
                                                  uint8_t has_legacy_compression_name,
                                                  uint8_t has_sound_cue_strip_and_graph,
                                                  uasset_audio_export_inspection* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", kAudioSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", kAudioSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_audio_asset_composition composition;
            std::memset(&composition, 0, sizeof(composition));
            const uasset_status classify_status =
                uasset_audio_asset_classify(class_path->c_str(), &composition, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", kAudioSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            const std::uint32_t property_count = uasset_tagged_property_list_count(list);
            uasset_tagged_property_list_release(list);
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Audio native tail offset exceeds export payload",
                                    kAudioSection);
            }
            uasset_audio_export_inspection result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.family = composition.family;
            result.has_tagged_properties = 1U;
            result.tagged_property_count = property_count;
            result.tagged_stream_offset = frame.stream.offset;
            result.tagged_stream_length = frame.stream.length;
            result.native_tail_offset = frame.native_tail_offset;
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            result.native_tail_size = static_cast<std::uint64_t>(tail.size());
            result.has_native_tail = tail.empty() ? 0U : 1U;
            if (composition.family == UASSET_ASSET_FAMILY_SOUND_WAVE) {
                size_t consumed = 0U;
                const uasset_status decode_status = uasset_sound_wave_native_decode(
                    source.byte_swapped ? 1U : 0U, tail.data(), tail.size(),
                    has_legacy_compression_name, &result.sound_wave, &consumed, error);
                if (decode_status != UASSET_OK) {
                    return decode_status;
                }
                result.has_sound_wave_native = 1U;
            } else if (composition.family == UASSET_ASSET_FAMILY_SOUND_CUE) {
                size_t consumed = 0U;
                const uasset_status decode_status = uasset_sound_cue_native_decode(
                    source.byte_swapped ? 1U : 0U, tail.data(), tail.size(),
                    has_sound_cue_strip_and_graph, &result.sound_cue, &consumed, error);
                if (decode_status != UASSET_OK) {
                    return decode_status;
                }
                result.has_sound_cue_native = 1U;
            } else if (composition.family == UASSET_ASSET_FAMILY_SOUND_BASE && !tail.empty()) {
                result.has_unexpected_native_tail = 1U;
            }
            *out = result;
            return UASSET_OK;
        },
        kAudioSection, "Unexpected package audio export inspection failure");
}

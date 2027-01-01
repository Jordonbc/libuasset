// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_assets.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_wire_codecs.h"
#include "assets/audio_umg_input_conformance.h"
#include "package/package_tables.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "audio-export-write";
constexpr std::uint32_t GCookedFlag = 0x00000001U;

/** Validates the SoundWave descriptor fields and composes its native tail. */
uasset_status encode_sound_wave(const uasset_package* package,
                                const uasset_sound_wave_export_write_desc& desc,
                                std::uint8_t** out_data, std::size_t* out_size,
                                uasset_error* error) {
    if (desc.struct_size != sizeof(uasset_sound_wave_export_write_desc) ||
        desc.has_legacy_compression_name > 1U || desc.is_class_default_object > 1U ||
        desc.has_lazy_guid > 1U || desc.reserved != 0U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid SoundWave payload descriptor size, flags or padding",
                            GSection);
    }
    if ((desc.flags & GCookedFlag) != 0U) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                            "Cooked USoundWave native data is outside uncooked scope", GSection);
    }
    if (desc.has_legacy_compression_name == 0U &&
        (desc.legacy_compression_name.index != 0 || desc.legacy_compression_name.number != 0)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Legacy compression FName supplied while the gate is clear", GSection);
    }
    const NameRef legacy{desc.legacy_compression_name.index, desc.legacy_compression_name.number};
    if (desc.has_legacy_compression_name != 0U &&
        !package->package.names.validate_reference(legacy, package->package.limits)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Legacy compression FName is outside the name table", GSection);
    }
    if (desc.opaque_payload_size != 0U && desc.opaque_payload == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "SoundWave opaque payload bytes are missing", GSection);
    }
    const uasset_status marker = validate_lazy_marker_fields(
        desc.is_class_default_object, desc.has_lazy_guid, desc.lazy_guid_words, error);
    if (marker != UASSET_OK)
        return marker;
    const VersionView versions(package->package.summary.versions,
                               package->package.summary.custom_versions);
    const AudioUmgInputGates gates = audio_umg_input_gates_from_versions(versions);
    asset_wire::SoundWaveNativeWriteDesc translated;
    translated.flags = desc.flags;
    translated.has_legacy_compression_name = desc.has_legacy_compression_name != 0U;
    translated.use_editor_bulk_data = gates.sound_wave_editor_bulk_data;
    translated.legacy_compression_name = legacy;
    for (std::size_t word = 0U; word < 4U; ++word) {
        translated.compressed_data_guid_words[word] = desc.compressed_data_guid_words[word];
    }
    if (desc.opaque_payload_size != 0U) {
        translated.opaque_payload =
            std::span<const std::uint8_t>(desc.opaque_payload, desc.opaque_payload_size);
    }
    const ValueResult<std::vector<std::uint8_t>> tail = asset_wire::encode_sound_wave_native_tail(
        package->package.byte_swapped, translated, GSection);
    if (!tail)
        return set_error(error, tail.error());
    const bool include_marker = desc.is_class_default_object == 0U;
    return compose_asset_object_payload(package, desc.stream, include_marker,
                                        desc.has_lazy_guid != 0U, desc.lazy_guid_words, nullptr, 0U,
                                        tail->data(), tail->size(), out_data, out_size, error);
}

/** Validates the SoundCue descriptor fields and composes its native tail. */
uasset_status encode_sound_cue(const uasset_package* package,
                               const uasset_sound_cue_export_write_desc& desc,
                               std::uint8_t** out_data, std::size_t* out_size,
                               uasset_error* error) {
    bool reserved_zero = true;
    for (std::uint8_t byte : desc.reserved) {
        if (byte != 0U)
            reserved_zero = false;
    }
    if (desc.struct_size != sizeof(uasset_sound_cue_export_write_desc) || !reserved_zero ||
        desc.has_strip_and_graph_gate > 1U || desc.is_class_default_object > 1U ||
        desc.has_lazy_guid > 1U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid SoundCue payload descriptor size, flags or padding", GSection);
    }
    if (desc.has_strip_and_graph_gate == 0U && desc.sound_cue_graph_ref != 0) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "SoundCueGraph reference supplied while the gate is clear", GSection);
    }
    if (desc.opaque_tail_size != 0U && desc.opaque_tail == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "SoundCue opaque tail bytes are missing", GSection);
    }
    const uasset_status marker = validate_lazy_marker_fields(
        desc.is_class_default_object, desc.has_lazy_guid, desc.lazy_guid_words, error);
    if (marker != UASSET_OK)
        return marker;
    asset_wire::SoundCueNativeWriteDesc translated;
    translated.global_strip_flags = desc.global_strip_flags;
    translated.class_strip_flags = desc.class_strip_flags;
    translated.has_strip_and_graph_gate = desc.has_strip_and_graph_gate != 0U;
    translated.sound_cue_graph_ref = desc.sound_cue_graph_ref;
    if (desc.opaque_tail_size != 0U) {
        translated.opaque_tail =
            std::span<const std::uint8_t>(desc.opaque_tail, desc.opaque_tail_size);
    }
    const ValueResult<std::vector<std::uint8_t>> tail = asset_wire::encode_sound_cue_native_tail(
        package->package.byte_swapped, translated, GSection);
    if (!tail)
        return set_error(error, tail.error());
    const bool include_marker = desc.is_class_default_object == 0U;
    return compose_asset_object_payload(package, desc.stream, include_marker,
                                        desc.has_lazy_guid != 0U, desc.lazy_guid_words, nullptr, 0U,
                                        tail->data(), tail->size(), out_data, out_size, error);
}

} // namespace

uasset_status uasset_package_encode_sound_wave_export_payload(
    const uasset_package* package, const uasset_sound_wave_export_write_desc* desc,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, SoundWave description and outputs are required",
                                    GSection);
            }
            return encode_sound_wave(package, *desc, out_data, out_size, error);
        },
        GSection, "Unexpected SoundWave export payload encode error");
}

uasset_status uasset_package_encode_sound_cue_export_payload(
    const uasset_package* package, const uasset_sound_cue_export_write_desc* desc,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, SoundCue description and outputs are required",
                                    GSection);
            }
            return encode_sound_cue(package, *desc, out_data, out_size, error);
        },
        GSection, "Unexpected SoundCue export payload encode error");
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/static_mesh_reader.h>

#include <cstdint>
#include <cstring>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "static-mesh";

/** Documented global FStripDataFlags bits from 21 README section 1.1. */
constexpr std::uint8_t GDocumentedGlobalStripMask = 0x07U;
constexpr std::uint8_t GEditorOnlyStripBit = 0x01U;
constexpr std::uint8_t GAudioVisualStripBit = 0x02U;
constexpr std::uint8_t GNeededForCookingStripBit = 0x04U;

/** Fills decoded global strip flag fields from the stored raw byte. */
void classify_strip_flags(std::uint8_t global_flags, std::uint8_t& editor_only,
                          std::uint8_t& audio_visual, std::uint8_t& needed_for_cooking,
                          std::uint8_t& unknown_global, std::uint8_t& has_unknown) noexcept {
    editor_only = (global_flags & GEditorOnlyStripBit) != 0U ? 1U : 0U;
    audio_visual = (global_flags & GAudioVisualStripBit) != 0U ? 1U : 0U;
    needed_for_cooking = (global_flags & GNeededForCookingStripBit) != 0U ? 1U : 0U;
    unknown_global = static_cast<std::uint8_t>(global_flags & ~GDocumentedGlobalStripMask);
    has_unknown = unknown_global != 0U ? 1U : 0U;
}

} // namespace

uasset_status uasset_static_mesh_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint8_t has_nav_collision_ref,
                                               uasset_static_mesh_native_info* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required",
                                    GSection);
            }
            uasset_static_mesh_prefix_info prefix;
            std::memset(&prefix, 0, sizeof(prefix));
            std::size_t consumed = 0U;
            const uasset_status status = uasset_static_mesh_prefix_decode(
                swapped, data, size, has_nav_collision_ref, &prefix, &consumed, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_static_mesh_native_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.global_strip_flags = prefix.global_strip_flags;
            result.class_strip_flags = prefix.class_strip_flags;
            classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                                 result.audio_visual_strip_flag,
                                 result.needed_for_cooking_strip_flag, result.unknown_global_bits,
                                 result.has_unknown_global_bits);
            result.b_cooked = prefix.b_cooked;
            result.has_nav_collision_ref = prefix.has_nav_collision_ref;
            result.body_setup_ref = prefix.body_setup_ref;
            result.nav_collision_ref = prefix.nav_collision_ref;
            for (std::size_t word = 0U; word < 4U; ++word) {
                result.lighting_guid_words[word] = prefix.lighting_guid_words[word];
            }
            result.has_opaque_tail = size > consumed ? 1U : 0U;
            result.prefix_size = static_cast<std::uint64_t>(consumed);
            result.opaque_tail_offset = static_cast<std::uint64_t>(consumed);
            result.opaque_tail_size = static_cast<std::uint64_t>(size - consumed);
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected static mesh native decode failure");
}

uasset_status
uasset_static_mesh_native_validate_uncooked(const uasset_static_mesh_native_info* info,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Info is required",
                                    GSection);
            }
            if (info->opaque_tail_offset != info->prefix_size ||
                (info->has_opaque_tail != 0U) != (info->opaque_tail_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh opaque tail bounds are inconsistent", GSection);
            }
            if (info->b_cooked != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                                    "UStaticMesh bCooked selects cooked render-data scope",
                                    GSection);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected static mesh uncooked validation failure");
}

uasset_status uasset_package_inspect_static_mesh_export(const uasset_package* package,
                                                        uint32_t export_index,
                                                        uint8_t has_nav_collision_ref,
                                                        uasset_static_mesh_export_inspection* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (classification.family != UASSET_ASSET_FAMILY_STATIC_MESH) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a documented UStaticMesh", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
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
                                    "Static mesh native tail offset exceeds export payload",
                                    GSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            uasset_static_mesh_native_info native;
            std::memset(&native, 0, sizeof(native));
            const uasset_status decode_status = uasset_static_mesh_native_decode(
                source.byte_swapped ? 1U : 0U, tail.data(), tail.size(), has_nav_collision_ref,
                &native, error);
            if (decode_status != UASSET_OK) {
                return decode_status;
            }
            uasset_static_mesh_export_inspection result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.family = classification.family;
            result.has_property_frame = 1U;
            result.has_static_mesh_prefix = 1U;
            result.has_opaque_native_tail = native.has_opaque_tail;
            result.global_strip_flags = native.global_strip_flags;
            result.class_strip_flags = native.class_strip_flags;
            result.editor_only_strip_flag = native.editor_only_strip_flag;
            result.audio_visual_strip_flag = native.audio_visual_strip_flag;
            result.needed_for_cooking_strip_flag = native.needed_for_cooking_strip_flag;
            result.unknown_global_bits = native.unknown_global_bits;
            result.has_unknown_global_bits = native.has_unknown_global_bits;
            result.b_cooked = native.b_cooked;
            result.has_nav_collision_ref = native.has_nav_collision_ref;
            result.body_setup_ref = native.body_setup_ref;
            result.nav_collision_ref = native.nav_collision_ref;
            for (std::size_t word = 0U; word < 4U; ++word) {
                result.lighting_guid_words[word] = native.lighting_guid_words[word];
            }
            result.tagged_property_count = property_count;
            result.payload_size = payload.size();
            result.tagged_stream_offset = frame.stream.offset;
            result.tagged_stream_length = frame.stream.length;
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = tail.size();
            result.prefix_consumed_size = native.prefix_size;
            result.opaque_tail_offset = frame.native_tail_offset + native.opaque_tail_offset;
            result.opaque_tail_size = native.opaque_tail_size;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected static mesh export inspection failure");
}

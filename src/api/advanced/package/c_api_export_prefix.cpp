// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/export_prefix.h>

#include <cstdint>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_export_metadata.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/properties.h"

namespace {

using libuasset::ExportEntry;
using libuasset::Package;
using libuasset::Status;
using libuasset::TaggedPropertyStream;
using libuasset::ValueResult;

constexpr const char* GSection = "export-prefix";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::size_t GGuidWordCount = 4U;

/** Fills fields shared by modern and legacy frame records. */
void fill_common(const Package& package, const ExportEntry& entry, std::uint32_t export_index,
                 std::span<const std::uint8_t> payload, const TaggedPropertyStream& parsed,
                 uasset_export_prefix_info& info) {
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.export_index = export_index;
    info.class_index = entry.class_index;
    info.tag_count = static_cast<std::uint32_t>(parsed.properties.size() - 1U);
    info.payload_size = static_cast<std::uint64_t>(payload.size());
    info.prefix_offset = 0U;
    info.terminator_offset = info.script_offset + parsed.terminator_offset;
    info.terminator_size = parsed.consumed_size - parsed.terminator_offset;
    info.byte_swapped = package.byte_swapped ? 1U : 0U;
    info.has_root_class_control = parsed.has_root_class_control ? 1U : 0U;
    info.root_control_mask = parsed.root_control_mask;
    info.has_root_overridden_operation = parsed.root_has_overridden_operation ? 1U : 0U;
    info.root_overridden_property_operation = parsed.root_overridden_operation;
    if (parsed.has_root_class_control) {
        info.root_control_offset = info.script_offset;
        info.root_control_size = parsed.root_has_overridden_operation ? 2U : 1U;
    }
}

/** Fills the marker and native tail fields after a validated marker read. */
void fill_marker(std::uint64_t marker_offset, const libuasset::LazyObjectMarker& marker,
                 std::size_t payload_size, uasset_export_prefix_info& info) {
    info.marker_offset = marker_offset;
    info.marker_size = marker.end_offset - marker_offset;
    info.has_lazy_marker = 1U;
    info.has_lazy_guid = marker.has_guid ? 1U : 0U;
    for (std::size_t index = 0U; index < GGuidWordCount; ++index) {
        info.lazy_guid_words[index] = marker.words[index];
    }
    info.native_tail_offset = marker.end_offset;
    info.native_tail_size = payload_size - marker.end_offset;
}

/** Builds a modern UE5 >= 1010 frame located by stored script offsets. */
uasset_status detect_modern(const Package& source, const ExportEntry& entry,
                            std::uint32_t export_index, std::span<const std::uint8_t> payload,
                            uasset_export_prefix_info& result, uasset_error* error) {
    if (entry.class_index == 0 ||
        (entry.class_index < 0 &&
         libuasset::is_exact_core_uobject_class(source, entry.class_index, "Class"))) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_UNSUPPORTED_OPERATION,
            "Exact UClass exports have no tagged script-property prefix", GSection);
    }
    if (!entry.has_script_offsets) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_UNSUPPORTED_OPERATION,
            "Modern export has no authoritative script serialization offsets", GSection);
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start == 0 && end == 0) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_UNSUPPORTED_OPERATION,
            "Export has no authoritative tagged script range", GSection);
    }
    if (start < 0 || end <= start || static_cast<std::uint64_t>(end) > payload.size()) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_MALFORMED_PROPERTY,
            "Export script offsets do not define a valid nonempty payload range", GSection);
    }
    const std::span<const std::uint8_t> script_bytes =
        payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
    ValueResult<TaggedPropertyStream> parsed =
        libuasset::parse_terminated_script_stream(source, script_bytes);
    if (!parsed) {
        return libuasset::c_api_detail::set_error(error, parsed.error());
    }
    if (parsed->consumed_size != script_bytes.size()) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_MALFORMED_PROPERTY,
            "Tagged script stream does not end at its exact stored range", GSection);
    }
    result.framing = UASSET_EXPORT_PREFIX_FRAMING_MODERN_OFFSETS;
    result.script_offset = static_cast<std::uint64_t>(start);
    result.script_size = parsed->consumed_size;
    result.prefix_size = static_cast<std::uint64_t>(start);
    fill_common(source, entry, export_index, payload, *parsed, result);
    const bool is_cdo = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
    result.is_class_default_object = is_cdo ? 1U : 0U;
    if (is_cdo) {
        result.marker_offset = 0U;
        result.marker_size = 0U;
        result.has_lazy_marker = 0U;
        result.has_lazy_guid = 0U;
        result.native_tail_offset = static_cast<std::uint64_t>(end);
        result.native_tail_size = payload.size() - static_cast<std::uint64_t>(end);
        return UASSET_OK;
    }
    const ValueResult<libuasset::LazyObjectMarker> marker = libuasset::read_lazy_object_marker(
        payload, static_cast<std::uint64_t>(end), source.byte_swapped);
    if (!marker) {
        return libuasset::c_api_detail::set_error(error, marker.error());
    }
    fill_marker(static_cast<std::uint64_t>(end), *marker, payload.size(), result);
    return UASSET_OK;
}

/** Builds a UE5 1000..1009 exact legacy CoreUObject.Object frame. */
uasset_status detect_legacy_exact_object(const Package& source, const ExportEntry& entry,
                                         std::uint32_t export_index,
                                         std::span<const std::uint8_t> payload,
                                         uasset_export_prefix_info& result, uasset_error* error) {
    const bool is_cdo = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
    if (is_cdo || entry.has_script_offsets || entry.script_serialization_start_offset != 0 ||
        entry.script_serialization_end_offset != 0 ||
        !libuasset::is_exact_core_uobject_class(source, entry.class_index, "Object")) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_UNSUPPORTED_OPERATION,
            "Legacy tagged prefix requires a proven exact CoreUObject.Object frame; unknown or "
            "derived legacy wrappers are not scanned",
            GSection);
    }
    ValueResult<TaggedPropertyStream> parsed =
        libuasset::parse_terminated_script_stream(source, payload);
    if (!parsed) {
        return libuasset::c_api_detail::set_error(error, parsed.error());
    }
    result.framing = UASSET_EXPORT_PREFIX_FRAMING_LEGACY_EXACT_UOBJECT;
    result.script_offset = 0U;
    result.script_size = parsed->consumed_size;
    result.prefix_size = 0U;
    fill_common(source, entry, export_index, payload, *parsed, result);
    result.is_class_default_object = 0U;
    const ValueResult<libuasset::LazyObjectMarker> marker =
        libuasset::read_lazy_object_marker(payload, parsed->consumed_size, source.byte_swapped);
    if (!marker) {
        return libuasset::c_api_detail::set_error(error, marker.error());
    }
    if (marker->end_offset != payload.size()) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_MALFORMED_PROPERTY,
            "Unexpected bytes after the exact legacy UObject annotation", GSection);
    }
    fill_marker(parsed->consumed_size, *marker, payload.size(), result);
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_detect_export_property_prefix(const uasset_package* package,
                                                           std::uint32_t export_index,
                                                           uasset_export_prefix_info* out_info,
                                                           uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package and prefix info output are required", GSection);
            }
            const Package& source = package->package;
            const std::vector<ExportEntry>& exports = source.exports.entries();
            if (export_index >= exports.size()) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range", GSection);
            }
            const ExportEntry& entry = exports[export_index];
            const libuasset::PackageIndexClassification class_ref =
                libuasset::classify_package_index(
                    entry.class_index, static_cast<std::int32_t>(exports.size()),
                    static_cast<std::int32_t>(source.imports.entries().size()));
            if (!class_ref.valid) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_MALFORMED_STRUCTURE,
                    "Export ClassIndex is outside the package tables", GSection);
            }
            if (!source.summary.versions.ue5_at_least(libuasset::ue5_version::kInitial)) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export prefix detection requires a supported UE5 package", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                                             "Export payload is unavailable",
                                                             GSection);
            }
            uasset_export_prefix_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            const uasset_status status =
                source.summary.versions.ue5_at_least(
                    libuasset::ue5_version::kScriptSerializationOffset)
                    ? detect_modern(source, entry, export_index, payload, result, error)
                    : detect_legacy_exact_object(source, entry, export_index, payload, result,
                                                 error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected export property prefix detection failure");
}

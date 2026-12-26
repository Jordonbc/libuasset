#include <libuasset/advanced/package/export_prefix.h>

#include <cstdint>
#include <cstring>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/properties.h"

namespace {

using libuasset::BinaryReader;
using libuasset::Diagnostics;
using libuasset::ErrorCategory;
using libuasset::ExportEntry;
using libuasset::Guid;
using libuasset::Package;
using libuasset::Status;
using libuasset::TaggedPropertyStream;
using libuasset::ValueResult;
using libuasset::VersionView;

constexpr const char* GSection = "export-prefix";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::size_t GGuidWordCount = 4U;

/** Builds a malformed-property framing error. */
libuasset::Error malformed(const char* message, std::uint64_t offset = 0U) {
    return libuasset::make_error(ErrorCategory::malformed_property, message, GSection, offset);
}

/** Reads and validates a lazy-object GUID marker at a payload offset. */
Status read_lazy_marker(std::span<const std::uint8_t> payload, std::uint64_t offset, bool swapped,
                        std::uint64_t& out_end, bool& out_has_guid,
                        std::uint32_t (&out_words)[GGuidWordCount]) {
    if (offset > payload.size()) {
        return std::unexpected(malformed("Lazy GUID marker starts beyond export payload", offset));
    }
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(offset)), swapped);
    bool present = false;
    const Status marker = reader.read_bool32(present);
    if (!marker) {
        return std::unexpected(malformed("Missing or invalid 32-bit lazy GUID marker", offset));
    }
    if (present) {
        Guid guid{};
        if (!reader.read_guid(guid)) {
            return std::unexpected(malformed("Truncated lazy GUID annotation", offset + 4U));
        }
        if (guid == Guid{}) {
            return std::unexpected(malformed("Lazy GUID annotation is zero", offset + 4U));
        }
        out_words[0] = guid.a;
        out_words[1] = guid.b;
        out_words[2] = guid.c;
        out_words[3] = guid.d;
    }
    out_has_guid = present;
    out_end = offset + reader.position();
    return {};
}

/** Parses one tagged script stream and requires its None terminator. */
ValueResult<TaggedPropertyStream> parse_script(const Package& package,
                                               std::span<const std::uint8_t> script_bytes) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = libuasset::parse_tagged_property_stream(
        script_bytes, true, versions, package.names, package.limits, diagnostics,
        package.byte_swapped, false);
    if (!parsed) {
        return parsed;
    }
    if (parsed->properties.empty() || !parsed->properties.back().terminator ||
        parsed->terminator_offset > parsed->consumed_size) {
        return std::unexpected(malformed("Tagged script stream has no terminating None"));
    }
    return parsed;
}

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
    ValueResult<TaggedPropertyStream> parsed = parse_script(source, script_bytes);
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
    std::uint64_t marker_end = 0U;
    bool has_guid = false;
    std::uint32_t words[GGuidWordCount] = {};
    const Status marker = read_lazy_marker(payload, static_cast<std::uint64_t>(end),
                                           source.byte_swapped, marker_end, has_guid, words);
    if (!marker) {
        return libuasset::c_api_detail::set_error(error, marker.error());
    }
    result.marker_offset = static_cast<std::uint64_t>(end);
    result.marker_size = marker_end - result.marker_offset;
    result.has_lazy_marker = 1U;
    result.has_lazy_guid = has_guid ? 1U : 0U;
    for (std::size_t index = 0U; index < GGuidWordCount; ++index) {
        result.lazy_guid_words[index] = words[index];
    }
    result.native_tail_offset = marker_end;
    result.native_tail_size = payload.size() - marker_end;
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
    ValueResult<TaggedPropertyStream> parsed = parse_script(source, payload);
    if (!parsed) {
        return libuasset::c_api_detail::set_error(error, parsed.error());
    }
    result.framing = UASSET_EXPORT_PREFIX_FRAMING_LEGACY_EXACT_UOBJECT;
    result.script_offset = 0U;
    result.script_size = parsed->consumed_size;
    result.prefix_size = 0U;
    fill_common(source, entry, export_index, payload, *parsed, result);
    result.is_class_default_object = 0U;
    std::uint64_t marker_end = 0U;
    bool has_guid = false;
    std::uint32_t words[GGuidWordCount] = {};
    const Status marker = read_lazy_marker(payload, parsed->consumed_size, source.byte_swapped,
                                           marker_end, has_guid, words);
    if (!marker) {
        return libuasset::c_api_detail::set_error(error, marker.error());
    }
    if (marker_end != payload.size()) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_MALFORMED_PROPERTY,
            "Unexpected bytes after the exact legacy UObject annotation", GSection);
    }
    result.marker_offset = parsed->consumed_size;
    result.marker_size = marker_end - parsed->consumed_size;
    result.has_lazy_marker = 1U;
    result.has_lazy_guid = has_guid ? 1U : 0U;
    for (std::size_t index = 0U; index < GGuidWordCount; ++index) {
        result.lazy_guid_words[index] = words[index];
    }
    result.native_tail_offset = marker_end;
    result.native_tail_size = 0U;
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

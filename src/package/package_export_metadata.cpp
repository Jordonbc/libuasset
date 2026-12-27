// SPDX-License-Identifier: MPL-2.0

#include "package/package_export_metadata.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "export-prefix";
constexpr std::uint64_t GReferenceValueSize = 4U;
constexpr std::uint64_t GLazyMarkerGuidOffset = 4U;

/**
 * Reads a serialized package index from a tag value region.
 * @param package Package supplying byte order.
 * @param tag Parsed tag whose value bytes have already been bounds checked.
 * @param stream_bytes Complete script stream bytes.
 * @param out Receives the signed package index.
 * @return Empty Status on success or malformed_structure on truncation.
 */
Status read_package_index(const Package& package, const TaggedPropertyTag& tag,
                          std::span<const std::uint8_t> stream_bytes, std::int32_t& out) {
    const std::span<const std::uint8_t> value = stream_bytes.subspan(
        static_cast<std::size_t>(tag.value_offset), static_cast<std::size_t>(GReferenceValueSize));
    BinaryReader reader(value, package.byte_swapped);
    return reader.read_i32(out);
}

/**
 * Extracts a single object reference property from a tagged property stream.
 *
 * @param package Package containing names and tables for reference resolution.
 * @param stream Parsed tagged property stream.
 * @param stream_bytes Bytes that were parsed.
 * @param property_name Property FName to locate.
 * @param out_state Receives the metadata state.
 * @param out_path Receives the resolved object path when present.
 */
void extract_reference_property(const Package& package, const TaggedPropertyStream& stream,
                                std::span<const std::uint8_t> stream_bytes,
                                std::string_view property_name, ExportMetadataState& out_state,
                                std::string& out_path) {
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator || tag.name_text != property_name) {
            continue;
        }
        if (tag.skipped_serialize) {
            out_state = ExportMetadataState::absent;
            return;
        }
        if (tag.has_binary_or_native_serialize ||
            (tag.root_type_name != "ObjectProperty" && tag.root_type_name != "ClassProperty")) {
            out_state = ExportMetadataState::unsupported;
            return;
        }
        if (!tag.has_value_bytes || tag.value_size != GReferenceValueSize ||
            tag.value_offset > stream_bytes.size() ||
            stream_bytes.size() - tag.value_offset < GReferenceValueSize) {
            out_state = ExportMetadataState::unsupported;
            return;
        }
        std::int32_t package_index = 0;
        const Status read_status = read_package_index(package, tag, stream_bytes, package_index);
        if (!read_status) {
            out_state = ExportMetadataState::unsupported;
            return;
        }
        if (package_index == 0) {
            out_state = ExportMetadataState::present;
            out_path.clear();
            return;
        }
        ValueResult<std::string> resolved = resolve_object_path(package, package_index);
        if (!resolved) {
            out_state = ExportMetadataState::unavailable;
            return;
        }
        out_state = ExportMetadataState::present;
        out_path = std::move(*resolved);
        return;
    }
    out_state = ExportMetadataState::absent;
}

} // namespace

ExportClassMetadata extract_export_class_metadata(const Package& package,
                                                  std::uint32_t export_index) {
    ExportClassMetadata result;
    if (export_index >= package.exports.entries().size()) {
        result.parent_class_state = ExportMetadataState::unavailable;
        result.generated_class_state = ExportMetadataState::unavailable;
        return result;
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    if (!entry.has_script_offsets) {
        result.parent_class_state = ExportMetadataState::unsupported;
        result.generated_class_state = ExportMetadataState::unsupported;
        return result;
    }
    if (entry.script_serialization_start_offset == 0 &&
        entry.script_serialization_end_offset == 0) {
        return result;
    }
    if (entry.script_serialization_start_offset < 0 || entry.script_serialization_end_offset < 0 ||
        entry.script_serialization_start_offset > entry.script_serialization_end_offset) {
        result.parent_class_state = ExportMetadataState::unavailable;
        result.generated_class_state = ExportMetadataState::unavailable;
        return result;
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload) ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        result.parent_class_state = ExportMetadataState::unavailable;
        result.generated_class_state = ExportMetadataState::unavailable;
        return result;
    }
    const std::span<const std::uint8_t> stream_bytes =
        payload.subspan(static_cast<std::size_t>(entry.script_serialization_start_offset),
                        static_cast<std::size_t>(entry.script_serialization_end_offset -
                                                 entry.script_serialization_start_offset));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(stream_bytes, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped);
    if (!parsed || parsed->consumed_size != stream_bytes.size()) {
        result.parent_class_state = ExportMetadataState::unavailable;
        result.generated_class_state = ExportMetadataState::unavailable;
        return result;
    }
    extract_reference_property(package, *parsed, stream_bytes, "ParentClass",
                               result.parent_class_state, result.parent_class_path);
    extract_reference_property(package, *parsed, stream_bytes, "GeneratedClass",
                               result.generated_class_state, result.generated_class_path);
    return result;
}

ValueResult<TaggedPropertyStream>
parse_terminated_script_stream(const Package& package, std::span<const std::uint8_t> script_bytes) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script_bytes, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return parsed;
    }
    if (parsed->properties.empty() || !parsed->properties.back().terminator ||
        parsed->terminator_offset > parsed->consumed_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Tagged script stream has no terminating None",
                                          GSection));
    }
    return parsed;
}

ValueResult<LazyObjectMarker> read_lazy_object_marker(std::span<const std::uint8_t> payload,
                                                      std::uint64_t offset, bool byte_swapped,
                                                      const LazyMarkerMessages& messages) {
    if (offset > payload.size()) {
        return messages.beyond_payload_has_offset
                   ? std::unexpected(make_error(ErrorCategory::malformed_property,
                                                messages.beyond_payload, messages.section, offset))
                   : std::unexpected(make_error(ErrorCategory::malformed_property,
                                                messages.beyond_payload, messages.section));
    }
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(offset)), byte_swapped);
    bool present = false;
    if (!reader.read_bool32(present)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property, messages.invalid_bool,
                                          messages.section, offset));
    }
    LazyObjectMarker marker;
    if (present) {
        Guid guid{};
        if (!reader.read_guid(guid)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              messages.truncated_guid, messages.section,
                                              offset + GLazyMarkerGuidOffset));
        }
        if (guid == Guid{}) {
            return std::unexpected(make_error(ErrorCategory::malformed_property, messages.zero_guid,
                                              messages.section, offset + GLazyMarkerGuidOffset));
        }
        marker.words = {guid.a, guid.b, guid.c, guid.d};
    }
    marker.has_guid = present;
    marker.end_offset = offset + reader.position();
    return marker;
}

} // namespace libuasset

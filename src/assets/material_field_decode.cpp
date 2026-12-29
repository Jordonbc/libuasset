// SPDX-License-Identifier: MPL-2.0

#include "assets/material_field_decode.h"

#include <expected>
#include <span>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "property/properties.h"

namespace libuasset::asset_wire {
namespace {

using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SerializationContext;
using libuasset::TaggedPropertyStream;
using libuasset::ValueResult;

/** Builds one malformed-structure error attributed to the caller section. */
std::unexpected<libuasset::Error> malformed(const char* message, const char* section) {
    return std::unexpected(
        libuasset::make_error(ErrorCategory::malformed_structure, message, section));
}

/** Builds the archive context matching one package's byte order and versions. */
SerializationContext make_package_context(const Package& package) {
    return SerializationContext(package.summary.versions, package.summary.custom_versions,
                                package.limits);
}

} // namespace

ValueResult<MaterialCachedStreamDecode>
decode_material_cached_stream(const Package& package, std::span<const std::uint8_t> bytes,
                              bool has_saved_cached_data_gate, const char* section) {
    MaterialCachedStreamDecode result;
    if (!has_saved_cached_data_gate) {
        return result;
    }
    BinaryReader reader(bytes, package.byte_swapped);
    LoadArchive archive(reader, make_package_context(package));
    bool saved = false;
    if (!archive.bool32(saved)) {
        return malformed("Material cached-data bool is truncated or invalid", section);
    }
    result.has_saved_cached_data = true;
    result.saved_cached_data = saved;
    std::size_t consumed = static_cast<std::size_t>(archive.position());
    if (saved) {
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> stream =
            parse_tagged_property_stream(bytes.subspan(consumed), false, versions, package.names,
                                         package.limits, diagnostics, package.byte_swapped, false);
        if (!stream) {
            return std::unexpected(stream.error());
        }
        if (stream->consumed_size == 0U || stream->consumed_size > bytes.size() - consumed) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::malformed_property,
                "Material cached tagged struct stream has invalid extent", section));
        }
        result.has_cached_stream = true;
        result.cached_stream_offset = static_cast<std::uint64_t>(consumed);
        result.cached_stream_length = stream->consumed_size;
        consumed += static_cast<std::size_t>(stream->consumed_size);
    }
    result.consumed = consumed;
    return result;
}

ValueResult<MaterialFieldBoolDecode>
decode_material_force_nanite_usage(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                   bool has_nanite_force_usage_gate, const char* section) {
    MaterialFieldBoolDecode result;
    if (!has_nanite_force_usage_gate) {
        return result;
    }
    BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader,
                        SerializationContext(libuasset::PackageFileVersion{}, ParseLimits{}));
    bool force_nanite = false;
    if (!archive.bool32(force_nanite)) {
        return malformed("bForceNaniteUsage bool is truncated or invalid", section);
    }
    result.has_field = true;
    result.value = force_nanite;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
    return result;
}

ValueResult<MaterialFieldWordDecode>
decode_material_expression_legacy_color(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                        bool has_legacy_color_input, const char* section) {
    MaterialFieldWordDecode result;
    if (!has_legacy_color_input) {
        return result;
    }
    BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader,
                        SerializationContext(libuasset::PackageFileVersion{}, ParseLimits{}));
    std::uint32_t color_word = 0U;
    if (!archive.u32(color_word)) {
        return malformed("Legacy expression-input FColor word is truncated", section);
    }
    result.has_value = true;
    result.value = color_word;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
    return result;
}

ValueResult<MaterialInstancePrefixDecode>
decode_material_instance_prefix(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                bool has_saved_cached_data_gate, const char* section) {
    MaterialInstancePrefixDecode result;
    if (!has_saved_cached_data_gate) {
        return result;
    }
    BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader,
                        SerializationContext(libuasset::PackageFileVersion{}, ParseLimits{}));
    bool saved = false;
    if (!archive.bool32(saved)) {
        return malformed("bSavedCachedData bool is truncated or invalid", section);
    }
    result.has_saved_cached_data = true;
    result.saved_cached_data = saved;
    result.has_opaque_cached_data = saved;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
    return result;
}

} // namespace libuasset::asset_wire

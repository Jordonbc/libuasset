// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::size_t GMaxSettingsEntries = 1U << 20;

SerializationContext conformance_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(PackageFileVersion{}, limits);
}

std::unexpected<Error> fail(ErrorCategory category, std::string message,
                            const char* section = GSection) {
    return std::unexpected(make_error(category, std::move(message), section));
}

std::size_t max_entries(const ParseLimits& limits) {
    return effective_max_entries(limits, GMaxSettingsEntries);
}

} // namespace

ValueResult<EnhancedInputSettingsPrefix>
decode_enhanced_input_settings_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                      std::int32_t current_save_version, bool legacy_save_version,
                                      bool has_dirty_mappings, const ParseLimits& limits,
                                      const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    EnhancedInputSettingsPrefix result;
    Status status = archive.i32(result.save_version);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "UEnhancedInputUserSettings SaveVersion is truncated", section);
    }
    if (result.save_version > current_save_version) {
        return fail(ErrorCategory::unsupported_version,
                    "UEnhancedInputUserSettings SaveVersion exceeds current", section);
    }
    /* shortcut: legacy pre-ConvertProfileIdFromTagToString header blob widths are unpinned; upgrade
     * when pinned. */
    if (legacy_save_version) {
        return fail(ErrorCategory::unsupported_operation,
                    "Legacy Enhanced Input settings header blob is outside pinned layout", section);
    }
    /* shortcut: DirtyMappings/FKeyMappingSaveData widths are unpinned; upgrade when pinned. */
    if (has_dirty_mappings) {
        return fail(ErrorCategory::unsupported_operation,
                    "Non-empty Enhanced Input DirtyMappings is outside pinned layout", section);
    }
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 12U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    result.headers.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        FString profile;
        FString class_path;
        FString object_path;
        status = archive.fstring(profile);
        if (status)
            status = archive.fstring(class_path);
        if (status)
            status = archive.fstring(object_path);
        if (!status) {
            return std::unexpected(status.error());
        }
        EnhancedInputSettingsHeader header;
        header.profile_identifier_string = profile.to_utf8();
        header.class_path = class_path.to_utf8();
        header.object_path = object_path.to_utf8();
        result.headers.push_back(std::move(header));
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    result.opaque_profile_data_offset = reader.position();
    result.opaque_profile_data_size = bytes.size() - result.opaque_profile_data_offset;
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_enhanced_input_settings_prefix(bool swapped, const EnhancedInputSettingsPrefix& prefix,
                                      bool has_dirty_mappings, const ParseLimits& limits,
                                      const char* section) {
    if (has_dirty_mappings) {
        return fail(ErrorCategory::unsupported_operation,
                    "Non-empty Enhanced Input DirtyMappings is outside pinned layout", section);
    }
    if (prefix.headers.size() > max_entries(limits)) {
        return fail(ErrorCategory::invalid_argument,
                    "Enhanced Input settings header count exceeds limits", section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    Status status = archive.i32(prefix.save_version);
    const std::int32_t count = static_cast<std::int32_t>(prefix.headers.size());
    if (status)
        status = archive.bounded_count(count, max_entries(limits), section);
    for (const EnhancedInputSettingsHeader& header : prefix.headers) {
        for (const std::string* field :
             {&header.profile_identifier_string, &header.class_path, &header.object_path}) {
            ValueResult<FString> value = FString::from_utf8(*field);
            if (!value) {
                return fail(value.error().category, value.error().message, section);
            }
            if (status)
                status = archive.fstring(*value);
        }
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<std::size_t>
decode_enhanced_input_object_end_terminator(bool swapped, std::span<const std::uint8_t> bytes,
                                            const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    FString terminator;
    const Status status = archive.fstring(terminator);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "Enhanced Input ObjectEnd terminator is truncated", section);
    }
    if (terminator.to_utf8() != "ObjectEnd") {
        return fail(ErrorCategory::malformed_structure,
                    "Enhanced Input terminator is not ObjectEnd", section);
    }
    return static_cast<std::size_t>(reader.position());
}

ValueResult<std::vector<std::uint8_t>>
encode_enhanced_input_object_end_terminator(bool swapped, const char* section) {
    BinaryWriter writer(swapped);
    ValueResult<FString> terminator = FString::from_utf8("ObjectEnd");
    if (!terminator) {
        return fail(ErrorCategory::internal_error, "ObjectEnd literal failed", section);
    }
    const Status status = writer.write_fstring(*terminator);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

EnhancedActionKeyMappingShape enhanced_action_key_mapping_shape() noexcept {
    return EnhancedActionKeyMappingShape{};
}

UmgNativeSchemaShape umg_native_schema_shape() noexcept {
    return UmgNativeSchemaShape{};
}

} // namespace libuasset

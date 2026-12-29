// SPDX-License-Identifier: MPL-2.0

#include "property/property_tag_wire.h"

namespace libuasset {

bool tag_encoding_is_modern(const VersionView& versions) noexcept {
    return versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
}

bool tag_encoding_is_modern(const PackageFileVersion& versions) noexcept {
    return versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
}

bool tag_class_stream_has_root_control(bool class_stream, const VersionView& versions) noexcept {
    return class_stream && versions.ue5_at_least(ue5_version::kPropertyTagExtension);
}

bool tag_class_stream_has_root_control(bool class_stream,
                                       const PackageFileVersion& versions) noexcept {
    return class_stream && versions.ue5_at_least(ue5_version::kPropertyTagExtension);
}

bool tag_flags_have_array_index(std::uint8_t flags) noexcept {
    return (flags & GTagFlagHasArrayIndex) != 0U;
}

bool tag_flags_have_property_guid(std::uint8_t flags) noexcept {
    return (flags & GTagFlagHasPropertyGuid) != 0U;
}

bool tag_flags_have_extensions(std::uint8_t flags) noexcept {
    return (flags & GTagFlagHasExtensions) != 0U;
}

bool tag_flags_have_binary_or_native(std::uint8_t flags) noexcept {
    return (flags & GTagFlagHasBinaryOrNativeSerialize) != 0U;
}

bool tag_flags_have_bool_true(std::uint8_t flags) noexcept {
    return (flags & GTagFlagBoolTrue) != 0U;
}

bool tag_flags_have_skipped_serialize(std::uint8_t flags) noexcept {
    return (flags & GTagFlagSkippedSerialize) != 0U;
}

bool tag_flags_have_unknown_bits(std::uint8_t flags) noexcept {
    return (flags & GTagFlagUnknownMask) != 0U;
}

bool extension_mask_is_reserved(std::uint8_t mask) noexcept {
    return (mask & GExtensionMaskReserved) != 0U;
}

bool extension_mask_has_unknown_bits(std::uint8_t mask) noexcept {
    return (mask & static_cast<std::uint8_t>(~GExtensionMaskKnown)) != 0U;
}

bool extension_mask_is_overridable(std::uint8_t mask) noexcept {
    return (mask & GExtensionMaskOverridable) != 0U;
}

bool extension_mask_has_external_objects(std::uint8_t mask) noexcept {
    return (mask & GExtensionMaskExternalObjects) != 0U;
}

std::uint64_t extension_block_payload_bytes(std::uint8_t mask) noexcept {
    std::uint64_t bytes = 0U;
    if (extension_mask_is_overridable(mask)) {
        bytes += GTagByteWireBytes + GTagInt32WireBytes;
    }
    if (extension_mask_has_external_objects(mask)) {
        bytes += GTagInt32WireBytes;
    }
    return bytes;
}

std::uint64_t extension_block_wire_bytes(std::uint8_t mask) noexcept {
    return GTagByteWireBytes + extension_block_payload_bytes(mask);
}

bool root_control_mask_has_unknown_bits(std::uint8_t mask) noexcept {
    return (mask & static_cast<std::uint8_t>(~GRootControlMaskOverridden)) != 0U;
}

std::uint64_t root_control_wire_bytes(bool has_overridden_operation) noexcept {
    return has_overridden_operation ? 2U * GTagByteWireBytes : GTagByteWireBytes;
}

bool overridden_property_operation_is_valid(std::uint8_t operation) noexcept {
    return operation <= GMaxOverriddenPropertyOperation;
}

std::uint8_t tag_bool_wire_mask(bool modern) noexcept {
    return modern ? GTagFlagBoolTrue : GLegacyBoolTrueByte;
}

bool tag_has_value_region(bool modern, bool bool_property, bool skipped_serialize) noexcept {
    if (bool_property) {
        return false;
    }
    return !(modern && skipped_serialize);
}

bool tag_type_is_bool_property(std::string_view root_type) noexcept {
    return root_type == "BoolProperty";
}

bool legacy_tag_has_property_guid(const VersionView& versions) noexcept {
    return versions.ue4_at_least(ue4_version::kPropertyGuidInTag);
}

bool legacy_tag_has_extension_block(const VersionView& versions) noexcept {
    return versions.ue5_at_least(ue5_version::kPropertyTagExtension);
}

LegacyTagExtras legacy_tag_extras_for(std::string_view root_type,
                                      const VersionView& versions) noexcept {
    LegacyTagExtras extras;
    if (root_type == "StructProperty") {
        extras.struct_name = true;
        extras.struct_guid = versions.ue4_at_least(ue4_version::kStructGuidInPropertyTag);
    } else if (root_type == "BoolProperty") {
        extras.bool_value = true;
    } else if (root_type == "ByteProperty" || root_type == "EnumProperty") {
        extras.enum_name = true;
    } else if (root_type == "ArrayProperty" &&
               versions.ue4_at_least(ue4_version::kArrayPropertyInnerTags)) {
        extras.inner_type = true;
    } else if (root_type == "OptionalProperty") {
        extras.inner_type = true;
    } else if ((root_type == "SetProperty" || root_type == "MapProperty") &&
               versions.ue4_at_least(ue4_version::kSetMapTagSupport)) {
        extras.inner_type = true;
        extras.value_type = root_type == "MapProperty";
    }
    return extras;
}

std::uint64_t legacy_tag_extras_wire_bytes(const LegacyTagExtras& extras) noexcept {
    std::uint64_t bytes = 0U;
    if (extras.struct_name) {
        bytes += GTagNameRefWireBytes;
    }
    if (extras.struct_guid) {
        bytes += GTagGuidWireBytes;
    }
    if (extras.bool_value) {
        bytes += GTagByteWireBytes;
    }
    if (extras.enum_name) {
        bytes += GTagNameRefWireBytes;
    }
    if (extras.inner_type) {
        bytes += GTagNameRefWireBytes;
    }
    if (extras.value_type) {
        bytes += GTagNameRefWireBytes;
    }
    return bytes;
}

std::uint64_t legacy_tag_bool_value_offset(const LegacyTagExtras& extras) noexcept {
    std::uint64_t offset = 0U;
    if (extras.struct_name) {
        offset += GTagNameRefWireBytes;
    }
    if (extras.struct_guid) {
        offset += GTagGuidWireBytes;
    }
    return offset;
}

std::uint64_t modern_tag_tail_wire_bytes(bool has_array_index, bool has_property_guid,
                                         bool has_extensions,
                                         std::uint8_t extension_mask) noexcept {
    std::uint64_t bytes = GTagInt32WireBytes + GTagByteWireBytes;
    if (has_array_index) {
        bytes += GTagInt32WireBytes;
    }
    if (has_property_guid) {
        bytes += GTagGuidWireBytes;
    }
    if (has_extensions) {
        bytes += extension_block_wire_bytes(extension_mask);
    }
    return bytes;
}

} // namespace libuasset

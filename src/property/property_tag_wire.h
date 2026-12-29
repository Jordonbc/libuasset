// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "property/properties.h"
#include "property/tagged_stream_constants.h"

namespace libuasset {

/** Wire width of a signed 32-bit tag field. */
inline constexpr std::uint64_t GTagInt32WireBytes = 4U;
/** Wire width of a serialized NameRef (name index and number). */
inline constexpr std::uint64_t GTagNameRefWireBytes = 8U;
/** Wire width of a serialized Guid. */
inline constexpr std::uint64_t GTagGuidWireBytes = 16U;
/** Wire width of a serialized single-byte tag field. */
inline constexpr std::uint64_t GTagByteWireBytes = 1U;
/** Wire width of one modern type-name node (NameRef plus InnerCount). */
inline constexpr std::uint64_t GPropertyTypeNodeWireBytes =
    GTagNameRefWireBytes + GTagInt32WireBytes;
/** Legacy inline BoolProperty BoolVal byte representing true. */
inline constexpr std::uint8_t GLegacyBoolTrueByte = 1U;

/** No-op hook policy for save-direction ordered wire transfers. */
struct TagWireNoHooks {};

/**
 * Returns true when tags use the modern complete type-name layout.
 *
 * @param versions Version view supplying UE5 gates.
 * @return True when UE5 >= 1012.
 */
bool tag_encoding_is_modern(const VersionView& versions) noexcept;

/**
 * Returns true when tags use the modern complete type-name layout.
 *
 * @param versions Stored package versions.
 * @return True when UE5 >= 1012.
 */
bool tag_encoding_is_modern(const PackageFileVersion& versions) noexcept;

/**
 * Returns true when a tagged stream prefix carries root class control.
 *
 * @param class_stream True for a UClass stream.
 * @param versions Version view supplying UE5 gates.
 * @return True when class_stream is true and UE5 >= 1011.
 */
bool tag_class_stream_has_root_control(bool class_stream, const VersionView& versions) noexcept;

/**
 * Returns true when a tagged stream prefix carries root class control.
 *
 * @param class_stream True for a UClass stream.
 * @param versions Stored package versions.
 * @return True when class_stream is true and UE5 >= 1011.
 */
bool tag_class_stream_has_root_control(bool class_stream,
                                       const PackageFileVersion& versions) noexcept;

/** Returns true when modern flag bit HasArrayIndex is set. */
bool tag_flags_have_array_index(std::uint8_t flags) noexcept;
/** Returns true when modern flag bit HasPropertyGuid is set. */
bool tag_flags_have_property_guid(std::uint8_t flags) noexcept;
/** Returns true when modern flag bit HasExtensions is set. */
bool tag_flags_have_extensions(std::uint8_t flags) noexcept;
/** Returns true when modern flag bit HasBinaryOrNativeSerialize is set. */
bool tag_flags_have_binary_or_native(std::uint8_t flags) noexcept;
/** Returns true when modern flag bit BoolTrue is set. */
bool tag_flags_have_bool_true(std::uint8_t flags) noexcept;
/** Returns true when modern flag bit SkippedSerialize is set. */
bool tag_flags_have_skipped_serialize(std::uint8_t flags) noexcept;
/** Returns true when any reserved/unknown modern flag bit is set. */
bool tag_flags_have_unknown_bits(std::uint8_t flags) noexcept;

/** Returns true when the reserved extension mask bit 0 is set. */
bool extension_mask_is_reserved(std::uint8_t mask) noexcept;
/** Returns true when any unknown extension mask bit is set. */
bool extension_mask_has_unknown_bits(std::uint8_t mask) noexcept;
/** Returns true when the overridable extension bit is set. */
bool extension_mask_is_overridable(std::uint8_t mask) noexcept;
/** Returns true when the external-objects extension bit is set. */
bool extension_mask_has_external_objects(std::uint8_t mask) noexcept;
/**
 * Returns payload bytes following an extension mask byte.
 *
 * @param mask Extension mask byte.
 * @return Serialized payload byte count for known mask bits.
 */
std::uint64_t extension_block_payload_bytes(std::uint8_t mask) noexcept;
/**
 * Returns total bytes of an extension block including its mask byte.
 *
 * @param mask Extension mask byte.
 * @return Mask byte plus payload byte count.
 */
std::uint64_t extension_block_wire_bytes(std::uint8_t mask) noexcept;

/** Returns true when a root class-control mask has unknown bits. */
bool root_control_mask_has_unknown_bits(std::uint8_t mask) noexcept;

/**
 * Returns serialized bytes of a root class-control prefix.
 *
 * @param has_overridden_operation True when an operation byte follows the mask.
 * @return Mask byte plus optional operation byte.
 */
std::uint64_t root_control_wire_bytes(bool has_overridden_operation) noexcept;

/**
 * Returns true when an OverriddenPropertyOperation value is in range.
 *
 * @param operation Serialized operation byte.
 * @return True when operation <= 6.
 */
bool overridden_property_operation_is_valid(std::uint8_t operation) noexcept;

/**
 * Returns the inline Bool wire mask for a tag generation.
 *
 * @param modern True for modern tag encoding.
 * @return Modern BoolTrue flag bit or legacy BoolVal true byte.
 */
std::uint8_t tag_bool_wire_mask(bool modern) noexcept;

/**
 * Returns true when a property tag is followed by a value region.
 *
 * @param modern True for modern tag encoding.
 * @param bool_property True when the root type is BoolProperty.
 * @param skipped_serialize True when SkippedSerialize is active (modern only).
 * @return True when value bytes follow the tag.
 */
bool tag_has_value_region(bool modern, bool bool_property, bool skipped_serialize) noexcept;

/**
 * Returns true when a root type name is BoolProperty.
 *
 * @param root_type Resolved root property type name.
 * @return True for BoolProperty.
 */
bool tag_type_is_bool_property(std::string_view root_type) noexcept;

/** Returns true when legacy HasPropertyGuid is gated on in versions. */
bool legacy_tag_has_property_guid(const VersionView& versions) noexcept;
/** Returns true when legacy extension blocks are gated on in versions. */
bool legacy_tag_has_extension_block(const VersionView& versions) noexcept;

/**
 * Type-specific legacy tag extras selected by root type and version gates.
 */
struct LegacyTagExtras {
    /** StructProperty StructName is present. */
    bool struct_name = false;
    /** StructProperty StructGuid follows StructName when gated on. */
    bool struct_guid = false;
    /** BoolProperty inline BoolVal byte is present. */
    bool bool_value = false;
    /** ByteProperty/EnumProperty EnumName is present. */
    bool enum_name = false;
    /** Container InnerType is present. */
    bool inner_type = false;
    /** MapProperty ValueType follows InnerType. */
    bool value_type = false;
};

/**
 * Computes legacy tag extras presence from root type and version gates.
 *
 * @param root_type Resolved root property type name.
 * @param versions Version view supplying UE4 gates.
 * @return Presence flags in serialized field order.
 */
LegacyTagExtras legacy_tag_extras_for(std::string_view root_type,
                                      const VersionView& versions) noexcept;

/**
 * Returns serialized byte count of legacy extras in field order.
 *
 * @param extras Legacy extras presence flags.
 * @return Total serialized extras byte count.
 */
std::uint64_t legacy_tag_extras_wire_bytes(const LegacyTagExtras& extras) noexcept;

/**
 * Returns the byte offset of the legacy BoolVal field within legacy extras.
 *
 * @param extras Legacy extras presence flags.
 * @return BoolVal offset from the start of the extras block.
 */
std::uint64_t legacy_tag_bool_value_offset(const LegacyTagExtras& extras) noexcept;

/**
 * Returns serialized byte count of the modern tag tail after the type tree.
 *
 * @param has_array_index True when modern HasArrayIndex is set.
 * @param has_property_guid True when modern HasPropertyGuid is set.
 * @param has_extensions True when modern HasExtensions is set.
 * @param extension_mask Extension mask byte used when extensions are present.
 * @return Serialized size, flags and optional suffix byte count.
 */
std::uint64_t modern_tag_tail_wire_bytes(bool has_array_index, bool has_property_guid,
                                         bool has_extensions, std::uint8_t extension_mask) noexcept;

/** Ordered field identifiers for legacy tag extras transfer hooks. */
enum class LegacyTagExtraField : std::uint8_t {
    /** Legacy StructName field. */
    struct_name = 0U,
    /** Legacy StructGuid field. */
    struct_guid = 1U,
    /** Legacy BoolProperty inline BoolVal field. */
    bool_value = 2U,
    /** Legacy Byte/Enum EnumName field. */
    enum_name = 3U,
    /** Legacy container InnerType field. */
    inner_type = 4U,
    /** Legacy Map ValueType field. */
    value_type = 5U,
};

/** Ordered legacy tag extras wire fields. */
struct LegacyTagExtrasWire {
    /** Legacy StructProperty StructName. */
    NameRef struct_name;
    /** Legacy StructProperty StructGuid. */
    Guid struct_guid;
    /** Legacy BoolProperty BoolVal byte. */
    std::uint8_t bool_value = 0U;
    /** Legacy ByteProperty/EnumProperty EnumName. */
    NameRef enum_name;
    /** Legacy container InnerType. */
    NameRef inner_type;
    /** Legacy MapProperty ValueType. */
    NameRef value_type;
};

/** Ordered extension block wire fields. */
struct PropertyExtensionWire {
    /** Extension presence mask byte. */
    std::uint8_t mask = 0U;
    /** OverriddenPropertyOperation value when overridable is present. */
    std::uint8_t overridden_property_operation = 0U;
    /** ExperimentalOverridableLogic bool32 when overridable is present. */
    bool experimental_overridable_logic = false;
    /** ExperimentalExternalObjects bool32 when external objects are present. */
    bool experimental_external_objects = false;
};

/** Ordered root class-control prefix wire fields. */
struct PropertyRootControlWire {
    /** True when a root class-control mask byte was transferred. */
    bool has_root_class_control = false;
    /** Root class-control mask byte. */
    std::uint8_t mask = 0U;
    /** Root OverriddenPropertyOperation value when present. */
    std::uint8_t overridden_operation = 0U;
    /** True when an overridden operation byte follows the mask. */
    bool has_overridden_operation = false;
};

/** Ordered modern tag tail fields after the type-name tree. */
struct ModernTagHeaderWire {
    /** Serialized value size field. */
    std::int32_t size = 0;
    /** Modern tag flags byte. */
    std::uint8_t flags = 0U;
    /** Array index when the HasArrayIndex flag is set. */
    std::int32_t array_index = 0;
    /** Property GUID when the HasPropertyGuid flag is set. */
    Guid property_guid;
    /** Extension block fields when the HasExtensions flag is set. */
    PropertyExtensionWire extensions;
};

/** Ordered legacy tag header fields including the flat type name. */
struct LegacyTagHeaderWire {
    /** Legacy flat property type name reference. */
    NameRef legacy_type;
    /** Serialized value size field. */
    std::int32_t size = 0;
    /** Legacy array index field (always serialized). */
    std::int32_t array_index = 0;
    /** Legacy type-specific extras in serialized order. */
    LegacyTagExtrasWire extras;
    /** Raw legacy HasPropertyGuid 0/1 byte when gated on. */
    std::uint8_t has_property_guid_byte = 0U;
    /** True when the legacy property GUID follows the presence byte. */
    bool has_property_guid = false;
    /** Legacy property GUID when present. */
    Guid property_guid;
    /** Extension block fields when the legacy gate is enabled. */
    PropertyExtensionWire extensions;
    /** True when a legacy extension block should be serialized on save. */
    bool has_extensions = false;
};

/**
 * Transfers one modern type-name node and its recursive children in wire order.
 *
 * Load hooks run before reading the node name, after loading the name, and
 * after loading InnerCount. Save direction writes NameRef, child count, and
 * children recursively without invoking hooks.
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation and capture hooks.
 * @param archive Archive positioned at the node.
 * @param node Node to load or save.
 * @param hooks Load hooks; unused on save.
 * @param depth Recursive nesting depth used by load hooks.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_type_name_node(
    Archive& archive,
    std::conditional_t<Archive::is_loading, TypeNameNode&, const TypeNameNode&> node, Hooks&& hooks,
    std::size_t depth = 0U);

/**
 * Transfers an extension block in mask, overridable payload, external payload order.
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation hooks.
 * @param archive Archive positioned at the mask byte.
 * @param wire Extension wire fields.
 * @param hooks Load hooks; unused on save.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_extension_block(
    Archive& archive,
    std::conditional_t<Archive::is_loading, PropertyExtensionWire&, const PropertyExtensionWire&>
        wire,
    Hooks&& hooks);

/**
 * Transfers a root class-control prefix in mask then optional operation order.
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation hooks.
 * @param archive Archive positioned at the root control mask.
 * @param wire Root control wire fields.
 * @param hooks Load hooks; unused on save.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_root_control(Archive& archive,
                             std::conditional_t<Archive::is_loading, PropertyRootControlWire&,
                                                const PropertyRootControlWire&>
                                 wire,
                             Hooks&& hooks);

/**
 * Transfers legacy type-specific extras in serialized field order.
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation hooks.
 * @param archive Archive positioned at the first present extra field.
 * @param extras Presence flags selecting serialized fields.
 * @param wire Extra wire fields.
 * @param hooks Load hooks; unused on save.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_legacy_tag_extras(
    Archive& archive, const LegacyTagExtras& extras,
    std::conditional_t<Archive::is_loading, LegacyTagExtrasWire&, const LegacyTagExtrasWire&> wire,
    Hooks&& hooks);

/**
 * Transfers the modern tag tail after the type-name tree in wire order.
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation hooks.
 * @param archive Archive positioned at the Size field.
 * @param wire Modern tag tail wire fields.
 * @param hooks Load hooks; unused on save.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_modern_tag_tail(
    Archive& archive,
    std::conditional_t<Archive::is_loading, ModernTagHeaderWire&, const ModernTagHeaderWire&> wire,
    Hooks&& hooks);

/**
 * Transfers a complete legacy tag header (type name through extension block).
 *
 * @tparam Archive Shared load/save serialization archive.
 * @tparam Hooks Load-direction validation hooks.
 * @param archive Archive positioned at the legacy type NameRef.
 * @param wire Legacy tag header wire fields.
 * @param root_type_name Resolved root type text provided by load hook or caller on save.
 * @param versions Version view supplying legacy gates.
 * @param hooks Load hooks; unused on save.
 * @return Empty Status on success or the first read/hook Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status transfer_legacy_tag_header(
    Archive& archive,
    std::conditional_t<Archive::is_loading, LegacyTagHeaderWire&, const LegacyTagHeaderWire&> wire,
    std::string& root_type_name, const VersionView& versions, Hooks&& hooks);

template <SerializationArchive Archive, typename Hooks>
Status transfer_type_name_node(
    Archive& archive,
    std::conditional_t<Archive::is_loading, TypeNameNode&, const TypeNameNode&> node, Hooks&& hooks,
    std::size_t depth) {
    if constexpr (Archive::is_loading) {
        Status status = hooks.before_type_node(archive, depth);
        if (!status) {
            return status;
        }
        status = archive.name_ref(node.name);
        if (!status) {
            return status;
        }
        status = hooks.after_type_node_name(archive, node);
        if (!status) {
            return status;
        }
        status = archive.i32(node.inner_count);
        if (!status) {
            return status;
        }
        status = hooks.after_type_node_inner_count(archive, node);
        if (!status) {
            return status;
        }
        node.children.clear();
        node.children.reserve(static_cast<std::size_t>(node.inner_count));
        for (std::int32_t index = 0; index < node.inner_count; ++index) {
            node.children.emplace_back();
            status = transfer_type_name_node(archive, node.children.back(), hooks, depth + 1U);
            if (!status) {
                return status;
            }
        }
        return {};
    } else {
        (void)depth;
        (void)hooks;
        Status status = archive.name_ref(node.name);
        if (!status) {
            return status;
        }
        status = archive.i32(static_cast<std::int32_t>(node.children.size()));
        if (!status) {
            return status;
        }
        for (const TypeNameNode& child : node.children) {
            status = transfer_type_name_node(archive, child, hooks, 0U);
            if (!status) {
                return status;
            }
        }
        return {};
    }
}

template <SerializationArchive Archive, typename Hooks>
Status transfer_extension_block(
    Archive& archive,
    std::conditional_t<Archive::is_loading, PropertyExtensionWire&, const PropertyExtensionWire&>
        wire,
    Hooks&& hooks) {
    if constexpr (Archive::is_loading) {
        std::uint8_t mask = 0U;
        Status status = archive.u8(mask);
        if (!status) {
            return status;
        }
        wire.mask = mask;
        status = hooks.after_extension_mask(archive, wire);
        if (!status) {
            return status;
        }
        if (extension_mask_is_overridable(mask)) {
            status = archive.u8(wire.overridden_property_operation);
            if (!status) {
                return status;
            }
            status = hooks.after_extension_operation(archive, wire);
            if (!status) {
                return status;
            }
            status = archive.bool32(wire.experimental_overridable_logic);
            if (!status) {
                return status;
            }
        }
        if (extension_mask_has_external_objects(mask)) {
            status = archive.bool32(wire.experimental_external_objects);
            if (!status) {
                return status;
            }
        }
        return {};
    } else {
        (void)hooks;
        Status status = archive.u8(wire.mask);
        if (!status) {
            return status;
        }
        if (extension_mask_is_overridable(wire.mask)) {
            status = archive.u8(wire.overridden_property_operation);
            if (!status) {
                return status;
            }
            status = archive.bool32(wire.experimental_overridable_logic);
            if (!status) {
                return status;
            }
        }
        if (extension_mask_has_external_objects(wire.mask)) {
            status = archive.bool32(wire.experimental_external_objects);
            if (!status) {
                return status;
            }
        }
        return {};
    }
}

template <SerializationArchive Archive, typename Hooks>
Status transfer_root_control(Archive& archive,
                             std::conditional_t<Archive::is_loading, PropertyRootControlWire&,
                                                const PropertyRootControlWire&>
                                 wire,
                             Hooks&& hooks) {
    if constexpr (Archive::is_loading) {
        std::uint8_t mask = 0U;
        Status status = archive.u8(mask);
        if (!status) {
            return status;
        }
        wire.has_root_class_control = true;
        wire.mask = mask;
        status = hooks.after_root_control_mask(archive, wire);
        if (!status) {
            return status;
        }
        if (mask == 0U) {
            return {};
        }
        status = archive.u8(wire.overridden_operation);
        if (!status) {
            return status;
        }
        status = hooks.after_root_control_operation(archive, wire);
        if (!status) {
            return status;
        }
        wire.has_overridden_operation = true;
        return {};
    } else {
        (void)hooks;
        if (wire.has_overridden_operation) {
            Status status = archive.u8(GRootControlMaskOverridden);
            if (!status) {
                return status;
            }
            return archive.u8(wire.overridden_operation);
        }
        return archive.u8(0U);
    }
}

template <SerializationArchive Archive, typename Hooks>
Status transfer_legacy_tag_extras(
    Archive& archive, const LegacyTagExtras& extras,
    std::conditional_t<Archive::is_loading, LegacyTagExtrasWire&, const LegacyTagExtrasWire&> wire,
    Hooks&& hooks) {
    if constexpr (Archive::is_loading) {
        Status status;
        if (extras.struct_name) {
            status = archive.name_ref(wire.struct_name);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::struct_name,
                                                  wire);
            if (!status) {
                return status;
            }
        }
        if (extras.struct_guid) {
            status = archive.guid(wire.struct_guid);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::struct_guid,
                                                  wire);
            if (!status) {
                return status;
            }
        }
        if (extras.bool_value) {
            status = archive.u8(wire.bool_value);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::bool_value,
                                                  wire);
            if (!status) {
                return status;
            }
        }
        if (extras.enum_name) {
            status = archive.name_ref(wire.enum_name);
            if (!status) {
                return status;
            }
            status =
                hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::enum_name, wire);
            if (!status) {
                return status;
            }
        }
        if (extras.inner_type) {
            status = archive.name_ref(wire.inner_type);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::inner_type,
                                                  wire);
            if (!status) {
                return status;
            }
        }
        if (extras.value_type) {
            status = archive.name_ref(wire.value_type);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_tag_extra(archive, extras, LegacyTagExtraField::value_type,
                                                  wire);
            if (!status) {
                return status;
            }
        }
        return {};
    } else {
        (void)hooks;
        Status status;
        if (extras.struct_name) {
            status = archive.name_ref(wire.struct_name);
            if (!status) {
                return status;
            }
        }
        if (extras.struct_guid) {
            status = archive.guid(wire.struct_guid);
            if (!status) {
                return status;
            }
        }
        if (extras.bool_value) {
            status = archive.u8(wire.bool_value);
            if (!status) {
                return status;
            }
        }
        if (extras.enum_name) {
            status = archive.name_ref(wire.enum_name);
            if (!status) {
                return status;
            }
        }
        if (extras.inner_type) {
            status = archive.name_ref(wire.inner_type);
            if (!status) {
                return status;
            }
        }
        if (extras.value_type) {
            status = archive.name_ref(wire.value_type);
            if (!status) {
                return status;
            }
        }
        return {};
    }
}

template <SerializationArchive Archive, typename Hooks>
Status transfer_modern_tag_tail(
    Archive& archive,
    std::conditional_t<Archive::is_loading, ModernTagHeaderWire&, const ModernTagHeaderWire&> wire,
    Hooks&& hooks) {
    if constexpr (Archive::is_loading) {
        Status status = archive.i32(wire.size);
        if (!status) {
            return status;
        }
        status = hooks.after_modern_tag_size(archive, wire);
        if (!status) {
            return status;
        }
        status = archive.u8(wire.flags);
        if (!status) {
            return status;
        }
        if (tag_flags_have_array_index(wire.flags)) {
            status = archive.i32(wire.array_index);
            if (!status) {
                return status;
            }
        }
        if (tag_flags_have_property_guid(wire.flags)) {
            status = archive.guid(wire.property_guid);
            if (!status) {
                return status;
            }
        }
        if (tag_flags_have_extensions(wire.flags)) {
            status = transfer_extension_block(archive, wire.extensions, hooks);
            if (!status) {
                return status;
            }
        }
        return {};
    } else {
        (void)hooks;
        Status status = archive.i32(wire.size);
        if (!status) {
            return status;
        }
        status = archive.u8(wire.flags);
        if (!status) {
            return status;
        }
        if (tag_flags_have_array_index(wire.flags)) {
            status = archive.i32(wire.array_index);
            if (!status) {
                return status;
            }
        }
        if (tag_flags_have_property_guid(wire.flags)) {
            status = archive.guid(wire.property_guid);
            if (!status) {
                return status;
            }
        }
        if (tag_flags_have_extensions(wire.flags)) {
            status = transfer_extension_block(archive, wire.extensions, hooks);
            if (!status) {
                return status;
            }
        }
        return {};
    }
}

template <SerializationArchive Archive, typename Hooks>
Status transfer_legacy_tag_header(
    Archive& archive,
    std::conditional_t<Archive::is_loading, LegacyTagHeaderWire&, const LegacyTagHeaderWire&> wire,
    std::string& root_type_name, const VersionView& versions, Hooks&& hooks) {
    if constexpr (Archive::is_loading) {
        Status status = archive.name_ref(wire.legacy_type);
        if (!status) {
            return status;
        }
        status = hooks.after_legacy_tag_type(archive, wire, root_type_name);
        if (!status) {
            return status;
        }
        const LegacyTagExtras extras = legacy_tag_extras_for(root_type_name, versions);
        status = archive.i32(wire.size);
        if (!status) {
            return status;
        }
        status = hooks.after_legacy_tag_size(archive, wire);
        if (!status) {
            return status;
        }
        status = archive.i32(wire.array_index);
        if (!status) {
            return status;
        }
        status = transfer_legacy_tag_extras(archive, extras, wire.extras, hooks);
        if (!status) {
            return status;
        }
        if (legacy_tag_has_property_guid(versions)) {
            status = archive.u8(wire.has_property_guid_byte);
            if (!status) {
                return status;
            }
            status = hooks.after_legacy_property_guid_flag(archive, wire);
            if (!status) {
                return status;
            }
            wire.has_property_guid = wire.has_property_guid_byte == GLegacyBoolTrueByte;
            if (wire.has_property_guid) {
                status = archive.guid(wire.property_guid);
                if (!status) {
                    return status;
                }
            }
        }
        if (legacy_tag_has_extension_block(versions)) {
            status = transfer_extension_block(archive, wire.extensions, hooks);
            if (!status) {
                return status;
            }
            wire.has_extensions = true;
        }
        return {};
    } else {
        (void)hooks;
        Status status = archive.name_ref(wire.legacy_type);
        if (!status) {
            return status;
        }
        const LegacyTagExtras extras = legacy_tag_extras_for(root_type_name, versions);
        status = archive.i32(wire.size);
        if (!status) {
            return status;
        }
        status = archive.i32(wire.array_index);
        if (!status) {
            return status;
        }
        status = transfer_legacy_tag_extras(archive, extras, wire.extras, hooks);
        if (!status) {
            return status;
        }
        if (legacy_tag_has_property_guid(versions)) {
            status = archive.u8(wire.has_property_guid ? GLegacyBoolTrueByte : 0U);
            if (!status) {
                return status;
            }
            if (wire.has_property_guid) {
                status = archive.guid(wire.property_guid);
                if (!status) {
                    return status;
                }
            }
        }
        if (legacy_tag_has_extension_block(versions)) {
            if (wire.has_extensions) {
                status = transfer_extension_block(archive, wire.extensions, hooks);
                if (!status) {
                    return status;
                }
            } else {
                status = archive.u8(0U);
                if (!status) {
                    return status;
                }
            }
        }
        return {};
    }
}

} // namespace libuasset

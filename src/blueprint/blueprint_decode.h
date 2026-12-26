#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include <libuasset/advanced/blueprint/blueprint.h>

namespace libuasset {

/**
 * Validated Blueprint wire format snapshot.
 */
struct BlueprintFormat {
    /** True when multi-byte fields use byte-swapped encoding. */
    bool swapped = false;
    /** UE4 object version. */
    std::int32_t file_version_ue4 = 0;
    /** FBlueprintsObjectVersion value. */
    std::int32_t blueprints_object_version = 0;
    /** FFrameworkObjectVersion value. */
    std::int32_t framework_object_version = 0;
    /** FReleaseObjectVersion value. */
    std::int32_t release_object_version = 0;
    /** FUE5MainStreamObjectVersion value. */
    std::int32_t ue5_main_stream_version = 0;
    /** FUE5ReleaseStreamObjectVersion value. */
    std::int32_t ue5_release_stream_version = 0;
    /** True when editor-only data is present and not filtered. */
    bool has_editor_only_data = false;
};

/**
 * Decoded inline FEdGraphTerminalType payload.
 */
struct DecodedBlueprintTerminalType {
    /** Stored TerminalCategory FName reference. */
    NameRef category_ref;
    /** Stored TerminalSubCategory FName reference. */
    NameRef sub_category_ref;
    /** Resolved TerminalCategory text as stored. */
    std::string category;
    /** Resolved TerminalCategory text after load-time version fixups. */
    std::string category_normalized;
    /** Resolved TerminalSubCategory text. */
    std::string sub_category;
    /** Raw TerminalSubCategoryObject package index. */
    std::int32_t sub_category_object = 0;
    /** True when the stored object reference was nonzero. */
    bool has_sub_category_object = false;
    /** Decoded bTerminalIsConst value. */
    bool is_const = false;
    /** Decoded bTerminalIsWeakPointer value. */
    bool is_weak_pointer = false;
    /** Decoded bTerminalIsUObjectWrapper value. */
    bool is_uobject_wrapper = false;
};

/**
 * Decoded FEdGraphPinType record.
 */
struct DecodedBlueprintPinType {
    /** Stored PinCategory FName reference (modern FName form only). */
    NameRef pin_category_ref;
    /** Stored PinSubCategory FName reference (modern FName form only). */
    NameRef pin_sub_category_ref;
    /** Resolved PinCategory text as stored. */
    std::string pin_category;
    /** Resolved PinCategory text after load-time version fixups. */
    std::string pin_category_normalized;
    /** Resolved PinSubCategory text. */
    std::string pin_sub_category;
    /** Raw PinSubCategoryObject package index. */
    std::int32_t pin_sub_category_object = 0;
    /** True when the stored object reference was nonzero. */
    bool has_pin_sub_category_object = false;
    /** Container kind: 0=None, 1=Array, 2=Set, 3=Map. */
    std::uint8_t container_type = 0;
    /** True when an inline terminal type was present. */
    bool has_terminal_type = false;
    /** True when categories used FName form. */
    bool pin_category_is_fname = false;
    /** Decoded inline terminal type when has_terminal_type is true. */
    DecodedBlueprintTerminalType terminal;
    /** Decoded bIsReference value. */
    bool is_reference = false;
    /** Decoded bIsWeakPointer value. */
    bool is_weak_pointer = false;
    /** True when the FSimpleMemberReference block was present. */
    bool has_member_reference = false;
    /** Raw MemberParent package index. */
    std::int32_t member_parent_ref = 0;
    /** Stored MemberName FName reference. */
    NameRef member_name;
    /** Stored MemberGuid. */
    Guid member_guid;
    /** Decoded bIsConst value. */
    bool is_const = false;
    /** Decoded bIsUObjectWrapper value. */
    bool is_uobject_wrapper = false;
    /** Decoded bSerializeAsSinglePrecisionFloat value. */
    bool is_single_precision = false;
};

/**
 * Decoded single pin reference record.
 */
struct DecodedBlueprintPinRef {
    /** Pin reference kind (0 null, 1 record). */
    std::uint32_t kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    /** Raw OwningNode package index for non-null records. */
    std::int32_t owning_node = 0;
    /** Stored pin GUID. */
    Guid pin_id;
};

/**
 * Decoded pin reference array.
 */
struct DecodedBlueprintPinRefList {
    /** Decoded entries in wire order. */
    std::vector<DecodedBlueprintPinRef> entries;
};

/**
 * Decoded FText field span and header inside a pin body.
 */
struct DecodedBlueprintTextSpan {
    /** Body-relative start offset of the FText record. */
    std::uint64_t offset = 0;
    /** FText record byte length. */
    std::uint64_t size = 0;
    /** Stored FText flags word. */
    std::uint32_t flags = 0;
    /** Stored ETextHistoryType value. */
    std::int8_t history = 0;
    /** True when the field was present. */
    bool present = false;
};

/**
 * Decoded UEdGraphPin::Serialize body.
 */
struct DecodedBlueprintPin {
    /** Stored OwningNode package index. */
    std::int32_t owning_node = 0;
    /** Stored PinId. */
    Guid pin_id;
    /** Resolved PinName text. */
    std::string pin_name;
    /** Stored PinName FName reference when pin_name_is_fname is true. */
    NameRef pin_name_ref;
    /** True when PinName was stored as FName. */
    bool pin_name_is_fname = false;
    /** Editor-only PinFriendlyName span/header. */
    DecodedBlueprintTextSpan friendly_name;
    /** SourceIndex value when has_source_index is true. */
    std::int32_t source_index = 0;
    /** True when SourceIndex was present. */
    bool has_source_index = false;
    /** Resolved PinToolTip text. */
    std::string pin_tool_tip;
    /** Stored Direction byte. */
    std::uint8_t direction = 0;
    /** Decoded PinType record. */
    DecodedBlueprintPinType pin_type;
    /** Resolved DefaultValue text. */
    std::string default_value;
    /** Resolved AutogeneratedDefaultValue text. */
    std::string autogenerated_default_value;
    /** Stored DefaultObject package index. */
    std::int32_t default_object = 0;
    /** True when DefaultObject was nonzero. */
    bool has_default_object = false;
    /** DefaultTextValue FText span/header. */
    DecodedBlueprintTextSpan default_text_value;
    /** Decoded LinkedTo pin reference array. */
    DecodedBlueprintPinRefList linked_to;
    /** Decoded SubPins pin reference array. */
    DecodedBlueprintPinRefList sub_pins;
    /** Decoded ParentPin reference. */
    DecodedBlueprintPinRef parent_pin;
    /** Decoded ReferencePassThroughConnection reference. */
    DecodedBlueprintPinRef reference_pass_through;
    /** Editor-only PersistentGuid when present. */
    Guid persistent_guid;
    /** True when editor-only PersistentGuid was present. */
    bool has_persistent_guid = false;
    /** Editor-only Flags when present. */
    std::uint32_t flags = 0;
    /** True when editor-only Flags was present. */
    bool has_flags = false;
    /** Decoded persistent editor-only Flags bit meanings. */
    bool is_hidden = false;
    bool is_not_connectable = false;
    bool is_default_value_read_only = false;
    bool is_default_value_ignored = false;
    bool is_advanced_view = false;
    bool is_orphaned_pin = false;
    bool has_snapped_child = false;
    bool has_snapped_parent = false;
};

/**
 * One entry of an owning-node optimized Pins array.
 */
struct DecodedBlueprintPinEntry {
    /** True when the wire entry was a null pin pointer. */
    bool is_null = false;
    /** Decoded pin body when is_null is false. */
    DecodedBlueprintPin pin;
};

/**
 * Decoded owning-node optimized Pins array.
 */
struct DecodedBlueprintPinList {
    /** Wire-ordered pin entries, including null markers. */
    std::vector<DecodedBlueprintPinEntry> entries;
};

/**
 * Validates a public format structure and copies its fields.
 *
 * @param format Public format structure; struct_size must be 0 or at least the
 *        public structure size and swapped must be 0 or 1.
 * @return Validated format or invalid_argument Error.
 */
ValueResult<BlueprintFormat> parse_blueprint_format(const uasset_blueprint_format& format);

/**
 * Decodes one FEdGraphPinType custom record.
 *
 * Records both stored category text and load-time version-normalized category
 * text for PinCategory and TerminalCategory per Graphs-And-Pins section 5.1.
 *
 * @param package Package supplying name and import/export tables.
 * @param data Borrowed wire bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded record or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedBlueprintPinType> decode_blueprint_pin_type(const Package& package,
                                                               std::span<const std::uint8_t> data,
                                                               const BlueprintFormat& format,
                                                               std::size_t& out_consumed);

/**
 * Decodes one single pin reference record.
 *
 * @param package Package supplying import/export tables.
 * @param data Borrowed wire bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded reference or malformed_property Error.
 */
ValueResult<DecodedBlueprintPinRef> decode_blueprint_pin_ref(const Package& package,
                                                             std::span<const std::uint8_t> data,
                                                             const BlueprintFormat& format,
                                                             std::size_t& out_consumed);

/**
 * Decodes a pin reference array.
 *
 * @param package Package supplying import/export tables.
 * @param data Borrowed wire bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded entries or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedBlueprintPinRefList>
decode_blueprint_pin_ref_array(const Package& package, std::span<const std::uint8_t> data,
                               const BlueprintFormat& format, std::size_t& out_consumed);

/**
 * Decodes one full UEdGraphPin::Serialize body.
 *
 * @param package Package supplying name and import/export tables.
 * @param data Borrowed pin body bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded pin or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedBlueprintPin> decode_blueprint_pin(const Package& package,
                                                      std::span<const std::uint8_t> data,
                                                      const BlueprintFormat& format,
                                                      std::size_t& out_consumed);

/**
 * Decodes an owning-node optimized Pins array.
 *
 * @param package Package supplying name and import/export tables.
 * @param data Borrowed array bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded entries or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedBlueprintPinList> decode_blueprint_pin_array(const Package& package,
                                                                std::span<const std::uint8_t> data,
                                                                const BlueprintFormat& format,
                                                                std::size_t& out_consumed);

} // namespace libuasset

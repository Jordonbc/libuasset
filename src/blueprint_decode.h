#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "libuasset/libuasset_blueprint.h"
#include "package.h"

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
};

/**
 * Decoded inline FEdGraphTerminalType payload.
 */
struct DecodedBlueprintTerminalType {
    /** Resolved TerminalCategory text. */
    std::string category;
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
    /** Resolved PinCategory text. */
    std::string pin_category;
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
    std::uint32_t kind = LU_BLUEPRINT_PIN_REF_NULL;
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
 * Validates a public format structure and copies its fields.
 *
 * @param format Public format structure; struct_size must be 0 or at least the
 *        public structure size and swapped must be 0 or 1.
 * @return Validated format or invalid_argument Error.
 */
ValueResult<BlueprintFormat> parse_blueprint_format(const lu_blueprint_format& format);

/**
 * Decodes one FEdGraphPinType custom record.
 *
 * @param package Package supplying name and import/export tables.
 * @param data Borrowed wire bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded record or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedBlueprintPinType>
decode_blueprint_pin_type(const Package& package, std::span<const std::uint8_t> data,
                          const BlueprintFormat& format, std::size_t& out_consumed);

/**
 * Decodes one single pin reference record.
 *
 * @param package Package supplying import/export tables.
 * @param data Borrowed wire bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success; unchanged on failure.
 * @return Decoded reference or malformed_property Error.
 */
ValueResult<DecodedBlueprintPinRef>
decode_blueprint_pin_ref(const Package& package, std::span<const std::uint8_t> data,
                         const BlueprintFormat& format, std::size_t& out_consumed);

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

} // namespace libuasset

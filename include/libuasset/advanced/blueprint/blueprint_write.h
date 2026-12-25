#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_WRITE_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_WRITE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Caller-supplied inline FEdGraphTerminalType fields used when a map pin type
 * is encoded. Terminal categories are FName references. All boolean fields
 * must be 0 or 1; fields gated out by the format must be zero. */
typedef struct lu_blueprint_terminal_type_desc {
    /** TerminalCategory FName reference. */
    lu_name_ref category;
    /** TerminalSubCategory FName reference. */
    lu_name_ref sub_category;
    /** Raw TerminalSubCategoryObject package index (0 is null). */
    int32_t sub_category_object;
    /** bTerminalIsConst value. */
    uint8_t is_const;
    /** bTerminalIsWeakPointer value. */
    uint8_t is_weak_pointer;
    /** bTerminalIsUObjectWrapper value; present only at Release >= 32. */
    uint8_t is_uobject_wrapper;
    /** Reserved padding; must be zero. */
    uint8_t reserved;
} lu_blueprint_terminal_type_desc;

/** Caller-supplied FEdGraphPinType descriptor. FName references are used for
 * PinCategory/PinSubCategory when Framework >= PinsStoreFName (31). Before
 * that gate the UTF-8 text pointers are encoded as FStrings; when a text
 * pointer is NULL the corresponding FName reference is resolved and converted
 * to UTF-8 instead. Text pointers are ignored for modern FName output. */
typedef struct lu_blueprint_pin_type_desc {
    /** Size of this structure; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** PinCategory FName reference (modern FName form). */
    lu_name_ref pin_category;
    /** PinSubCategory FName reference (modern FName form). */
    lu_name_ref pin_sub_category;
    /** UTF-8 PinCategory text for the legacy pre-31 FString form. */
    const char* pin_category_text;
    /** Byte length of pin_category_text. */
    size_t pin_category_text_size;
    /** UTF-8 PinSubCategory text for the legacy pre-31 FString form. */
    const char* pin_sub_category_text;
    /** Byte length of pin_sub_category_text. */
    size_t pin_sub_category_text_size;
    /** Raw PinSubCategoryObject package index (0 is null). */
    int32_t pin_sub_category_object;
    /** EPinContainerType value 0=None, 1=Array, 2=Set, 3=Map. */
    uint8_t container_type;
    /** bIsReference value. */
    uint8_t is_reference;
    /** bIsWeakPointer value. */
    uint8_t is_weak_pointer;
    /** bIsConst value; present only at UE4 >= 456. */
    uint8_t is_const;
    /** bIsUObjectWrapper value; present only at Release >= 32. */
    uint8_t is_uobject_wrapper;
    /** bSerializeAsSinglePrecisionFloat value; present only at UE5Release >= 36. */
    uint8_t is_single_precision;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
    /** FSimpleMemberReference MemberParent package index; UE4 >= 355 only. */
    int32_t member_parent;
    /** FSimpleMemberReference MemberName FName reference. */
    lu_name_ref member_name;
    /** FSimpleMemberReference MemberGuid in little-endian bytes per word. */
    uint8_t member_guid[16];
    /** Inline map value terminal type; used only when container_type is Map. */
    lu_blueprint_terminal_type_desc terminal;
} lu_blueprint_pin_type_desc;

/** Caller-supplied UEdGraphPin::Serialize body descriptor.
 *
 * Field order, version gates and widths follow Graphs-And-Pins section 4.
 * FText fields are supplied as complete, validated native FText record bytes:
 * friendly_name when editor-only data is enabled, default_text_value always.
 * PinType is validated and encoded with the same rules as
 * lu_blueprint_encode_pin_type. PersistentGuid and Flags are written only when
 * editor-only data is enabled; transacting-only flag bits are refused. */
typedef struct lu_blueprint_pin_desc {
    /** Size of this structure; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Raw OwningNode package index (0 is null). */
    int32_t owning_node;
    /** PinId FGuid in little-endian bytes per word. */
    uint8_t pin_id[16];
    /** PinName FName reference for Framework >= PinsStoreFName (31). */
    lu_name_ref pin_name;
    /** UTF-8 PinName text for the legacy pre-31 FString form. */
    const char* pin_name_text;
    /** Byte length of pin_name_text. */
    size_t pin_name_text_size;
    /** Complete FText record bytes for PinFriendlyName (editor-only data). */
    const uint8_t* friendly_name;
    /** Byte length of friendly_name. */
    size_t friendly_name_size;
    /** SourceIndex value; present only at UE5MainStream >= 50. */
    int32_t source_index;
    /** UTF-8 PinToolTip text. */
    const char* pin_tool_tip;
    /** Byte length of pin_tool_tip. */
    size_t pin_tool_tip_size;
    /** EDirection byte value. */
    uint8_t direction;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** PinType descriptor. */
    lu_blueprint_pin_type_desc pin_type;
    /** UTF-8 DefaultValue text. */
    const char* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
    /** UTF-8 AutogeneratedDefaultValue text. */
    const char* autogenerated_default_value;
    /** Byte length of autogenerated_default_value. */
    size_t autogenerated_default_value_size;
    /** Raw DefaultObject package index (0 is null). */
    int32_t default_object;
    /** Complete FText record bytes for DefaultTextValue. */
    const uint8_t* default_text_value;
    /** Byte length of default_text_value. */
    size_t default_text_value_size;
    /** LinkedTo pin reference array entries. */
    const lu_blueprint_pin_ref* linked_to;
    /** Number of entries in linked_to. */
    size_t linked_to_count;
    /** SubPins pin reference array entries. */
    const lu_blueprint_pin_ref* sub_pins;
    /** Number of entries in sub_pins. */
    size_t sub_pins_count;
    /** ParentPin single pin reference. */
    lu_blueprint_pin_ref parent_pin;
    /** ReferencePassThroughConnection single pin reference. */
    lu_blueprint_pin_ref reference_pass_through_connection;
    /** Editor-only PersistentGuid in little-endian bytes per word. */
    uint8_t persistent_guid[16];
    /** Editor-only Flags; only persistent bits 0..7 are accepted. */
    uint32_t flags;
} lu_blueprint_pin_desc;

/** One owning-node optimized Pins array entry. */
typedef struct lu_blueprint_pin_array_entry {
    /** Nonzero for a null pin pointer (4-byte true marker, no body). */
    uint8_t is_null;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** Pin body descriptor for non-null entries; ignored for null entries. */
    const lu_blueprint_pin_desc* pin;
} lu_blueprint_pin_array_entry;

/** Encodes one inline FEdGraphTerminalType record. Output uses format byte
 * order; release with lu_buffer_release. On failure outputs remain unchanged. */
LU_API lu_status lu_blueprint_encode_terminal_type(const lu_package* package,
                                                   const lu_blueprint_terminal_type_desc* terminal,
                                                   const lu_blueprint_format* format,
                                                   uint8_t** out_data, size_t* out_size,
                                                   lu_error* error);

/** Encodes one FEdGraphPinType record with its optional inline map terminal
 * type. UE4 < 324 is refused with UNSUPPORTED_OPERATION. Pre-26 legacy
 * container flags are emitted from container_type when representable. */
LU_API lu_status lu_blueprint_encode_pin_type(const lu_package* package,
                                              const lu_blueprint_pin_type_desc* pin_type,
                                              const lu_blueprint_format* format, uint8_t** out_data,
                                              size_t* out_size, lu_error* error);

/** Encodes one single pin reference record (ParentPin or
 * ReferencePassThroughConnection framing). */
LU_API lu_status lu_blueprint_encode_pin_ref(const lu_package* package,
                                             const lu_blueprint_pin_ref* reference,
                                             const lu_blueprint_format* format, uint8_t** out_data,
                                             size_t* out_size, lu_error* error);

/** Encodes a pin reference array (LinkedTo or SubPins framing). Entry count
 * above 65536 returns UNSUPPORTED_OPERATION. */
LU_API lu_status lu_blueprint_encode_pin_ref_array(
    const lu_package* package, const lu_blueprint_pin_ref* entries, size_t entry_count,
    const lu_blueprint_format* format, uint8_t** out_data, size_t* out_size, lu_error* error);

/** Encodes one complete UEdGraphPin::Serialize body. Both copies of OwningNode
 * and PinId appear in array entries when this body is used there. */
LU_API lu_status lu_blueprint_encode_pin(const lu_package* package,
                                         const lu_blueprint_pin_desc* pin,
                                         const lu_blueprint_format* format, uint8_t** out_data,
                                         size_t* out_size, lu_error* error);

/** Encodes an owning-node optimized Pins array including duplicate reference
 * header and pin body per non-null entry. Requires Blueprints >= 4
 * (EdGraphPinOptimized); older formats return UNSUPPORTED_OPERATION. */
LU_API lu_status lu_blueprint_encode_pin_array(
    const lu_package* package, const lu_blueprint_pin_array_entry* entries, size_t entry_count,
    const lu_blueprint_format* format, uint8_t** out_data, size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

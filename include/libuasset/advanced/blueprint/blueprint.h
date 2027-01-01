// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H

#include <libuasset/advanced/package/decode_context.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Version snapshot controlling Blueprint graph wire decoding.
 *
 * The decoder takes byte order and all version gates from this structure; the
 * package argument supplies the name table and import/export table sizes only.
 * Initialize with zeroes and set struct_size to sizeof(uasset_blueprint_format),
 * or leave struct_size zero; a nonzero struct_size smaller than the structure
 * is rejected.
 */
typedef struct uasset_blueprint_format {
    /** Size of this structure in bytes; 0 or at least sizeof(uasset_blueprint_format). */
    uint32_t struct_size;
    /** Nonzero for byte-swapped (big-endian) multi-byte fields; must be 0 or 1. */
    uint8_t swapped;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** UE4 object version (FileVersionUE4). */
    int32_t file_version_ue4;
    /**
     * FBlueprintsObjectVersion gates. AdvancedContainerSupport is 6 and
     * EdGraphPinOptimized is 4 (optimized Pins array gate).
     */
    int32_t blueprints_object_version;
    /**
     * FFrameworkObjectVersion gates: EdGraphPinContainerType is 26 and
     * PinsStoreFName is 31.
     */
    int32_t framework_object_version;
    /** FReleaseObjectVersion; PinTypeIncludesUObjectWrapperFlag is 32. */
    int32_t release_object_version;
    /**
     * FUE5MainStreamObjectVersion; EdGraphPinSourceIndex is 50 (SourceIndex
     * pin body field gate).
     */
    int32_t ue5_main_stream_version;
    /**
     * FUE5ReleaseStreamObjectVersion; BlueprintPinsUseRealNumbers is 29 and
     * SerializeFloatPinDefaultValuesAsSinglePrecision is 36.
     */
    int32_t ue5_release_stream_version;
    /**
     * Nonzero when editor-only data is present and not filtered for the
     * decoded pin body. Controls PinFriendlyName, PersistentGuid and Flags.
     * Must be 0 or 1.
     */
    uint8_t has_editor_only_data;
    /** Reserved padding; must be zero. */
    uint8_t reserved2[3];
} uasset_blueprint_format;

/**
 * Decoded FEdGraphPinType with an optional inline FEdGraphTerminalType.
 *
 * Per-pin string fields are owned UTF-8-style buffers released by
 * uasset_string_release or uasset_blueprint_pin_type_release. FName references are
 * resolved through the supplied package name table (a nonzero FName number is
 * rendered as "_<number>"). Legacy FString pin names convert UTF-16 to UTF-8
 * and pass ANSI bytes through unchanged, documented as raw legacy bytes.
 *
 * The *_normalized fields report post-load category text after the documented
 * version fixups; the primary fields always report the stored category text.
 * Before FUE5ReleaseStreamObjectVersion BlueprintPinsUseRealNumbers (29),
 * "double" maps to "real" and "float" maps to "double"; before
 * FileVersionUE4 ADDED_SOFT_OBJECT_PATH (514), "asset" maps to "softobject"
 * and "assetclass" maps to "softclass". The fixups apply to PinCategory and
 * TerminalCategory only.
 */
typedef struct uasset_blueprint_pin_type {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** Owned resolved PinCategory text as stored. */
    uasset_string pin_category;
    /** Owned resolved PinCategory text after load-time version fixups. */
    uasset_string pin_category_normalized;
    /** Owned resolved PinSubCategory text. */
    uasset_string pin_sub_category;
    /** Raw PinSubCategoryObject package index (0 is null). */
    int32_t pin_sub_category_object;
    /** Nonzero when the stored PinSubCategoryObject reference was nonzero. */
    uint8_t has_pin_sub_category_object;
    /** Container kind: 0=None, 1=Array, 2=Set, 3=Map. */
    uint8_t container_type;
    /** Nonzero when a Map inline terminal type followed the container field. */
    uint8_t has_terminal_type;
    /** Nonzero when categories were stored as FName; zero for legacy FString. */
    uint8_t pin_category_is_fname;
    /** Owned resolved TerminalCategory text as stored; empty when has_terminal_type is 0. */
    uasset_string terminal_category;
    /** Owned resolved TerminalCategory text after version fixups; empty when has_terminal_type is
     * 0. */
    uasset_string terminal_category_normalized;
    /** Owned resolved TerminalSubCategory text; empty when has_terminal_type is 0. */
    uasset_string terminal_sub_category;
    /** Raw TerminalSubCategoryObject package index (0 is null). */
    int32_t terminal_sub_category_object;
    /** Nonzero when the stored TerminalSubCategoryObject reference was nonzero. */
    uint8_t has_terminal_sub_category_object;
    /** Nonzero when bTerminalIsConst was stored as 1. */
    uint8_t terminal_is_const;
    /** Nonzero when bTerminalIsWeakPointer was stored as 1. */
    uint8_t terminal_is_weak_pointer;
    /** Nonzero when bTerminalIsUObjectWrapper was stored as 1. */
    uint8_t terminal_is_uobject_wrapper;
    /** Nonzero when bIsReference was stored as 1. */
    uint8_t pin_is_reference;
    /** Nonzero when bIsWeakPointer was stored as 1. */
    uint8_t pin_is_weak_pointer;
    /** Nonzero when bIsConst was stored as 1. */
    uint8_t pin_is_const;
    /** Nonzero when bIsUObjectWrapper was stored as 1. */
    uint8_t pin_is_uobject_wrapper;
    /** Nonzero when bSerializeAsSinglePrecisionFloat was stored as 1. */
    uint8_t pin_is_single_precision;
    /** Nonzero when the FSimpleMemberReference block was present. */
    uint8_t has_member_reference;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Raw MemberParent package index (0 is null). */
    int32_t member_parent_ref;
    /** Stored MemberName FName reference. */
    uasset_name_ref member_name;
    /** FGuid words A, B, C, D stored as little-endian bytes per word. */
    uint8_t member_guid[16];
} uasset_blueprint_pin_type;

/**
 * Kind of a decoded single pin reference record.
 */
typedef enum uasset_blueprint_pin_ref_kind {
    /** Null pin reference (bNullPtr was 1). */
    UASSET_BLUEPRINT_PIN_REF_NULL = 0,
    /** Non-null pin reference carrying an owning node index and pin GUID. */
    UASSET_BLUEPRINT_PIN_REF_RECORD = 1
} uasset_blueprint_pin_ref_kind;

/**
 * One decoded pin reference from LinkedTo/SubPins arrays or single references.
 *
 * This module decodes the reference header only. The owning UEdGraphPin body
 * and the owning-node optimized Pins array (which embeds full pin bodies) are
 * deliberately outside this module's scope.
 */
typedef struct uasset_blueprint_pin_ref {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** One of uasset_blueprint_pin_ref_kind. */
    uint32_t kind;
    /** Raw OwningNode package index when kind is RECORD; 0 for NULL. */
    int32_t owning_node;
    /** FGuid words A, B, C, D stored as little-endian bytes per word. */
    uint8_t pin_id[16];
} uasset_blueprint_pin_ref;

/**
 * Decoded FText field span and outer header from a UEdGraphPin body.
 *
 * offset and size are relative to the start of the UEdGraphPin body passed to
 * uasset_blueprint_decode_pin (or to the individual pin body inside a pin array).
 * The bytes are preserved exactly; flags and history are the validated FText
 * header values. Missing optional fields have present == 0 and zero offsets.
 */
typedef struct uasset_blueprint_text_span {
    /** Body-relative start offset of the FText record. */
    uint64_t offset;
    /** FText record byte length. */
    uint64_t size;
    /** Stored FText flags word. */
    uint32_t flags;
    /** Stored ETextHistoryType value. */
    int8_t history;
    /** Nonzero when this optional FText field was present. */
    uint8_t present;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_text_span;

/**
 * Owned list of decoded pin references.
 */
typedef struct uasset_blueprint_pin_ref_list uasset_blueprint_pin_ref_list;

/**
 * Decoded UEdGraphPin::Serialize body.
 *
 * Owned strings and nested objects are released by uasset_blueprint_pin_release;
 * lists returned from a pin array are owned by that list.
 */
typedef struct uasset_blueprint_pin {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** Nonzero for a null pin entry in an owning-node Pins array. */
    uint8_t is_null;
    /** Nonzero when PinName was stored as FName; zero for legacy FString. */
    uint8_t pin_name_is_fname;
    /** Nonzero when editor-only PinFriendlyName was present. */
    uint8_t has_friendly_name;
    /** Nonzero when SourceIndex was present for UE5MainStream >= 50. */
    uint8_t has_source_index;
    /** Nonzero when DefaultObject was a nonzero package index. */
    uint8_t has_default_object;
    /** Nonzero when editor-only PersistentGuid was present. */
    uint8_t has_persistent_guid;
    /** Nonzero when editor-only Flags was present. */
    uint8_t has_flags;
    /** Stored EDirection value. */
    uint8_t direction;
    /** Raw OwningNode package index (0 is null). */
    int32_t owning_node;
    /** Stored PinId FGuid as little-endian bytes per word. */
    uint8_t pin_id[16];
    /** Owned resolved PinName text. */
    uasset_string pin_name;
    /** Stored PinName FName reference when pin_name_is_fname is nonzero. */
    uasset_name_ref pin_name_ref;
    /** Validated editor-only PinFriendlyName span and header. */
    uasset_blueprint_text_span friendly_name;
    /** Stored SourceIndex when has_source_index is nonzero. */
    int32_t source_index;
    /** Owned PinToolTip text. */
    uasset_string pin_tool_tip;
    /** Decoded PinType record, including owned string fields. */
    uasset_blueprint_pin_type pin_type;
    /** Owned DefaultValue text. */
    uasset_string default_value;
    /** Owned AutogeneratedDefaultValue text. */
    uasset_string autogenerated_default_value;
    /** Raw DefaultObject package index (0 is null). */
    int32_t default_object;
    /** Validated DefaultTextValue FText span and header. */
    uasset_blueprint_text_span default_text_value;
    /** Owned LinkedTo pin reference array. */
    uasset_blueprint_pin_ref_list* linked_to;
    /** Owned SubPins pin reference array. */
    uasset_blueprint_pin_ref_list* sub_pins;
    /** Decoded ParentPin reference. */
    uasset_blueprint_pin_ref parent_pin;
    /** Decoded ReferencePassThroughConnection reference. */
    uasset_blueprint_pin_ref reference_pass_through_connection;
    /** Editor-only PersistentGuid bytes when has_persistent_guid is nonzero. */
    uint8_t persistent_guid[16];
    /** Editor-only Flags bitfield when has_flags is nonzero. */
    uint32_t flags;
    /** Nonzero when editor-only Flags bit 0 (bHidden) was set. */
    uint8_t is_hidden;
    /** Nonzero when editor-only Flags bit 1 (bNotConnectable) was set. */
    uint8_t is_not_connectable;
    /** Nonzero when editor-only Flags bit 2 (bDefaultValueIsReadOnly) was set. */
    uint8_t is_default_value_read_only;
    /** Nonzero when editor-only Flags bit 3 (bDefaultValueIgnored) was set. */
    uint8_t is_default_value_ignored;
    /** Nonzero when editor-only Flags bit 4 (bAdvancedView) was set. */
    uint8_t is_advanced_view;
    /** Nonzero when editor-only Flags bit 5 (bOrphanedPin) was set. */
    uint8_t is_orphaned_pin;
    /** Nonzero when editor-only Flags bit 6 (bHasSnappedChild) was set. */
    uint8_t has_snapped_child;
    /** Nonzero when editor-only Flags bit 7 (bHasSnappedParent) was set. */
    uint8_t has_snapped_parent;
} uasset_blueprint_pin;

/**
 * Owned list of decoded owning-node Pins array entries.
 */
typedef struct uasset_blueprint_pin_list uasset_blueprint_pin_list;

/**
 * Converts a decode context into a Blueprint format.
 *
 * Validates context->struct_size (0 or at least sizeof(uasset_decode_context)),
 * requires every presence flag to be 0 or 1, and requires all six streams the
 * Blueprint wire decoder consumes (file_version_ue4, blueprints_object_version,
 * framework_object_version, release_object_version, ue5_main_stream_version,
 * ue5_release_stream_version) to be present. swapped and has_editor_only_data
 * are copied from the context. Callers that need to supply streams the
 * package cannot resolve pass an explicit uasset_blueprint_format to the
 * decoder directly.
 * The missing streams are checked in uasset_decode_context_missing
 * enumeration order; the first missing field returns UASSET_ERROR_SCHEMA_UNRESOLVED
 * with a message naming that field and out remains unchanged. On success out
 * receives struct_size, swapped and all version fields. error may be NULL.
 * This function does not allocate.
 */
UASSET_API uasset_status uasset_decode_context_to_blueprint_format(
    const uasset_decode_context* context, uasset_blueprint_format* out, uasset_error* error);

/**
 * Resolves a Blueprint format directly from a package.
 *
 * Equivalent to uasset_package_resolve_decode_context followed by
 * uasset_decode_context_to_blueprint_format. Because the FFrameworkObjectVersion,
 * FUE5MainStreamObjectVersion and FUE5ReleaseStreamObjectVersion GUID keys are
 * not enumerated by the specifications, a package-derived format is unresolved
 * for wire decoding and UASSET_ERROR_SCHEMA_UNRESOLVED is returned naming the
 * first missing stream with out unchanged. Fail-closed by design: callers
 * decoding pins or variables from such packages pass an explicit
 * uasset_blueprint_format to the explicit-format decoder entry points. error
 * may be NULL.
 * This function does not allocate.
 */
UASSET_API uasset_status uasset_package_blueprint_format(const uasset_package* package,
                                                         uasset_blueprint_format* out,
                                                         uasset_error* error);

/**
 * Decodes one FEdGraphPinType custom record (with optional inline
 * FEdGraphTerminalType when the container is a Map).
 *
 * Layout follows Specifications/19-Blueprints/Graphs-And-Pins.md sections 5.1
 * and 5.2: FName categories for framework >= 31 and legacy FString before;
 * inline terminal type in the modern Map branch or legacy bIsMap branch;
 * FSimpleMemberReference at UE4 >= 355; bIsConst at UE4 >= 456;
 * bIsUObjectWrapper at Release >= 32; bSerializeAsSinglePrecisionFloat at
 * UE5ReleaseStream >= 36. TerminalCategory and TerminalSubCategory follow the
 * same PinsStoreFName (framework >= 31) FName/FString gate per section 5.1.
 * Stored PinCategory and TerminalCategory text is reported in pin_category and
 * terminal_category; load-time version fixups (double/float to real/double
 * before BlueprintPinsUseRealNumbers >= 29; asset/assetclass to
 * softobject/softclass before ADDED_SOFT_OBJECT_PATH >= 514) are reported in
 * pin_category_normalized and terminal_category_normalized.
 *
 * UE4 < 324 (pre-EDGRAPHPINTYPE_SERIALIZATION) is rejected with
 * UASSET_ERROR_UNSUPPORTED_OPERATION. Package-index fields, including MemberParent,
 * accept 0 and validate nonzero values against the package import/export
 * tables; out-of-range values are UASSET_ERROR_MALFORMED_PROPERTY. Unknown FName
 * indexes, truncation, invalid container kinds and archive booleans other than
 * 0/1 are also UASSET_ERROR_MALFORMED_PROPERTY.
 *
 * On success out receives struct_size and owned strings, and out_consumed
 * receives the number of bytes read. On failure out and out_consumed are
 * unchanged. Release owned strings with uasset_blueprint_pin_type_release (or
 * release each field with uasset_string_release; release treats NULL as empty).
 * The full UEdGraphPin payload, reflected graph/node properties and the
 * optimized owning-node Pins array are out of scope for this module.
 */
UASSET_API uasset_status uasset_blueprint_decode_pin_type(const uasset_package* package,
                                                          const uint8_t* data, size_t size,
                                                          const uasset_blueprint_format* format,
                                                          uasset_blueprint_pin_type* out,
                                                          size_t* out_consumed,
                                                          uasset_error* error);

/**
 * Releases owned strings in value and zeroes the structure. NULL is ignored.
 * Safe after individual uasset_string_release calls because released strings have
 * NULL data.
 */
UASSET_API void uasset_blueprint_pin_type_release(uasset_blueprint_pin_type* value);

/**
 * Decodes one single pin reference record (ParentPin or
 * ReferencePassThroughConnection framing).
 *
 * Reads a generic 4-byte archive bool (strict 0/1). A null marker consumes
 * only those 4 bytes and yields UASSET_BLUEPRINT_PIN_REF_NULL; a non-null marker is
 * followed by a 4-byte OwningNode package index and a 16-byte FGuid. No pin
 * body follows. On failure out and out_consumed are unchanged.
 */
UASSET_API uasset_status uasset_blueprint_decode_pin_ref(const uasset_package* package,
                                                         const uint8_t* data, size_t size,
                                                         const uasset_blueprint_format* format,
                                                         uasset_blueprint_pin_ref* out,
                                                         size_t* out_consumed, uasset_error* error);

/**
 * Decodes a pin reference array (LinkedTo or SubPins framing).
 *
 * Reads a non-negative int32 entry count followed by that many entries, each
 * using the single pin reference encoding. The count is bounded by the
 * remaining input (at least four bytes per entry) and by a 65536-entry cap;
 * counts above the cap return UASSET_ERROR_UNSUPPORTED_OPERATION. No pin bodies
 * follow. On success *out receives an owned list released with
 * uasset_blueprint_pin_ref_list_release; on failure *out and out_consumed are
 * unchanged.
 */
UASSET_API uasset_status uasset_blueprint_decode_pin_ref_array(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_blueprint_format* format, uasset_blueprint_pin_ref_list** out,
    size_t* out_consumed, uasset_error* error);

/**
 * Returns the number of entries in a pin reference list, or 0 for NULL.
 */
UASSET_API uint32_t uasset_blueprint_pin_ref_list_count(const uasset_blueprint_pin_ref_list* list);

/**
 * Copies one pin reference from list into out. On failure out is unchanged;
 * error may be NULL.
 */
UASSET_API uasset_status
uasset_blueprint_pin_ref_list_get(const uasset_blueprint_pin_ref_list* list, uint32_t index,
                                  uasset_blueprint_pin_ref* out, uasset_error* error);

/**
 * Releases an owned pin reference list. NULL is ignored.
 */
UASSET_API void uasset_blueprint_pin_ref_list_release(uasset_blueprint_pin_ref_list* list);

/**
 * Decodes one full UEdGraphPin::Serialize body.
 *
 * The caller supplies the pin body bytes (after any owning-node array
 * reference header). Field order and version gates follow
 * Specifications/19-Blueprints/Graphs-And-Pins.md section 4. Pin friendly
 * name, PersistentGuid and Flags are read only when the format requests
 * editor-only data. Editor-only Flags are exposed both raw and as the
 * documented persistent bit meanings (is_hidden through has_snapped_parent);
 * transacting-only bits remain visible only in raw flags. FText fields are
 * structurally validated and their exact wire span/header are returned; the
 * complete FText tree is not materialized.
 * Owned outputs are released with uasset_blueprint_pin_release. On failure out and
 * out_consumed are unchanged; earlier UE4 < 324 pin layouts return
 * UASSET_ERROR_UNSUPPORTED_OPERATION. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_decode_pin(const uasset_package* package,
                                                     const uint8_t* data, size_t size,
                                                     const uasset_blueprint_format* format,
                                                     uasset_blueprint_pin* out,
                                                     size_t* out_consumed, uasset_error* error);

/**
 * Releases owned strings, lists and nested outputs in a standalone pin.
 * NULL is ignored. Do not call on pins borrowed from a pin list.
 */
UASSET_API void uasset_blueprint_pin_release(uasset_blueprint_pin* value);

/**
 * Decodes an owning-node optimized Pins array.
 *
 * Uses section 3.1 framing: non-negative int32 count, then per entry a strict
 * 4-byte null marker; non-null entries carry a reference header (OwningNode,
 * PinId) followed by the full UEdGraphPin body. Both copies of OwningNode and
 * PinId must match. Null entries are retained in wire order with is_null set.
 * A count above 65536 returns UASSET_ERROR_UNSUPPORTED_OPERATION. On success *out
 * receives an owned list released with uasset_blueprint_pin_list_release; on
 * failure *out and out_consumed are unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_decode_pin_array(const uasset_package* package,
                                                           const uint8_t* data, size_t size,
                                                           const uasset_blueprint_format* format,
                                                           uasset_blueprint_pin_list** out,
                                                           size_t* out_consumed,
                                                           uasset_error* error);

/** Returns the number of entries in a pin list, or 0 for NULL. */
UASSET_API uint32_t uasset_blueprint_pin_list_count(const uasset_blueprint_pin_list* list);

/**
 * Borrows one pin entry from a list. The pointer remains valid until the list
 * is released. Returns NULL for NULL list or out-of-range index.
 */
UASSET_API const uasset_blueprint_pin*
uasset_blueprint_pin_list_get(const uasset_blueprint_pin_list* list, uint32_t index);

/** Releases an owned pin list and all nested pin outputs. NULL is ignored. */
UASSET_API void uasset_blueprint_pin_list_release(uasset_blueprint_pin_list* list);

/**
 * Materializes semantic UTF-8 text from a validated pin FText field span.
 *
 * body and body_size identify the complete pin body bytes that produced the
 * span (standalone uasset_blueprint_decode_pin input, or one pin body inside a pin
 * list). format supplies byte order and validation rules; gates may be NULL
 * (all auto) or supply FText layout gates. The record is decoded
 * through uasset_package_decode_ftext_value. None culture-invariant strings, Base
 * SourceString, Transform of an ASCII materialized source, and format
 * histories with zero arguments materialize their source/template text.
 * Histories that require runtime formatting, culture, string-table or
 * generator data return UASSET_ERROR_UNSUPPORTED_OPERATION; unknown histories or
 * unresolved gates propagate the public FText decoder rejection. out receives
 * an owned uasset_string released with uasset_string_release. On failure out is
 * unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_pin_text_materialize(
    const uasset_package* package, const uint8_t* body, size_t body_size,
    const uasset_blueprint_format* format, const uasset_blueprint_text_span* span,
    const uasset_ftext_decode_gates* gates, uasset_string* out, uasset_error* error);

/**
 * Decodes an owning-node optimized Pins array from an explicit export offset.
 *
 * offset is a caller-verified export-payload offset, normally the native
 * Pins block start. The Blueprint format must satisfy the EdGraphPinOptimized
 * gate (FBlueprintsObjectVersion >= 4); older optimization layouts return
 * UASSET_ERROR_UNSUPPORTED_OPERATION. The array must fit inside the export payload;
 * out_consumed receives the number of payload bytes consumed from offset.
 */
UASSET_API uasset_status uasset_blueprint_decode_node_pins_explicit(
    const uasset_package* package, uint32_t export_index, uint64_t offset,
    const uasset_blueprint_format* format, uasset_blueprint_pin_list** out, size_t* out_consumed,
    uasset_error* error);

/** Caller-supplied inline FEdGraphTerminalType fields used when a map pin type
 * is encoded. Terminal category references follow the PinsStoreFName gate
 * (FString legacy form resolved from the name when framework < 31). All
 * boolean fields must be 0 or 1; fields gated out by the format must be zero. */
typedef struct uasset_blueprint_terminal_type_desc {
    /** TerminalCategory FName reference. */
    uasset_name_ref category;
    /** TerminalSubCategory FName reference. */
    uasset_name_ref sub_category;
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
} uasset_blueprint_terminal_type_desc;

/** Caller-supplied FEdGraphPinType descriptor. FName references are used for
 * PinCategory/PinSubCategory when Framework >= PinsStoreFName (31). Before
 * that gate the UTF-8 text pointers are encoded as FStrings; when a text
 * pointer is NULL the corresponding FName reference is resolved and converted
 * to UTF-8 instead. Text pointers are ignored for modern FName output. */
typedef struct uasset_blueprint_pin_type_desc {
    /** Size of this structure; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** PinCategory FName reference (modern FName form). */
    uasset_name_ref pin_category;
    /** PinSubCategory FName reference (modern FName form). */
    uasset_name_ref pin_sub_category;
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
    uasset_name_ref member_name;
    /** FSimpleMemberReference MemberGuid in little-endian bytes per word. */
    uint8_t member_guid[16];
    /** Inline map value terminal type; used only when container_type is Map. */
    uasset_blueprint_terminal_type_desc terminal;
} uasset_blueprint_pin_type_desc;

/** Caller-supplied UEdGraphPin::Serialize body descriptor.
 *
 * Field order, version gates and widths follow Graphs-And-Pins section 4.
 * FText fields are supplied as complete, validated native FText record bytes:
 * friendly_name when editor-only data is enabled, default_text_value always.
 * PinType is validated and encoded with the same rules as
 * uasset_blueprint_encode_pin_type. PersistentGuid and Flags are written only when
 * editor-only data is enabled; transacting-only flag bits are refused. */
typedef struct uasset_blueprint_pin_desc {
    /** Size of this structure; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Raw OwningNode package index (0 is null). */
    int32_t owning_node;
    /** PinId FGuid in little-endian bytes per word. */
    uint8_t pin_id[16];
    /** PinName FName reference for Framework >= PinsStoreFName (31). */
    uasset_name_ref pin_name;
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
    uasset_blueprint_pin_type_desc pin_type;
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
    const uasset_blueprint_pin_ref* linked_to;
    /** Number of entries in linked_to. */
    size_t linked_to_count;
    /** SubPins pin reference array entries. */
    const uasset_blueprint_pin_ref* sub_pins;
    /** Number of entries in sub_pins. */
    size_t sub_pins_count;
    /** ParentPin single pin reference. */
    uasset_blueprint_pin_ref parent_pin;
    /** ReferencePassThroughConnection single pin reference. */
    uasset_blueprint_pin_ref reference_pass_through_connection;
    /** Editor-only PersistentGuid in little-endian bytes per word. */
    uint8_t persistent_guid[16];
    /**
     * Editor-only Flags bitfield. Persistent bits 0..7 are accepted; unknown
     * and transacting-only bits are refused on encode (decode preserves the
     * raw stored value in the decoded pin).
     */
    uint32_t flags;
} uasset_blueprint_pin_desc;

/** One owning-node optimized Pins array entry. */
typedef struct uasset_blueprint_pin_array_entry {
    /** Nonzero for a null pin pointer (4-byte true marker, no body). */
    uint8_t is_null;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** Pin body descriptor for non-null entries; ignored for null entries. */
    const uasset_blueprint_pin_desc* pin;
} uasset_blueprint_pin_array_entry;

/** Encodes one inline FEdGraphTerminalType record. Output uses format byte
 * order; release with uasset_buffer_release. On failure outputs remain unchanged. */
UASSET_API uasset_status uasset_blueprint_encode_terminal_type(
    const uasset_package* package, const uasset_blueprint_terminal_type_desc* terminal,
    const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Encodes one FEdGraphPinType record with its optional inline map terminal
 * type. UE4 < 324 is refused with UNSUPPORTED_OPERATION. Pre-26 legacy
 * container flags are emitted from container_type when representable. */
UASSET_API uasset_status uasset_blueprint_encode_pin_type(
    const uasset_package* package, const uasset_blueprint_pin_type_desc* pin_type,
    const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Encodes one single pin reference record (ParentPin or
 * ReferencePassThroughConnection framing). */
UASSET_API uasset_status uasset_blueprint_encode_pin_ref(const uasset_package* package,
                                                         const uasset_blueprint_pin_ref* reference,
                                                         const uasset_blueprint_format* format,
                                                         uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error);

/** Encodes a pin reference array (LinkedTo or SubPins framing). Entry count
 * above 65536 returns UNSUPPORTED_OPERATION. */
UASSET_API uasset_status uasset_blueprint_encode_pin_ref_array(
    const uasset_package* package, const uasset_blueprint_pin_ref* entries, size_t entry_count,
    const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Encodes one complete UEdGraphPin::Serialize body. Both copies of OwningNode
 * and PinId appear in array entries when this body is used there. */
UASSET_API uasset_status uasset_blueprint_encode_pin(const uasset_package* package,
                                                     const uasset_blueprint_pin_desc* pin,
                                                     const uasset_blueprint_format* format,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error);

/** Encodes an owning-node optimized Pins array including duplicate reference
 * header and pin body per non-null entry. Requires Blueprints >= 4
 * (EdGraphPinOptimized); older formats return UNSUPPORTED_OPERATION. */
UASSET_API uasset_status uasset_blueprint_encode_pin_array(
    const uasset_package* package, const uasset_blueprint_pin_array_entry* entries,
    size_t entry_count, const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H */

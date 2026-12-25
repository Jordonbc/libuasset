#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H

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
 * Initialize with zeroes and set struct_size to sizeof(lu_blueprint_format),
 * or leave struct_size zero; a nonzero struct_size smaller than the structure
 * is rejected.
 */
typedef struct lu_blueprint_format {
    /** Size of this structure in bytes; 0 or at least sizeof(lu_blueprint_format). */
    uint32_t struct_size;
    /** Nonzero for byte-swapped (big-endian) multi-byte fields; must be 0 or 1. */
    uint8_t swapped;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** UE4 object version (FileVersionUE4). */
    int32_t file_version_ue4;
    /**
     * FBlueprintsObjectVersion gates. AdvancedContainerSupport is 6 and
     * EdGraphPinOptimized is 4; EdGraphPinOptimized is outside this decoder's
     * scope and is not consulted here.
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
     * FUE5MainStreamObjectVersion; EdGraphPinSourceIndex is 50 and is outside
     * this decoder's scope.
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
} lu_blueprint_format;

/**
 * Decoded FEdGraphPinType with an optional inline FEdGraphTerminalType.
 *
 * Per-pin string fields are owned UTF-8-style buffers released by
 * lu_string_release or lu_blueprint_pin_type_release. FName references are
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
typedef struct lu_blueprint_pin_type {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** Owned resolved PinCategory text as stored. */
    lu_string pin_category;
    /** Owned resolved PinCategory text after load-time version fixups. */
    lu_string pin_category_normalized;
    /** Owned resolved PinSubCategory text. */
    lu_string pin_sub_category;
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
    lu_string terminal_category;
    /** Owned resolved TerminalCategory text after version fixups; empty when has_terminal_type is
     * 0. */
    lu_string terminal_category_normalized;
    /** Owned resolved TerminalSubCategory text; empty when has_terminal_type is 0. */
    lu_string terminal_sub_category;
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
    lu_name_ref member_name;
    /** FGuid words A, B, C, D stored as little-endian bytes per word. */
    uint8_t member_guid[16];
} lu_blueprint_pin_type;

/**
 * Kind of a decoded single pin reference record.
 */
typedef enum lu_blueprint_pin_ref_kind {
    /** Null pin reference (bNullPtr was 1). */
    LU_BLUEPRINT_PIN_REF_NULL = 0,
    /** Non-null pin reference carrying an owning node index and pin GUID. */
    LU_BLUEPRINT_PIN_REF_RECORD = 1
} lu_blueprint_pin_ref_kind;

/**
 * One decoded pin reference from LinkedTo/SubPins arrays or single references.
 *
 * This module decodes the reference header only. The owning UEdGraphPin body
 * and the owning-node optimized Pins array (which embeds full pin bodies) are
 * deliberately outside this module's scope.
 */
typedef struct lu_blueprint_pin_ref {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** One of lu_blueprint_pin_ref_kind. */
    uint32_t kind;
    /** Raw OwningNode package index when kind is RECORD; 0 for NULL. */
    int32_t owning_node;
    /** FGuid words A, B, C, D stored as little-endian bytes per word. */
    uint8_t pin_id[16];
} lu_blueprint_pin_ref;

/**
 * Decoded FText field span and outer header from a UEdGraphPin body.
 *
 * offset and size are relative to the start of the UEdGraphPin body passed to
 * lu_blueprint_decode_pin (or to the individual pin body inside a pin array).
 * The bytes are preserved exactly; flags and history are the validated FText
 * header values. Missing optional fields have present == 0 and zero offsets.
 */
typedef struct lu_blueprint_text_span {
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
} lu_blueprint_text_span;

/**
 * Owned list of decoded pin references.
 */
typedef struct lu_blueprint_pin_ref_list lu_blueprint_pin_ref_list;

/**
 * Decoded UEdGraphPin::Serialize body.
 *
 * Owned strings and nested objects are released by lu_blueprint_pin_release;
 * lists returned from a pin array are owned by that list.
 */
typedef struct lu_blueprint_pin {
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
    lu_string pin_name;
    /** Stored PinName FName reference when pin_name_is_fname is nonzero. */
    lu_name_ref pin_name_ref;
    /** Validated editor-only PinFriendlyName span and header. */
    lu_blueprint_text_span friendly_name;
    /** Stored SourceIndex when has_source_index is nonzero. */
    int32_t source_index;
    /** Owned PinToolTip text. */
    lu_string pin_tool_tip;
    /** Decoded PinType record, including owned string fields. */
    lu_blueprint_pin_type pin_type;
    /** Owned DefaultValue text. */
    lu_string default_value;
    /** Owned AutogeneratedDefaultValue text. */
    lu_string autogenerated_default_value;
    /** Raw DefaultObject package index (0 is null). */
    int32_t default_object;
    /** Validated DefaultTextValue FText span and header. */
    lu_blueprint_text_span default_text_value;
    /** Owned LinkedTo pin reference array. */
    lu_blueprint_pin_ref_list* linked_to;
    /** Owned SubPins pin reference array. */
    lu_blueprint_pin_ref_list* sub_pins;
    /** Decoded ParentPin reference. */
    lu_blueprint_pin_ref parent_pin;
    /** Decoded ReferencePassThroughConnection reference. */
    lu_blueprint_pin_ref reference_pass_through_connection;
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
} lu_blueprint_pin;

/**
 * Owned list of decoded owning-node Pins array entries.
 */
typedef struct lu_blueprint_pin_list lu_blueprint_pin_list;

/**
 * Decodes one FEdGraphPinType custom record (with optional inline
 * FEdGraphTerminalType when the container is a Map).
 *
 * Layout follows Specifications/19-Blueprints/Graphs-And-Pins.md sections 5.1
 * and 5.2: FName categories for framework >= 31 and legacy FString before;
 * inline terminal type in the modern Map branch or legacy bIsMap branch;
 * FSimpleMemberReference at UE4 >= 355; bIsConst at UE4 >= 456;
 * bIsUObjectWrapper at Release >= 32; bSerializeAsSinglePrecisionFloat at
 * UE5ReleaseStream >= 36. TerminalCategory and TerminalSubCategory are always
 * FName per section 5.2. The spec does not gate them on PinsStoreFName.
 * Stored PinCategory and TerminalCategory text is reported in pin_category and
 * terminal_category; load-time version fixups (double/float to real/double
 * before BlueprintPinsUseRealNumbers >= 29; asset/assetclass to
 * softobject/softclass before ADDED_SOFT_OBJECT_PATH >= 514) are reported in
 * pin_category_normalized and terminal_category_normalized.
 *
 * UE4 < 324 (pre-EDGRAPHPINTYPE_SERIALIZATION) is rejected with
 * LU_ERROR_UNSUPPORTED_OPERATION. Package-index fields, including MemberParent,
 * accept 0 and validate nonzero values against the package import/export
 * tables; out-of-range values are LU_ERROR_MALFORMED_PROPERTY. Unknown FName
 * indexes, truncation, invalid container kinds and archive booleans other than
 * 0/1 are also LU_ERROR_MALFORMED_PROPERTY.
 *
 * On success out receives struct_size and owned strings, and out_consumed
 * receives the number of bytes read. On failure out and out_consumed are
 * unchanged. Release owned strings with lu_blueprint_pin_type_release (or
 * release each field with lu_string_release; release treats NULL as empty).
 * The full UEdGraphPin payload, reflected graph/node properties and the
 * optimized owning-node Pins array are out of scope for this module.
 */
LU_API lu_status lu_blueprint_decode_pin_type(const lu_package* package, const uint8_t* data,
                                              size_t size, const lu_blueprint_format* format,
                                              lu_blueprint_pin_type* out, size_t* out_consumed,
                                              lu_error* error);

/**
 * Releases owned strings in value and zeroes the structure. NULL is ignored.
 * Safe after individual lu_string_release calls because released strings have
 * NULL data.
 */
LU_API void lu_blueprint_pin_type_release(lu_blueprint_pin_type* value);

/**
 * Decodes one single pin reference record (ParentPin or
 * ReferencePassThroughConnection framing).
 *
 * Reads a generic 4-byte archive bool (strict 0/1). A null marker consumes
 * only those 4 bytes and yields LU_BLUEPRINT_PIN_REF_NULL; a non-null marker is
 * followed by a 4-byte OwningNode package index and a 16-byte FGuid. No pin
 * body follows. On failure out and out_consumed are unchanged.
 */
LU_API lu_status lu_blueprint_decode_pin_ref(const lu_package* package, const uint8_t* data,
                                             size_t size, const lu_blueprint_format* format,
                                             lu_blueprint_pin_ref* out, size_t* out_consumed,
                                             lu_error* error);

/**
 * Decodes a pin reference array (LinkedTo or SubPins framing).
 *
 * Reads a non-negative int32 entry count followed by that many entries, each
 * using the single pin reference encoding. The count is bounded by the
 * remaining input (at least four bytes per entry) and by a 65536-entry cap;
 * counts above the cap return LU_ERROR_UNSUPPORTED_OPERATION. No pin bodies
 * follow. On success *out receives an owned list released with
 * lu_blueprint_pin_ref_list_release; on failure *out and out_consumed are
 * unchanged.
 */
LU_API lu_status lu_blueprint_decode_pin_ref_array(const lu_package* package, const uint8_t* data,
                                                   size_t size, const lu_blueprint_format* format,
                                                   lu_blueprint_pin_ref_list** out,
                                                   size_t* out_consumed, lu_error* error);

/**
 * Returns the number of entries in a pin reference list, or 0 for NULL.
 */
LU_API uint32_t lu_blueprint_pin_ref_list_count(const lu_blueprint_pin_ref_list* list);

/**
 * Copies one pin reference from list into out. On failure out is unchanged;
 * error may be NULL.
 */
LU_API lu_status lu_blueprint_pin_ref_list_get(const lu_blueprint_pin_ref_list* list,
                                               uint32_t index, lu_blueprint_pin_ref* out,
                                               lu_error* error);

/**
 * Releases an owned pin reference list. NULL is ignored.
 */
LU_API void lu_blueprint_pin_ref_list_release(lu_blueprint_pin_ref_list* list);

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
 * Owned outputs are released with lu_blueprint_pin_release. On failure out and
 * out_consumed are unchanged; earlier UE4 < 324 pin layouts return
 * LU_ERROR_UNSUPPORTED_OPERATION. error may be NULL.
 */
LU_API lu_status lu_blueprint_decode_pin(const lu_package* package, const uint8_t* data,
                                         size_t size, const lu_blueprint_format* format,
                                         lu_blueprint_pin* out, size_t* out_consumed,
                                         lu_error* error);

/**
 * Releases owned strings, lists and nested outputs in a standalone pin.
 * NULL is ignored. Do not call on pins borrowed from a pin list.
 */
LU_API void lu_blueprint_pin_release(lu_blueprint_pin* value);

/**
 * Decodes an owning-node optimized Pins array.
 *
 * Uses section 3.1 framing: non-negative int32 count, then per entry a strict
 * 4-byte null marker; non-null entries carry a reference header (OwningNode,
 * PinId) followed by the full UEdGraphPin body. Both copies of OwningNode and
 * PinId must match. Null entries are retained in wire order with is_null set.
 * A count above 65536 returns LU_ERROR_UNSUPPORTED_OPERATION. On success *out
 * receives an owned list released with lu_blueprint_pin_list_release; on
 * failure *out and out_consumed are unchanged. error may be NULL.
 */
LU_API lu_status lu_blueprint_decode_pin_array(const lu_package* package, const uint8_t* data,
                                               size_t size, const lu_blueprint_format* format,
                                               lu_blueprint_pin_list** out, size_t* out_consumed,
                                               lu_error* error);

/** Returns the number of entries in a pin list, or 0 for NULL. */
LU_API uint32_t lu_blueprint_pin_list_count(const lu_blueprint_pin_list* list);

/**
 * Borrows one pin entry from a list. The pointer remains valid until the list
 * is released. Returns NULL for NULL list or out-of-range index.
 */
LU_API const lu_blueprint_pin* lu_blueprint_pin_list_get(const lu_blueprint_pin_list* list,
                                                         uint32_t index);

/** Releases an owned pin list and all nested pin outputs. NULL is ignored. */
LU_API void lu_blueprint_pin_list_release(lu_blueprint_pin_list* list);

/**
 * Materializes semantic UTF-8 text from a validated pin FText field span.
 *
 * body and body_size identify the complete pin body bytes that produced the
 * span (standalone lu_blueprint_decode_pin input, or one pin body inside a pin
 * list). format supplies byte order and validation rules; gates may be NULL
 * (all auto) or supply FText layout gates. The record is decoded
 * through lu_package_decode_ftext_value. None culture-invariant strings, Base
 * SourceString, Transform of an ASCII materialized source, and format
 * histories with zero arguments materialize their source/template text.
 * Histories that require runtime formatting, culture, string-table or
 * generator data return LU_ERROR_UNSUPPORTED_OPERATION; unknown histories or
 * unresolved gates propagate the public FText decoder rejection. out receives
 * an owned lu_string released with lu_string_release. On failure out is
 * unchanged. error may be NULL.
 */
LU_API lu_status lu_blueprint_pin_text_materialize(const lu_package* package, const uint8_t* body,
                                                   size_t body_size,
                                                   const lu_blueprint_format* format,
                                                   const lu_blueprint_text_span* span,
                                                   const lu_ftext_decode_gates* gates,
                                                   lu_string* out, lu_error* error);

/**
 * Decodes an owning-node optimized Pins array from an explicit export offset.
 *
 * offset is a caller-verified export-payload offset, normally the native
 * Pins block start. The Blueprint format must satisfy the EdGraphPinOptimized
 * gate (FBlueprintsObjectVersion >= 4); older optimization layouts return
 * LU_ERROR_UNSUPPORTED_OPERATION. The array must fit inside the export payload;
 * out_consumed receives the number of payload bytes consumed from offset.
 */
LU_API lu_status lu_blueprint_decode_node_pins_explicit(const lu_package* package,
                                                        uint32_t export_index, uint64_t offset,
                                                        const lu_blueprint_format* format,
                                                        lu_blueprint_pin_list** out,
                                                        size_t* out_consumed, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_H */

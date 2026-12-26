#ifndef LIBUASSET_ADVANCED_PACKAGE_EXPORT_PREFIX_H
#define LIBUASSET_ADVANCED_PACKAGE_EXPORT_PREFIX_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Framing mode used to locate one export's tagged UObject script prefix.
 */
typedef enum uasset_export_prefix_framing {
    /** No framing mode was selected. */
    UASSET_EXPORT_PREFIX_FRAMING_UNKNOWN = 0,
    /** UE5 >= 1010 authoritative ScriptSerializationStart/EndOffset range. */
    UASSET_EXPORT_PREFIX_FRAMING_MODERN_OFFSETS = 1,
    /**
     * UE5 1000..1009 exact CoreUObject.Object frame starting at payload byte
     * zero; unknown or derived legacy wrappers are refused instead of scanned.
     */
    UASSET_EXPORT_PREFIX_FRAMING_LEGACY_EXACT_UOBJECT = 2
} uasset_export_prefix_framing;

/**
 * Read-only validation and location record for one export's tagged property
 * prefix and surrounding UObject base framing.
 *
 * Offsets are relative to the export payload start. Prefix bytes before the
 * script stream and trailing native bytes after the lazy GUID marker are
 * reported but never inspected as tags. Validated fields include the script
 * stream's root class-control prefix, terminating None FName, lazy-object GUID
 * marker and exact stored script extent.
 */
typedef struct uasset_export_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_export_prefix_framing value. */
    uint32_t framing;
    /** Requested export table index. */
    uint32_t export_index;
    /** Stored export ClassIndex package reference. */
    int32_t class_index;
    /** Number of non-terminating top-level property tags in the script stream. */
    uint32_t tag_count;
    /** Lazy-object GUID words in native A, B, C, D order; zero when absent. */
    uint32_t lazy_guid_words[4];
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** Complete export payload byte length. */
    uint64_t payload_size;
    /** Opaque prefix start offset relative to the payload (zero). */
    uint64_t prefix_offset;
    /** Opaque prefix byte count before the script stream. */
    uint64_t prefix_size;
    /** Tagged script-property stream start offset relative to the payload. */
    uint64_t script_offset;
    /** Tagged script-property stream byte length including the None terminator. */
    uint64_t script_size;
    /** Root class-control prefix offset relative to the payload, or zero. */
    uint64_t root_control_offset;
    /** Root class-control prefix byte length: zero, one or two. */
    uint64_t root_control_size;
    /** Offset of the terminating None FName relative to the payload. */
    uint64_t terminator_offset;
    /** Byte length of the terminating None FName. */
    uint64_t terminator_size;
    /** Lazy-object GUID marker offset relative to the payload, or zero. */
    uint64_t marker_offset;
    /** Lazy-object GUID marker byte length: zero, four or twenty. */
    uint64_t marker_size;
    /** Offset of the first uninterpreted native tail byte (may equal size). */
    uint64_t native_tail_offset;
    /** Uninterpreted native tail byte count after the script/marker frame. */
    uint64_t native_tail_size;
    /** Nonzero when the package stores byte-swapped summary/data words. */
    uint8_t byte_swapped;
    /** Nonzero when the script stream carried a root class-control byte. */
    uint8_t has_root_class_control;
    /** Stored root class-control mask byte when has_root_class_control is set. */
    uint8_t root_control_mask;
    /** Nonzero when a root OverriddenPropertyOperation byte followed the mask. */
    uint8_t has_root_overridden_operation;
    /** Stored root OverriddenPropertyOperation when present. */
    uint8_t root_overridden_property_operation;
    /** Nonzero when the export carries the class-default-object object flag. */
    uint8_t is_class_default_object;
    /** Nonzero when a validated lazy-object GUID marker follows the script. */
    uint8_t has_lazy_marker;
    /** Nonzero when the lazy-object GUID marker carries a nonzero FGuid. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[8];
} uasset_export_prefix_info;

/**
 * Detects and validates one export's tagged property prefix and UObject frame.
 *
 * Modern UE5 packages (FileVersionUE5 >= 1010) must record authoritative
 * ScriptSerializationStartOffset/EndOffset for a non-exact-UClass export. The
 * exact script range is parsed with the package's stored version and byte-order
 * rules and must end at its terminating None FName. Class-specific native bytes
 * before Start and after the lazy marker/tail remain opaque; only an exact
 * UClass export (ClassIndex 0 or a verified exact CoreUObject.Class import) is
 * refused because it has no tagged property call.
 *
 * Pre-offset packages (UE5 1000..1009) are accepted only for a proven exact
 * CoreUObject.Object export with no script offset fields and no class-default
 * flag: its tagged stream starts at payload byte zero and ends at the lazy
 * marker with no trailing native bytes. Unknown or derived legacy wrappers are
 * refused rather than scanned for a tag-like prefix.
 *
 * Outputs remain unchanged on failure. error may be NULL. Root class-control
 * mask/extension validation, lazy marker boolean/GUID validation and exact
 * stream bounds follow the existing tagged-property framing rules.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param out_info Non-NULL destination record.
 * @param error Optional error output.
 * @return UASSET_OK, an argument error, an unsupported legacy/package/class frame,
 *         or a malformed structure/property error.
 */
UASSET_API uasset_status uasset_package_detect_export_property_prefix(const uasset_package* package,
                                                          uint32_t export_index,
                                                          uasset_export_prefix_info* out_info,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_EXPORT_PREFIX_H */

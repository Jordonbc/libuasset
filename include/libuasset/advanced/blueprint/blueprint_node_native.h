// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_NODE_NATIVE_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_NODE_NATIVE_H

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Resolved Blueprint graph/node class family. */
typedef enum uasset_blueprint_graph_node_family {
    /** Class is not a proven UEdGraph/UEdGraphNode family class. */
    UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN = 0,
    /** UEdGraph or a proven/documented derived graph class. */
    UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH = 1,
    /** UEdGraphNode or a proven/documented derived node class. */
    UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE = 2
} uasset_blueprint_graph_node_family;

/** Documented native class payload kind serialized after UEdGraphNode Pins. */
typedef enum uasset_blueprint_node_payload_kind {
    /** No documented class-specific native payload (base/opaque derived nodes). */
    UASSET_BLUEPRINT_NODE_PAYLOAD_NONE = 0,
    /** UK2Node_EditablePinBase: TArray<FUserPinInfo>. */
    UASSET_BLUEPRINT_NODE_PAYLOAD_K2_EDITABLE_PIN_BASE = 1,
    /** UDEPRECATED_K2Node_CastPatchToType: TArray<FUserPinInfo> via grandparent serializer. */
    UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE = 2,
    /**
     * UK2Node_DynamicCast: current PureState enum byte; automatic decoding
     * cannot select the legacy bool32 form without an enumerated gate ordinal.
     */
    UASSET_BLUEPRINT_NODE_PAYLOAD_K2_DYNAMIC_CAST = 3,
    /** UK2Node_BitmaskLiteral: no class-specific wire fields. */
    UASSET_BLUEPRINT_NODE_PAYLOAD_K2_BITMASK_LITERAL = 4,
    /** UK2Node_GameplayCueEvent: no class-specific wire fields. */
    UASSET_BLUEPRINT_NODE_PAYLOAD_K2_GAMEPLAY_CUE_EVENT = 5
} uasset_blueprint_node_payload_kind;

/** Classification of one graph/node export or class reference. */
typedef struct uasset_blueprint_graph_node_class_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_node_family. */
    uint32_t family;
    /** uasset_blueprint_node_payload_kind. */
    uint32_t payload_kind;
    /** Nonzero for the exact UEdGraph/UEdGraphNode native class. */
    uint8_t exact;
    /** Nonzero for a proven derived (ancestry-resolved) class. */
    uint8_t derived;
    /** Nonzero for a documented native K2Node_ and EdGraphNode_ subclass. */
    uint8_t documented_native;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Owned resolved canonical class path; release with uasset_string_release. */
    uasset_string class_path;
} uasset_blueprint_graph_node_class_info;

/**
 * Classifies one graph/node export by its class reference.
 *
 * Resolves exact UEdGraph/UEdGraphNode, proven local class ancestry and
 * documented native K2Node_ and EdGraphNode_ subclasses of the BlueprintGraph
 * module. Unrelated classes resolve to family UNKNOWN with UASSET_OK;
 * malformed class references fail. Release the class path with
 * uasset_string_release. On failure *out is unchanged. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export table index.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_classify_graph_node_export(
    const uasset_package* package, uint32_t export_index,
    uasset_blueprint_graph_node_class_info* out, uasset_error* error);

/**
 * Classifies one raw class package index into the graph/node family.
 *
 * Same rules as uasset_blueprint_classify_graph_node_export for a class
 * package index (positive local export or negative import).
 *
 * @param package Non-NULL package handle.
 * @param class_index Raw class package index.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_classify_graph_node_class(
    const uasset_package* package, int32_t class_index, uasset_blueprint_graph_node_class_info* out,
    uasset_error* error);

/**
 * Resolves the documented native payload kind for a canonical class path.
 *
 * @param class_path UTF-8 canonical class path; NULL resolves to NONE.
 * @return UASSET_BLUEPRINT_NODE_PAYLOAD_NONE for undocumented classes.
 */
UASSET_API uint32_t uasset_blueprint_node_payload_kind_for_class_path(const char* class_path);

/** One decoded FUserPinInfo (UK2Node_EditablePinBase / CastPatchToType). */
typedef struct uasset_blueprint_user_pin_info {
    /**
     * Size of this structure in bytes. Outputs set sizeof(this); encoder
     * inputs accept 0 (meaning sizeof) or any value at least sizeof(this).
     */
    uint32_t struct_size;
    /** Nonzero when PinName was stored as FName (Framework >= 31). */
    uint8_t pin_name_is_fname;
    /** Stored EDirection byte. */
    uint8_t direction;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /**
     * Stored PinName FName reference when pin_name_is_fname is nonzero. Encoder
     * validates and uses a nonzero reference; zero falls back to text lookup.
     */
    uasset_name_ref pin_name_ref;
    /** Owned resolved PinName text. */
    uasset_string pin_name;
    /** Decoded FEdGraphPinType (owned strings released with pin type release). */
    uasset_blueprint_pin_type pin_type;
    /** Owned PinDefaultValue text. */
    uasset_string pin_default_value;
} uasset_blueprint_user_pin_info;

/** Opaque owned list of decoded FUserPinInfo entries. */
typedef struct uasset_blueprint_user_pin_list uasset_blueprint_user_pin_list;

/**
 * Decodes a UK2Node_EditablePinBase FUserPinInfo array.
 *
 * Modern layout requires UE4 >= VER_UE4_SERIALIZE_PINTYPE_CONST (456): per item
 * PinName FName at Framework >= 31 else FString, FEdGraphPinType, direction
 * uint8 enum and FString PinDefaultValue. The pre-456 old layout is not
 * specified and returns UASSET_ERROR_UNSUPPORTED_OPERATION. On failure *out and
 * out_consumed are unchanged. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param data Non-NULL array bytes.
 * @param size Byte length of data.
 * @param format Non-NULL Blueprint format/gates.
 * @param out Non-NULL destination receiving the owned list.
 * @param out_consumed Non-NULL bytes consumed on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_decode_user_pin_infos(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_blueprint_format* format, uasset_blueprint_user_pin_list** out,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes a UK2Node_EditablePinBase FUserPinInfo array.
 *
 * Requires UE4 >= 456. Modern entries use the supplied nonzero PinName FName
 * reference (validated against the package name table), falling back to text
 * lookup when the reference is zero; pre-31 entries use UTF-8 text or resolve
 * a nonzero supplied reference. Encoding preserves the supplied FName index and
 * number. On failure outputs remain unchanged. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param entries Entry array; may be NULL only when count is zero.
 * @param count Number of entries.
 * @param format Non-NULL Blueprint format/gates.
 * @param out_data Non-NULL destination receiving malloc-owned bytes.
 * @param out_size Non-NULL destination receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a validation/encode error.
 */
UASSET_API uasset_status uasset_blueprint_encode_user_pin_infos(
    const uasset_package* package, const uasset_blueprint_user_pin_info* entries, size_t count,
    const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Returns the number of entries in a user pin list.
 *
 * @param list User pin list; NULL returns 0.
 * @return Entry count.
 */
UASSET_API uint32_t
uasset_blueprint_user_pin_list_count(const uasset_blueprint_user_pin_list* list);

/**
 * Copies one user pin entry by index. Owned strings in out are copied and must
 * be released with uasset_blueprint_user_pin_info_release.
 *
 * @param list Non-NULL user pin list.
 * @param index Zero-based entry index.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status
uasset_blueprint_user_pin_list_get(const uasset_blueprint_user_pin_list* list, uint32_t index,
                                   uasset_blueprint_user_pin_info* out, uasset_error* error);

/**
 * Releases owned strings in a user pin info structure and zeroes it.
 *
 * @param value Structure to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_user_pin_info_release(uasset_blueprint_user_pin_info* value);

/**
 * Releases an owned user pin list. NULL is ignored.
 *
 * @param list List to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_user_pin_list_release(uasset_blueprint_user_pin_list* list);

/** Wire form selector for UK2Node_DynamicCast class payload. */
typedef enum uasset_blueprint_dynamic_cast_payload_form {
    /** Current layout: one PureState enum byte. */
    UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE = 0,
    /** Deprecated pre-gate layout: generic archive bool (4-byte 0/1). */
    UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32 = 1
} uasset_blueprint_dynamic_cast_payload_form;

/**
 * Decodes the UK2Node_DynamicCast PureState enum byte.
 *
 * Current-form convenience wrapper over
 * uasset_blueprint_decode_dynamic_cast_payload_form with form
 * UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE. Automatic node decoding can
 * only select the current enum-byte form because the public specification does
 * not enumerate the DynamicCastNodesUsePureStateEnum gate ordinal; use the
 * explicit form API to read legacy pre-gate payloads. Decode requires exactly
 * one byte (trailing bytes are rejected) and leaves outputs unchanged on
 * failure. error may be NULL.
 *
 * @param data Non-NULL input bytes.
 * @param size Byte length of data.
 * @param format Non-NULL Blueprint format/byte order.
 * @param out_pure_state Non-NULL destination receiving the enum byte.
 * @param out_consumed Non-NULL destination receiving consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_decode_dynamic_cast_payload(
    const uint8_t* data, size_t size, const uasset_blueprint_format* format,
    uint8_t* out_pure_state, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the UK2Node_DynamicCast PureState enum byte.
 *
 * Current-form convenience wrapper over
 * uasset_blueprint_encode_dynamic_cast_payload_form with form
 * UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE.
 *
 * @param pure_state Stored PureState enum byte.
 * @param format Non-NULL Blueprint format/byte order.
 * @param out_data Non-NULL destination receiving malloc-owned bytes.
 * @param out_size Non-NULL destination receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an encode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_encode_dynamic_cast_payload(
    uint8_t pure_state, const uasset_blueprint_format* format, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Decodes an explicit UK2Node_DynamicCast payload form.
 *
 * ENUM_BYTE expects exactly one enum byte. LEGACY_BOOL32 expects exactly one
 * byte-order-aware generic archive bool (4 bytes, value 0 or 1), validated and
 * mapped to PureState 0 or 1. Truncated, trailing and malformed bool values
 * fail; outputs remain unchanged on failure. error may be NULL.
 *
 * @param data Non-NULL input bytes.
 * @param size Byte length of data.
 * @param format Non-NULL Blueprint format/byte order.
 * @param form uasset_blueprint_dynamic_cast_payload_form value.
 * @param out_pure_state Non-NULL destination receiving the enum byte.
 * @param out_consumed Non-NULL destination receiving consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_decode_dynamic_cast_payload_form(
    const uint8_t* data, size_t size, const uasset_blueprint_format* format, uint32_t form,
    uint8_t* out_pure_state, size_t* out_consumed, uasset_error* error);

/**
 * Encodes an explicit UK2Node_DynamicCast payload form.
 *
 * ENUM_BYTE writes one enum byte. LEGACY_BOOL32 accepts PureState 0 or 1 and
 * writes a byte-order-aware 4-byte generic archive bool; larger PureState
 * values are rejected. Outputs remain unchanged on failure. error may be NULL.
 *
 * @param pure_state Stored PureState enum byte.
 * @param format Non-NULL Blueprint format/byte order.
 * @param form uasset_blueprint_dynamic_cast_payload_form value.
 * @param out_data Non-NULL destination receiving malloc-owned bytes.
 * @param out_size Non-NULL destination receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an encode/argument error.
 */
UASSET_API uasset_status uasset_blueprint_encode_dynamic_cast_payload_form(
    uint8_t pure_state, const uasset_blueprint_format* format, uint32_t form, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Opaque owned decoded node native payload snapshot. */
typedef struct uasset_blueprint_node_native uasset_blueprint_node_native;

/**
 * Decodes one node export's complete native payload.
 *
 * Exposes the resolved class classification, Pins array offset/extent, decoded
 * Pins, decoded documented class payload, opaque derived class tail and class
 * path. The export class must be a proven UEdGraphNode family class. Exact
 * UEdGraphNode and documented native payload classes reject trailing bytes
 * beyond their documented payload; undocumented derived classes preserve
 * unknown trailing bytes as an opaque tail. CDO bodies and pre-EdGraphPinOptimized
 * formats return UASSET_ERROR_UNSUPPORTED_OPERATION; unsupported legacy class
 * payload layouts fail closed. DynamicCast automatic decoding is limited to the
 * current enum-byte form because the public specification does not enumerate
 * the DynamicCastNodesUsePureStateEnum gate ordinal (genuine spec blocker);
 * legacy bool32 payloads are supported through the explicit form APIs. Release
 * with uasset_blueprint_node_native_release.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export table index.
 * @param format Non-NULL Blueprint format/gates.
 * @param out Non-NULL destination handle; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument/format error.
 */
UASSET_API uasset_status uasset_blueprint_decode_node_native(const uasset_package* package,
                                                             uint32_t export_index,
                                                             const uasset_blueprint_format* format,
                                                             uasset_blueprint_node_native** out,
                                                             uasset_error* error);

/** Summary of one decoded node native payload. */
typedef struct uasset_blueprint_node_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_node_family. */
    uint32_t family;
    /** uasset_blueprint_node_payload_kind. */
    uint32_t payload_kind;
    /** Nonzero for the exact UEdGraphNode class. */
    uint8_t exact;
    /** Nonzero for a proven derived class. */
    uint8_t derived;
    /** Nonzero for a documented native K2* subclass. */
    uint8_t documented_native;
    /** Nonzero when dynamic_cast carried a PureState byte. */
    uint8_t has_pure_state;
    /** Stored PureState byte when has_pure_state is nonzero. */
    uint8_t pure_state;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Number of decoded Pins entries including null markers. */
    uint32_t pin_count;
    /** Number of decoded FUserPinInfo entries. */
    uint32_t user_pin_count;
    /** Reserved padding; zero. */
    uint32_t reserved2;
    /** Pins array offset relative to the export payload. */
    uint64_t pins_offset;
    /** Bytes consumed by the Pins array. */
    uint64_t pins_size;
    /** Class payload offset relative to the export payload. */
    uint64_t class_payload_offset;
    /** Bytes consumed by the documented class payload. */
    uint64_t class_payload_size;
    /** Opaque tail bytes after documented class payload consumption. */
    uint64_t opaque_tail_size;
    /** Owned resolved class path; release with uasset_string_release. */
    uasset_string class_path;
} uasset_blueprint_node_native_info;

/**
 * Copies the graph/node family classification of a uasset_blueprint_graph
 * snapshot.
 *
 * @param graph Non-NULL graph snapshot.
 * @param out Non-NULL destination; release class_path with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_blueprint_graph_get_class_info(
    const uasset_blueprint_graph* graph, uasset_blueprint_graph_node_class_info* out,
    uasset_error* error);

/**
 * Copies the native node payload summary.
 *
 * @param node Non-NULL native node snapshot.
 * @param out Non-NULL destination; release class_path with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status
uasset_blueprint_node_native_get_info(const uasset_blueprint_node_native* node,
                                      uasset_blueprint_node_native_info* out, uasset_error* error);

/**
 * Returns the number of decoded Pins entries.
 *
 * @param node Native node snapshot; NULL returns 0.
 * @return Decoded Pins entry count.
 */
UASSET_API uint32_t
uasset_blueprint_node_native_pin_count(const uasset_blueprint_node_native* node);

/**
 * Borrows one decoded Pins entry. The pointer remains valid until the native
 * snapshot is released.
 *
 * @param node Native node snapshot; NULL returns NULL.
 * @param index Zero-based Pins entry index.
 * @return Borrowed pin, or NULL for NULL node or out-of-range index.
 */
UASSET_API const uasset_blueprint_pin*
uasset_blueprint_node_native_get_pin(const uasset_blueprint_node_native* node, uint32_t index);

/**
 * Returns the number of decoded FUserPinInfo entries.
 *
 * @param node Native node snapshot; NULL returns 0.
 * @return Decoded FUserPinInfo entry count.
 */
UASSET_API uint32_t
uasset_blueprint_node_native_user_pin_count(const uasset_blueprint_node_native* node);

/**
 * Copies one FUserPinInfo entry. Owned strings must be released by caller.
 *
 * @param node Non-NULL native node snapshot.
 * @param index Zero-based user pin index.
 * @param out Non-NULL destination; release with uasset_blueprint_user_pin_info_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status
uasset_blueprint_node_native_get_user_pin(const uasset_blueprint_node_native* node, uint32_t index,
                                          uasset_blueprint_user_pin_info* out, uasset_error* error);

/**
 * Borrows the opaque derived class tail bytes after documented payload consumption.
 *
 * @param node Non-NULL native node snapshot.
 * @param out_data Non-NULL destination receiving a borrowed pointer.
 * @param out_size Non-NULL destination receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_blueprint_node_native_get_opaque_tail(
    const uasset_blueprint_node_native* node, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Releases a native node payload snapshot.
 *
 * @param node Snapshot to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_node_native_release(uasset_blueprint_node_native* node);

/** Caller-supplied full node payload encoding descriptor. */
typedef struct uasset_blueprint_node_payload_desc {
    /** Size of this structure in bytes; 0 means sizeof(this), or at least sizeof(this). */
    uint32_t struct_size;
    /** Export class package index used to validate payload compatibility. */
    int32_t class_index;
    /** Reflected fields in caller order (preserved through the property writer). */
    const uasset_blueprint_field_value* fields;
    /** Number of reflected fields. */
    size_t field_count;
    /** Owning-node Pins array entries; may be NULL when pin_count is zero. */
    const uasset_blueprint_pin_array_entry* pins;
    /** Number of Pins entries. */
    size_t pin_count;
    /** FUserPinInfo entries for editable-pin-base classes; may be NULL when zero. */
    const uasset_blueprint_user_pin_info* user_pins;
    /** Number of FUserPinInfo entries. */
    size_t user_pin_count;
    /** Nonzero when dynamic_cast payload carries the PureState byte. */
    uint8_t has_dynamic_cast_pure_state;
    /** PureState enum byte for dynamic_cast. */
    uint8_t dynamic_cast_pure_state;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Opaque derived class tail bytes appended after class payload. */
    const uint8_t* opaque_class_tail;
    /** Length of opaque_class_tail. */
    size_t opaque_class_tail_size;
    /** Opaque native prefix before the tagged property stream. */
    const uint8_t* prefix;
    /** Length of prefix. */
    size_t prefix_size;
    /** Nonzero to include the lazy-object GUID marker. */
    uint8_t include_marker;
    /** Optional nonzero marker GUID words; NULL for a marker without GUID. */
    const uint32_t* marker_guid_words;
} uasset_blueprint_node_payload_desc;

/**
 * Encodes a complete UEdGraphNode-family export payload.
 *
 * Validates that the class is a proven UEdGraphNode family class and that the
 * supplied class payload is compatible: exact UEdGraphNode and documented
 * no-payload classes reject all class payloads and opaque tails; documented
 * editable-pin classes require user_pins and reject dynamic-cast
 * fields/opaque tails; dynamic_cast requires the PureState byte and rejects
 * other payloads; undocumented derived classes reject user_pins and
 * dynamic-cast fields while accepting opaque_class_tail only. Composition
 * reuses uasset_blueprint_encode_graph_payload. Outputs remain unchanged on
 * failure. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param format Non-NULL Blueprint format/gates matching the package byte order.
 * @param desc Non-NULL caller-supplied payload descriptor.
 * @param out_data Non-NULL destination receiving malloc-owned bytes.
 * @param out_size Non-NULL destination receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a validation/encode error.
 */
UASSET_API uasset_status uasset_blueprint_encode_node_payload(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_node_payload_desc* desc, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_NODE_NATIVE_H */

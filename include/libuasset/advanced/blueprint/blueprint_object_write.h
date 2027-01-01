// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_OBJECT_WRITE_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_OBJECT_WRITE_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/property/struct_decode.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Encodes a Blueprint-family native object payload by combining the native
 * object encoder with reflected property stream emission.
 *
 * When reflected_stream is non-NULL, it must be a class stream (class_stream
 * = 1); entries and optional caller rules are encoded through
 * uasset_package_encode_reflected_property_stream and passed as the replacement
 * script stream. When reflected_stream is NULL, the native snapshot's stored
 * script stream is re-emitted unchanged (rules must be NULL/zero). The
 * snapshot's decoded schema list, script bytecode framing/bytes, native
 * UStruct/UClass/UFunction fields and opaque trailing bytes are re-emitted by
 * uasset_package_encode_native_object_payload. Exact UClass snapshots reject a
 * replacement script stream. No sparse-class-data layout is interpreted.
 * Outputs remain unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_encode_native_object_payload(
    const uasset_package* package, const uasset_native_object* native_object,
    const uasset_property_stream_desc* reflected_stream,
    const uasset_reflected_property_rule* rules, size_t rule_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Decodes a Blueprint/Kismet bytecode instruction stream.
 *
 * Always fails with UASSET_ERROR_UNSUPPORTED_OPERATION because U-010 leaves the
 * opcode enumeration, operand layouts, reference encoding and version gates
 * unspecified. Callers must preserve the opaque bytecode bytes obtained from
 * uasset_kismet_decode_bytecode or uasset_native_object_get_bytecode.
 */
UASSET_API uasset_status uasset_blueprint_decode_kismet_opcodes(const uint8_t* bytecode,
                                                                size_t bytecode_size,
                                                                uasset_error* error);

/**
 * Regenerates compiler-equivalent Blueprint bytecode for an export.
 *
 * Always fails with UASSET_ERROR_UNSUPPORTED_OPERATION after validating the
 * package export index: U-010 leaves expression semantics, opcode selection
 * and invalidation rules unspecified, so no bytecode is fabricated.
 */
UASSET_API uasset_status uasset_blueprint_regenerate_kismet_bytecode(const uasset_package* package,
                                                                     uint32_t export_index,
                                                                     uasset_error* error);

/**
 * Semantically decodes BlueprintGeneratedClass sparse class data.
 *
 * Always fails with UASSET_ERROR_UNSUPPORTED_OPERATION after validating the
 * package export index: U-008 leaves the sparse-class-data schema-specific
 * field/record layout and version gates unspecified. Existing raw boundary
 * bytes remain available via uasset_blueprint_object_get_sparse_class_data_bytes.
 */
UASSET_API uasset_status uasset_blueprint_decode_bgc_sparse_class_data(
    const uasset_package* package, uint32_t export_index, uasset_error* error);

/**
 * Semantically encodes BlueprintGeneratedClass sparse class data.
 *
 * Always fails with UASSET_ERROR_UNSUPPORTED_OPERATION after validating the
 * package export index for the same U-008 unresolved layout. CDO tagged bodies
 * can be composed without sparse data through
 * uasset_blueprint_encode_graph_payload(include_marker=0) or
 * uasset_package_encode_object_payload; BGC trailing opaque bytes are preserved
 * by uasset_blueprint_encode_native_object_payload.
 */
UASSET_API uasset_status uasset_blueprint_encode_bgc_sparse_class_data(
    const uasset_package* package, uint32_t export_index, uasset_error* error);

/**
 * Decodes a recognized BGC CDO sparse class data boundary using a schema list.
 *
 * The object must expose a recognized sparse-class-data byte range (not absent,
 * skipped or struct-unavailable); otherwise returns UASSET_ERROR_UNSUPPORTED_OPERATION
 * with the unavailable/skipped state preserved on the object snapshot. Schema
 * fields follow uasset_package_decode_immutable_struct_value_from_schema;
 * the untagged binary sparse data must be consumed exactly. Release success
 * with uasset_property_value_release; output is unchanged on failure.
 *
 * @param package Non-NULL package handle.
 * @param object Non-NULL decoded Blueprint object snapshot.
 * @param schema Non-NULL schema list describing the sparse data struct.
 * @param struct_node_index Root struct node index inside schema.
 * @param out_value Required output receiving the owned decoded value on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_decode_sparse_class_data_from_schema(
    const uasset_package* package, const uasset_blueprint_object* object,
    const uasset_schema_list* schema, uint32_t struct_node_index, uasset_property_value** out_value,
    uasset_error* error);

/**
 * Native-UScriptStruct-schema variant of the sparse class data decoder.
 *
 * @param package Non-NULL package handle.
 * @param object Non-NULL decoded Blueprint object snapshot.
 * @param schema_object Non-NULL native UScriptStruct snapshot supplying the schema.
 * @param out_value Required output receiving the owned decoded value on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_decode_sparse_class_data_from_native_schema(
    const uasset_package* package, const uasset_blueprint_object* object,
    const uasset_native_object* schema_object, uasset_property_value** out_value,
    uasset_error* error);

/**
 * Encodes BGC CDO sparse class data bytes from a schema list and ordered direct
 * field values (same direct-value conventions as
 * uasset_package_encode_immutable_struct_value_from_schema).
 *
 * @param package Non-NULL package handle.
 * @param schema Non-NULL schema list describing the sparse data struct.
 * @param struct_node_index Root struct node index inside schema.
 * @param values Direct field values in schema field order.
 * @param value_count Number of field values.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_encode_sparse_class_data_from_schema(
    const uasset_package* package, const uasset_schema_list* schema, uint32_t struct_node_index,
    const uasset_struct_field_value* values, uint32_t value_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Native-UScriptStruct-schema variant of the sparse class data encoder.
 *
 * @param package Non-NULL package handle.
 * @param schema_object Non-NULL native UScriptStruct snapshot supplying the schema.
 * @param values Direct field values in schema field order.
 * @param value_count Number of field values.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_encode_sparse_class_data_from_native_schema(
    const uasset_package* package, const uasset_native_object* schema_object,
    const uasset_struct_field_value* values, uint32_t value_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Encodes the full BGC CDO sparse-class tail (SparseClassDataStruct reference
 * plus sparse data) under the 19.1/14 save rules.
 *
 * format supplies UE5MainStream >= 33; context supplies serializable/cooked
 * block condition, save-side override decision, skip and struct ref. At gate
 * >= 33 a missing override writes a null struct reference and blocks; an
 * overridden class writes the struct reference and, when the block condition
 * holds and not skipped, the schema-encoded sparse data. Below gate 33, only
 * the block condition/not-skipped path emits direct sparse bytes (no ref).
 * Unavailable schemas fail closed.
 *
 * @param package Non-NULL package handle.
 * @param format Non-NULL Blueprint format/gate description.
 * @param context Non-NULL save context.
 * @param schema Non-NULL schema list describing the sparse data struct.
 * @param struct_node_index Root struct node index inside schema.
 * @param values Direct field values in schema field order.
 * @param value_count Number of field values.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_blueprint_encode_sparse_class_data_tail(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_object_context* context, const uasset_schema_list* schema,
    uint32_t struct_node_index, const uasset_struct_field_value* values, uint32_t value_count,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** One FBPVariableDescription MetaDataArray entry. */
typedef struct uasset_blueprint_variable_metadata_desc {
    /** Metadata key FName reference in the target package name table. */
    uasset_name_ref key;
    /** UTF-8 metadata value text. */
    const char* value;
    /** Byte length of value. */
    size_t value_size;
} uasset_blueprint_variable_metadata_desc;

/**
 * Canonical FBPVariableDescription descriptor for modern (UE5 >= 1012)
 * nested tagged struct streams. Field order follows Specifications/19 §3.3;
 * the decoder matches by identity regardless of order. Category is a complete
 * native FText record; VarType uses the pin-type descriptor encoder.
 * ReplicationCondition is either one numeric byte or an EnumProperty FName
 * value whose complete type tree is EnumProperty(enum type path, ByteProperty)
 * when replication_condition_is_enum is nonzero; the enum type path is a
 * separate caller-supplied FName and is never derived from the value name.
 * Metadata is an
 * ArrayProperty of nested {Key NameProperty, Value StrProperty} streams.
 * Legacy pre-1012 tag emission requires struct GUID metadata not clean-room
 * specified and is refused with UNSUPPORTED_OPERATION.
 */
typedef struct uasset_blueprint_variable_desc {
    /** Size of this structure; must equal sizeof(uasset_blueprint_variable_desc). */
    uint32_t struct_size;
    /** VarName FName reference. */
    uasset_name_ref var_name;
    /** VarGuid FGuid in little-endian bytes per word. */
    uint8_t var_guid[16];
    /** VarType FEdGraphPinType descriptor. */
    uasset_blueprint_pin_type_desc var_type;
    /** UTF-8 FriendlyName text. */
    const char* friendly_name;
    /** Byte length of friendly_name. */
    size_t friendly_name_size;
    /** Complete native FText record bytes for Category. */
    const uint8_t* category_ftext;
    /** Byte length of category_ftext. */
    size_t category_ftext_size;
    /** PropertyFlags value. */
    uint64_t property_flags;
    /** RepNotifyFunc FName reference. */
    uasset_name_ref rep_notify_func;
    /** ReplicationCondition numeric byte when not enum form. */
    uint8_t replication_condition;
    /** Nonzero to encode ReplicationCondition as an EnumProperty FName. */
    uint8_t replication_condition_is_enum;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
    /** ReplicationCondition enum value FName when replication_condition_is_enum != 0. */
    uasset_name_ref replication_condition_enum;
    /** Enum type-path FName child for the EnumProperty type tree; required when
     * replication_condition_is_enum != 0 and must resolve to a non-None name. */
    uasset_name_ref replication_condition_enum_type_path;
    /** MetaDataArray entries. */
    const uasset_blueprint_variable_metadata_desc* metadata;
    /** Number of metadata entries. */
    size_t metadata_count;
    /** UTF-8 DefaultValue text. */
    const char* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
} uasset_blueprint_variable_desc;

/**
 * Encodes one FBPVariableDescription nested tagged stream (no root class
 * control and with terminating None). Uses the target package's stored modern
 * tag generations and byte order; format supplies the pin-type edition gates
 * and swapped mode, which must match the package byte order. All FName and
 * object references are validated against the package tables; required type
 * names must exist in the package name table. Outputs remain unchanged on
 * failure. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_encode_variable_description(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_variable_desc* description, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif

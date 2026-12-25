#ifndef LIBUASSET_ADVANCED_OBJECTS_NATIVE_OBJECT_H
#define LIBUASSET_ADVANCED_OBJECTS_NATIVE_OBJECT_H

#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned immutable snapshot of one UField/UStruct/UClass/UFunction native
 * payload.
 *
 * Decoding uses the supported uncooked UE5 package frame (script offsets and
 * lazy GUID annotation) and decodes the documented UField/UStruct/UClass/
 * UFunction native fields following the base UObject payload. The lazy GUID
 * annotation state and GUID words are exposed in the snapshot, and the schema
 * property list, script bytecode bytes, class function-map entries and
 * interface entries are copied into the snapshot. CDO bodies and trailing
 * class-specific native fields are left opaque and reported through the
 * trailing/CDO offsets; they are not guessed or interpreted as tags.
 */
typedef struct lu_native_object lu_native_object;

/** Kind of native UStruct-family object identified from its class path. */
typedef enum lu_native_object_kind {
    LU_NATIVE_OBJECT_UNKNOWN = 0,
    LU_NATIVE_OBJECT_STRUCT = 1,
    LU_NATIVE_OBJECT_CLASS = 2,
    LU_NATIVE_OBJECT_FUNCTION = 3,
    LU_NATIVE_OBJECT_FIELD = 4
} lu_native_object_kind;

/**
 * Caller-supplied decoding context for archive-state native fields.
 *
 * Native object payloads normally omit fields that are present only in a
 * duplication archive (PPF_Duplicate). Set duplicate_archive when the caller
 * knows the payload was serialized under that archive flag.
 */
typedef struct lu_native_object_decode_options {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Nonzero when decoding a duplication archive (PPF_Duplicate). */
    uint8_t duplicate_archive;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
} lu_native_object_decode_options;

/** UClass FuncMap entry: FName key and UFunction package index. */
typedef struct lu_native_object_func_map_entry {
    /** FName key reference in the source package name table. */
    lu_name_ref name;
    /** UFunction package index. */
    int32_t function_ref;
} lu_native_object_func_map_entry;

/** UClass interface record. */
typedef struct lu_native_object_interface_entry {
    /** UClass object package index. */
    int32_t interface_class_ref;
    /** Pointer offset value (serialized metadata). */
    int32_t pointer_offset;
    /** Nonzero when bImplementedByK2 was true. */
    uint8_t implemented_by_k2;
    /** Reserved padding. */
    uint8_t reserved[3];
} lu_native_object_interface_entry;

/** Parsed native fields of one UStruct-family export. */
typedef struct lu_native_object_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_native_object_kind. */
    uint32_t kind;
    /** Offset in the export payload where native fields begin (after lazy marker). */
    uint64_t native_tail_offset;
    /** Offset in the export payload after all fields decoded by this snapshot. */
    uint64_t trailing_offset;
    /** Number of uninterpreted trailing bytes in the export payload. */
    uint64_t trailing_size;
    /** Lazy-object GUID words in native byte order; zero unless has_lazy_guid is set. */
    uint32_t lazy_guid_words[4];
    /** SuperStruct package index. */
    int32_t super_struct;
    /** Number of UField Children references. */
    uint32_t child_count;
    /** Number of top-level properties in the schema property list (0 if absent). */
    uint32_t property_count;
    /** UScriptStruct StructFlags value when has_struct_flags is nonzero. */
    uint32_t struct_flags;
    /** ScriptBytecodeSize serialized value. */
    uint32_t script_bytecode_size;
    /** SerializedScriptSize / stored bytecode byte count. */
    uint32_t serialized_script_size;
    /** UFunction FunctionFlags value when has_function_flags is nonzero. */
    uint32_t function_flags;
    /** UClass FuncMap entry count. */
    uint32_t func_map_count;
    /** UClass ClassFlags value. */
    uint32_t class_flags;
    /** UClass ClassWithin package index. */
    int32_t class_within;
    /** UClass ClassConfigName FName reference. */
    lu_name_ref class_config_name;
    /** UClass Interfaces entry count. */
    uint32_t interface_count;
    /** UClass ClassGeneratedBy package index when present. */
    int32_t class_generated_by;
    /** UClass CDO package index when present. */
    int32_t class_default_object;
    /** UFunction RepOffset when FUNC_Net is set. */
    int16_t rep_offset;
    /** UFunction EventGraphFunction package index when present. */
    int32_t event_graph_function;
    /** UFunction EventGraphCallOffset when present. */
    int32_t event_graph_call_offset;
    /** UFunction NumParms when has_duplicate_fields is nonzero. */
    int32_t num_parms;
    /** UFunction ParmsSize when has_duplicate_fields is nonzero. */
    int32_t parms_size;
    /** UFunction ReturnValueOffset when has_duplicate_fields is nonzero. */
    int32_t return_value_offset;
    /** UFunction FirstPropertyToInit package index when has_duplicate_fields is nonzero. */
    int32_t first_property_to_init;
    /** Nonzero when the schema property list was decoded. */
    uint8_t has_schema_list;
    /** Nonzero when the lazy-object GUID marker carried a nonzero FGuid. */
    uint8_t has_lazy_guid;
    /** Nonzero when StructFlags was present (UScriptStruct). */
    uint8_t has_struct_flags;
    /** Nonzero when a script bytecode section was present. */
    uint8_t has_script_bytecode;
    /** Nonzero when UFunction fields were present. */
    uint8_t has_function_flags;
    /** Nonzero when RepOffset was serialized. */
    uint8_t has_rep_offset;
    /** Nonzero when EventGraphFunction/CallOffset were serialized. */
    uint8_t has_event_graph;
    /** Nonzero when UFunction duplication-only fields were decoded. */
    uint8_t has_duplicate_fields;
    /** Nonzero when ClassGeneratedBy was serialized. */
    uint8_t has_class_generated_by;
    /** Nonzero when bDeprecatedForceScriptOrder was serialized. */
    uint8_t has_deprecated_force_script_order;
    /** Nonzero when bDeprecatedForceScriptOrder was true. */
    uint8_t deprecated_force_script_order;
    /** Nonzero when bCooked was serialized. */
    uint8_t has_is_cooked;
    /** Nonzero when bCooked was true. */
    uint8_t is_cooked;
    /** Nonzero when CDO package index was serialized. */
    uint8_t has_class_default_object;
    /** Nonzero when CDO body bytes follow the CDO reference. */
    uint8_t has_cdo_body;
    /** Reserved padding. */
    uint8_t reserved[4];
} lu_native_object_info;

/**
 * Decodes one export's UField/UStruct/UClass/UFunction native payload fields.
 *
 * Supported exports are ordinary uncooked UE5 packages with stored script
 * offsets (or exact UClass exports). The export class path must resolve to
 * CoreUObject.Field, CoreUObject.ScriptStruct, CoreUObject.Class (including
 * verified exact UClass and Engine.BlueprintGeneratedClass class objects), or
 * CoreUObject.Function. Imported class objects must also carry matching stored
 * class, package and outer identities; a matching resolved path alone is not
 * sufficient. Standalone UField payloads decode the base UObject sequence only
 * because the documented UField Next field is not written in UE 5.9. Pre-UE5
 * frameworks whose UField Next field may be present are rejected rather than
 * guessed because the FFrameworkObjectVersion GUID is not specified. Legacy
 * pre-FProperties schema layouts are rejected; packages with no
 * FCoreObjectVersion entry in the UE5 range use the modern schema layout.
 *
 * On success *out_object owns all decoded values; release it with
 * lu_native_object_release. On failure outputs are unchanged. Unsupported
 * class paths return LU_ERROR_UNSUPPORTED_OPERATION; malformed known fields
 * return LU_ERROR_MALFORMED_PROPERTY. error may be NULL.
 */
LU_API lu_status lu_package_decode_native_object(lu_package* package, uint32_t export_index,
                                                 lu_native_object** out_object, lu_error* error);

/**
 * Same as lu_package_decode_native_object, additionally using caller-declared
 * external field descriptor layouts from registry while decoding the embedded
 * schema property list and its nested fields. Unknown field types absent from
 * both built-ins and registry remain fatal. registry may be NULL.
 */
LU_API lu_status lu_package_decode_native_object_with_registry(const lu_package* package,
                                                               uint32_t export_index,
                                                               const lu_schema_registry* registry,
                                                               lu_native_object** out_object,
                                                               lu_error* error);

/**
 * Same as lu_package_decode_native_object_with_registry, additionally taking
 * caller-supplied archive context. registry and options may be NULL.
 *
 * When options requests a duplication archive, UFunction payloads decode the
 * documented duplication-only NumParms, ParmsSize, ReturnValueOffset and
 * FirstPropertyToInit fields after the event-graph fields. Otherwise those
 * payload bytes remain opaque trailing data. Invalid option flags or sizes
 * return LU_ERROR_INVALID_ARGUMENT; malformed option-controlled fields return
 * LU_ERROR_MALFORMED_PROPERTY. Outputs remain unchanged on failure.
 */
LU_API lu_status lu_package_decode_native_object_with_options(
    const lu_package* package, uint32_t export_index, const lu_schema_registry* registry,
    const lu_native_object_decode_options* options, lu_native_object** out_object, lu_error* error);

/** Copies the snapshot's native object information. */
LU_API lu_status lu_native_object_get_info(const lu_native_object* object,
                                           lu_native_object_info* out_info, lu_error* error);

/** Returns the number of decoded schema tree nodes (0 when absent). */
LU_API uint32_t lu_native_object_schema_node_count(const lu_native_object* object);

/** Copies one decoded schema node. out is unchanged on error. */
LU_API lu_status lu_native_object_get_schema_node(const lu_native_object* object,
                                                  uint32_t node_index, lu_schema_node_info* out,
                                                  lu_error* error);

/**
 * Copies one schema metadata node's value text. Returns UNSUPPORTED_OPERATION
 * for non-metadata nodes and INVALID_ARGUMENT for invalid nodes/outputs.
 */
LU_API lu_status lu_native_object_get_schema_metadata_value(const lu_native_object* object,
                                                            uint32_t node_index, lu_string* out,
                                                            lu_error* error);

/** Copies one decoded UStruct Children package-index reference. */
LU_API lu_status lu_native_object_get_child(const lu_native_object* object, uint32_t index,
                                            int32_t* out_package_index, lu_error* error);

/** Returns the number of external extras decoded for one schema node. */
LU_API uint32_t lu_native_object_schema_node_extra_count(const lu_native_object* object,
                                                         uint32_t node_index);

/** Copies one decoded external schema extra for a native object schema node. */
LU_API lu_status lu_native_object_get_schema_node_extra(const lu_native_object* object,
                                                        uint32_t node_index, uint32_t extra_index,
                                                        lu_schema_extra_info* out, lu_error* error);

/** Borrows the stored script bytecode bytes until the snapshot is released. */
LU_API lu_status lu_native_object_get_bytecode(const lu_native_object* object,
                                               const uint8_t** out_data, size_t* out_size,
                                               lu_error* error);

/**
 * Borrows opaque trailing bytes after decoded native fields until release.
 *
 * For example, BGC cooked editor-tag tails and CDO body bytes remain opaque
 * here without layout interpretation. Empty trailing data returns NULL/0.
 * Outputs are unchanged on failure.
 */
LU_API lu_status lu_native_object_get_trailing_bytes(const lu_native_object* object,
                                                     const uint8_t** out_data, size_t* out_size,
                                                     lu_error* error);

/** Copies one UClass FuncMap entry. */
LU_API lu_status lu_native_object_get_func_map_entry(const lu_native_object* object, uint32_t index,
                                                     lu_native_object_func_map_entry* out_entry,
                                                     lu_error* error);

/** Copies one UClass interface entry. */
LU_API lu_status lu_native_object_get_interface_entry(const lu_native_object* object,
                                                      uint32_t index,
                                                      lu_native_object_interface_entry* out_entry,
                                                      lu_error* error);

/**
 * Borrows the decoded script-property stream bytes for a non-exact-UClass
 * object until the snapshot is released. Exact UClass/empty streams return
 * NULL and zero. Output pointers are unchanged on error.
 */
LU_API lu_status lu_native_object_get_script_stream(const lu_native_object* object,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    lu_error* error);

/**
 * Encodes one supported UField/UStruct/UClass/UFunction export payload.
 *
 * Re-emits script properties (caller-supplied bytes, or the snapshot's decoded
 * stream when script_stream/script_size are NULL/0), lazy GUID marker, schema
 * property list, script bytecode, kind-specific native fields and opaque
 * trailing bytes in documented order with package byte order. Non-exact
 * objects validate the script stream as a complete class tagged stream ending
 * at None. Exact UClass exports carry no script stream. Pre-UE5/pre-FProperties
 * layouts, unsupported classes and malformed references/counts are rejected.
 * On success out_data/out_size receive an allocated payload (release with
 * lu_buffer_release); outputs are unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_package_encode_native_object_payload(const lu_package* package,
                                                         const lu_native_object* object,
                                                         const uint8_t* script_stream,
                                                         size_t script_size, uint8_t** out_data,
                                                         size_t* out_size, lu_error* error);

/** Releases a native object snapshot. NULL is accepted. */
LU_API void lu_native_object_release(lu_native_object* object);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_OBJECTS_NATIVE_OBJECT_H */

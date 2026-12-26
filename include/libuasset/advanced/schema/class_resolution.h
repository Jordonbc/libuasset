#ifndef LIBUASSET_ADVANCED_SCHEMA_CLASS_RESOLUTION_H
#define LIBUASSET_ADVANCED_SCHEMA_CLASS_RESOLUTION_H

#include <libuasset/advanced/property/property_delta.h>
#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned effective class/struct schema resolved from package tables and an
 * optional external schema context.
 */
typedef struct uasset_resolved_class_schema uasset_resolved_class_schema;

/** Native object kind of the resolved root export. */
typedef enum uasset_class_schema_object_kind {
    /** Unset or unsupported root object kind. */
    UASSET_CLASS_SCHEMA_OBJECT_UNKNOWN = 0,
    /** Root export is a UClass (including BlueprintGeneratedClass). */
    UASSET_CLASS_SCHEMA_OBJECT_CLASS = 1,
    /** Root export is a UScriptStruct. */
    UASSET_CLASS_SCHEMA_OBJECT_STRUCT = 2
} uasset_class_schema_object_kind;

/** Provenance category of one effective top-level schema field. */
typedef enum uasset_class_schema_field_provenance {
    /** Unset provenance. */
    UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_UNKNOWN = 0,
    /** Field declared by the requested root export in the local package. */
    UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_LOCAL_EXPORT = 1,
    /** Field inherited through a SuperStruct chain. */
    UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_INHERITED = 2,
    /** Field declared by a root export resolved from a registered external package. */
    UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_EXTERNAL_DESCRIPTOR = 3
} uasset_class_schema_field_provenance;

/** Summary of one resolved class schema. */
typedef struct uasset_resolved_class_schema_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_class_schema_object_kind. */
    uint32_t object_kind;
    /** Export table index of the resolved root export in its package. */
    uint32_t export_index;
    /** Number of effective top-level fields in the root merged schema. */
    uint32_t field_count;
    /** Number of schema tree nodes in the root merged schema (including root). */
    uint32_t schema_node_count;
    /** Number of resolved nested StructProperty schemas excluding the root. */
    uint32_t nested_struct_count;
    /** Maximum observed SuperStruct inheritance depth of root fields. */
    uint32_t inheritance_depth;
    /** Reserved; zero. */
    uint32_t reserved;
    /** Immutable context package identity (zero for the local package). */
    uint64_t package_id;
    /** Borrowed package handle owning the root export. */
    const uasset_package* source_package;
} uasset_resolved_class_schema_info;

/** Descriptor of one effective top-level field in an owning package name table. */
typedef struct uasset_resolved_class_field_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Effective top-level field ordinal (parent-first merge order). */
    uint32_t field_index;
    /** Schema node index of this field in the owning merged schema. */
    uint32_t schema_node_index;
    /** Decoded property kind (uasset_schema_property_kind). */
    uint32_t property_kind;
    /** uasset_class_schema_field_provenance. */
    uint32_t provenance;
    /** Export index of the schema export that declared this field. */
    uint32_t source_export_index;
    /** SuperStruct inheritance depth of the declaring export (0 = root). */
    uint32_t inheritance_depth;
    /** Static array dimension count from the field descriptor. */
    uint32_t array_dim;
    /** Serialized element size from the field descriptor. */
    int32_t element_size;
    /** Target export index when has_nested_struct is nonzero. */
    int32_t nested_struct_target_export_index;
    /** Context package identity of the nested struct target. */
    uint64_t nested_struct_target_package_id;
    /** Context package identity of the declaring schema export. */
    uint64_t source_package_id;
    /** Raw PropertyFlags bitmask from the declaring schema field. */
    uint64_t property_flags;
    /** Field name reference in the declaring package's name table. */
    uasset_name_ref name;
    /** Field root type reference in the declaring package's name table. */
    uasset_name_ref root_type;
    /** Borrowed package handle owning this field descriptor and name tables. */
    const uasset_package* source_package;
    /** Nonzero when the field node has a direct resolved StructProperty target. */
    uint8_t has_nested_struct;
    /** Reserved; zero. */
    uint8_t reserved[7];
} uasset_resolved_class_field_info;

/** Provenance of one schema tree node. */
typedef struct uasset_resolved_class_node_source {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export index in package that declared this schema node. */
    uint32_t export_index;
    /** SuperStruct inheritance depth of the declaring export. */
    uint32_t inheritance_depth;
    /** Reserved; zero. */
    uint32_t reserved;
    /** Immutable context package identity (zero for local package). */
    uint64_t package_id;
    /** Borrowed package handle owning the node name references. */
    const uasset_package* package;
} uasset_resolved_class_node_source;

/** Summary of one resolved nested StructProperty schema. */
typedef struct uasset_resolved_class_nested_struct_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export index of the nested UScriptStruct export in its package. */
    uint32_t export_index;
    /** Number of effective top-level fields in the nested merged schema. */
    uint32_t field_count;
    /** Number of schema tree nodes in the nested merged schema (including root). */
    uint32_t schema_node_count;
    /** Number of nested StructProperty bindings owned by this schema. */
    uint32_t binding_count;
    /** Reserved; zero. */
    uint32_t reserved;
    /** Immutable context package identity (zero for local package). */
    uint64_t package_id;
    /** Borrowed package handle owning the nested export. */
    const uasset_package* source_package;
} uasset_resolved_class_nested_struct_info;

/**
 * Resolves a class/struct object reference to its effective inherited schema.
 *
 * Local exports and SuperStruct references are decoded from package. When
 * context is non-NULL imported references, imported SuperStruct parents and
 * nested StructProperty targets are resolved through its registered packages;
 * when context is NULL only local references resolve and imported references
 * fail closed. Parent fields merge before child fields with deterministic
 * source package/export provenance. Cycles, depth/schema-node budgets,
 * duplicate field identities, malformed payloads, unsupported layouts, and
 * root native-kind or canonical object-path derivation failures fail closed
 * with structured errors and leave *out_schema unchanged. A successful
 * resolution therefore always carries a derived root object kind and
 * non-empty canonical object path. The resolution borrows package handles and
 * never opens packages or takes ownership of them.
 *
 * @param package Package containing the raw class/struct reference.
 * @param class_reference Raw package index (positive export, negative import).
 * @param context Optional external schema context; NULL is local-only.
 * @param out_schema Non-NULL output receiving the owned resolved schema.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_resolve_class_schema(const uasset_package* package, int32_t class_reference,
                                                 uasset_external_schema_context* context,
                                                 uasset_resolved_class_schema** out_schema,
                                                 uasset_error* error);

/** Copies the resolved class schema summary. */
UASSET_API uasset_status uasset_resolved_class_schema_get_info(const uasset_resolved_class_schema* schema,
                                                   uasset_resolved_class_schema_info* out_info,
                                                   uasset_error* error);

/** Copies the resolved root package path spelling. */
UASSET_API uasset_status uasset_resolved_class_schema_get_package_path(const uasset_resolved_class_schema* schema,
                                                           uasset_string* out, uasset_error* error);

/** Copies the resolved root canonical object path derived during resolution. */
UASSET_API uasset_status uasset_resolved_class_schema_get_object_path(const uasset_resolved_class_schema* schema,
                                                          uasset_string* out, uasset_error* error);

/** Returns the number of effective top-level fields, or zero for NULL. */
UASSET_API uint32_t uasset_resolved_class_schema_field_count(const uasset_resolved_class_schema* schema);

/** Copies one effective top-level field descriptor by field ordinal. */
UASSET_API uasset_status uasset_resolved_class_schema_get_field(const uasset_resolved_class_schema* schema,
                                                    uint32_t field_index,
                                                    uasset_resolved_class_field_info* out,
                                                    uasset_error* error);

/** Copies resolved field name text from the declaring package name table. */
UASSET_API uasset_status uasset_resolved_class_schema_get_field_name(const uasset_resolved_class_schema* schema,
                                                         uint32_t field_index, uasset_string* out,
                                                         uasset_error* error);

/** Copies resolved field root type text from the declaring package name table. */
UASSET_API uasset_status uasset_resolved_class_schema_get_field_root_type(
    const uasset_resolved_class_schema* schema, uint32_t field_index, uasset_string* out, uasset_error* error);

/** Copies the declaring package path spelling of one effective field. */
UASSET_API uasset_status uasset_resolved_class_schema_get_field_source_package_path(
    const uasset_resolved_class_schema* schema, uint32_t field_index, uasset_string* out, uasset_error* error);

/** Returns the number of schema tree nodes in the root merged schema. */
UASSET_API uint32_t uasset_resolved_class_schema_schema_node_count(const uasset_resolved_class_schema* schema);

/** Copies one root merged schema node descriptor. */
UASSET_API uasset_status uasset_resolved_class_schema_get_schema_node(const uasset_resolved_class_schema* schema,
                                                          uint32_t node_index,
                                                          uasset_schema_node_info* out,
                                                          uasset_error* error);

/** Copies the declaring package/export provenance of one root schema node. */
UASSET_API uasset_status uasset_resolved_class_schema_get_schema_node_source(
    const uasset_resolved_class_schema* schema, uint32_t node_index,
    uasset_resolved_class_node_source* out_source, uasset_error* error);

/** Copies resolved schema node name text from its owning package name table. */
UASSET_API uasset_status uasset_resolved_class_schema_get_schema_node_name(
    const uasset_resolved_class_schema* schema, uint32_t node_index, uasset_string* out, uasset_error* error);

/** Copies resolved schema node type text from its owning package name table. */
UASSET_API uasset_status uasset_resolved_class_schema_get_schema_node_type(
    const uasset_resolved_class_schema* schema, uint32_t node_index, uasset_string* out, uasset_error* error);

/** Returns the number of resolved nested struct schemas, or zero for NULL. */
UASSET_API uint32_t
uasset_resolved_class_schema_nested_struct_count(const uasset_resolved_class_schema* schema);

/** Copies one resolved nested struct summary. */
UASSET_API uasset_status uasset_resolved_class_schema_get_nested_struct_info(
    const uasset_resolved_class_schema* schema, uint32_t nested_index,
    uasset_resolved_class_nested_struct_info* out_info, uasset_error* error);

/** Copies the package path spelling of one resolved nested struct schema. */
UASSET_API uasset_status uasset_resolved_class_schema_get_nested_struct_package_path(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uasset_string* out, uasset_error* error);

/** Returns the number of effective top-level fields in one nested struct schema. */
UASSET_API uint32_t uasset_resolved_class_schema_nested_struct_field_count(
    const uasset_resolved_class_schema* schema, uint32_t nested_index);

/** Copies one effective field descriptor from a nested struct schema. */
UASSET_API uasset_status uasset_resolved_class_schema_get_nested_struct_field(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uint32_t field_index,
    uasset_resolved_class_field_info* out, uasset_error* error);

/** Copies resolved field name text from a nested struct schema field. */
UASSET_API uasset_status uasset_resolved_class_schema_get_nested_struct_field_name(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uint32_t field_index,
    uasset_string* out, uasset_error* error);

/** Releases a resolved class schema. NULL is accepted. */
UASSET_API void uasset_resolved_class_schema_release(uasset_resolved_class_schema* schema);

/** Policy flags for automatic class-property resolution. */
typedef enum uasset_class_property_resolution_flag {
    /** Use request.class_reference instead of the target export's class index. */
    UASSET_CLASS_PROPERTY_USE_CLASS_REFERENCE = 1U << 0,
    /** Require target export to carry the class-default-object flag. */
    UASSET_CLASS_PROPERTY_CDO_EXPORT = 1U << 1,
    /** Derive omitted/skipped defaults from request.default_source. */
    UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE = 1U << 2
} uasset_class_property_resolution_flag;

/** Flags for one caller-supplied effective-field override. */
typedef enum uasset_class_property_field_override_flag {
    /** Exact encoded default value bytes are supplied in default_value. */
    UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE = 1U << 0,
    /** Match effective static ArrayIndex using array_index. */
    UASSET_CLASS_PROPERTY_FIELD_HAS_ARRAY_INDEX = 1U << 1,
    /** Match/redirect by PropertyGuid using property_guid. */
    UASSET_CLASS_PROPERTY_FIELD_HAS_PROPERTY_GUID = 1U << 2
} uasset_class_property_field_override_flag;

/** Caller-supplied exact default/identity/classification for one effective field. */
typedef struct uasset_class_property_field_override {
    /** Must be sizeof(uasset_class_property_field_override). */
    uint32_t struct_size;
    /** Bitmask of uasset_class_property_field_override_flag. */
    uint32_t flags;
    /** Effective top-level field ordinal from the auto-resolved class schema. */
    uint32_t field_index;
    /** Optional caller save classification bits (uasset_property_delta_save_property_flag). */
    uint32_t save_property_flags;
    /** Effective static ArrayIndex when HAS_ARRAY_INDEX is set. */
    int32_t array_index;
    /** Reserved; must be zero. */
    uint32_t reserved0;
    /** PropertyGuid identity bytes when HAS_PROPERTY_GUID is set. */
    uint8_t property_guid[16];
    /** Exact encoded default value bytes when HAS_DEFAULT_VALUE is set. */
    const uint8_t* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
} uasset_class_property_field_override;

/**
 * Explicit CDO/default export supplying exact values for omitted/skipped fields.
 *
 * The default source package must have the same stored byte order and stored
 * version context as the target package: legacy/UE4/UE5/licensee file versions
 * and the custom version container must match because tagged value layouts are
 * version dependent. Cross-endian or cross-version default derivation is not
 * performed: mismatch is rejected with UASSET_ERROR_UNSUPPORTED_OPERATION so raw
 * default bytes are never silently copied or reinterpreted under the wrong
 * representation. The source export's class identity and effective class schema
 * must also match the target class schema; unrelated classes are rejected with
 * UASSET_ERROR_INVALID_ARGUMENT.
 */
typedef struct uasset_class_property_default_source {
    /** Must be sizeof(uasset_class_property_default_source). */
    uint32_t struct_size;
    /** Reserved; must be zero. */
    uint32_t reserved0;
    /** Package containing the default export; NULL selects the target package. */
    const uasset_package* package;
    /** Export table index of the default/CDO export. */
    uint32_t export_index;
    /** Reserved; must be zero. */
    uint32_t reserved1;
} uasset_class_property_default_source;

/** Request for automatic class-schema tagged property resolution. */
typedef struct uasset_class_property_resolution_request {
    /** Must be sizeof(uasset_class_property_resolution_request). */
    uint32_t struct_size;
    /** Bitmask of uasset_class_property_resolution_flag. */
    uint32_t flags;
    /** Target export table index. */
    uint32_t export_index;
    /** Explicit class reference when USE_CLASS_REFERENCE is set. */
    int32_t class_reference;
    /** Optional save-context flags (uasset_property_delta_save_context_flag). */
    uint32_t save_context_flags;
    /** Number of caller-supplied field override records. */
    uint32_t field_override_count;
    /** Contiguous field override records; NULL only when count is zero. */
    const uasset_class_property_field_override* field_overrides;
    /** Optional raw PropertyFlags classification policy; may be NULL. */
    const uasset_property_delta_flag_policy* flag_policy;
    /** Optional default/CDO source when USE_DEFAULT_SOURCE is set. */
    const uasset_class_property_default_source* default_source;
    /** Optional external schema context; NULL is local-only. */
    uasset_external_schema_context* context;
} uasset_class_property_resolution_request;

/**
 * Resolves one export's tagged property stream using the automatically
 * resolved class schema.
 *
 * The class reference comes from request.class_reference when
 * UASSET_CLASS_PROPERTY_USE_CLASS_REFERENCE is set, otherwise from the target
 * export table class index. The class schema is resolved with
 * uasset_package_resolve_class_schema semantics using request.context (local-only
 * when NULL). Effective fields are matched against tags by resolved FName
 * identity across owning package name tables, including inherited/external
 * fields and modern type trees resolved in each schema package. ArrayIndex
 * must satisfy 0 <= index < ArrayDim for matched schema fields. Save-context
 * filtering applies only the documented transient/duplicate-transient/non-PIE/
 * editor-only rules using schema PropertyFlags with request.flag_policy plus
 * caller field save classification; filtered tags are reported but never
 * bound. Omitted/skipped fields reconstruct only from exact caller-supplied
 * default bytes or exact values matched in an explicit default/CDO export;
 * no engine defaults are guessed. If the explicit default/CDO source package
 * and the target package have different stored byte orders or stored version
 * contexts (file versions or custom version entries), resolution fails closed
 * with UASSET_ERROR_UNSUPPORTED_OPERATION and *out_result is left unchanged. If the
 * source export's class identity or effective class schema does not match the
 * target class schema, resolution fails closed with UASSET_ERROR_INVALID_ARGUMENT
 * and *out_result is left unchanged. Missing masks/defaults/conditions leave
 * fields unresolved.
 *
 * The result is an ordinary uasset_property_delta_result released with
 * uasset_property_delta_result_release. Result field ordinals align with the
 * auto-resolved effective top-level fields; schema-node name/root-type refs in
 * result descriptors refer to the declaring schema package (inspect source
 * packages/text through uasset_resolved_class_schema). On failure *out_result is
 * unchanged and error receives a structured diagnostic. error may be NULL.
 */
UASSET_API uasset_status uasset_package_resolve_class_properties(
    const uasset_package* package, const uasset_class_property_resolution_request* request,
    uasset_property_delta_result** out_result, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_SCHEMA_CLASS_RESOLUTION_H */

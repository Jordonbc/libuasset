#ifndef LIBUASSET_ADVANCED_SCHEMA_SCHEMA_REGISTRY_H
#define LIBUASSET_ADVANCED_SCHEMA_SCHEMA_REGISTRY_H

#include <libuasset/advanced/schema/schema.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Caller-owned registry of explicitly declared external schema layouts.
 *
 * Core FField/FProperty descriptor types are built in. Plugin or project
 * field classes are never guessed from package bytes; a caller may register
 * their exact extra-field wire layout here and pass the registry to the
 * schema-list decoder.
 */
typedef struct lu_schema_registry lu_schema_registry;

/** Wire layout of one extra field serialized after the FProperty base body. */
typedef enum lu_schema_extra_kind {
    /** one uint8 */
    LU_SCHEMA_EXTRA_UINT8 = 1,
    /** signed little/big-endian int16 */
    LU_SCHEMA_EXTRA_INT16 = 2,
    /** unsigned 16-bit value in package byte order */
    LU_SCHEMA_EXTRA_UINT16 = 3,
    /** signed 32-bit value in package byte order */
    LU_SCHEMA_EXTRA_INT32 = 4,
    /** unsigned 32-bit value in package byte order */
    LU_SCHEMA_EXTRA_UINT32 = 5,
    /** signed 64-bit value in package byte order */
    LU_SCHEMA_EXTRA_INT64 = 6,
    /** unsigned 64-bit value in package byte order */
    LU_SCHEMA_EXTRA_UINT64 = 7,
    /** IEEE binary32 value in package byte order */
    LU_SCHEMA_EXTRA_FLOAT32 = 8,
    /** IEEE binary64 value in package byte order */
    LU_SCHEMA_EXTRA_FLOAT64 = 9,
    /** strict 32-bit archive boolean (0 or 1 only) */
    LU_SCHEMA_EXTRA_BOOL32 = 10,
    /** validated 8-byte FName reference */
    LU_SCHEMA_EXTRA_FNAME = 11,
    /** validated signed 32-bit package index */
    LU_SCHEMA_EXTRA_PACKAGE_REF = 12,
    /** nested SerializeSingleField FName plus recursive field body */
    LU_SCHEMA_EXTRA_NESTED_FIELD = 13
} lu_schema_extra_kind;

/** Slot policy for LU_SCHEMA_EXTRA_PACKAGE_REF extras. */
typedef enum lu_schema_package_ref_slot {
    /** Keep the validated reference only in the extra value record. */
    LU_SCHEMA_PACKAGE_REF_GENERIC = 0,
    /** Also expose it as the field node's primary object_ref. */
    LU_SCHEMA_PACKAGE_REF_PRIMARY = 1,
    /** Also expose it as the field node's secondary_object_ref. */
    LU_SCHEMA_PACKAGE_REF_SECONDARY = 2
} lu_schema_package_ref_slot;

/** Declarative layout of one external field type's serialized extras. */
typedef struct lu_schema_extra_descriptor {
    /** lu_schema_extra_kind. */
    uint32_t kind;
    /** lu_schema_node_role for NESTED_FIELD; zero otherwise. */
    uint32_t role;
    /** lu_schema_package_ref_slot for PACKAGE_REF; zero otherwise. */
    uint32_t slot;
} lu_schema_extra_descriptor;

/** Registration record for one external field class name. */
typedef struct lu_schema_field_registration {
    /** Must be sizeof(lu_schema_field_registration). */
    uint32_t struct_size;
    /** Number of entries in extras; zero is allowed. */
    uint32_t extra_count;
    /** NUL-terminated UTF-8 serialized type FName text (e.g. "MyPluginProperty"). */
    const char* field_type_name;
    /** Contiguous extra descriptors; NULL only when extra_count is zero. */
    const lu_schema_extra_descriptor* extras;
} lu_schema_field_registration;

/** Decoded value of one external field extra. */
typedef struct lu_schema_extra_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_schema_extra_kind. */
    uint32_t kind;
    /** Node role used for NESTED_FIELD; otherwise zero. */
    uint32_t role;
    /** Child schema node index for NESTED_FIELD, else LU_SCHEMA_NO_INDEX. */
    uint32_t child_node_index;
    /** Resolved FName value for FNAME extras. */
    lu_name_ref name;
    /** Validated signed package index for PACKAGE_REF extras. */
    int32_t package_ref;
    /** Numeric value for unsigned integer/uint8 extras. */
    uint64_t unsigned_value;
    /** Numeric value for signed integer extras. */
    int64_t signed_value;
    /** Floating-point value for FLOAT32/FLOAT64 extras. */
    double floating_value;
    /** Boolean value for BOOL32 extras. */
    uint8_t bool_value;
    /** Nonzero when name is populated. */
    uint8_t has_name;
    /** Nonzero when package_ref is populated. */
    uint8_t has_package_ref;
    /** Reserved, zero. */
    uint8_t reserved[5];
} lu_schema_extra_info;

/** Creates an empty external schema registry. Release with lu_schema_registry_release. */
LU_API lu_schema_registry* lu_schema_registry_create(lu_error* error);

/**
 * Registers one external field type descriptor.
 *
 * The name must be non-empty UTF-8 and not collide with a built-in core field
 * type or an existing registration. The extra list is copied. Invalid kinds,
 * roles, slots or oversized layouts return LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_schema_registry_register_field(lu_schema_registry* registry,
                                                   const lu_schema_field_registration* registration,
                                                   lu_error* error);

/** Releases a schema registry. NULL is accepted. */
LU_API void lu_schema_registry_release(lu_schema_registry* registry);

/**
 * Decodes a schema property list using built-in types plus registered externals.
 *
 * Behaves like lu_package_decode_schema_list; registered external field bodies
 * are parsed from the exact declarative layout and unknown unregistered types
 * remain fatal. External extras are queryable through lu_schema_list_node_extra_count
 * and lu_schema_list_get_node_extra. registry may be NULL for built-in only.
 */
LU_API lu_status lu_package_decode_schema_list_with_registry(
    const lu_package* package, const lu_schema_registry* registry, const uint8_t* data, size_t size,
    uint8_t editor_metadata, lu_schema_list** out_list, size_t* out_consumed, lu_error* error);

/** Returns the number of external extras decoded for one schema node. */
LU_API uint32_t lu_schema_list_node_extra_count(const lu_schema_list* list, uint32_t node_index);

/** Copies one decoded external extra. Out is unchanged on error. */
LU_API lu_status lu_schema_list_get_node_extra(const lu_schema_list* list, uint32_t node_index,
                                               uint32_t extra_index, lu_schema_extra_info* out,
                                               lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_SCHEMA_SCHEMA_REGISTRY_H */

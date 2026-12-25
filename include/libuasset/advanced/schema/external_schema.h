#ifndef LIBUASSET_ADVANCED_SCHEMA_EXTERNAL_SCHEMA_H
#define LIBUASSET_ADVANCED_SCHEMA_EXTERNAL_SCHEMA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Opaque caller-populated registry of borrowed external packages used to
 * resolve imported UScriptStruct schema references across packages.
 *
 * The context owns only its registration table, immutable resolution graph
 * cache and failure cache. It never opens packages, performs I/O or takes
 * ownership of registered lu_package handles. Callers must keep every
 * registered handle alive and immutable while it is registered and while any
 * operation uses the context. Registration is keyed by the caller-supplied
 * package path using ASCII case-insensitive path equality; the caller's
 * spelling is retained for diagnostics. The context is not thread-safe and
 * callers must serialize access to it.
 */
typedef struct lu_external_schema_context lu_external_schema_context;

/**
 * Optional budgets for an external schema context.
 *
 * A NULL limits pointer or zero struct_size selects every default. A zero
 * budget field selects that field's default as well. reserved must be zero.
 */
typedef struct lu_external_schema_context_limits {
    /** Size of this structure in bytes; zero selects defaults. */
    uint32_t struct_size;
    /** Maximum registered external packages; zero selects the default. */
    uint32_t max_packages;
    /** Maximum total resolved schema nodes per resolution; zero selects the default. */
    uint32_t max_schema_nodes;
    /** Maximum nested schema/validation depth; zero selects the default. */
    uint32_t max_nesting_depth;
    /** Maximum SuperStruct inheritance chain depth; zero selects the default. */
    uint32_t max_inheritance_depth;
    /** Reserved; must be zero. */
    uint32_t reserved;
} lu_external_schema_context_limits;

/**
 * Creates an external schema context.
 *
 * On success *out receives an owned context released with
 * lu_external_schema_context_release. On failure *out is unchanged.
 * error may be NULL.
 *
 * @param limits Optional limits; NULL uses defaults.
 * @param out Non-NULL output receiving the new context.
 * @param error Optional error output.
 * @return LU_OK or an allocation/argument status.
 */
LU_API lu_status lu_external_schema_context_create(const lu_external_schema_context_limits* limits,
                                                   lu_external_schema_context** out,
                                                   lu_error* error);

/**
 * Releases an external schema context. Registered packages are not released.
 *
 * @param context Context to release; NULL is ignored.
 */
LU_API void lu_external_schema_context_release(lu_external_schema_context* context);

/**
 * Registers a borrowed package under an explicit package path.
 *
 * Paths are compared ASCII case-insensitively and the caller's spelling is
 * retained for diagnostics. Re-registering the same path with the same handle
 * is harmless; registering the same path with a different handle returns
 * LU_ERROR_INVALID_ARGUMENT. Empty paths and NULL packages are rejected.
 * Successful registration or any change to the registration table discards
 * dependent cached resolutions. On failure the context is unchanged.
 *
 * @param context Non-NULL context.
 * @param package_path Non-empty UTF-8 package path.
 * @param package Non-NULL borrowed package handle kept alive by the caller.
 * @param error Optional error output.
 * @return LU_OK or a structured failure status.
 */
LU_API lu_status lu_external_schema_context_add_package(lu_external_schema_context* context,
                                                        const char* package_path,
                                                        const lu_package* package, lu_error* error);

/**
 * Removes a previously registered package by package path.
 *
 * The package handle itself is not released. Cached resolutions are discarded.
 * On failure the context is unchanged.
 *
 * @param context Non-NULL context.
 * @param package_path Non-empty registered package path.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT when absent/invalid.
 */
LU_API lu_status lu_external_schema_context_remove_package(lu_external_schema_context* context,
                                                           const char* package_path,
                                                           lu_error* error);

/**
 * Removes all registered packages and discards all cached resolutions.
 *
 * @param context Non-NULL context.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for a NULL context.
 */
LU_API lu_status lu_external_schema_context_clear(lu_external_schema_context* context,
                                                  lu_error* error);

/**
 * Returns the number of registered packages, or zero for a NULL context.
 */
LU_API uint32_t lu_external_schema_context_package_count(const lu_external_schema_context* context);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_SCHEMA_EXTERNAL_SCHEMA_H */

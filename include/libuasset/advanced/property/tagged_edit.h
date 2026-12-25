#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_EDIT_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_EDIT_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable expected tag and value bytes for one proved export position. */
typedef struct lu_tagged_value_edit lu_tagged_value_edit;

/** Capture a zero-based ordinal after discovering the ordinary UObject's
 * authoritative tagged frame. No caller-provided byte offsets or guessed
 * schema are used. Inspect tags with lu_package_read_export_properties.
 * Supported targets are a plain FString, fixed numeric or FName value, or a
 * modern bare Array/Optional tree with FString/numeric/Bool/FName leaves.
 * An ordinary complete non-built-in modern StructProperty can also be edited
 * at the same size if all its nested fields are understood. For this case, unrelated
 * length-framed sibling bytes are retained without interpreting them.
 * Native tails, prefixes and unsupported target flags are refused. Other
 * reconstruction paths also reject unknown sibling values.
 * On error out remains unchanged. Release the snapshot with
 * lu_tagged_value_edit_release. */
LU_API lu_status lu_package_prepare_tagged_value_edit(lu_package* package, uint32_t export_index,
                                                      uint32_t ordinal, lu_tagged_value_edit** out,
                                                      lu_error* error);

/** Borrow the captured original value (without its property tag) until edit
 * is released. The immutable bytes remain readable if the package is closed.
 * Both outputs remain unchanged on error. */
LU_API lu_status lu_tagged_value_edit_get_original_value(const lu_tagged_value_edit* edit,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         lu_error* error);

/** Apply a complete detached value in the originating live package's byte
 * order and existing schema. Closing that handle invalidates its snapshots
 * for applying even if a reopened package reuses the address. A stale
 * ordinal, relocated tag within the
 * export, changed tag or old value is refused. Unsupported value bytes never
 * bypass validation. General supported value resizing recomputes the property
 * tag Size and script end. A tagged struct must keep its value size and exact
 * ordered field identities, occurrences, types and GUIDs. No tags or offsets
 * move for that edit, and any existing staged resize is refused on loaded
 * packages. All other tagged and lazy GUID bytes are kept. The ordinary writer
 * preflights the result without allowing unknown offset relocation. On error
 * the package remains unchanged and no file is written. Invalid container
 * framing or name references use LU_ERROR_MALFORMED_PROPERTY; primitive
 * failures keep their existing codec status. Rediscover after
 * success before preparing another edit. */
LU_API lu_status lu_package_apply_tagged_value_edit(lu_package* package,
                                                    const lu_tagged_value_edit* edit,
                                                    const uint8_t* value, size_t value_size,
                                                    lu_error* error);

/** Release a snapshot; NULL is accepted. */
LU_API void lu_tagged_value_edit_release(lu_tagged_value_edit* edit);

#ifdef __cplusplus
}
#endif
#endif

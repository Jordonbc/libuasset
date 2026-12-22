#ifndef LIBUASSET_FTEXT_TABLE_PROPERTIES_H
#define LIBUASSET_FTEXT_TABLE_PROPERTIES_H

#include "libuasset_fstring.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owned stored StringTableEntry FText history. It is independent of the
 * package lifetime; the TableId is a reference into the source name table. */
typedef struct lu_ftext_table_value lu_ftext_table_value;

/** Stored FText flags, table identifier and borrowed lossless key. No table
 * is resolved or loaded. Key remains valid until the history is released. */
typedef struct lu_ftext_table_view {
    uint32_t flags;
    lu_name_ref table_id;
    const lu_fstring_value* key;
} lu_ftext_table_view;

/** Read a plain tagged TextProperty's exact StringTableEntry history.
 * Modern and legacy tag generations are accepted. Caller supplies a verified
 * tagged range. Other histories and unsupported tag framing are rejected.
 * Out is unchanged on failure. */
LU_API lu_status lu_package_get_ftext_table(lu_package* package,
                                            const lu_tagged_stream_range* range, uint32_t ordinal,
                                            lu_ftext_table_value** out, lu_error* error);

/** Inspect an immutable StringTableEntry history; out is unchanged on error. */
LU_API lu_status lu_ftext_table_get_view(const lu_ftext_table_value* value,
                                         lu_ftext_table_view* out, lu_error* error);

/** Release a value returned by the library. NULL is accepted. */
LU_API void lu_ftext_table_release(lu_ftext_table_value* value);

/** Replace only the encoded key of an existing supported StringTableEntry
 * history with a same-wire-size FString. The table ID, flags, tag and
 * surrounding bytes are unchanged; no table assets or dependencies are
 * resolved or modified. A failed edit leaves the export unchanged. */
LU_API lu_status lu_package_set_ftext_table_key(lu_package* package,
                                                const lu_tagged_stream_range* range,
                                                uint32_t ordinal, const lu_fstring_value* key,
                                                lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

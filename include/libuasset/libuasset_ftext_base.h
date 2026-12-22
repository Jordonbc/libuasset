#ifndef LIBUASSET_FTEXT_BASE_PROPERTIES_H
#define LIBUASSET_FTEXT_BASE_PROPERTIES_H

#include "libuasset_fstring.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable stored Base FText history, owned by the caller. Does not
 * perform localization lookup or format text. */
typedef struct lu_ftext_base_value lu_ftext_base_value;

/** A borrowed view into a stored Base history. All strings remain raw
 * FStrings, preserving the stored encoding. dev_notes is NULL when the
 * package's Fortnite custom version predates that field. Fields can be
 * inspected with lu_fstring_get_view and must not be released separately. */
typedef struct lu_ftext_base_view {
    uint32_t flags;
    const lu_fstring_value* name_space;
    const lu_fstring_value* key;
    const lu_fstring_value* source;
    const lu_fstring_value* dev_notes;
} lu_ftext_base_view;

/** Read one tagged TextProperty with Base history by ordinal in a
 * caller-verified stream. The stored file/custom versions determine the
 * supported layout. Pre-history, None, non-Base and unknown histories are
 * rejected without decoding their contents. Out is unchanged on error. */
LU_API lu_status lu_package_get_ftext_base(lu_package* package, const lu_tagged_stream_range* range,
                                           uint32_t ordinal, lu_ftext_base_value** out,
                                           lu_error* error);

/** Get borrowed fields, valid until the Base value is released. Out is
 * unchanged on error. */
LU_API lu_status lu_ftext_base_get_view(const lu_ftext_base_value* value, lu_ftext_base_view* out,
                                        lu_error* error);

/** Release a Base FText value returned by the library. NULL is accepted. */
LU_API void lu_ftext_base_release(lu_ftext_base_value* value);

/** Replace only the existing wire-size-matched source string in Base
 * history. Flags, namespace, key, DevNotes, tag and all other bytes are
 * unchanged. No localization tables are changed; use the normal package
 * writer to save. Any error leaves the export unchanged. */
LU_API lu_status lu_package_set_ftext_base_source(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal, const lu_fstring_value* source,
                                                  lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

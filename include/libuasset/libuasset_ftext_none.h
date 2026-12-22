#ifndef LIBUASSET_FTEXT_NONE_PROPERTIES_H
#define LIBUASSET_FTEXT_NONE_PROPERTIES_H

#include "libuasset_fstring.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owned snapshot of explicit stored FText None history. No text is looked up,
 * synthesized or formatted by the library. */
typedef struct lu_ftext_none_value lu_ftext_none_value;

/** Stored flags and whether this version serializes the presence marker.
 * invariant_string is NULL when no string was stored, not when a stored FString
 * is empty. A non-NULL string is borrowed until the history is released. */
typedef struct lu_ftext_none_view {
    uint32_t flags;
    uint8_t marker_serialized;
    const lu_fstring_value* invariant_string;
} lu_ftext_none_view;

/** Read only explicit None history from a plain TextProperty. The stored
 * FileVersionUE4 and Dev-Editor custom version determine the layout.
 * Other histories are rejected. Out remains unchanged on error. */
LU_API lu_status lu_package_get_ftext_none(lu_package* package, const lu_tagged_stream_range* range,
                                           uint32_t ordinal, lu_ftext_none_value** out,
                                           lu_error* error);

/** Read the immutable stored fields, without changing out on error. */
LU_API lu_status lu_ftext_none_get_view(const lu_ftext_none_value* value, lu_ftext_none_view* out,
                                        lu_error* error);

/** Release the owned history. NULL is accepted. */
LU_API void lu_ftext_none_release(lu_ftext_none_value* value);

/** Replace an already-present invariant FString with a same-wire-size value.
 * Does not add a missing string, change flags/marker, or rewrite other bytes.
 * Failure leaves the export unchanged. */
LU_API lu_status lu_package_set_ftext_none_string(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal, const lu_fstring_value* text,
                                                  lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

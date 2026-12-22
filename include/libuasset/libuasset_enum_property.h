#ifndef LIBUASSET_ENUM_PROPERTIES_H
#define LIBUASSET_ENUM_PROPERTIES_H

#include "libuasset_name_property.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The two name-backed on-disk enum descriptors. Plain ByteProperty
 * uses the separate byte accessor rather than this representation. */
typedef enum lu_enum_property_kind {
    LU_ENUM_BYTE_BACKED = 1,
    LU_ENUM_STRONG = 2
} lu_enum_property_kind;

/** Raw persistent enum entry reference, not a resolved numeric enumerator. */
typedef struct lu_stored_enum_value {
    uint32_t kind;
    lu_name_ref entry;
} lu_stored_enum_value;

/** Read a plain one-byte ByteProperty, as distinguished by the stored type
 * tree or legacy EnumName. A one-byte size alone is not sufficient. Out
 * remains unchanged on failure. */
LU_API lu_status lu_package_get_byte_property(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              uint8_t* out, lu_error* error);

/** Edit only the existing payload byte of a plain ByteProperty. Enum-backed
 * byte tags are never edited by this function. */
LU_API lu_status lu_package_set_byte_property(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              uint8_t value, lu_error* error);

/** Read the exact FName stored by a strong EnumProperty or enum-backed
 * ByteProperty. Resolves no enum membership or fallback semantics. None and
 * unknown but table-valid names are returned as stored. Unsupported or
 * ambiguous forms and old numeric conversions are not decoded. */
LU_API lu_status lu_package_get_enum_property(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              lu_stored_enum_value* out, lu_error* error);

/** Replace a stored enum entry with an existing name-table reference.
 * The supplied kind must match the stored descriptor. No enum schema is
 * loaded; callers must validate semantic membership separately. Does not
 * resize the value or change surrounding bytes, tags or the name table. */
LU_API lu_status lu_package_set_enum_property(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              lu_stored_enum_value value, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

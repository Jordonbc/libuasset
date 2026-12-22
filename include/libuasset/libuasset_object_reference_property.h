#ifndef LIBUASSET_OBJECT_REFERENCE_PROPERTY_H
#define LIBUASSET_OBJECT_REFERENCE_PROPERTY_H

#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Exact stored tag kinds, not the target object/class identity. */
enum {
    LU_OBJECT_REF_PROPERTY_HARD = 1,
    LU_OBJECT_REF_PROPERTY_WEAK = 2,
    LU_OBJECT_REF_PROPERTY_LAZY = 3
};

/** A validated stored package index and its same-package table classification.
 * table_index is zero-based within its export or import table and -1 for null.
 * Import names, class/subclass constraints, and lazy target annotations are not
 * resolved. Hard values include ordinary object and class-reference wire forms. */
typedef struct lu_object_ref_property_value {
    uint32_t property_kind;
    int32_t package_index;
    lu_reference_kind reference_kind;
    int32_t table_index;
} lu_object_ref_property_value;

/** Read exactly one plain modern ObjectProperty, WeakObjectProperty or
 * LazyObjectProperty from a caller-verified tagged range in a stock-version
 * UE5.9 editor package (legacy -9, UE4 522, UE5 1018, licensee 0). The
 * package index must be null or exist in the export/import table. A lazy
 * value is a package index, not a GUID. Out remains unchanged on error. */
LU_API lu_status lu_package_get_object_ref_property(lu_package* package,
                                                    const lu_tagged_stream_range* range,
                                                    uint32_t ordinal,
                                                    lu_object_ref_property_value* out,
                                                    lu_error* error);

/** Replace only the four stored bytes of an existing supported reference.
 * expected_property_kind must match the actual tag. For hard/weak values,
 * the new index must be null or already in the same package's tables. The
 * caller is responsible for target class/descriptor compatibility. Lazy
 * writes only clear the value to null or accept an exact no-op; non-null
 * retargeting would require proof of the target's GUID annotation. No
 * annotation, table, property tag, dependency or adjacent bytes are edited.
 * Failure leaves the original export unchanged. */
LU_API lu_status lu_package_set_object_ref_property(lu_package* package,
                                                    const lu_tagged_stream_range* range,
                                                    uint32_t ordinal,
                                                    uint32_t expected_property_kind,
                                                    int32_t package_index, lu_error* error);

/** Redirect a lazy reference to an already annotated local export, without
 * changing any GUID or reference-table entry. target_package_index must be
 * strictly positive. The current value may be null or an already annotated
 * local export; imported values and targets are not resolved.
 *
 * range must identify the holder's exact authoritative root property stream.
 * Every export's annotation must be provable using known ordinary UObject,
 * exact UClass or CDO framing. Reject opaque or malformed exports, missing
 * chosen annotations and duplicate GUIDs anywhere in this package. The
 * proof is limited to 4,096 exports and an 8 MiB export-frame scan budget.
 * The budget includes the holder's second script pass and an upper bound on
 * each annotation. It does not prove cross-package uniqueness or assignability.
 * Even an exact no-op requires the same proof. Only the four-byte reference
 * field changes. No failure mutates the export. */
LU_API lu_status lu_package_retarget_lazy_object_ref_property(lu_package* package,
                                                              const lu_tagged_stream_range* range,
                                                              uint32_t ordinal,
                                                              int32_t target_package_index,
                                                              lu_error* error);

#ifdef __cplusplus
}
#endif
#endif

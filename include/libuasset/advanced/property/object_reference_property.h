#ifndef LIBUASSET_ADVANCED_PROPERTY_OBJECT_REFERENCE_PROPERTY_H
#define LIBUASSET_ADVANCED_PROPERTY_OBJECT_REFERENCE_PROPERTY_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Exact stored tag kinds, not the target object/class identity. */
enum {
    UASSET_OBJECT_REF_PROPERTY_HARD = 1,
    UASSET_OBJECT_REF_PROPERTY_WEAK = 2,
    UASSET_OBJECT_REF_PROPERTY_LAZY = 3
};

/** A validated stored package index and its same-package table classification.
 * table_index is zero-based within its export or import table and -1 for null.
 * Import names, class/subclass constraints, and lazy target annotations are not
 * resolved. Hard values include ordinary object and class-reference wire forms. */
typedef struct uasset_object_ref_property_value {
    uint32_t property_kind;
    int32_t package_index;
    uasset_reference_kind reference_kind;
    int32_t table_index;
} uasset_object_ref_property_value;

/** Read exactly one plain modern ObjectProperty, WeakObjectProperty or
 * LazyObjectProperty from a caller-verified tagged range in a stock-version
 * UE5.9 editor package (legacy -9, UE4 522, UE5 1018, licensee 0). The
 * package index must be null or exist in the export/import table. A lazy
 * value is a package index, not a GUID. Out remains unchanged on error.
 * InterfaceProperty and historical tag generations are exposed through
 * uasset_package_get_reference_property_value in libuasset_reference_values.h. */
UASSET_API uasset_status uasset_package_get_object_ref_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* range,
                                                    uint32_t ordinal,
                                                    uasset_object_ref_property_value* out,
                                                    uasset_error* error);

/** Replace only the four stored bytes of an existing supported reference.
 * expected_property_kind must match the actual tag. For hard/weak values,
 * the new index must be null or already in the same package's tables. The
 * caller is responsible for target class/descriptor compatibility. Lazy
 * writes only clear the value to null or accept an exact no-op; non-null
 * retargeting would require proof of the target's GUID annotation. No
 * annotation, table, property tag, dependency or adjacent bytes are edited.
 * Failure leaves the original export unchanged. */
UASSET_API uasset_status uasset_package_set_object_ref_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* range,
                                                    uint32_t ordinal,
                                                    uint32_t expected_property_kind,
                                                    int32_t package_index, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif

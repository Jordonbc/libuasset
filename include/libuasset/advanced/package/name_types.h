// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_NAME_TYPES_H
#define LIBUASSET_ADVANCED_PACKAGE_NAME_TYPES_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * In-package FName reference: a name-table index plus a disambiguating number.
 */
typedef struct uasset_name_ref {
    /** Name table index; must be non-negative. */
    int32_t index;
    /** FName number suffix; zero for an unsuffixed name. */
    int32_t number;
} uasset_name_ref;

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_NAME_TYPES_H */

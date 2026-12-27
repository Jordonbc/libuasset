// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_OFFSET_TABLE_H
#define LIBUASSET_ADVANCED_PACKAGE_OFFSET_TABLE_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Enable (1) or disable (0) canonical primary SPOT emission for a new
 * libuasset-authored UE5.9 editor package. Disabled by default; the setting
 * affects subsequent writes without changing ordinary package APIs or wire
 * defaults. Rows are computed from the actual written sections, not supplied
 * by the caller. Loaded packages retain their existing offset-table rules;
 * this function does not add, replace or remove a table on them. A reopened
 * package with authored header rows is not generally size-relocatable:
 * existing preservation checks still apply. On error the package is unchanged. */
UASSET_API uasset_status uasset_package_set_primary_offset_table(uasset_package* package,
                                                                 uint8_t enabled,
                                                                 uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif

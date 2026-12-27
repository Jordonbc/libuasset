// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <string.h>

/**
 * Adds the canonical CoreUObject package import and the `/Script/CoreUObject.Object`
 * class import to a programmatically created package.
 *
 * Ordinary non-UClass exports must reference a non-zero class package index.
 * The returned signed package index addresses the added class import and can be
 * assigned to `uasset_export_info.class_index` on every ordinary export.
 *
 * @param package Package receiving the imports.
 * @param out_class_index Receives the negative import reference for the Object class.
 * @param error Receives the first failure, when non-null.
 * @return UASSET_OK when both imports were added, otherwise the failing status.
 */
static inline uasset_status uasset_test_add_object_class_import(uasset_package* package,
                                                                int32_t* out_class_index,
                                                                uasset_error* error) {
    const char* names[4] = {"/Script/CoreUObject", "Package", "Class", "Object"};
    uint32_t name_indices[4] = {0U, 0U, 0U, 0U};
    for (uint32_t position = 0U; position < 4U; ++position) {
        const uasset_status status =
            uasset_package_add_name(package, names[position], &name_indices[position], error);
        if (status != UASSET_OK) {
            return status;
        }
    }

    uasset_import_info package_import;
    memset(&package_import, 0, sizeof(package_import));
    package_import.class_package.index = (int32_t)name_indices[0];
    package_import.class_name.index = (int32_t)name_indices[1];
    package_import.object_name.index = (int32_t)name_indices[0];
    uint32_t import_index = 0U;
    uasset_status status =
        uasset_package_add_import(package, &package_import, &import_index, error);
    if (status != UASSET_OK) {
        return status;
    }

    uasset_import_info object_class_import;
    memset(&object_class_import, 0, sizeof(object_class_import));
    object_class_import.class_package.index = (int32_t)name_indices[0];
    object_class_import.class_name.index = (int32_t)name_indices[2];
    object_class_import.object_name.index = (int32_t)name_indices[3];
    object_class_import.outer_index = -1;
    status = uasset_package_add_import(package, &object_class_import, &import_index, error);
    if (status != UASSET_OK) {
        return status;
    }

    *out_class_index = -(int32_t)(import_index + 1U);
    return UASSET_OK;
}

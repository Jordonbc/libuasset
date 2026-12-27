// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_partition.h>

int main(void) {
    uasset_world_partition_reflected_info info;
    info.struct_size = sizeof(info);
    const uasset_status status =
        uasset_package_decode_world_partition_reflected(NULL, 0U, &info, NULL);

    const char* names[] = {"None",           "/Script/CoreUObject", "Class",
                           "/Script/Engine", "WorldPartition",      "RuntimeHash",
                           "ObjectProperty", "WorldExport"};
    uasset_package* package = uasset_package_create(NULL);
    uint32_t index = 0U;
    uint8_t names_ok = package != NULL ? 1U : 0U;
    const size_t name_count = sizeof(names) / sizeof(names[0]);
    for (size_t name = 0U; names_ok != 0U && name < name_count; ++name) {
        if (uasset_package_add_name(package, names[name], &index, NULL) != UASSET_OK ||
            index != name) {
            names_ok = 0U;
        }
    }
    uasset_import_info imported = {0};
    imported.class_package.index = 1;
    imported.class_name.index = 2;
    imported.object_name.index = 4;
    imported.package_name.index = 3;
    imported.has_package_name = 1U;
    uint32_t import_index = 0U;
    uint8_t setup_ok = names_ok != 0U && uasset_package_add_import(package, &imported,
                                                                   &import_index, NULL) == UASSET_OK
                           ? 1U
                           : 0U;
    const uint8_t payload[13] = {0};
    uasset_export_info exported = {0};
    exported.class_index = -1;
    exported.object_name.index = 7;
    exported.first_export_dependency = -1;
    exported.has_script_offsets = 1U;
    exported.script_serialization_start_offset = 0;
    exported.script_serialization_end_offset = 9;
    uint32_t export_index = 0U;
    if (setup_ok == 0U ||
        uasset_package_add_export(package, &exported, payload, sizeof(payload), &export_index,
                                  NULL) != UASSET_OK ||
        export_index != 0U) {
        setup_ok = 0U;
    }
    uasset_world_partition_reflected_info decoded;
    decoded.struct_size = sizeof(decoded);
    const uasset_status success_status =
        setup_ok != 0U
            ? uasset_package_decode_world_partition_reflected(package, 0U, &decoded, NULL)
            : UASSET_ERROR_INTERNAL;
    const uint8_t success_matches =
        setup_ok != 0U && success_status == UASSET_OK && decoded.struct_size == sizeof(decoded) &&
        decoded.unknown_property_count == 0U && decoded.opaque_property_count == 0U &&
        decoded.has_runtime_hash == 0U && decoded.has_enable_streaming == 0U;
    uasset_package_release(package);
    return status == UASSET_ERROR_INVALID_ARGUMENT && success_matches ? 0 : 1;
}

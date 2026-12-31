// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>

typedef uasset_package_inspection* (*open_memory_fn)(const uint8_t*, size_t, uint32_t,
                                                     const uasset_parse_limits*, uasset_error*);
typedef uasset_package_inspection* (*open_file_fn)(const char*, uint32_t,
                                                   const uasset_parse_limits*, uasset_error*);
typedef uasset_status (*get_object_metadata_fn)(const uasset_package_inspection*,
                                                uasset_object_kind, uint32_t, const char*,
                                                uasset_object_metadata*,
                                                uasset_inspection_object_resolution*,
                                                uasset_error*);
typedef uasset_status (*read_dependencies_fn)(const uasset_package_inspection*, uint32_t,
                                              uasset_dependency_snapshot**,
                                              uasset_inspection_dependency_scope*, uasset_error*);
typedef uint32_t (*snapshot_class_count_fn)(const uasset_dependency_snapshot*,
                                            uasset_dependency_class);
typedef uasset_status (*snapshot_get_class_fn)(const uasset_dependency_snapshot*,
                                               uasset_dependency_class, uint32_t, uasset_string*,
                                               uasset_error*);
typedef uint32_t (*snapshot_record_count_fn)(const uasset_dependency_snapshot*);
typedef uasset_status (*snapshot_get_record_fn)(const uasset_dependency_snapshot*, uint32_t,
                                                uasset_dependency_record_info*, uasset_string*,
                                                uasset_string*, uasset_error*);

int main(void) {
    uasset_package_inspection_summary summary = {0};
    summary.struct_size = (uint32_t)sizeof(summary);
    uasset_offset_table_range_info range = {0};
    range.struct_size = (uint32_t)sizeof(range);
    uasset_inspection_identity_state identity = UASSET_INSPECTION_IDENTITY_RESOLVED;
    uasset_inspection_identity_state identity_unresolved = UASSET_INSPECTION_IDENTITY_UNRESOLVED;
    uasset_inspection_object_resolution resolution = {0};
    resolution.struct_size = (uint32_t)sizeof(resolution);
    resolution.object_path_state = (uint32_t)UASSET_INSPECTION_IDENTITY_ABSENT;
    resolution.class_path_state = (uint32_t)UASSET_INSPECTION_IDENTITY_UNAVAILABLE;
    uasset_inspection_dependency_scope scope = {0};
    scope.struct_size = (uint32_t)sizeof(scope);
    scope.requested_sources = UASSET_INSPECTION_IMPORTS;
    scope.present_sources = UASSET_INSPECTION_IMPORTS;
    scope.not_in_layout_sources = 0U;
    uasset_dependency_record_source record_source = UASSET_DEPENDENCY_RECORD_IMPORT_OBJECT;
    uasset_dependency_record_source record_registry = UASSET_DEPENDENCY_RECORD_REGISTRY_EXTRA;
    uasset_dependency_record_info record = {0};
    record.struct_size = (uint32_t)sizeof(record);
    record.source = (uint32_t)record_source;
    record.source_index = 0U;
    record.target_package_index = -1;
    record.preload_category = 0U;
    record.registry_extra_flags = 0U;
    uasset_dependency_class dependency_class_value = UASSET_DEPENDENCY_HARD;

    open_memory_fn open_memory = uasset_package_inspection_open_memory;
    open_file_fn open_file = uasset_package_inspection_open_file;
    open_file_fn open_file_mapped = uasset_package_inspection_open_file_mapped;
    get_object_metadata_fn get_object_metadata = uasset_package_inspection_get_object_metadata;
    read_dependencies_fn read_dependencies = uasset_package_inspection_read_dependencies;
    snapshot_class_count_fn class_count = uasset_dependency_snapshot_class_count;
    snapshot_get_class_fn get_class = uasset_dependency_snapshot_get_class;
    snapshot_record_count_fn record_count = uasset_dependency_snapshot_record_count;
    snapshot_get_record_fn get_record = uasset_dependency_snapshot_get_record;

    (void)identity;
    (void)identity_unresolved;
    (void)record_source;
    (void)record_registry;
    (void)dependency_class_value;
    (void)open_memory;
    (void)open_file;
    (void)open_file_mapped;
    (void)get_object_metadata;
    (void)read_dependencies;
    (void)class_count;
    (void)get_class;
    (void)record_count;
    (void)get_record;
    uasset_package_inspection_release(NULL);
    return (UASSET_INSPECTION_ALL & UASSET_INSPECTION_NAMES) != 0U &&
                   summary.struct_size == sizeof(summary) && range.struct_size == sizeof(range) &&
                   resolution.struct_size == sizeof(resolution) &&
                   scope.struct_size == sizeof(scope) && record.struct_size == sizeof(record)
               ? 0
               : 1;
}

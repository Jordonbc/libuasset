#include "libuasset/libuasset.h"

#include <cstdint>
#include <cstring>
#include <string>

#include "package.h"

#include "c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/**
 * Resolves a metadata NameRef to a UTF-8 string.
 *
 * @param package Package whose name table is used.
 * @param reference Name reference to resolve.
 * @param out Receives the resolved text.
 * @return Empty Status or malformed_structure Error.
 */
libuasset::Status resolve_extra_name(const libuasset::Package& package,
                                     const libuasset::NameRef& reference, std::string& out) {
    libuasset::ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    out = std::move(*resolved);
    return {};
}

} // namespace

extern "C" {

uint32_t lu_package_gatherable_text_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.gatherable_text.entries.size());
}

lu_status lu_package_get_gatherable_text_entry(lu_package* package, uint32_t index,
                                               lu_gatherable_text_info* out_info,
                                               lu_string* out_namespace,
                                               lu_string* out_source_string, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr || out_namespace == nullptr ||
        out_source_string == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const std::vector<libuasset::GatherableTextData>& entries =
        package->package.gatherable_text.entries;
    if (index >= entries.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Gatherable text index is out of range");
    }
    const libuasset::GatherableTextData& entry = entries[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_gatherable_text_info));
    out_info->context_count = static_cast<std::uint32_t>(entry.contexts.size());
    out_info->source_metadata_entry_count =
        static_cast<std::uint32_t>(entry.source_metadata.entries.size());
    const std::string namespace_text = entry.namespace_name.to_utf8();
    const std::string source_text = entry.source_string.to_utf8();
    return make_lu_strings(
        {{&namespace_text, out_namespace}, {&source_text, out_source_string}}, error);
}

lu_status lu_package_get_gatherable_text_context(
    lu_package* package, uint32_t entry_index, uint32_t context_index,
    lu_gatherable_text_context_info* out_info, lu_string* out_key_name,
    lu_string* out_site_description, lu_string* out_dev_notes, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr || out_key_name == nullptr ||
        out_site_description == nullptr || out_dev_notes == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const std::vector<libuasset::GatherableTextData>& entries =
        package->package.gatherable_text.entries;
    if (entry_index >= entries.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Gatherable text index is out of range");
    }
    const std::vector<libuasset::TextSourceSiteContext>& contexts =
        entries[entry_index].contexts;
    if (context_index >= contexts.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Gatherable text context index is out of range");
    }
    const libuasset::TextSourceSiteContext& context = contexts[context_index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_gatherable_text_context_info));
    out_info->info_metadata_entry_count =
        static_cast<std::uint32_t>(context.info_metadata.entries.size());
    out_info->key_metadata_entry_count =
        static_cast<std::uint32_t>(context.key_metadata.entries.size());
    out_info->is_editor_only = context.is_editor_only ? 1U : 0U;
    out_info->is_optional = context.is_optional ? 1U : 0U;
    out_info->has_dev_notes = context.has_dev_notes ? 1U : 0U;
    const std::string key_name = context.key_name.to_utf8();
    const std::string site_description = context.site_description.to_utf8();
    const std::string dev_notes =
        context.has_dev_notes ? context.dev_notes.to_utf8() : std::string();
    return make_lu_strings({{&key_name, out_key_name},
                             {&site_description, out_site_description},
                             {&dev_notes, out_dev_notes}},
                            error);
}

uint32_t lu_package_import_type_hierarchy_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.import_type_hierarchies.entries.size());
}

lu_status lu_package_get_import_type_hierarchy_entry(lu_package* package, uint32_t index,
                                                     int32_t* out_package_index,
                                                     uint32_t* out_super_type_count,
                                                     lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_package_index == nullptr ||
        out_super_type_count == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const std::vector<libuasset::ImportTypeHierarchyEntry>& entries =
        package->package.import_type_hierarchies.entries;
    if (index >= entries.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Import type hierarchy index is out of range");
    }
    *out_package_index = entries[index].package_index;
    *out_super_type_count = static_cast<uint32_t>(entries[index].super_types.size());
    return LU_OK;
}

lu_status lu_package_get_import_type_resource(lu_package* package, uint32_t entry_index,
                                              uint32_t resource_index,
                                              lu_string* out_type_name,
                                              lu_string* out_package_name,
                                              lu_string* out_class_name,
                                              lu_string* out_class_package_name,
                                              lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_type_name == nullptr || out_package_name == nullptr ||
        out_class_name == nullptr || out_class_package_name == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const std::vector<libuasset::ImportTypeHierarchyEntry>& entries =
        package->package.import_type_hierarchies.entries;
    if (entry_index >= entries.size() ||
        resource_index >= entries[entry_index].super_types.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Import type resource index is out of range");
    }
    const libuasset::TypeResource& resource =
        entries[entry_index].super_types[resource_index];
    std::string type_name;
    std::string package_name;
    std::string class_name;
    std::string class_package_name;
    libuasset::Status status =
        resolve_extra_name(package->package, resource.type_name, type_name);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    status = resolve_extra_name(package->package, resource.package_name, package_name);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    status = resolve_extra_name(package->package, resource.class_name, class_name);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    status = resolve_extra_name(package->package, resource.class_package_name,
                                class_package_name);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    return make_lu_strings({{&type_name, out_type_name},
                             {&package_name, out_package_name},
                             {&class_name, out_class_name},
                             {&class_package_name, out_class_package_name}},
                            error);
}

uint32_t lu_package_offset_table_row_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.offset_table.rows.size());
}

lu_status lu_package_get_offset_table_row(lu_package* package, uint32_t index,
                                          lu_offset_table_row_info* out_info, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    const std::vector<libuasset::OffsetTableRow>& rows = package->package.offset_table.rows;
    if (index >= rows.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Offset table row index is out of range");
    }
    const libuasset::OffsetTableRow& row = rows[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_offset_table_row_info));
    for (std::size_t byte_index = 0U; byte_index < 4U; ++byte_index) {
        out_info->fourcc[byte_index] =
            static_cast<std::uint8_t>(row.fourcc[byte_index]);
    }
    out_info->reserved_field = row.reserved;
    out_info->offset = row.offset;
    out_info->size = row.size;
    return LU_OK;
}

uint32_t lu_package_offset_table_nested_offset_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.offset_table.table_offsets.size());
}

lu_status lu_package_get_offset_table_nested_offset(lu_package* package, uint32_t index,
                                                    uint64_t* out_offset, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_offset == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointer must be non-NULL");
    }
    const std::vector<std::uint64_t>& offsets = package->package.offset_table.table_offsets;
    if (index >= offsets.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Offset table nested offset index is out of range");
    }
    *out_offset = offsets[index];
    return LU_OK;
}

uint32_t lu_package_preload_dependency_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.preload_dependencies.size());
}

lu_status lu_package_get_preload_dependency(lu_package* package, uint32_t index,
                                            int32_t* out_package_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_package_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointer must be non-NULL");
    }
    if (index >= package->package.preload_dependencies.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Preload dependency index is out of range");
    }
    *out_package_index = package->package.preload_dependencies[index];
    return LU_OK;
}

} // extern "C"

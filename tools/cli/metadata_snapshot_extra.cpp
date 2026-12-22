#include "metadata_snapshot.h"

#include <cstring>
#include <string>
#include <utility>

namespace cli {

namespace {

std::string take_string(lu_string& value) {
    if (value.data == nullptr) {
        return {};
    }
    std::string text(value.data, value.length);
    lu_string_release(&value);
    return text;
}

bool collect_gatherable_text(lu_package* package, PackageSnapshot& out, lu_error& error) {
    const std::uint32_t count = lu_package_gatherable_text_count(package);
    out.gatherable_text.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_gatherable_text_info info{};
        lu_string namespace_name{};
        lu_string source_string{};
        lu_error local;
        lu_error_clear(&local);
        if (lu_package_get_gatherable_text_entry(package, index, &info, &namespace_name,
                                                 &source_string, &local) != LU_OK) {
            error = local;
            return false;
        }
        GatherableTextMetadata entry;
        entry.info = info;
        entry.namespace_name = take_string(namespace_name);
        entry.source_string = take_string(source_string);
        entry.contexts.reserve(info.context_count);
        for (std::uint32_t context_index = 0U; context_index < info.context_count;
             ++context_index) {
            lu_gatherable_text_context_info context_info{};
            lu_string key_name{};
            lu_string site_description{};
            lu_string dev_notes{};
            lu_error context_error;
            lu_error_clear(&context_error);
            if (lu_package_get_gatherable_text_context(
                    package, index, context_index, &context_info, &key_name, &site_description,
                    &dev_notes, &context_error) != LU_OK) {
                error = context_error;
                return false;
            }
            GatherableTextContextMetadata context;
            context.info = context_info;
            context.key_name = take_string(key_name);
            context.site_description = take_string(site_description);
            context.dev_notes = take_string(dev_notes);
            entry.contexts.push_back(std::move(context));
        }
        out.gatherable_text.push_back(std::move(entry));
    }
    return true;
}

bool collect_import_type_hierarchies(lu_package* package, PackageSnapshot& out,
                                     lu_error& error) {
    const std::uint32_t count = lu_package_import_type_hierarchy_count(package);
    out.import_type_hierarchies.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::int32_t package_index = 0;
        std::uint32_t super_count = 0U;
        lu_error local;
        lu_error_clear(&local);
        if (lu_package_get_import_type_hierarchy_entry(package, index, &package_index,
                                                       &super_count, &local) != LU_OK) {
            error = local;
            return false;
        }
        ImportTypeHierarchyMetadata entry;
        entry.package_index = package_index;
        lu_string resolved{};
        lu_error resolve_error;
        lu_error_clear(&resolve_error);
        if (lu_package_resolve_reference(package, package_index, &resolved, &resolve_error) ==
            LU_OK) {
            entry.resolved_path = take_string(resolved);
        } else {
            lu_string_release(&resolved);
        }
        entry.super_types.reserve(super_count);
        for (std::uint32_t resource_index = 0U; resource_index < super_count; ++resource_index) {
            lu_string type_name{};
            lu_string package_name{};
            lu_string class_name{};
            lu_string class_package_name{};
            lu_error resource_error;
            lu_error_clear(&resource_error);
            if (lu_package_get_import_type_resource(
                    package, index, resource_index, &type_name, &package_name, &class_name,
                    &class_package_name, &resource_error) != LU_OK) {
                error = resource_error;
                return false;
            }
            TypeResourceMetadata resource;
            resource.type_name = take_string(type_name);
            resource.package_name = take_string(package_name);
            resource.class_name = take_string(class_name);
            resource.class_package_name = take_string(class_package_name);
            entry.super_types.push_back(std::move(resource));
        }
        out.import_type_hierarchies.push_back(std::move(entry));
    }
    return true;
}

bool collect_offset_table(lu_package* package, PackageSnapshot& out, lu_error& error) {
    const std::uint32_t row_count = lu_package_offset_table_row_count(package);
    out.offset_table_rows.reserve(row_count);
    for (std::uint32_t index = 0U; index < row_count; ++index) {
        lu_offset_table_row_info info{};
        lu_error local;
        lu_error_clear(&local);
        if (lu_package_get_offset_table_row(package, index, &info, &local) != LU_OK) {
            error = local;
            return false;
        }
        OffsetTableRowMetadata row;
        row.info = info;
        row.fourcc.assign(reinterpret_cast<const char*>(info.fourcc), 4U);
        out.offset_table_rows.push_back(std::move(row));
    }
    const std::uint32_t nested_count =
        lu_package_offset_table_nested_offset_count(package);
    out.offset_table_nested_offsets.reserve(nested_count);
    for (std::uint32_t index = 0U; index < nested_count; ++index) {
        std::uint64_t offset = 0U;
        lu_error local;
        lu_error_clear(&local);
        if (lu_package_get_offset_table_nested_offset(package, index, &offset, &local) !=
            LU_OK) {
            error = local;
            return false;
        }
        out.offset_table_nested_offsets.push_back(offset);
    }
    return true;
}

bool collect_preload_dependencies(lu_package* package, PackageSnapshot& out, lu_error& error) {
    const std::uint32_t count = lu_package_preload_dependency_count(package);
    out.preload_dependencies.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::int32_t dependency = 0;
        lu_error local;
        lu_error_clear(&local);
        if (lu_package_get_preload_dependency(package, index, &dependency, &local) != LU_OK) {
            error = local;
            return false;
        }
        out.preload_dependencies.push_back(dependency);
    }
    return true;
}

} // namespace

bool collect_extra_sections(lu_package* package, PackageSnapshot& out, lu_error& error) {
    return collect_gatherable_text(package, out, error) &&
           collect_import_type_hierarchies(package, out, error) &&
           collect_offset_table(package, out, error) &&
           collect_preload_dependencies(package, out, error);
}

} // namespace cli

// SPDX-License-Identifier: MPL-2.0

#include "metadata_snapshot.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace cli {

namespace {

constexpr std::int32_t kLocMetadataKindArray = 3;
constexpr std::int32_t kLocMetadataKindObject = 4;

std::string take_string(uasset_string& value) {
    if (value.data == nullptr) {
        return {};
    }
    std::string text(value.data, value.length);
    uasset_string_release(&value);
    return text;
}

bool fetch_loc_metadata_node(uasset_package* package, std::uint32_t text_index,
                             std::uint32_t context_index, uasset_loc_metadata_slot slot,
                             const std::vector<std::uint32_t>& path, LocMetadataValueMetadata& out,
                             uasset_loc_metadata_value_info& out_info, std::string& out_key,
                             uasset_error& error) {
    uasset_loc_metadata_value_info info{};
    uasset_string key{};
    uasset_string string_value{};
    uasset_error local;
    uasset_error_clear(&local);
    const std::uint32_t* path_data = path.empty() ? nullptr : path.data();
    const uasset_status status = uasset_package_get_gatherable_text_metadata(
        package, text_index, context_index, slot, path_data,
        static_cast<std::uint32_t>(path.size()), &info, &key, &string_value, &local);
    if (status != UASSET_OK) {
        uasset_string_release(&key);
        uasset_string_release(&string_value);
        error = local;
        return false;
    }
    out.type = info.type;
    out.bool_value = info.bool_value != 0U;
    out.string_value = take_string(string_value);
    out_key = take_string(key);
    out_info = info;
    return true;
}

bool collect_loc_metadata_children(uasset_package* package, std::uint32_t text_index,
                                   std::uint32_t context_index, uasset_loc_metadata_slot slot,
                                   const uasset_loc_metadata_value_info& info,
                                   std::vector<std::uint32_t>& path,
                                   LocMetadataValueMetadata& target, uasset_error& error) {
    if (info.type == kLocMetadataKindArray) {
        target.array_values.clear();
        target.array_values.reserve(info.element_count);
        for (std::uint32_t index = 0U; index < info.element_count; ++index) {
            path.push_back(index);
            LocMetadataValueMetadata child;
            uasset_loc_metadata_value_info child_info{};
            std::string child_key;
            if (!fetch_loc_metadata_node(package, text_index, context_index, slot, path, child,
                                         child_info, child_key, error) ||
                !collect_loc_metadata_children(package, text_index, context_index, slot, child_info,
                                               path, child, error)) {
                return false;
            }
            target.array_values.push_back(std::move(child));
            path.pop_back();
        }
        return true;
    }
    if (info.type == kLocMetadataKindObject) {
        target.object_entries.clear();
        target.object_entries.reserve(info.entry_count);
        for (std::uint32_t index = 0U; index < info.entry_count; ++index) {
            path.push_back(index);
            LocMetadataEntryMetadata entry;
            uasset_loc_metadata_value_info child_info{};
            if (!fetch_loc_metadata_node(package, text_index, context_index, slot, path,
                                         entry.value, child_info, entry.key, error) ||
                !collect_loc_metadata_children(package, text_index, context_index, slot, child_info,
                                               path, entry.value, error)) {
                return false;
            }
            target.object_entries.push_back(std::move(entry));
            path.pop_back();
        }
    }
    return true;
}

bool collect_loc_metadata_object(uasset_package* package, std::uint32_t text_index,
                                 std::uint32_t context_index, uasset_loc_metadata_slot slot,
                                 LocMetadataValueMetadata& out, uasset_error& error) {
    std::vector<std::uint32_t> path;
    LocMetadataValueMetadata root;
    uasset_loc_metadata_value_info info{};
    std::string root_key;
    if (!fetch_loc_metadata_node(package, text_index, context_index, slot, path, root, info,
                                 root_key, error)) {
        return false;
    }
    if (!collect_loc_metadata_children(package, text_index, context_index, slot, info, path, root,
                                       error)) {
        return false;
    }
    out = std::move(root);
    return true;
}

bool collect_gatherable_text(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t count = uasset_package_gatherable_text_count(package);
    out.gatherable_text.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_gatherable_text_info info{};
        uasset_string namespace_name{};
        uasset_string source_string{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_gatherable_text_entry(package, index, &info, &namespace_name,
                                                     &source_string, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        GatherableTextMetadata entry;
        entry.info = info;
        entry.namespace_name = take_string(namespace_name);
        entry.source_string = take_string(source_string);
        if (!collect_loc_metadata_object(package, index, 0U, UASSET_LOC_METADATA_SOURCE,
                                         entry.source_metadata, error)) {
            return false;
        }
        entry.contexts.reserve(info.context_count);
        for (std::uint32_t context_index = 0U; context_index < info.context_count;
             ++context_index) {
            uasset_gatherable_text_context_info context_info{};
            uasset_string key_name{};
            uasset_string site_description{};
            uasset_string dev_notes{};
            uasset_error context_error;
            uasset_error_clear(&context_error);
            if (uasset_package_get_gatherable_text_context(
                    package, index, context_index, &context_info, &key_name, &site_description,
                    &dev_notes, &context_error) != UASSET_OK) {
                error = context_error;
                return false;
            }
            GatherableTextContextMetadata context;
            context.info = context_info;
            context.key_name = take_string(key_name);
            context.site_description = take_string(site_description);
            context.dev_notes = take_string(dev_notes);
            if (!collect_loc_metadata_object(package, index, context_index,
                                             UASSET_LOC_METADATA_CONTEXT_INFO,
                                             context.info_metadata, error) ||
                !collect_loc_metadata_object(package, index, context_index,
                                             UASSET_LOC_METADATA_CONTEXT_KEY, context.key_metadata,
                                             error)) {
                return false;
            }
            entry.contexts.push_back(std::move(context));
        }
        out.gatherable_text.push_back(std::move(entry));
    }
    return true;
}

bool collect_import_type_hierarchies(uasset_package* package, PackageSnapshot& out,
                                     uasset_error& error) {
    const std::uint32_t count = uasset_package_import_type_hierarchy_count(package);
    out.import_type_hierarchies.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::int32_t package_index = 0;
        std::uint32_t super_count = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_import_type_hierarchy_entry(package, index, &package_index,
                                                           &super_count, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        ImportTypeHierarchyMetadata entry;
        entry.package_index = package_index;
        uasset_string resolved{};
        uasset_error resolve_error;
        uasset_error_clear(&resolve_error);
        if (uasset_package_resolve_reference(package, package_index, &resolved, &resolve_error) ==
            UASSET_OK) {
            entry.resolved_path = take_string(resolved);
        } else {
            uasset_string_release(&resolved);
        }
        entry.super_types.reserve(super_count);
        for (std::uint32_t resource_index = 0U; resource_index < super_count; ++resource_index) {
            uasset_string type_name{};
            uasset_string package_name{};
            uasset_string class_name{};
            uasset_string class_package_name{};
            uasset_error resource_error;
            uasset_error_clear(&resource_error);
            if (uasset_package_get_import_type_resource(
                    package, index, resource_index, &type_name, &package_name, &class_name,
                    &class_package_name, &resource_error) != UASSET_OK) {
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

bool collect_offset_table(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t row_count = uasset_package_offset_table_row_count(package);
    out.offset_table_rows.reserve(row_count);
    for (std::uint32_t index = 0U; index < row_count; ++index) {
        uasset_offset_table_row_info info{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_offset_table_row(package, index, &info, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        OffsetTableRowMetadata row;
        row.info = info;
        row.fourcc.assign(reinterpret_cast<const char*>(info.fourcc), 4U);
        out.offset_table_rows.push_back(std::move(row));
    }
    const std::uint32_t nested_count = uasset_package_offset_table_nested_offset_count(package);
    out.offset_table_nested_offsets.reserve(nested_count);
    for (std::uint32_t index = 0U; index < nested_count; ++index) {
        std::uint64_t offset = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_offset_table_nested_offset(package, index, &offset, &local) !=
            UASSET_OK) {
            error = local;
            return false;
        }
        out.offset_table_nested_offsets.push_back(offset);
    }
    return true;
}

bool collect_preload_dependencies(uasset_package* package, PackageSnapshot& out,
                                  uasset_error& error) {
    const std::uint32_t count = uasset_package_preload_dependency_count(package);
    out.preload_dependencies.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::int32_t dependency = 0;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_preload_dependency(package, index, &dependency, &local) !=
            UASSET_OK) {
            error = local;
            return false;
        }
        out.preload_dependencies.push_back(dependency);
    }
    return true;
}

struct BitsetTarget {
    uasset_asset_registry_bitset kind;
    std::vector<std::uint32_t>* words;
};

} // namespace

bool collect_section_snapshots(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    return collect_gatherable_text(package, out, error) &&
           collect_import_type_hierarchies(package, out, error) &&
           collect_offset_table(package, out, error) &&
           collect_preload_dependencies(package, out, error);
}

bool collect_registry_bitsets(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const BitsetTarget targets[2] = {
        {UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, &out.import_used_in_game_words},
        {UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME,
         &out.soft_package_used_in_game_words},
    };
    for (const BitsetTarget& target : targets) {
        const std::uint32_t count =
            uasset_package_asset_registry_bitset_word_count(package, target.kind);
        target.words->reserve(count);
        for (std::uint32_t index = 0U; index < count; ++index) {
            std::uint32_t word = 0U;
            uasset_error local;
            uasset_error_clear(&local);
            if (uasset_package_get_asset_registry_bitset_word(package, target.kind, index, &word,
                                                              &local) != UASSET_OK) {
                error = local;
                return false;
            }
            target.words->push_back(word);
        }
    }
    return true;
}

} // namespace cli

#include <libuasset/advanced/package/metadata_views.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_sections.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::FString;
using libuasset::NameEntry;
using libuasset::NameRef;
using libuasset::Package;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "metadata-views";

/** Converts a stored FString field into a borrowed raw view. */
void fill_fstring_view(const FString& value, lu_fstring_view& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    if (value.encoded_as_zero_length) {
        out.form = LU_FSTRING_EMPTY;
        out.units = 0U;
        return;
    }
    if (value.encoding == FString::Encoding::utf16) {
        out.form = LU_FSTRING_UTF16;
        out.units = value.utf16.size();
        out.utf16 = value.utf16.empty()
                        ? nullptr
                        : reinterpret_cast<const std::uint16_t*>(value.utf16.data());
        return;
    }
    out.form = LU_FSTRING_ANSI;
    out.units = value.ansi.size();
    out.ansi =
        value.ansi.empty() ? nullptr : reinterpret_cast<const std::uint8_t*>(value.ansi.data());
}

/** Resolves a zero-number NameRef to a borrowed NameEntry FString view. */
lu_status fill_name_ref_view(const Package& package, const NameRef& reference, lu_fstring_view& out,
                             lu_error* error) {
    if (reference.number != 0) {
        return make_error_status(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                 ErrorCategory::unsupported_operation,
                                 "FName number suffix requires materialization");
    }
    const NameEntry* entry = package.names.get(reference.index);
    if (entry == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Name reference index is out of range");
    }
    fill_fstring_view(entry->name, out);
    return LU_OK;
}

/** Reports an invalid-argument metadata view request. */
lu_status invalid_view(lu_error* error, const char* message) {
    return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message);
}

/** Fills a canonical empty FString view with no backing units. */
void fill_empty_view(lu_fstring_view& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.form = LU_FSTRING_EMPTY;
}

/** Fills an ANSI view for a process-lifetime C string. */
void fill_c_string_view(const char* text, lu_fstring_view& out) noexcept {
    if (text == nullptr || text[0] == '\0') {
        fill_empty_view(out);
        return;
    }
    std::memset(&out, 0, sizeof(out));
    out.form = LU_FSTRING_ANSI;
    out.units = std::strlen(text);
    out.ansi = reinterpret_cast<const std::uint8_t*>(text);
}

/** Serialized localization metadata type discriminators. */
constexpr std::int32_t kLocMetadataTypeString = 2;
constexpr std::int32_t kLocMetadataTypeArray = 3;
constexpr std::int32_t kLocMetadataTypeObject = 4;

/** Fills a public localization metadata node summary. */
void fill_loc_metadata_info(lu_loc_metadata_value_info* out_info, std::int32_t type,
                            bool bool_value, std::size_t entry_count,
                            std::size_t element_count) noexcept {
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
    out_info->type = type;
    out_info->bool_value = bool_value ? 1U : 0U;
    out_info->entry_count = static_cast<std::uint32_t>(entry_count);
    out_info->element_count = static_cast<std::uint32_t>(element_count);
}

/** Resolves a gatherable localization metadata root object. */
libuasset::ValueResult<const libuasset::LocMetadataObject*>
resolve_loc_metadata_root(const Package& package, std::uint32_t text_index,
                          std::uint32_t context_index,
                          std::underlying_type_t<lu_loc_metadata_slot> slot_bits) {
    using SlotUnderlying = std::underlying_type_t<lu_loc_metadata_slot>;
    const std::vector<libuasset::GatherableTextData>& entries = package.gatherable_text.entries;
    if (text_index >= entries.size()) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Gatherable text index is out of range"));
    }
    const libuasset::GatherableTextData& entry = entries[text_index];
    if (slot_bits == static_cast<SlotUnderlying>(LU_LOC_METADATA_SOURCE)) {
        return &entry.source_metadata;
    }
    if (slot_bits != static_cast<SlotUnderlying>(LU_LOC_METADATA_CONTEXT_INFO) &&
        slot_bits != static_cast<SlotUnderlying>(LU_LOC_METADATA_CONTEXT_KEY)) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Localization metadata slot is invalid"));
    }
    if (context_index >= entry.contexts.size()) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Gatherable text context index is out of range"));
    }
    const libuasset::TextSourceSiteContext& context = entry.contexts[context_index];
    if (slot_bits == static_cast<SlotUnderlying>(LU_LOC_METADATA_CONTEXT_INFO)) {
        return &context.info_metadata;
    }
    return &context.key_metadata;
}

} // namespace

extern "C" {

lu_status lu_package_get_name_view(const lu_package* package, uint32_t name_index,
                                   lu_fstring_view* out, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            if (name_index > static_cast<uint32_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid_view(error, "Name index is out of range");
            }
            const NameEntry* entry =
                package->package.names.get(static_cast<std::int32_t>(name_index));
            if (entry == nullptr) {
                return invalid_view(error, "Name index is out of range");
            }
            lu_fstring_view view;
            fill_fstring_view(entry->name, view);
            *out = view;
            return LU_OK;
        });
}

lu_status lu_package_get_package_name_view(const lu_package* package, lu_fstring_view* out,
                                           lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package name view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            lu_fstring_view view;
            fill_fstring_view(package->package.summary.package_name, view);
            *out = view;
            return LU_OK;
        });
}

lu_status lu_package_get_localization_id_view(const lu_package* package, lu_fstring_view* out,
                                              lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected localization ID view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            lu_fstring_view view;
            fill_fstring_view(package->package.summary.localization_id, view);
            *out = view;
            return LU_OK;
        });
}

lu_status lu_package_get_additional_package_view(const lu_package* package, uint32_t index,
                                                 lu_fstring_view* out, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected additional package view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const std::vector<FString>& packages =
                package->package.summary.additional_packages_to_cook;
            if (index >= packages.size()) {
                return invalid_view(error, "Additional package index is out of range");
            }
            lu_fstring_view view;
            fill_fstring_view(packages[index], view);
            *out = view;
            return LU_OK;
        });
}

lu_status lu_package_get_searchable_name_view(const lu_package* package, uint32_t entry_index,
                                              uint32_t name_index, lu_fstring_view* out,
                                              lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected searchable name view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size() || name_index >= entries[entry_index].names.size()) {
                return invalid_view(error, "Searchable name index is out of range");
            }
            lu_fstring_view view;
            const lu_status status = fill_name_ref_view(
                package->package, entries[entry_index].names[name_index], view, error);
            if (status != LU_OK) {
                return status;
            }
            *out = view;
            return LU_OK;
        });
}

lu_status lu_package_get_asset_registry_object_views(const lu_package* package, uint32_t index,
                                                     lu_fstring_view* out_object_path,
                                                     lu_fstring_view* out_class_name,
                                                     uint32_t* out_tag_count, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected asset registry object view failure", [&]() -> lu_status {
            if (package == nullptr || out_object_path == nullptr || out_class_name == nullptr ||
                out_tag_count == nullptr) {
                return invalid_view(error, "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (index >= objects.size()) {
                return invalid_view(error, "Asset registry object index is out of range");
            }
            const libuasset::RegistryObjectEntry& entry = objects[index];
            lu_fstring_view path_view;
            lu_fstring_view class_view;
            fill_fstring_view(entry.object_path, path_view);
            fill_fstring_view(entry.object_class_name, class_view);
            *out_object_path = path_view;
            *out_class_name = class_view;
            *out_tag_count = static_cast<uint32_t>(entry.tags.size());
            return LU_OK;
        });
}

lu_status lu_package_get_asset_registry_tag_views(const lu_package* package, uint32_t object_index,
                                                  uint32_t tag_index, lu_fstring_view* out_key,
                                                  lu_fstring_view* out_value, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected asset registry tag view failure", [&]() -> lu_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (object_index >= objects.size()) {
                return invalid_view(error, "Asset registry object index is out of range");
            }
            const std::vector<libuasset::RegistryTag>& tags = objects[object_index].tags;
            if (tag_index >= tags.size()) {
                return invalid_view(error, "Asset registry tag index is out of range");
            }
            lu_fstring_view key_view;
            lu_fstring_view value_view;
            fill_fstring_view(tags[tag_index].key, key_view);
            fill_fstring_view(tags[tag_index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return LU_OK;
        });
}

lu_status lu_package_get_metadata_object_tag_views(const lu_package* package, uint32_t object_index,
                                                   uint32_t tag_index, lu_fstring_view* out_key,
                                                   lu_fstring_view* out_value, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata tag view failure", [&]() -> lu_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::MetadataObjectEntry>& entries =
                package->package.metadata.object_entries;
            if (object_index >= entries.size()) {
                return invalid_view(error, "Metadata object index is out of range");
            }
            const std::vector<libuasset::MetadataTag>& tags = entries[object_index].tags;
            if (tag_index >= tags.size()) {
                return invalid_view(error, "Metadata tag index is out of range");
            }
            lu_fstring_view key_view;
            const lu_status key_status =
                fill_name_ref_view(package->package, tags[tag_index].key, key_view, error);
            if (key_status != LU_OK) {
                return key_status;
            }
            lu_fstring_view value_view;
            fill_fstring_view(tags[tag_index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return LU_OK;
        });
}

lu_status lu_package_get_metadata_root_views(const lu_package* package, uint32_t index,
                                             lu_fstring_view* out_key, lu_fstring_view* out_value,
                                             lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata root view failure", [&]() -> lu_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::MetadataRootEntry>& entries =
                package->package.metadata.root_entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Metadata root index is out of range");
            }
            lu_fstring_view key_view;
            const lu_status key_status =
                fill_name_ref_view(package->package, entries[index].key, key_view, error);
            if (key_status != LU_OK) {
                return key_status;
            }
            lu_fstring_view value_view;
            fill_fstring_view(entries[index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return LU_OK;
        });
}

lu_status lu_package_get_gatherable_text_entry_views(const lu_package* package, uint32_t index,
                                                     lu_fstring_view* out_namespace,
                                                     lu_fstring_view* out_source_string,
                                                     lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable text view failure", [&]() -> lu_status {
            if (package == nullptr || out_namespace == nullptr || out_source_string == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::GatherableTextData>& entries =
                package->package.gatherable_text.entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Gatherable text index is out of range");
            }
            lu_fstring_view namespace_view;
            lu_fstring_view source_view;
            fill_fstring_view(entries[index].namespace_name, namespace_view);
            fill_fstring_view(entries[index].source_string, source_view);
            *out_namespace = namespace_view;
            *out_source_string = source_view;
            return LU_OK;
        });
}

lu_status lu_package_get_gatherable_text_context_views(const lu_package* package,
                                                       uint32_t entry_index, uint32_t context_index,
                                                       lu_fstring_view* out_key_name,
                                                       lu_fstring_view* out_site_description,
                                                       lu_fstring_view* out_dev_notes,
                                                       lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable context view failure", [&]() -> lu_status {
            if (package == nullptr || out_key_name == nullptr || out_site_description == nullptr ||
                out_dev_notes == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::GatherableTextData>& entries =
                package->package.gatherable_text.entries;
            if (entry_index >= entries.size()) {
                return invalid_view(error, "Gatherable text index is out of range");
            }
            const std::vector<libuasset::TextSourceSiteContext>& contexts =
                entries[entry_index].contexts;
            if (context_index >= contexts.size()) {
                return invalid_view(error, "Gatherable text context index is out of range");
            }
            lu_fstring_view key_view;
            lu_fstring_view site_view;
            lu_fstring_view notes_view;
            fill_fstring_view(contexts[context_index].key_name, key_view);
            fill_fstring_view(contexts[context_index].site_description, site_view);
            fill_fstring_view(contexts[context_index].dev_notes, notes_view);
            *out_key_name = key_view;
            *out_site_description = site_view;
            *out_dev_notes = notes_view;
            return LU_OK;
        });
}

lu_status lu_package_get_thumbnail_views(const lu_package* package, uint32_t index,
                                         lu_fstring_view* out_object_class_name,
                                         lu_fstring_view* out_object_path, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected thumbnail view failure", [&]() -> lu_status {
            if (package == nullptr || out_object_class_name == nullptr ||
                out_object_path == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::ThumbnailTableEntry>& entries =
                package->package.thumbnails.entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Thumbnail index is out of range");
            }
            lu_fstring_view class_view;
            lu_fstring_view path_view;
            fill_fstring_view(entries[index].object_class_name, class_view);
            fill_fstring_view(entries[index].object_path_without_package_name, path_view);
            *out_object_class_name = class_view;
            *out_object_path = path_view;
            return LU_OK;
        });
}

lu_status lu_package_get_world_tile_views(const lu_package* package,
                                          lu_fstring_view* out_layer_name,
                                          lu_fstring_view* out_parent_tile_package_name,
                                          lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected world tile view failure", [&]() -> lu_status {
            if (package == nullptr || out_layer_name == nullptr ||
                out_parent_tile_package_name == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const libuasset::WorldTileInfo& info = package->package.world_tile_info.info;
            lu_fstring_view layer_view;
            lu_fstring_view parent_view;
            fill_fstring_view(info.layer.name, layer_view);
            fill_fstring_view(info.parent_tile_package_name, parent_view);
            *out_layer_name = layer_view;
            *out_parent_tile_package_name = parent_view;
            return LU_OK;
        });
}

lu_status lu_package_get_import_type_resource_views(
    const lu_package* package, uint32_t entry_index, uint32_t resource_index,
    lu_fstring_view* out_type_name, lu_fstring_view* out_package_name,
    lu_fstring_view* out_class_name, lu_fstring_view* out_class_package_name, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import type resource view failure", [&]() -> lu_status {
            if (package == nullptr || out_type_name == nullptr || out_package_name == nullptr ||
                out_class_name == nullptr || out_class_package_name == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::ImportTypeHierarchyEntry>& entries =
                package->package.import_type_hierarchies.entries;
            if (entry_index >= entries.size() ||
                resource_index >= entries[entry_index].super_types.size()) {
                return invalid_view(error, "Import type resource index is out of range");
            }
            const libuasset::TypeResource& resource =
                entries[entry_index].super_types[resource_index];
            lu_fstring_view type_view;
            lu_fstring_view package_view;
            lu_fstring_view class_view;
            lu_fstring_view class_package_view;
            lu_status status =
                fill_name_ref_view(package->package, resource.type_name, type_view, error);
            if (status != LU_OK) {
                return status;
            }
            status =
                fill_name_ref_view(package->package, resource.package_name, package_view, error);
            if (status != LU_OK) {
                return status;
            }
            status = fill_name_ref_view(package->package, resource.class_name, class_view, error);
            if (status != LU_OK) {
                return status;
            }
            status = fill_name_ref_view(package->package, resource.class_package_name,
                                        class_package_view, error);
            if (status != LU_OK) {
                return status;
            }
            *out_type_name = type_view;
            *out_package_name = package_view;
            *out_class_name = class_view;
            *out_class_package_name = class_package_view;
            return LU_OK;
        });
}

lu_status lu_package_get_asset_registry_extra_dependency_views(const lu_package* package,
                                                               uint32_t index,
                                                               lu_fstring_view* out_name,
                                                               uint32_t* out_flags,
                                                               lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected extra dependency view failure", [&]() -> lu_status {
            if (package == nullptr || out_name == nullptr || out_flags == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::ExtraPackageDependency>& dependencies =
                package->package.asset_registry.dependency.extra_package_dependencies;
            if (index >= dependencies.size()) {
                return invalid_view(error, "Extra dependency index is out of range");
            }
            const libuasset::ExtraPackageDependency& dependency = dependencies[index];
            lu_fstring_view name_view;
            const lu_status status =
                fill_name_ref_view(package->package, dependency.name, name_view, error);
            if (status != LU_OK) {
                return status;
            }
            *out_name = name_view;
            *out_flags = dependency.flags;
            return LU_OK;
        });
}

lu_status lu_package_get_gatherable_text_metadata_views(
    const lu_package* package, uint32_t text_index, uint32_t context_index,
    lu_loc_metadata_slot slot, const uint32_t* path, uint32_t path_length,
    lu_loc_metadata_value_info* out_info, lu_fstring_view* out_key, lu_fstring_view* out_string,
    lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected localization metadata view failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_key == nullptr ||
                out_string == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            if (path_length > 0U && path == nullptr) {
                return invalid_view(error,
                                    "Localization metadata path must be non-NULL when non-empty");
            }
            const libuasset::ValueResult<const libuasset::LocMetadataObject*> root =
                resolve_loc_metadata_root(package->package, text_index, context_index,
                                          enum_storage_bits(slot));
            if (!root) {
                set_error(error, root.error());
                return status_from_category(root.error().category);
            }
            lu_loc_metadata_value_info info{};
            lu_fstring_view key_view;
            lu_fstring_view string_view;
            fill_empty_view(key_view);
            fill_empty_view(string_view);
            if (path_length == 0U) {
                fill_loc_metadata_info(&info,
                                       static_cast<std::int32_t>(LU_LOC_METADATA_KIND_OBJECT),
                                       false, (*root)->entries.size(), 0U);
                *out_info = info;
                *out_key = key_view;
                *out_string = string_view;
                return LU_OK;
            }

            const libuasset::LocMetadataObject* object = *root;
            const std::vector<libuasset::LocMetadataValue>* array = nullptr;
            bool in_object = true;
            for (std::uint32_t level = 0U; level < path_length; ++level) {
                const std::uint32_t index = path[level];
                const bool last = level + 1U == path_length;
                if (in_object) {
                    if (index >= object->entries.size()) {
                        return invalid_view(error,
                                            "Localization metadata path index is out of range");
                    }
                    const libuasset::LocMetadataObject::Entry& entry = object->entries[index];
                    if (last) {
                        const std::size_t entry_count =
                            entry.type == kLocMetadataTypeObject && entry.object_value
                                ? entry.object_value->entries.size()
                                : 0U;
                        const std::size_t element_count =
                            entry.type == kLocMetadataTypeArray ? entry.array_values.size() : 0U;
                        fill_loc_metadata_info(&info, entry.type, entry.bool_value, entry_count,
                                               element_count);
                        fill_fstring_view(entry.key, key_view);
                        if (entry.type == kLocMetadataTypeString) {
                            fill_fstring_view(entry.string_value, string_view);
                        } else {
                            fill_empty_view(string_view);
                        }
                        *out_info = info;
                        *out_key = key_view;
                        *out_string = string_view;
                        return LU_OK;
                    }
                    if (entry.type == kLocMetadataTypeObject) {
                        if (!entry.object_value) {
                            return invalid_view(
                                error, "Localization metadata path traverses an empty object");
                        }
                        object = entry.object_value.get();
                        in_object = true;
                    } else if (entry.type == kLocMetadataTypeArray) {
                        array = &entry.array_values;
                        in_object = false;
                    } else {
                        return invalid_view(
                            error, "Localization metadata path descends into a scalar value");
                    }
                    continue;
                }
                if (array == nullptr || index >= array->size()) {
                    return invalid_view(error, "Localization metadata path index is out of range");
                }
                const libuasset::LocMetadataValue& value = (*array)[index];
                if (last) {
                    const std::size_t entry_count =
                        value.type == kLocMetadataTypeObject && value.object_value
                            ? value.object_value->entries.size()
                            : 0U;
                    const std::size_t element_count =
                        value.type == kLocMetadataTypeArray ? value.array_values.size() : 0U;
                    fill_loc_metadata_info(&info, value.type, value.bool_value, entry_count,
                                           element_count);
                    if (value.type == kLocMetadataTypeString) {
                        fill_fstring_view(value.string_value, string_view);
                    } else {
                        fill_empty_view(string_view);
                    }
                    *out_info = info;
                    *out_key = key_view;
                    *out_string = string_view;
                    return LU_OK;
                }
                if (value.type == kLocMetadataTypeObject) {
                    if (!value.object_value) {
                        return invalid_view(error,
                                            "Localization metadata path traverses an empty object");
                    }
                    object = value.object_value.get();
                    in_object = true;
                } else if (value.type == kLocMetadataTypeArray) {
                    array = &value.array_values;
                    in_object = false;
                } else {
                    return invalid_view(error,
                                        "Localization metadata path descends into a scalar value");
                }
            }
            return LU_OK;
        });
}

lu_status lu_package_get_custom_version_views(const lu_package* package, uint32_t index,
                                              lu_custom_version_info* out_info,
                                              lu_fstring_view* out_friendly_name,
                                              lu_fstring_view* out_registered_name,
                                              lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected custom version view failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_friendly_name == nullptr ||
                out_registered_name == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::CustomVersionEntry>& entries =
                package->package.summary.custom_versions.entries();
            if (index >= entries.size()) {
                return invalid_view(error, "Custom version index is out of range");
            }
            const libuasset::CustomVersionEntry& entry = entries[index];
            lu_custom_version_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.key_a = entry.key.a;
            info.key_b = entry.key.b;
            info.key_c = entry.key.c;
            info.key_d = entry.key.d;
            info.version = entry.version;
            info.has_friendly_name = entry.has_friendly_name ? 1U : 0U;
            lu_fstring_view friendly_view;
            if (entry.has_friendly_name) {
                fill_fstring_view(entry.friendly_name, friendly_view);
            } else {
                fill_empty_view(friendly_view);
            }
            lu_fstring_view registered_view;
            const std::optional<libuasset::RegisteredCustomVersion> registered =
                libuasset::find_registered_custom_version(entry.key);
            if (registered) {
                info.is_registered = 1U;
                fill_c_string_view(registered->name, registered_view);
            } else {
                fill_empty_view(registered_view);
            }
            *out_info = info;
            *out_friendly_name = friendly_view;
            *out_registered_name = registered_view;
            return LU_OK;
        });
}

lu_status lu_package_get_engine_version_branch_view(const lu_package* package,
                                                    lu_engine_version_kind kind,
                                                    lu_fstring_view* out, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected engine branch view failure", [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const auto kind_bits = enum_storage_bits(kind);
            if (kind_bits != static_cast<std::underlying_type_t<lu_engine_version_kind>>(
                                 LU_ENGINE_VERSION_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<lu_engine_version_kind>>(
                                 LU_ENGINE_VERSION_COMPATIBLE) &&
                kind_bits != static_cast<std::underlying_type_t<lu_engine_version_kind>>(
                                 LU_ENGINE_VERSION_RAW_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<lu_engine_version_kind>>(
                                 LU_ENGINE_VERSION_RAW_COMPATIBLE)) {
                return invalid_view(error, "Engine version kind is invalid");
            }
            const lu_engine_version_kind checked_kind =
                static_cast<lu_engine_version_kind>(kind_bits);
            const libuasset::PackageSummary& summary = package->package.summary;
            lu_fstring_view view;
            if (checked_kind == LU_ENGINE_VERSION_RAW_SAVED ||
                checked_kind == LU_ENGINE_VERSION_RAW_COMPATIBLE) {
                const bool raw_saved = checked_kind == LU_ENGINE_VERSION_RAW_SAVED;
                const bool raw_present = raw_saved ? summary.has_raw_saved_by_engine_version
                                                   : summary.has_raw_compatible_with_engine_version;
                if (!raw_present) {
                    fill_empty_view(view);
                } else {
                    const libuasset::EngineVersion& raw =
                        raw_saved ? summary.raw_saved_by_engine_version
                                  : summary.raw_compatible_with_engine_version;
                    fill_fstring_view(raw.branch, view);
                }
            } else {
                const bool saved = checked_kind == LU_ENGINE_VERSION_SAVED;
                const bool derived =
                    summary.has_legacy_engine_changelist && summary.engine_changelist != 0;
                const bool present =
                    derived || (saved ? summary.has_saved_by_engine_version
                                      : summary.has_compatible_with_engine_version);
                if (derived || !present) {
                    fill_empty_view(view);
                } else {
                    const libuasset::EngineVersion& version =
                        saved ? summary.saved_by_engine_version
                              : summary.compatible_with_engine_version;
                    fill_fstring_view(version.branch, view);
                }
            }
            *out = view;
            return LU_OK;
        });
}

} // extern "C"

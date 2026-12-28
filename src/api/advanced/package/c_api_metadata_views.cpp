// SPDX-License-Identifier: MPL-2.0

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
void fill_fstring_view(const FString& value, uasset_fstring_view& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    if (value.encoded_as_zero_length) {
        out.form = UASSET_FSTRING_EMPTY;
        out.units = 0U;
        return;
    }
    if (value.encoding == FString::Encoding::utf16) {
        out.form = UASSET_FSTRING_UTF16;
        out.units = value.utf16.size();
        out.utf16 = value.utf16.empty()
                        ? nullptr
                        : reinterpret_cast<const std::uint16_t*>(value.utf16.data());
        return;
    }
    out.form = UASSET_FSTRING_ANSI;
    out.units = value.ansi.size();
    out.ansi =
        value.ansi.empty() ? nullptr : reinterpret_cast<const std::uint8_t*>(value.ansi.data());
}

/** Resolves a zero-number NameRef to a borrowed NameEntry FString view. */
uasset_status fill_name_ref_view(const Package& package, const NameRef& reference,
                                 uasset_fstring_view& out, uasset_error* error) {
    if (reference.number != 0) {
        return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                 ErrorCategory::unsupported_operation,
                                 "FName number suffix requires materialization");
    }
    const NameEntry* entry = package.names.get(reference.index);
    if (entry == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Name reference index is out of range");
    }
    fill_fstring_view(entry->name, out);
    return UASSET_OK;
}

/** Reports an invalid-argument metadata view request. */
uasset_status invalid_view(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message);
}

/** Fills a canonical empty FString view with no backing units. */
void fill_empty_view(uasset_fstring_view& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.form = UASSET_FSTRING_EMPTY;
}

/** Fills an ANSI view for a process-lifetime C string. */
void fill_c_string_view(const char* text, uasset_fstring_view& out) noexcept {
    if (text == nullptr || text[0] == '\0') {
        fill_empty_view(out);
        return;
    }
    std::memset(&out, 0, sizeof(out));
    out.form = UASSET_FSTRING_ANSI;
    out.units = std::strlen(text);
    out.ansi = reinterpret_cast<const std::uint8_t*>(text);
}

/** Serialized localization metadata type discriminators. */
constexpr std::int32_t GLocMetadataTypeString = 2;
constexpr std::int32_t GLocMetadataTypeArray = 3;
constexpr std::int32_t GLocMetadataTypeObject = 4;

/** Fills a public localization metadata node summary. */
void fill_loc_metadata_info(uasset_loc_metadata_value_info* out_info, std::int32_t type,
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
                          std::underlying_type_t<uasset_loc_metadata_slot> slot_bits) {
    using SlotUnderlying = std::underlying_type_t<uasset_loc_metadata_slot>;
    const std::vector<libuasset::GatherableTextData>& entries = package.gatherable_text.entries;
    if (text_index >= entries.size()) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Gatherable text index is out of range"));
    }
    const libuasset::GatherableTextData& entry = entries[text_index];
    if (slot_bits == static_cast<SlotUnderlying>(UASSET_LOC_METADATA_SOURCE)) {
        return &entry.source_metadata;
    }
    if (slot_bits != static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_INFO) &&
        slot_bits != static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_KEY)) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Localization metadata slot is invalid"));
    }
    if (context_index >= entry.contexts.size()) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Gatherable text context index is out of range"));
    }
    const libuasset::TextSourceSiteContext& context = entry.contexts[context_index];
    if (slot_bits == static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_INFO)) {
        return &context.info_metadata;
    }
    return &context.key_metadata;
}

} // namespace

extern "C" {

uasset_status uasset_package_get_name_view(const uasset_package* package, uint32_t name_index,
                                           uasset_fstring_view* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name view failure", [&]() -> uasset_status {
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
            uasset_fstring_view view;
            fill_fstring_view(entry->name, view);
            *out = view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_package_name_view(const uasset_package* package,
                                                   uasset_fstring_view* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package name view failure", [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            uasset_fstring_view view;
            fill_fstring_view(package->package.summary.package_name, view);
            *out = view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_localization_id_view(const uasset_package* package,
                                                      uasset_fstring_view* out,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected localization ID view failure", [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            uasset_fstring_view view;
            fill_fstring_view(package->package.summary.localization_id, view);
            *out = view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_additional_package_view(const uasset_package* package,
                                                         uint32_t index, uasset_fstring_view* out,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected additional package view failure", [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const std::vector<FString>& packages =
                package->package.summary.additional_packages_to_cook;
            if (index >= packages.size()) {
                return invalid_view(error, "Additional package index is out of range");
            }
            uasset_fstring_view view;
            fill_fstring_view(packages[index], view);
            *out = view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_searchable_name_view(const uasset_package* package,
                                                      uint32_t entry_index, uint32_t name_index,
                                                      uasset_fstring_view* out,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected searchable name view failure", [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const std::vector<libuasset::SearchableNameEntry>& entries =
                package->package.searchable_names.entries;
            if (entry_index >= entries.size() || name_index >= entries[entry_index].names.size()) {
                return invalid_view(error, "Searchable name index is out of range");
            }
            uasset_fstring_view view;
            const uasset_status status = fill_name_ref_view(
                package->package, entries[entry_index].names[name_index], view, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_asset_registry_object_views(
    const uasset_package* package, uint32_t index, uasset_fstring_view* out_object_path,
    uasset_fstring_view* out_class_name, uint32_t* out_tag_count, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected asset registry object view failure", [&]() -> uasset_status {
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
            uasset_fstring_view path_view;
            uasset_fstring_view class_view;
            fill_fstring_view(entry.object_path, path_view);
            fill_fstring_view(entry.object_class_name, class_view);
            *out_object_path = path_view;
            *out_class_name = class_view;
            *out_tag_count = static_cast<uint32_t>(entry.tags.size());
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_asset_registry_tag_views(const uasset_package* package,
                                                          uint32_t object_index, uint32_t tag_index,
                                                          uasset_fstring_view* out_key,
                                                          uasset_fstring_view* out_value,
                                                          uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected asset registry tag view failure", [&]() -> uasset_status {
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
            uasset_fstring_view key_view;
            uasset_fstring_view value_view;
            fill_fstring_view(tags[tag_index].key, key_view);
            fill_fstring_view(tags[tag_index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_get_metadata_object_tag_views(const uasset_package* package, uint32_t object_index,
                                             uint32_t tag_index, uasset_fstring_view* out_key,
                                             uasset_fstring_view* out_value, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata tag view failure", [&]() -> uasset_status {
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
            uasset_fstring_view key_view;
            const uasset_status key_status =
                fill_name_ref_view(package->package, tags[tag_index].key, key_view, error);
            if (key_status != UASSET_OK) {
                return key_status;
            }
            uasset_fstring_view value_view;
            fill_fstring_view(tags[tag_index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_metadata_root_views(const uasset_package* package, uint32_t index,
                                                     uasset_fstring_view* out_key,
                                                     uasset_fstring_view* out_value,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata root view failure", [&]() -> uasset_status {
            if (package == nullptr || out_key == nullptr || out_value == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::MetadataRootEntry>& entries =
                package->package.metadata.root_entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Metadata root index is out of range");
            }
            uasset_fstring_view key_view;
            const uasset_status key_status =
                fill_name_ref_view(package->package, entries[index].key, key_view, error);
            if (key_status != UASSET_OK) {
                return key_status;
            }
            uasset_fstring_view value_view;
            fill_fstring_view(entries[index].value, value_view);
            *out_key = key_view;
            *out_value = value_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_gatherable_text_entry_views(const uasset_package* package,
                                                             uint32_t index,
                                                             uasset_fstring_view* out_namespace,
                                                             uasset_fstring_view* out_source_string,
                                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable text view failure", [&]() -> uasset_status {
            if (package == nullptr || out_namespace == nullptr || out_source_string == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::GatherableTextData>& entries =
                package->package.gatherable_text.entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Gatherable text index is out of range");
            }
            uasset_fstring_view namespace_view;
            uasset_fstring_view source_view;
            fill_fstring_view(entries[index].namespace_name, namespace_view);
            fill_fstring_view(entries[index].source_string, source_view);
            *out_namespace = namespace_view;
            *out_source_string = source_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_gatherable_text_context_views(
    const uasset_package* package, uint32_t entry_index, uint32_t context_index,
    uasset_fstring_view* out_key_name, uasset_fstring_view* out_site_description,
    uasset_fstring_view* out_dev_notes, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable context view failure", [&]() -> uasset_status {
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
            uasset_fstring_view key_view;
            uasset_fstring_view site_view;
            uasset_fstring_view notes_view;
            fill_fstring_view(contexts[context_index].key_name, key_view);
            fill_fstring_view(contexts[context_index].site_description, site_view);
            fill_fstring_view(contexts[context_index].dev_notes, notes_view);
            *out_key_name = key_view;
            *out_site_description = site_view;
            *out_dev_notes = notes_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_thumbnail_views(const uasset_package* package, uint32_t index,
                                                 uasset_fstring_view* out_object_class_name,
                                                 uasset_fstring_view* out_object_path,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected thumbnail view failure", [&]() -> uasset_status {
            if (package == nullptr || out_object_class_name == nullptr ||
                out_object_path == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::ThumbnailTableEntry>& entries =
                package->package.thumbnails.entries;
            if (index >= entries.size()) {
                return invalid_view(error, "Thumbnail index is out of range");
            }
            uasset_fstring_view class_view;
            uasset_fstring_view path_view;
            fill_fstring_view(entries[index].object_class_name, class_view);
            fill_fstring_view(entries[index].object_path_without_package_name, path_view);
            *out_object_class_name = class_view;
            *out_object_path = path_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_world_tile_views(const uasset_package* package,
                                                  uasset_fstring_view* out_layer_name,
                                                  uasset_fstring_view* out_parent_tile_package_name,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected world tile view failure", [&]() -> uasset_status {
            if (package == nullptr || out_layer_name == nullptr ||
                out_parent_tile_package_name == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const libuasset::WorldTileInfo& info = package->package.world_tile_info.info;
            uasset_fstring_view layer_view;
            uasset_fstring_view parent_view;
            fill_fstring_view(info.layer.name, layer_view);
            fill_fstring_view(info.parent_tile_package_name, parent_view);
            *out_layer_name = layer_view;
            *out_parent_tile_package_name = parent_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_import_type_resource_views(
    const uasset_package* package, uint32_t entry_index, uint32_t resource_index,
    uasset_fstring_view* out_type_name, uasset_fstring_view* out_package_name,
    uasset_fstring_view* out_class_name, uasset_fstring_view* out_class_package_name,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import type resource view failure", [&]() -> uasset_status {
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
            uasset_fstring_view type_view;
            uasset_fstring_view package_view;
            uasset_fstring_view class_view;
            uasset_fstring_view class_package_view;
            uasset_status status =
                fill_name_ref_view(package->package, resource.type_name, type_view, error);
            if (status != UASSET_OK) {
                return status;
            }
            status =
                fill_name_ref_view(package->package, resource.package_name, package_view, error);
            if (status != UASSET_OK) {
                return status;
            }
            status = fill_name_ref_view(package->package, resource.class_name, class_view, error);
            if (status != UASSET_OK) {
                return status;
            }
            status = fill_name_ref_view(package->package, resource.class_package_name,
                                        class_package_view, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_type_name = type_view;
            *out_package_name = package_view;
            *out_class_name = class_view;
            *out_class_package_name = class_package_view;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_asset_registry_extra_dependency_views(
    const uasset_package* package, uint32_t index, uasset_fstring_view* out_name,
    uint32_t* out_flags, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected extra dependency view failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr || out_flags == nullptr) {
                return invalid_view(error, "Package and output views must be non-NULL");
            }
            const std::vector<libuasset::ExtraPackageDependency>& dependencies =
                package->package.asset_registry.dependency.extra_package_dependencies;
            if (index >= dependencies.size()) {
                return invalid_view(error, "Extra dependency index is out of range");
            }
            const libuasset::ExtraPackageDependency& dependency = dependencies[index];
            uasset_fstring_view name_view;
            const uasset_status status =
                fill_name_ref_view(package->package, dependency.name, name_view, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_name = name_view;
            *out_flags = dependency.flags;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_gatherable_text_metadata_views(
    const uasset_package* package, uint32_t text_index, uint32_t context_index,
    uasset_loc_metadata_slot slot, const uint32_t* path, uint32_t path_length,
    uasset_loc_metadata_value_info* out_info, uasset_fstring_view* out_key,
    uasset_fstring_view* out_string, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected localization metadata view failure", [&]() -> uasset_status {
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
            uasset_loc_metadata_value_info info{};
            uasset_fstring_view key_view;
            uasset_fstring_view string_view;
            fill_empty_view(key_view);
            fill_empty_view(string_view);
            if (path_length == 0U) {
                fill_loc_metadata_info(&info,
                                       static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_OBJECT),
                                       false, (*root)->entries.size(), 0U);
                *out_info = info;
                *out_key = key_view;
                *out_string = string_view;
                return UASSET_OK;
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
                            entry.type == GLocMetadataTypeObject && entry.object_value
                                ? entry.object_value->entries.size()
                                : 0U;
                        const std::size_t element_count =
                            entry.type == GLocMetadataTypeArray ? entry.array_values.size() : 0U;
                        fill_loc_metadata_info(&info, entry.type, entry.bool_value, entry_count,
                                               element_count);
                        fill_fstring_view(entry.key, key_view);
                        if (entry.type == GLocMetadataTypeString) {
                            fill_fstring_view(entry.string_value, string_view);
                        } else {
                            fill_empty_view(string_view);
                        }
                        *out_info = info;
                        *out_key = key_view;
                        *out_string = string_view;
                        return UASSET_OK;
                    }
                    if (entry.type == GLocMetadataTypeObject) {
                        if (!entry.object_value) {
                            return invalid_view(
                                error, "Localization metadata path traverses an empty object");
                        }
                        object = entry.object_value.get();
                        in_object = true;
                    } else if (entry.type == GLocMetadataTypeArray) {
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
                        value.type == GLocMetadataTypeObject && value.object_value
                            ? value.object_value->entries.size()
                            : 0U;
                    const std::size_t element_count =
                        value.type == GLocMetadataTypeArray ? value.array_values.size() : 0U;
                    fill_loc_metadata_info(&info, value.type, value.bool_value, entry_count,
                                           element_count);
                    if (value.type == GLocMetadataTypeString) {
                        fill_fstring_view(value.string_value, string_view);
                    } else {
                        fill_empty_view(string_view);
                    }
                    *out_info = info;
                    *out_key = key_view;
                    *out_string = string_view;
                    return UASSET_OK;
                }
                if (value.type == GLocMetadataTypeObject) {
                    if (!value.object_value) {
                        return invalid_view(error,
                                            "Localization metadata path traverses an empty object");
                    }
                    object = value.object_value.get();
                    in_object = true;
                } else if (value.type == GLocMetadataTypeArray) {
                    array = &value.array_values;
                    in_object = false;
                } else {
                    return invalid_view(error,
                                        "Localization metadata path descends into a scalar value");
                }
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_custom_version_views(const uasset_package* package, uint32_t index,
                                                      uasset_custom_version_info* out_info,
                                                      uasset_fstring_view* out_friendly_name,
                                                      uasset_fstring_view* out_registered_name,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected custom version view failure", [&]() -> uasset_status {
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
            uasset_custom_version_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.key_a = entry.key.a;
            info.key_b = entry.key.b;
            info.key_c = entry.key.c;
            info.key_d = entry.key.d;
            info.version = entry.version;
            info.has_friendly_name = entry.has_friendly_name ? 1U : 0U;
            uasset_fstring_view friendly_view;
            if (entry.has_friendly_name) {
                fill_fstring_view(entry.friendly_name, friendly_view);
            } else {
                fill_empty_view(friendly_view);
            }
            uasset_fstring_view registered_view;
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
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_engine_version_branch_view(const uasset_package* package,
                                                            uasset_engine_version_kind kind,
                                                            uasset_fstring_view* out,
                                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected engine branch view failure", [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return invalid_view(error, "Package and output view must be non-NULL");
            }
            const std::underlying_type_t<uasset_engine_version_kind> kind_bits =
                enum_storage_bits(kind);
            if (kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_COMPATIBLE) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_RAW_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_RAW_COMPATIBLE)) {
                return invalid_view(error, "Engine version kind is invalid");
            }
            const uasset_engine_version_kind checked_kind =
                static_cast<uasset_engine_version_kind>(kind_bits);
            const libuasset::PackageSummary& summary = package->package.summary;
            uasset_fstring_view view;
            if (checked_kind == UASSET_ENGINE_VERSION_RAW_SAVED ||
                checked_kind == UASSET_ENGINE_VERSION_RAW_COMPATIBLE) {
                const bool raw_saved = checked_kind == UASSET_ENGINE_VERSION_RAW_SAVED;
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
                const bool saved = checked_kind == UASSET_ENGINE_VERSION_SAVED;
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
            return UASSET_OK;
        });
}

} // extern "C"

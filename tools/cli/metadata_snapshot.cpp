// SPDX-License-Identifier: MPL-2.0

#include "metadata_snapshot.h"
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <utility>

#include "format.h"

namespace cli {

namespace {

std::string take_string(uasset_string& value) {
    if (value.data == nullptr) {
        return {};
    }
    std::string text(value.data, value.length);
    uasset_string_release(&value);
    return text;
}

bool resolve_name_required(uasset_package* package, uasset_name_ref name, std::string& out,
                           uasset_error& error) {
    uasset_string value{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_resolve_name(package, name, &value, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out = take_string(value);
    return true;
}

void resolve_reference_optional(uasset_package* package, std::int32_t package_index,
                                std::string& out, std::uint8_t& state) {
    out.clear();
    if (package_index == 0) {
        state = static_cast<std::uint8_t>(UASSET_METADATA_ABSENT);
        return;
    }
    uasset_string value{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_resolve_reference(package, package_index, &value, &local) != UASSET_OK) {
        state = static_cast<std::uint8_t>(UASSET_METADATA_UNAVAILABLE);
        return;
    }
    out = take_string(value);
    state = static_cast<std::uint8_t>(UASSET_METADATA_PRESENT);
}

bool collect_engine_version(uasset_package* package, uasset_engine_version_kind kind,
                            EngineVersionMetadata& out, uasset_error& error) {
    uasset_engine_version_info info{};
    uasset_string branch{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_get_engine_version(package, kind, &info, &branch, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out.present = info.present != 0U;
    out.major = info.major;
    out.minor = info.minor;
    out.patch = info.patch;
    out.is_licensee_build = info.is_licensee_build != 0U;
    out.changelist = info.changelist;
    out.changelist_number = info.changelist_number;
    out.branch = take_string(branch);
    return true;
}

bool collect_export(uasset_package* package, std::uint32_t export_index,
                    const uasset_export_info& info, bool include_dependencies, ExportMetadata& out,
                    uasset_error& error) {
    out.index = export_index;
    out.object_flags = info.object_flags;
    out.package_flags = info.package_flags;
    out.class_index = info.class_index;
    out.super_index = info.super_index;
    out.template_index = info.template_index;
    out.outer_index = info.outer_index;
    out.serial_offset = info.serial_offset;
    out.serial_size = info.serial_size;
    out.script_start = info.script_serialization_start_offset;
    out.script_end = info.script_serialization_end_offset;
    out.is_asset = info.is_asset != 0U;
    out.forced_export = info.forced_export != 0U;
    out.not_for_client = info.not_for_client != 0U;
    out.not_for_server = info.not_for_server != 0U;
    out.is_inherited_instance = info.is_inherited_instance != 0U;
    out.not_always_loaded_for_editor_game = info.not_always_loaded_for_editor_game != 0U;
    out.has_script_offsets = info.has_script_offsets != 0U;

    if (!resolve_name_required(package, info.object_name, out.object_name, error)) {
        return false;
    }
    std::uint8_t object_path_state = UASSET_METADATA_ABSENT;
    resolve_reference_optional(package, static_cast<std::int32_t>(export_index + 1U),
                               out.object_path, object_path_state);
    if (object_path_state != static_cast<std::uint8_t>(UASSET_METADATA_PRESENT)) {
        out.object_path = out.object_name;
    }

    if (info.class_index == 0) {
        out.class_path_state = static_cast<std::uint8_t>(UASSET_METADATA_UNKNOWN);
    } else {
        resolve_reference_optional(package, info.class_index, out.class_path, out.class_path_state);
        uasset_name_ref class_object_name{};
        bool have_class_name = false;
        if (info.class_index > 0) {
            uasset_export_info class_export{};
            uasset_error local;
            uasset_error_clear(&local);
            if (uasset_package_get_export(package, static_cast<std::uint32_t>(info.class_index - 1),
                                          &class_export, &local) == UASSET_OK) {
                class_object_name = class_export.object_name;
                have_class_name = true;
            }
        } else {
            uasset_import_info class_import{};
            uasset_error local;
            uasset_error_clear(&local);
            if (uasset_package_get_import(package,
                                          static_cast<std::uint32_t>(-info.class_index - 1),
                                          &class_import, &local) == UASSET_OK) {
                class_object_name = class_import.object_name;
                have_class_name = true;
            }
        }
        if (have_class_name) {
            uasset_error local;
            uasset_error_clear(&local);
            uasset_string class_name{};
            if (uasset_package_resolve_name(package, class_object_name, &class_name, &local) ==
                UASSET_OK) {
                out.class_name = take_string(class_name);
            }
        }
    }
    resolve_reference_optional(package, info.super_index, out.super_class_path,
                               out.super_class_state);

    uasset_export_metadata derived{};
    uasset_string parent_class{};
    uasset_string generated_class{};
    uasset_error derived_error;
    uasset_error_clear(&derived_error);
    if (uasset_package_get_export_metadata(package, export_index, &derived, &parent_class,
                                           &generated_class, &derived_error) != UASSET_OK) {
        error = derived_error;
        return false;
    }
    out.parent_class_state = derived.parent_class_state;
    out.generated_class_state = derived.generated_class_state;
    out.parent_class = take_string(parent_class);
    out.generated_class = take_string(generated_class);

    if (include_dependencies) {
        uasset_error depends_error;
        uasset_error_clear(&depends_error);
        const std::uint32_t count =
            uasset_package_depends_count(package, export_index, &depends_error);
        if (depends_error.code != UASSET_OK) {
            error = depends_error;
            return false;
        }
        out.dependencies.reserve(count);
        for (std::uint32_t dependency_index = 0U; dependency_index < count; ++dependency_index) {
            std::int32_t raw_index = 0;
            uasset_error dependency_error;
            uasset_error_clear(&dependency_error);
            if (uasset_package_get_depends(package, export_index, dependency_index, &raw_index,
                                           &dependency_error) != UASSET_OK) {
                error = dependency_error;
                return false;
            }
            DependencyMetadata dependency;
            dependency.raw_index = raw_index;
            std::uint8_t path_state = UASSET_METADATA_ABSENT;
            resolve_reference_optional(package, raw_index, dependency.resolved_path, path_state);
            out.dependencies.push_back(std::move(dependency));
        }
    }
    return true;
}

bool collect_names(uasset_package* package, std::vector<NameEntryMetadata>& out,
                   uasset_error& error) {
    const std::uint32_t count = uasset_package_name_count(package);
    out.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string value{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_name(package, index, &value, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        NameEntryMetadata entry;
        entry.index = index;
        entry.name = take_string(value);
        out.push_back(std::move(entry));
    }
    return true;
}

bool collect_imports(uasset_package* package, std::vector<ImportMetadata>& out,
                     uasset_error& error) {
    const std::uint32_t count = uasset_package_import_count(package);
    out.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_import_info info{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_import(package, index, &info, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        ImportMetadata entry;
        entry.index = index;
        entry.outer_index = info.outer_index;
        entry.has_package_name = info.has_package_name != 0U;
        entry.import_optional = info.import_optional != 0U;
        if (!resolve_name_required(package, info.class_package, entry.class_package, error) ||
            !resolve_name_required(package, info.class_name, entry.class_name, error) ||
            !resolve_name_required(package, info.object_name, entry.object_name, error)) {
            return false;
        }
        if (info.has_package_name != 0U) {
            if (!resolve_name_required(package, info.package_name, entry.package_name, error)) {
                return false;
            }
        }
        out.push_back(std::move(entry));
    }
    return true;
}

bool collect_soft_references(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t soft_ref_count = uasset_package_soft_package_reference_count(package);
    out.soft_package_references.reserve(soft_ref_count);
    for (std::uint32_t index = 0U; index < soft_ref_count; ++index) {
        uasset_name_ref name{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_soft_package_reference(package, index, &name, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        std::string resolved;
        if (!resolve_name_required(package, name, resolved, error)) {
            return false;
        }
        out.soft_package_references.push_back(std::move(resolved));
    }
    const std::uint32_t path_count = uasset_package_soft_object_path_count(package);
    out.soft_object_paths.reserve(path_count);
    for (std::uint32_t index = 0U; index < path_count; ++index) {
        uasset_string value{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_soft_object_path(package, index, &value, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        out.soft_object_paths.push_back(take_string(value));
    }
    return true;
}

bool collect_registry(uasset_package* package, bool full, PackageSnapshot& out,
                      uasset_error& error) {
    const std::uint32_t object_count = uasset_package_asset_registry_object_count(package);
    out.registry_objects.reserve(object_count);
    for (std::uint32_t object_index = 0U; object_index < object_count; ++object_index) {
        uasset_string path{};
        uasset_string class_name{};
        std::uint32_t tag_count = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_asset_registry_object(package, object_index, &path, &class_name,
                                                     &tag_count, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        RegistryObjectMetadata object;
        object.object_path = take_string(path);
        object.class_name = take_string(class_name);
        if (full) {
            object.tags.reserve(tag_count);
            for (std::uint32_t tag_index = 0U; tag_index < tag_count; ++tag_index) {
                uasset_string key{};
                uasset_string value{};
                uasset_error tag_error;
                uasset_error_clear(&tag_error);
                if (uasset_package_get_asset_registry_tag(package, object_index, tag_index, &key,
                                                          &value, &tag_error) != UASSET_OK) {
                    error = tag_error;
                    return false;
                }
                StringPair pair;
                pair.first = take_string(key);
                pair.second = take_string(value);
                object.tags.push_back(std::move(pair));
            }
        }
        out.registry_objects.push_back(std::move(object));
    }
    if (!full) {
        return true;
    }
    const std::uint32_t extra_count = uasset_package_asset_registry_extra_dependency_count(package);
    out.extra_dependencies.reserve(extra_count);
    for (std::uint32_t index = 0U; index < extra_count; ++index) {
        uasset_name_ref name{};
        std::uint32_t flags = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_asset_registry_extra_dependency(package, index, &name, &flags,
                                                               &local) != UASSET_OK) {
            error = local;
            return false;
        }
        ExtraDependencyMetadata entry;
        entry.flags = flags;
        if (!resolve_name_required(package, name, entry.name, error)) {
            return false;
        }
        out.extra_dependencies.push_back(std::move(entry));
    }
    return collect_registry_bitsets(package, out, error);
}

bool collect_metadata_entries(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t object_count = uasset_package_metadata_object_count(package);
    out.metadata_objects.reserve(object_count);
    for (std::uint32_t object_index = 0U; object_index < object_count; ++object_index) {
        uasset_string path{};
        std::uint32_t tag_count = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_metadata_object(package, object_index, &path, &tag_count, &local) !=
            UASSET_OK) {
            error = local;
            return false;
        }
        MetadataObjectMetadata object;
        object.object_path = take_string(path);
        object.tags.reserve(tag_count);
        for (std::uint32_t tag_index = 0U; tag_index < tag_count; ++tag_index) {
            uasset_string key{};
            uasset_string value{};
            uasset_error tag_error;
            uasset_error_clear(&tag_error);
            if (uasset_package_get_metadata_object_tag(package, object_index, tag_index, &key,
                                                       &value, &tag_error) != UASSET_OK) {
                error = tag_error;
                return false;
            }
            StringPair pair;
            pair.first = take_string(key);
            pair.second = take_string(value);
            object.tags.push_back(std::move(pair));
        }
        out.metadata_objects.push_back(std::move(object));
    }
    const std::uint32_t root_count = uasset_package_metadata_root_count(package);
    out.metadata_roots.reserve(root_count);
    for (std::uint32_t index = 0U; index < root_count; ++index) {
        uasset_string key{};
        uasset_string value{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_metadata_root(package, index, &key, &value, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        MetadataRootMetadata entry;
        entry.key = take_string(key);
        entry.value = take_string(value);
        out.metadata_roots.push_back(std::move(entry));
    }
    return true;
}

bool collect_searchable_names(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t entry_count = uasset_package_searchable_name_entry_count(package);
    out.searchable_names.reserve(entry_count);
    for (std::uint32_t entry_index = 0U; entry_index < entry_count; ++entry_index) {
        std::int32_t package_index = 0;
        std::uint32_t name_count = 0U;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_searchable_name_entry(package, entry_index, &package_index,
                                                     &name_count, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        SearchableNameMetadata entry;
        entry.package_index = package_index;
        std::uint8_t path_state = UASSET_METADATA_ABSENT;
        resolve_reference_optional(package, package_index, entry.resolved_path, path_state);
        entry.names.reserve(name_count);
        for (std::uint32_t name_index = 0U; name_index < name_count; ++name_index) {
            uasset_string name{};
            uasset_error name_error;
            uasset_error_clear(&name_error);
            if (uasset_package_get_searchable_name(package, entry_index, name_index, &name,
                                                   &name_error) != UASSET_OK) {
                error = name_error;
                return false;
            }
            entry.names.push_back(take_string(name));
        }
        out.searchable_names.push_back(std::move(entry));
    }
    return true;
}

bool collect_thumbnails(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t count = uasset_package_thumbnail_count(package);
    out.thumbnails.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_thumbnail_info info{};
        uasset_string class_name{};
        uasset_string object_path{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_thumbnail(package, index, &info, &class_name, &object_path,
                                         &local) != UASSET_OK) {
            error = local;
            return false;
        }
        ThumbnailMetadata entry;
        entry.info = info;
        entry.object_class_name = take_string(class_name);
        entry.object_path = take_string(object_path);
        out.thumbnails.push_back(std::move(entry));
    }
    return true;
}

bool collect_world_tile(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    uasset_world_tile_info info{};
    uasset_string layer_name{};
    uasset_string parent_tile{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_get_world_tile_info(package, &info, &layer_name, &parent_tile, &local) !=
        UASSET_OK) {
        error = local;
        return false;
    }
    out.world_tile.info = info;
    out.world_tile.layer_name = take_string(layer_name);
    out.world_tile.parent_tile_package_name = take_string(parent_tile);
    if (info.present != 0U) {
        out.world_tile.lods.reserve(info.lod_count);
        for (std::uint32_t index = 0U; index < info.lod_count; ++index) {
            uasset_world_tile_lod_info lod{};
            uasset_error lod_error;
            uasset_error_clear(&lod_error);
            if (uasset_package_get_world_tile_lod(package, index, &lod, &lod_error) != UASSET_OK) {
                error = lod_error;
                return false;
            }
            WorldTileLodMetadata entry;
            entry.info = lod;
            out.world_tile.lods.push_back(entry);
        }
    }
    return true;
}

bool collect_trailer(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    uasset_trailer_info info{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_get_trailer_info(package, &info, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out.trailer.info = info;
    if (info.present == 0U) {
        return true;
    }
    out.trailer.entries.reserve(info.entry_count);
    for (std::uint32_t index = 0U; index < info.entry_count; ++index) {
        uasset_trailer_entry_info entry_info{};
        uasset_string access_mode_name{};
        uasset_error entry_error;
        uasset_error_clear(&entry_error);
        if (uasset_package_get_trailer_entry(package, index, &entry_info, &access_mode_name,
                                             &entry_error) != UASSET_OK) {
            error = entry_error;
            return false;
        }
        TrailerEntryMetadata entry;
        entry.info = entry_info;
        entry.identifier_hex = hex_encode(entry_info.identifier, sizeof(entry_info.identifier));
        entry.access_mode_name = take_string(access_mode_name);
        out.trailer.entries.push_back(std::move(entry));
    }
    return true;
}

bool collect_details_extra(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t generation_count = uasset_package_generation_count(package);
    out.generations.reserve(generation_count);
    for (std::uint32_t index = 0U; index < generation_count; ++index) {
        uasset_generation_info info{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_generation(package, index, &info, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        GenerationMetadata entry;
        entry.export_count = info.export_count;
        entry.name_count = info.name_count;
        out.generations.push_back(entry);
    }
    const std::uint32_t custom_count = uasset_package_custom_version_count(package);
    out.custom_versions.reserve(custom_count);
    for (std::uint32_t index = 0U; index < custom_count; ++index) {
        uasset_custom_version_info info{};
        uasset_string key{};
        uasset_string friendly_name{};
        uasset_string registered_name{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_custom_version(package, index, &info, &key, &friendly_name,
                                              &registered_name, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        CustomVersionMetadata entry;
        entry.key = take_string(key);
        entry.version = info.version;
        entry.has_friendly_name = info.has_friendly_name != 0U;
        entry.friendly_name = take_string(friendly_name);
        entry.is_registered = info.is_registered != 0U;
        entry.registered_name = take_string(registered_name);
        out.custom_versions.push_back(std::move(entry));
    }
    out.chunk_ids.reserve(out.details.chunk_id_count);
    for (std::uint32_t index = 0U; index < out.details.chunk_id_count; ++index) {
        std::int32_t chunk_id = 0;
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_chunk_id(package, index, &chunk_id, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        out.chunk_ids.push_back(chunk_id);
    }
    out.additional_packages.reserve(out.details.additional_package_count);
    for (std::uint32_t index = 0U; index < out.details.additional_package_count; ++index) {
        uasset_string value{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_additional_package(package, index, &value, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        out.additional_packages.push_back(take_string(value));
    }
    const std::uint32_t section_count = uasset_package_section_count(package);
    out.sections.reserve(section_count);
    for (std::uint32_t index = 0U; index < section_count; ++index) {
        uasset_string name{};
        uasset_section_info info{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_section(package, index, &name, &info, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        SectionMetadata entry;
        entry.name = take_string(name);
        entry.present = info.present != 0U;
        entry.offset = info.offset;
        entry.end_offset = info.end_offset;
        entry.size = info.size;
        out.sections.push_back(std::move(entry));
    }
    return true;
}

bool collect_string_details(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    uasset_string value{};
    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_get_package_name(package, &value, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out.package_name = take_string(value);
    uasset_error_clear(&local);
    if (uasset_package_get_localization_id(package, &value, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out.localization_id = take_string(value);
    uasset_error_clear(&local);
    if (uasset_package_describe_flags(package, out.info.package_flags, &value, &local) !=
        UASSET_OK) {
        error = local;
        return false;
    }
    out.flags_decoded = take_string(value);
    uasset_error_clear(&local);
    if (uasset_package_describe_flags(package, out.info.effective_package_flags, &value, &local) !=
        UASSET_OK) {
        error = local;
        return false;
    }
    out.effective_flags_decoded = take_string(value);
    return true;
}

bool collect_guids(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const uasset_guid_kind kinds[3] = {UASSET_GUID_LEGACY, UASSET_GUID_PERSISTENT,
                                       UASSET_GUID_OWNER};
    GuidMetadata* targets[3] = {&out.legacy_guid, &out.persistent_guid, &out.owner_guid};
    for (std::size_t index = 0U; index < 3U; ++index) {
        uasset_guid_info info{};
        uasset_string formatted{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_guid(package, kinds[index], &info, &formatted, &local) !=
            UASSET_OK) {
            error = local;
            return false;
        }
        targets[index]->present = info.present != 0U;
        targets[index]->formatted = take_string(formatted);
    }
    return true;
}

bool collect_diagnostics(uasset_package* package, PackageSnapshot& out, uasset_error& error) {
    const std::uint32_t count = uasset_package_diagnostic_count(package);
    out.diagnostics.reserve(count);
    out.warning_count = 0U;
    out.error_count = 0U;
    out.info_diagnostic_count = 0U;
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_diagnostic_info info{};
        uasset_string category{};
        uasset_string section{};
        uasset_string message{};
        uasset_error local;
        uasset_error_clear(&local);
        if (uasset_package_get_diagnostic_detail(package, index, &info, &category, &section,
                                                 &message, &local) != UASSET_OK) {
            error = local;
            return false;
        }
        DiagnosticMetadata entry;
        entry.severity = info.severity;
        entry.category = take_string(category);
        entry.section = take_string(section);
        entry.has_offset = info.has_offset != 0U;
        entry.offset = info.offset;
        entry.message = take_string(message);
        if (entry.severity == UASSET_SEVERITY_WARNING) {
            ++out.warning_count;
        } else if (entry.severity == UASSET_SEVERITY_ERROR) {
            ++out.error_count;
        } else {
            ++out.info_diagnostic_count;
        }
        out.diagnostics.push_back(std::move(entry));
    }
    return true;
}

} // namespace

std::string filename_from_path(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    if (separator == std::string::npos) {
        return path;
    }
    return path.substr(separator + 1U);
}

std::string extension_from_path(const std::string& path) {
    const std::string filename = filename_from_path(path);
    const std::size_t dot = filename.find_last_of('.');
    if (dot == std::string::npos || dot == 0U) {
        return {};
    }
    std::string extension = filename.substr(dot);
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

bool collect_package_metadata(uasset_package* package, const std::string& path, bool full,
                              PackageSnapshot& out, uasset_error& error) {
    out = PackageSnapshot{};
    out.file.path = path;
    out.file.filename = filename_from_path(path);
    out.file.extension = extension_from_path(path);
    std::memset(&out.info, 0, sizeof(out.info));
    std::memset(&out.details, 0, sizeof(out.details));

    uasset_error local;
    uasset_error_clear(&local);
    if (uasset_package_get_info(package, &out.info, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    uasset_error_clear(&local);
    if (uasset_package_get_details(package, &out.details, &local) != UASSET_OK) {
        error = local;
        return false;
    }
    out.file.size_bytes = out.details.file_size;
    out.file.package_tag = out.details.package_tag;
    out.file.byte_swapped = out.details.byte_swapped != 0U;
    out.warning_count = out.details.diagnostic_warning_count;
    out.error_count = out.details.diagnostic_error_count;
    out.info_diagnostic_count = out.details.diagnostic_info_count;

    if (!collect_engine_version(package, UASSET_ENGINE_VERSION_SAVED, out.saved_engine, error) ||
        !collect_engine_version(package, UASSET_ENGINE_VERSION_COMPATIBLE, out.compatible_engine,
                                error)) {
        return false;
    }
    out.has_legacy_engine_changelist = out.details.has_legacy_engine_changelist != 0U;
    out.legacy_engine_changelist = out.details.legacy_engine_changelist;

    const std::uint32_t export_count = uasset_package_export_count(package);
    for (std::uint32_t export_index = 0U; export_index < export_count; ++export_index) {
        uasset_export_info export_info{};
        uasset_error export_error;
        uasset_error_clear(&export_error);
        if (uasset_package_get_export(package, export_index, &export_info, &export_error) !=
            UASSET_OK) {
            error = export_error;
            return false;
        }
        const bool is_asset = export_info.is_asset != 0U;
        if (!is_asset && !full) {
            continue;
        }
        ExportMetadata metadata;
        if (!collect_export(package, export_index, export_info, full, metadata, error)) {
            return false;
        }
        if (is_asset) {
            out.assets.push_back(metadata);
        }
        if (full) {
            out.exports.push_back(std::move(metadata));
        }
    }

    if (!collect_registry(package, full, out, error)) {
        return false;
    }

    if (full) {
        if (!collect_string_details(package, out, error) || !collect_guids(package, out, error) ||
            !collect_details_extra(package, out, error) ||
            !collect_names(package, out.names, error) ||
            !collect_imports(package, out.imports, error) ||
            !collect_soft_references(package, out, error) ||
            !collect_metadata_entries(package, out, error) ||
            !collect_searchable_names(package, out, error) ||
            !collect_thumbnails(package, out, error) || !collect_world_tile(package, out, error) ||
            !collect_trailer(package, out, error) ||
            !collect_section_snapshots(package, out, error) ||
            !collect_diagnostics(package, out, error)) {
            return false;
        }
        if (out.info.has_saved_hash != 0U) {
            out.saved_hash_hex = hex_encode(out.info.saved_hash, sizeof(out.info.saved_hash));
        }
    }
    return true;
}

} // namespace cli

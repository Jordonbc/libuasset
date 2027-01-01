// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_encode_codec.h"
#include "world/world_partition_descriptor.h"
#include "world/world_prefix_layout.h"
#include "world/world_serialization_internal.h"

namespace {

using libuasset::ActorMetaDataVersion;
using libuasset::Error;
using libuasset::FString;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-encode";
constexpr std::uint32_t GWorldLoading = 0U;
constexpr std::uint32_t GWorldNonLoading = 1U;
constexpr std::uint32_t GWpNormal = 0U;
constexpr std::uint32_t GWpPie = 1U;
constexpr std::uint32_t GMaxActorMetadataVersions = 1024U;
constexpr std::size_t GMaxGeneratedPackageNames = 1U << 20;

/** Converts one public owned FString into internal raw form; NULL is empty. */
libuasset::Status from_public_fstring(const uasset_fstring_value* value, FString& out) {
    if (libuasset::c_api_detail::copy_public_fstring(value, out, GSection, nullptr) != UASSET_OK) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                     "Invalid FString value", GSection));
    }
    return {};
}

/** Commits an encoded byte vector to an allocated buffer. */
uasset_status commit_bytes(const std::vector<std::uint8_t>& bytes, uint8_t** out_data,
                           size_t* out_size, uasset_error* error) {
    return libuasset::c_api_detail::publish_uasset_bytes(
        bytes, out_data, out_size, "Output allocation failed", GSection, error);
}

} // namespace

uasset_status uasset_package_encode_world_native_full(const uasset_package* package,
                                                      const uasset_world_native_encode_info* info,
                                                      uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, info and outputs are required", GSection);
            }
            if (info->struct_size != sizeof(uasset_world_native_encode_info)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid uasset_world_native_encode_info struct_size",
                                    GSection);
            }
            if ((info->level_count != 0U && info->level_refs == nullptr) ||
                (info->line_batcher_count != 0U && info->line_batcher_refs == nullptr) ||
                (info->extra_referenced_object_count != 0U &&
                 info->extra_referenced_object_refs == nullptr) ||
                (info->streaming_level_count != 0U && info->streaming_level_refs == nullptr) ||
                (info->opaque_tail == nullptr && info->opaque_tail_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing reference arrays", GSection);
            }
            const std::size_t array_limit =
                libuasset::bounded_limit(libuasset::effective_max_entries(package->package.limits),
                                         libuasset::world_prefix_layout::GMaxLevelRefs);
            if (info->level_count > array_limit || info->line_batcher_count > array_limit ||
                info->extra_referenced_object_count > array_limit ||
                info->streaming_level_count > array_limit) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "UWorld reference array count exceeds limit", GSection);
            }
            FString url;
            libuasset::Status converted = from_public_fstring(info->url, url);
            if (!converted) {
                return set_error(error, converted.error());
            }
            FString pie_name;
            converted = from_public_fstring(info->pie_original_world_name, pie_name);
            if (!converted) {
                return set_error(error, converted.error());
            }
            libuasset::WorldNativeEncodeInput input;
            input.archive_mode = info->archive_mode;
            input.flags = info->flags;
            input.persistent_level = info->persistent_level;
            input.legacy_savegame_summary_ref = info->legacy_savegame_summary_ref;
            input.levels = info->level_count == 0U
                               ? std::span<const std::int32_t>()
                               : std::span<const std::int32_t>(info->level_refs, info->level_count);
            input.current_level = info->current_level;
            input.url = &url;
            input.net_driver = info->net_driver;
            input.line_batchers = info->line_batcher_count == 0U
                                      ? std::span<const std::int32_t>()
                                      : std::span<const std::int32_t>(info->line_batcher_refs,
                                                                      info->line_batcher_count);
            input.physics_field = info->physics_field;
            input.game_state = info->game_state;
            input.authority_game_mode = info->authority_game_mode;
            input.network_manager = info->network_manager;
            input.navigation_system = info->navigation_system;
            input.avoidance_manager = info->avoidance_manager;
            input.extra_referenced_objects =
                info->extra_referenced_object_count == 0U
                    ? std::span<const std::int32_t>()
                    : std::span<const std::int32_t>(info->extra_referenced_object_refs,
                                                    info->extra_referenced_object_count);
            input.streaming_levels =
                info->streaming_level_count == 0U
                    ? std::span<const std::int32_t>()
                    : std::span<const std::int32_t>(info->streaming_level_refs,
                                                    info->streaming_level_count);
            for (std::size_t index = 0U; index < 3U; ++index) {
                input.pie_origin_location[index] = info->pie_origin_location[index];
                input.pie_requested_origin_location[index] =
                    info->pie_requested_origin_location[index];
            }
            input.pie_original_world_name = &pie_name;
            input.opaque_tail =
                info->opaque_tail_size == 0U
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(info->opaque_tail, info->opaque_tail_size);
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_world_native_prefix_full(package->package, input);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected UWorld native full encode failure");
}

uasset_status uasset_package_encode_world_native(
    const uasset_package* package, uint32_t archive_mode, int32_t persistent_level,
    const int32_t* level_refs, size_t level_count, int32_t current_level,
    const uasset_fstring_value* url, uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr ||
                (level_refs == nullptr && level_count != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, references and outputs are required", GSection);
            }
            if (archive_mode != GWorldLoading && archive_mode != GWorldNonLoading &&
                archive_mode != 2U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "UWorld archive mode value is invalid", GSection);
            }
            if (archive_mode == GWorldLoading && level_count != 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Loading/saving mode accepts no Levels array", GSection);
            }
            FString url_value;
            libuasset::Status converted = from_public_fstring(url, url_value);
            if (!converted) {
                return set_error(error, converted.error());
            }
            const std::span<const std::int32_t> refs =
                level_refs == nullptr ? std::span<const std::int32_t>()
                                      : std::span<const std::int32_t>(level_refs, level_count);
            ValueResult<std::vector<std::uint8_t>> encoded = libuasset::encode_world_native_prefix(
                package->package, archive_mode, persistent_level, refs, current_level, url_value);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected UWorld native encode failure");
}

uasset_status uasset_package_encode_world_partition_native(
    const uasset_package* package, const uasset_wp_native_info* info,
    uint8_t include_streaming_policy_on_cook_gate,
    const uasset_fstring_value* const* generated_names, size_t generated_name_count,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_data == nullptr ||
                out_size == nullptr || (generated_names == nullptr && generated_name_count != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, info, names and outputs are required", GSection);
            }
            if (info->struct_size != sizeof(*info)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid uasset_wp_native_info struct_size", GSection);
            }
            if (info->archive_mode != GWpNormal && info->archive_mode != GWpPie) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "WorldPartition archive mode value is invalid", GSection);
            }
            if (info->is_cooked > 1U || info->is_pie > 1U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "WorldPartition boolean fields must be 0 or 1", GSection);
            }
            if (info->archive_mode == GWpNormal) {
                if (info->has_cooked == 0U || info->generated_package_name_count != 0U ||
                    generated_name_count != 0U) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Normal mode requires bCooked and no generated names",
                                        GSection);
                }
                const bool policy_present = info->has_cooked_streaming_policy != 0U;
                if (policy_present &&
                    (info->is_cooked == 0U || include_streaming_policy_on_cook_gate == 0U)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Cooked StreamingPolicy gate/presence mismatch", GSection);
                }
                if (!policy_present && info->streaming_policy_ref != 0) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "StreamingPolicy reference requires presence flag",
                                        GSection);
                }
            } else {
                if (info->has_external_data_layer_manager == 0U ||
                    info->has_streaming_policy == 0U || info->has_generated_package_names == 0U ||
                    info->has_is_pie == 0U ||
                    generated_name_count != info->generated_package_name_count) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "PIE-duplicate mode requires complete presence metadata",
                                        GSection);
                }
            }
            const std::size_t max_generated_names =
                libuasset::bounded_limit(libuasset::effective_max_entries(package->package.limits),
                                         GMaxGeneratedPackageNames);
            if (generated_name_count > max_generated_names ||
                generated_name_count >
                    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                libuasset::c_api_detail::set_bounded_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "World partition generated package name count exceeds limit", GSection);
                if (error != nullptr) {
                    libuasset::c_api_detail::copy_c_string(error->path, sizeof(error->path),
                                                           "WorldPartition.GeneratedNames");
                }
                return UASSET_ERROR_INVALID_ARGUMENT;
            }
            std::vector<FString> names;
            names.reserve(generated_name_count);
            for (size_t index = 0U; index < generated_name_count; ++index) {
                FString name;
                const libuasset::Status converted =
                    from_public_fstring(generated_names[index], name);
                if (!converted) {
                    return set_error(error, converted.error());
                }
                names.push_back(std::move(name));
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_world_partition_native_prefix(
                    package->package, info->archive_mode, info->is_cooked != 0U,
                    info->streaming_policy_ref, include_streaming_policy_on_cook_gate != 0U,
                    info->external_data_layer_manager_ref, names, info->is_pie != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected UWorldPartition native encode failure");
}

uasset_status uasset_wp_runtime_cell_data_encode(uint8_t swapped,
                                                 const uasset_fstring_value* debug_name,
                                                 uint8_t** out_data, size_t* out_size,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Byte order and outputs are required", GSection);
            }
            FString name;
            const libuasset::Status converted = from_public_fstring(debug_name, name);
            if (!converted) {
                return set_error(error, converted.error());
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_wp_runtime_cell_data_prefix(swapped != 0U, name);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected runtime cell data encode failure");
}

uasset_status uasset_package_encode_world_partition_cell_streaming_data(
    const uasset_package* package, const uasset_fstring_value* package_name,
    const uasset_soft_path_value* world_asset, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || world_asset == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GSection);
            }
            FString name;
            const libuasset::Status converted = from_public_fstring(package_name, name);
            if (!converted) {
                return set_error(error, converted.error());
            }
            libuasset::SoftObjectPath path{};
            path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
            path.package_name = {world_asset->package_name.index, world_asset->package_name.number};
            path.asset_name = {world_asset->asset_name.index, world_asset->asset_name.number};
            if (world_asset->sub_path.length != 0U) {
                if (world_asset->sub_path.data == nullptr) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Soft path subpath pointer is missing", GSection);
                }
                path.sub_path.bytes.assign(world_asset->sub_path.data,
                                           world_asset->sub_path.length);
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_wp_cell_streaming_data(package->package, name, path);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected cell streaming data encode failure");
}

uasset_status uasset_package_encode_wp_runtime_cell_object_mapping(
    const uasset_package* package, const uasset_wp_cell_mapping_encode_input* input,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || input == nullptr || out_data == nullptr ||
                out_size == nullptr ||
                (input->opaque_override_bytes == nullptr && input->opaque_override_size != 0U) ||
                (input->property_overrides == nullptr && input->property_override_count != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GSection);
            }
            if (input->struct_size != 0U && input->struct_size < sizeof(*input)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uasset_wp_cell_mapping_encode_input struct_size is too small",
                                    GSection);
            }
            if (input->is_editor_only > 1U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "bIsEditorOnly must be 0 or 1", GSection);
            }
            if (input->opaque_override_size != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Opaque PropertyOverrides bytes are not a tagged struct stream",
                                    GSection);
            }
            libuasset::WpCellMappingEncoding mapping{};
            mapping.package = &package->package;
            mapping.package_name = {input->package.index, input->package.number};
            mapping.path_name = {input->path.index, input->path.number};
            mapping.base_class_package = {input->base_class_package_name.index,
                                          input->base_class_package_name.number};
            mapping.base_class_name = {input->base_class_name.index, input->base_class_name.number};
            mapping.native_class_package = {input->native_class_package_name.index,
                                            input->native_class_package_name.number};
            mapping.native_class_name = {input->native_class_name.index,
                                         input->native_class_name.number};
            for (size_t index = 0U; index < 4U; ++index) {
                mapping.container_id_words[index] = input->container_id_words[index];
                mapping.actor_instance_guid_words[index] = input->actor_instance_guid_words[index];
            }
            mapping.container_rotation = input->container_rotation;
            mapping.container_translation = input->container_translation;
            mapping.container_scale = input->container_scale;
            mapping.editor_rotation = input->editor_parent_rotation;
            mapping.editor_translation = input->editor_parent_translation;
            mapping.editor_scale = input->editor_parent_scale;
            mapping.container_package = {input->container_package.index,
                                         input->container_package.number};
            mapping.world_package = {input->world_package.index, input->world_package.number};
            mapping.loaded_path = {input->loaded_path.index, input->loaded_path.number};
            mapping.is_editor_only = input->is_editor_only != 0U;
            mapping.property_override_count = input->property_override_count;
            std::vector<FString> override_paths;
            std::vector<std::vector<std::array<std::uint32_t, 4>>> override_container_paths;
            std::vector<libuasset::WpCellPropertyOverrideEncoding> override_entries;
            if (input->property_overrides != nullptr) {
                if (input->property_override_count == 0U) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "PropertyOverrides pointer requires a count", GSection);
                }
                override_paths.resize(input->property_override_count);
                override_container_paths.resize(input->property_override_count);
                override_entries.resize(input->property_override_count);
                for (uint32_t index = 0U; index < input->property_override_count; ++index) {
                    const uasset_wp_cell_property_override& entry =
                        input->property_overrides[index];
                    if (entry.struct_size != 0U && entry.struct_size < sizeof(entry)) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Invalid uasset_wp_cell_property_override struct_size",
                                            GSection);
                    }
                    if (entry.container_path_word_count % 4U != 0U ||
                        (entry.container_path_words == nullptr &&
                         entry.container_path_word_count != 0U)) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Invalid ContainerPath word array", GSection);
                    }
                    if (libuasset::c_api_detail::copy_public_fstring(
                            entry.asset_path, override_paths[index], GSection, nullptr) !=
                        UASSET_OK) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Invalid property override AssetPath FString",
                                            GSection);
                    }
                    const std::size_t path_count = entry.container_path_word_count / 4U;
                    override_container_paths[index].resize(path_count);
                    for (std::size_t path_index = 0U; path_index < path_count; ++path_index) {
                        for (std::size_t word = 0U; word < 4U; ++word) {
                            override_container_paths[index][path_index][word] =
                                entry.container_path_words[path_index * 4U + word];
                        }
                    }
                }
                for (uint32_t index = 0U; index < input->property_override_count; ++index) {
                    const uasset_wp_cell_property_override& entry =
                        input->property_overrides[index];
                    libuasset::WpCellPropertyOverrideEncoding& converted = override_entries[index];
                    for (std::size_t word = 0U; word < 4U; ++word) {
                        converted.owner_container_id_words[word] =
                            entry.owner_container_id_words[word];
                    }
                    converted.asset_path = override_paths[index];
                    converted.package_name = {entry.package_name.index, entry.package_name.number};
                    converted.container_path = override_container_paths[index];
                }
                mapping.property_overrides = override_entries;
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_wp_cell_object_mapping(mapping);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return commit_bytes(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected cell object mapping encode failure");
}

uasset_status uasset_actor_metadata_encode(const uint8_t* descriptor, size_t descriptor_size,
                                           const uasset_actor_metadata_version* versions,
                                           uint32_t version_count, uasset_string* out_base64,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_base64 == nullptr || (descriptor == nullptr && descriptor_size != 0U) ||
                (versions == nullptr && version_count != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, versions and output are required", GSection);
            }
            if (version_count > GMaxActorMetadataVersions ||
                version_count >
                    static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "ActorMetaData version count exceeds limit", GSection);
            }
            std::vector<ActorMetaDataVersion> entries;
            entries.reserve(version_count);
            for (uint32_t index = 0U; index < version_count; ++index) {
                const uasset_actor_metadata_version& entry = versions[index];
                if (entry.struct_size != sizeof(entry)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid uasset_actor_metadata_version struct_size",
                                        GSection);
                }
                ActorMetaDataVersion converted;
                converted.key = Guid{entry.key_words[0], entry.key_words[1], entry.key_words[2],
                                     entry.key_words[3]};
                converted.version = entry.version;
                entries.push_back(converted);
            }
            const std::span<const std::uint8_t> descriptor_bytes =
                descriptor == nullptr ? std::span<const std::uint8_t>()
                                      : std::span<const std::uint8_t>(descriptor, descriptor_size);
            ValueResult<std::string> encoded =
                libuasset::encode_actor_metadata_base64(descriptor_bytes, entries);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return make_uasset_string(*encoded, out_base64, error);
        },
        GSection, "Unexpected ActorMetaData encode failure");
}

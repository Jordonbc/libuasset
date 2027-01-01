// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>

#include "api/advanced/world/world_partition_validation_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_metadata.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_validation_scan.h"
#include "world/world_partition_versions.h"

struct uasset_wp_actor_descriptor {
    libuasset::WpActorDescriptorState state;
};

namespace {

using libuasset::WpActorDescriptorState;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_world_partition_versions;

constexpr const char* GSection = "wp-actor-descriptor";

/** Copies a private FName reference into the public name struct. */
uasset_name_ref to_public_name(const libuasset::NameRef& name) noexcept {
    uasset_name_ref out{};
    out.index = name.index;
    out.number = name.number;
    return out;
}

/** Copies private relative bounds into the public struct. */
uasset_wp_relative_bounds
to_public_relative_bounds(const libuasset::WpRelativeBounds& bounds) noexcept {
    uasset_wp_relative_bounds out{};
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.center[index] = bounds.center[index];
        out.extents[index] = bounds.extents[index];
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.rotation[index] = bounds.rotation[index];
    }
    out.is_valid = bounds.is_valid ? 1U : 0U;
    return out;
}

/** Copies a private asset path record into the public struct. */
uasset_wp_asset_path_ref to_public_asset_path(const libuasset::WpAssetPathRef& path) noexcept {
    uasset_wp_asset_path_ref out{};
    out.package_name = to_public_name(path.package_name);
    out.asset_name = to_public_name(path.asset_name);
    out.has_package_name = path.has_package_name ? 1U : 0U;
    return out;
}

/** Copies a private soft path record into the public struct. */
uasset_wp_soft_path_ref to_public_soft_path(const libuasset::WpSoftPathRef& path) noexcept {
    uasset_wp_soft_path_ref out{};
    out.package_name = to_public_name(path.package_name);
    out.asset_name = to_public_name(path.asset_name);
    out.present = path.present ? 1U : 0U;
    out.has_package_name = path.has_package_name ? 1U : 0U;
    out.has_asset_name = path.has_asset_name ? 1U : 0U;
    return out;
}

/** Copies a private transform record into the public struct. */
uasset_wp_transform to_public_transform(const libuasset::WpTransform& transform) noexcept {
    uasset_wp_transform out{};
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.rotation[index] = transform.rotation[index];
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.translation[index] = transform.translation[index];
        out.scale[index] = transform.scale[index];
    }
    return out;
}

/** Converts the private decoded info into the public ABI struct. */
void fill_public_info(const libuasset::WpActorDescriptorInfo& info,
                      uasset_wp_actor_descriptor_info& out) noexcept {
    out = {};
    out.struct_size = static_cast<uint32_t>(sizeof(out));
    out.has_default_actor_desc = info.has_default_actor_desc ? 1U : 0U;
    out.is_default_actor_desc = info.is_default_actor_desc ? 1U : 0U;
    out.has_base_class = info.has_base_class ? 1U : 0U;
    out.base_class_is_top_level_asset_path = info.base_class_is_top_level_asset_path ? 1U : 0U;
    out.has_native_class = info.has_native_class ? 1U : 0U;
    out.native_class_is_top_level_asset_path = info.native_class_is_top_level_asset_path ? 1U : 0U;
    out.has_guid = info.has_guid ? 1U : 0U;
    out.has_discarded_guid = info.has_discarded_guid ? 1U : 0U;
    out.base_class = to_public_asset_path(info.base_class);
    out.native_class = to_public_asset_path(info.native_class);
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.guid_words[index] = info.guid_words[index];
        out.discarded_guid_words[index] = info.discarded_guid_words[index];
        out.parent_actor_words[index] = info.parent_actor_words[index];
        out.folder_guid_words[index] = info.folder_guid_words[index];
        out.content_bundle_guid_words[index] = info.content_bundle_guid_words[index];
    }
    out.has_transform = info.has_transform ? 1U : 0U;
    out.transform_is_relative = info.transform_is_relative ? 1U : 0U;
    out.has_spatially_loaded = info.has_spatially_loaded ? 1U : 0U;
    out.spatially_loaded_is_enum = info.spatially_loaded_is_enum ? 1U : 0U;
    out.spatially_loaded = info.spatially_loaded ? 1U : 0U;
    out.spatially_loaded_enum_raw = info.spatially_loaded_enum_raw;
    out.has_actor_is_editor_only = info.has_actor_is_editor_only ? 1U : 0U;
    out.actor_is_editor_only = info.actor_is_editor_only ? 1U : 0U;
    out.has_actor_is_runtime_only = info.has_actor_is_runtime_only ? 1U : 0U;
    out.actor_is_runtime_only = info.actor_is_runtime_only ? 1U : 0U;
    out.has_discarded_level_bounds_relevant = info.has_discarded_level_bounds_relevant ? 1U : 0U;
    out.discarded_level_bounds_relevant = info.discarded_level_bounds_relevant ? 1U : 0U;
    out.has_uses_data_layer_asset = info.has_uses_data_layer_asset ? 1U : 0U;
    out.uses_data_layer_asset = info.uses_data_layer_asset ? 1U : 0U;
    out.has_hlod_relevant = info.has_hlod_relevant ? 1U : 0U;
    out.hlod_relevant = info.hlod_relevant ? 1U : 0U;
    out.has_hlod_layer = info.has_hlod_layer ? 1U : 0U;
    out.hlod_layer_is_soft_path = info.hlod_layer_is_soft_path ? 1U : 0U;
    out.has_actor_package = info.has_actor_package ? 1U : 0U;
    out.has_actor_path = info.has_actor_path ? 1U : 0U;
    out.actor_path_is_soft_path = info.actor_path_is_soft_path ? 1U : 0U;
    out.has_actor_label = info.has_actor_label ? 1U : 0U;
    out.has_folder_path = info.has_folder_path ? 1U : 0U;
    out.has_parent_actor = info.has_parent_actor ? 1U : 0U;
    out.has_absolute_flags = info.has_absolute_flags ? 1U : 0U;
    out.absolute_location = info.absolute_location ? 1U : 0U;
    out.absolute_rotation = info.absolute_rotation ? 1U : 0U;
    out.absolute_scale = info.absolute_scale ? 1U : 0U;
    out.has_folder_guid = info.has_folder_guid ? 1U : 0U;
    out.has_content_bundle_guid = info.has_content_bundle_guid ? 1U : 0U;
    out.content_bundle_guid_derived = info.content_bundle_guid_derived ? 1U : 0U;
    out.has_main_world_only = info.has_main_world_only ? 1U : 0U;
    out.main_world_only = info.main_world_only ? 1U : 0U;
    out.has_listed_in_scene_outliner = info.has_listed_in_scene_outliner ? 1U : 0U;
    out.listed_in_scene_outliner = info.listed_in_scene_outliner ? 1U : 0U;
    out.has_external_data_layer_asset = info.has_external_data_layer_asset ? 1U : 0U;
    out.has_runtime_grid = info.has_runtime_grid ? 1U : 0U;
    out.bounds_form = static_cast<uint32_t>(info.bounds_form);
    out.runtime_grid = to_public_name(info.runtime_grid);
    out.transform = to_public_transform(info.transform);
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.bounds_runtime_location[index] = info.bounds_runtime_location[index];
        out.bounds_runtime_extent[index] = info.bounds_runtime_extent[index];
        out.bounds_editor_min[index] = info.bounds_editor_min[index];
        out.bounds_editor_max[index] = info.bounds_editor_max[index];
    }
    out.has_editor_bounds_valid_flag = info.has_editor_bounds_valid_flag ? 1U : 0U;
    out.editor_bounds_valid = info.editor_bounds_valid ? 1U : 0U;
    out.bounds_runtime_relative = to_public_relative_bounds(info.bounds_runtime_relative);
    out.bounds_editor_relative = to_public_relative_bounds(info.bounds_editor_relative);
    out.actor_package = to_public_name(info.actor_package);
    out.actor_path_name = to_public_name(info.actor_path_name);
    out.actor_path_soft = to_public_soft_path(info.actor_path_soft);
    out.actor_label = to_public_name(info.actor_label);
    out.hlod_layer_name = to_public_name(info.hlod_layer_name);
    out.hlod_layer_soft = to_public_soft_path(info.hlod_layer_soft);
    out.folder_path = to_public_name(info.folder_path);
    out.external_data_layer_asset = to_public_soft_path(info.external_data_layer_asset);
    out.reference_count = info.reference_count;
    out.editor_only_reference_count = info.editor_only_reference_count;
    out.tag_count = info.tag_count;
    out.deprecated_layer_count = info.deprecated_layer_count;
    out.data_layer_count = info.data_layer_count;
    out.component_init_count = info.component_init_count;
    out.consumed_offset = info.consumed_offset;
    out.opaque_tail_offset = info.opaque_tail_offset;
    out.opaque_tail_size = info.opaque_tail_size;
    out.stopped_at = static_cast<uint32_t>(info.stopped_at);
    out.has_component_payload_tail = info.has_component_payload_tail ? 1U : 0U;
}

/** Translates public gate versions and validates required descriptor streams. */
libuasset::Status
translate_and_validate_gate_versions(const uasset_world_partition_versions& versions,
                                     libuasset::WorldPartitionVersions& out_versions) {
    if (versions.struct_size != 0U &&
        versions.struct_size < sizeof(uasset_world_partition_versions)) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                     "Versions struct_size is too small",
                                                     GSection));
    }
    out_versions = translate_world_partition_versions(versions);
    return libuasset::validate_world_partition_gate_versions(out_versions, true);
}

/** Decodes descriptor bytes with an explicit span build. */
libuasset::ValueResult<WpActorDescriptorState>
decode_descriptor_payload(const libuasset::Package& package, const uint8_t* data, size_t size,
                          const libuasset::WorldPartitionVersions& versions) {
    const std::span<const std::uint8_t> bytes = data == nullptr
                                                    ? std::span<const std::uint8_t>()
                                                    : std::span<const std::uint8_t>(data, size);
    return libuasset::decode_wp_actor_descriptor(package, bytes, versions);
}

/** Moves a decoded descriptor into a new public handle and reports consumption. */
uasset_status commit_descriptor(libuasset::ValueResult<WpActorDescriptorState> decoded,
                                uasset_wp_actor_descriptor** out_descriptor, size_t* out_consumed,
                                uasset_error* error) {
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    uasset_wp_actor_descriptor* handle = new uasset_wp_actor_descriptor();
    handle->state = std::move(*decoded);
    *out_consumed = static_cast<size_t>(handle->state.info.consumed_offset +
                                        handle->state.info.opaque_tail_size);
    *out_descriptor = handle;
    return UASSET_OK;
}

} // namespace

uasset_status
uasset_package_resolve_world_partition_versions(const uasset_package* package,
                                                uasset_world_partition_versions* out_versions,
                                                uint8_t* out_complete, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_versions == nullptr || out_complete == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            libuasset::WorldPartitionVersions resolved;
            if (!libuasset::resolve_package_wp_versions(package->package, resolved)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Package summary custom version key is duplicated", GSection);
            }
            *out_versions = libuasset::c_api_detail::to_public_world_partition_versions(resolved);
            *out_complete = libuasset::has_descriptor_gate_streams(resolved) ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected WP version resolution failure");
}

uasset_status
uasset_world_partition_versions_is_complete(const uasset_world_partition_versions* versions,
                                            uint8_t* out_complete, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (versions == nullptr || out_complete == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Versions and output are required", GSection);
            }
            if (versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Versions struct_size is too small", GSection);
            }
            const libuasset::WorldPartitionVersions private_gate =
                translate_world_partition_versions(*versions);
            *out_complete = libuasset::has_descriptor_gate_streams(private_gate) ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected WP completeness check failure");
}

uasset_status
uasset_actor_metadata_resolve_wp_versions(const uasset_actor_metadata* metadata,
                                          uasset_world_partition_versions* out_versions,
                                          uint8_t* out_complete, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (metadata == nullptr || out_versions == nullptr || out_complete == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Metadata and outputs are required", GSection);
            }
            libuasset::WorldPartitionVersions resolved;
            if (!libuasset::resolve_actor_metadata_wp_versions(metadata->versions, resolved)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ActorMetaData custom version key is duplicated", GSection);
            }
            *out_versions = libuasset::c_api_detail::to_public_world_partition_versions(resolved);
            *out_complete = libuasset::has_descriptor_gate_streams(resolved) ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected WP version resolution failure");
}

uasset_status uasset_package_validate_actor_registry_metadata(
    const uasset_package* package, uint32_t object_index,
    const uasset_world_partition_versions* versions, uasset_actor_registry_metadata_validation* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Versions struct_size is too small", GSection);
            }
            uasset_string class_path{};
            uasset_actor_metadata* metadata = nullptr;
            const uasset_status read_status = uasset_package_get_actor_registry_metadata(
                package, object_index, &class_path, &metadata, error);
            if (read_status != UASSET_OK) {
                return read_status;
            }
            const std::unique_ptr<uasset_string, decltype(&uasset_string_release)> class_path_owner(
                &class_path, &uasset_string_release);
            const std::unique_ptr<uasset_actor_metadata, decltype(&uasset_actor_metadata_release)>
                metadata_owner(metadata, &uasset_actor_metadata_release);
            libuasset::ActorMetaDataVersionReport report;
            std::string reason;
            const libuasset::Status inspected =
                libuasset::inspect_actor_metadata_versions(metadata->versions, report, reason);
            if (!inspected) {
                return set_error(error, inspected.error());
            }
            if (report.duplicate_key) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ActorMetaData custom version key is duplicated", GSection);
            }
            const std::string class_text = class_path.data == nullptr
                                               ? std::string()
                                               : std::string(class_path.data, class_path.length);
            uasset_actor_registry_metadata_validation result{};
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.version_count = report.total_count;
            result.known_version_count = report.known_count;
            result.unknown_version_count = report.unknown_count;
            result.historical_gate_count = report.historical_count;
            result.descriptor_size = static_cast<uint64_t>(metadata->descriptor.size());
            result.has_class_path = class_text.empty() ? 0U : 1U;
            result.has_descriptor_payload = metadata->descriptor.empty() ? 0U : 1U;
            result.opaque_required = 1U;
            const bool gates_current = report.total_count != 0U && report.unknown_count == 0U &&
                                       report.missing_count == 0U && report.historical_count == 0U;
            const bool streams_present = versions != nullptr && versions->has_fortnite_main != 0U &&
                                         versions->has_fortnite_season != 0U &&
                                         versions->has_ue5_release != 0U &&
                                         versions->has_ue5_main != 0U;
            libuasset::WorldPartitionVersions private_gate;
            if (versions != nullptr) {
                const libuasset::Status gate_status =
                    translate_and_validate_gate_versions(*versions, private_gate);
                if (!gate_status) {
                    return set_error(error, gate_status.error());
                }
            }
            if (gates_current && streams_present && result.has_class_path != 0U) {
                libuasset::ActorMetaDataParsed parsed;
                parsed.versions = metadata->versions;
                parsed.descriptor = metadata->descriptor;
                const libuasset::ValueResult<libuasset::ActorMetaDataConsistency> consistency =
                    libuasset::check_actor_metadata_consistency(package->package, class_text,
                                                                parsed, private_gate);
                if (!consistency) {
                    return set_error(error, consistency.error());
                }
                result.consistency_checked = 1U;
                result.has_descriptor_class_fields = (consistency->has_descriptor_base_class ||
                                                      consistency->has_descriptor_native_class)
                                                         ? 1U
                                                         : 0U;
                result.class_path_matches_base_class =
                    consistency->class_matches_base_class ? 1U : 0U;
                result.class_path_matches_native_class =
                    consistency->class_matches_native_class ? 1U : 0U;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry metadata validation failure");
}

uasset_status uasset_actor_metadata_check_consistency(
    const uasset_package* package, const char* class_path, const uasset_actor_metadata* metadata,
    const uasset_world_partition_versions* versions, uasset_actor_metadata_consistency* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || class_path == nullptr || metadata == nullptr ||
                versions == nullptr || out == nullptr) {
                return tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package, class path, metadata, versions and output are required", GSection);
            }
            libuasset::WorldPartitionVersions private_gate;
            const libuasset::Status gate_status =
                translate_and_validate_gate_versions(*versions, private_gate);
            if (!gate_status) {
                return set_error(error, gate_status.error());
            }
            libuasset::ActorMetaDataParsed parsed;
            parsed.versions = metadata->versions;
            parsed.descriptor = metadata->descriptor;
            const libuasset::ValueResult<libuasset::ActorMetaDataConsistency> consistency =
                libuasset::check_actor_metadata_consistency(package->package, class_path, parsed,
                                                            private_gate);
            if (!consistency) {
                return set_error(error, consistency.error());
            }
            uasset_actor_metadata_consistency result{};
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.has_class_path = consistency->has_class_path ? 1U : 0U;
            result.descriptor_decoded = consistency->descriptor_decoded ? 1U : 0U;
            result.has_descriptor_base_class = consistency->has_descriptor_base_class ? 1U : 0U;
            result.has_descriptor_native_class = consistency->has_descriptor_native_class ? 1U : 0U;
            result.class_matches_base_class = consistency->class_matches_base_class ? 1U : 0U;
            result.class_matches_native_class = consistency->class_matches_native_class ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected ActorMetaData consistency check failure");
}

uasset_status uasset_package_decode_world_partition_actor_descriptor(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_world_partition_versions* versions, uasset_wp_actor_descriptor** out_descriptor,
    size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_descriptor == nullptr || out_consumed == nullptr ||
                versions == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs, versions and outputs are required", GSection);
            }
            libuasset::WorldPartitionVersions private_gate;
            const libuasset::Status gate_status =
                translate_and_validate_gate_versions(*versions, private_gate);
            if (!gate_status) {
                return set_error(error, gate_status.error());
            }
            libuasset::ValueResult<WpActorDescriptorState> decoded =
                decode_descriptor_payload(package->package, data, size, private_gate);
            return commit_descriptor(std::move(decoded), out_descriptor, out_consumed, error);
        },
        GSection, "Unexpected WP actor descriptor decode failure");
}

uasset_status uasset_wp_actor_descriptor_get_info(const uasset_wp_actor_descriptor* descriptor,
                                                  uasset_wp_actor_descriptor_info* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            fill_public_info(descriptor->state.info, *out);
            return UASSET_OK;
        },
        GSection, "Unexpected WP descriptor info read failure");
}

uasset_status uasset_wp_actor_descriptor_get_reference(const uasset_wp_actor_descriptor* descriptor,
                                                       uint32_t index, uint32_t out_words[4],
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_words == nullptr ||
                index >= descriptor->state.references.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            for (std::size_t word = 0U; word < 4U; ++word) {
                out_words[word] = descriptor->state.references[index][word];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected WP reference read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_editor_only_reference(const uasset_wp_actor_descriptor* descriptor,
                                                     uint32_t index, uint32_t out_words[4],
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_words == nullptr ||
                index >= descriptor->state.editor_only_references.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            for (std::size_t word = 0U; word < 4U; ++word) {
                out_words[word] = descriptor->state.editor_only_references[index][word];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected WP editor-only reference read failure");
}

uasset_status uasset_wp_actor_descriptor_get_tag(const uasset_wp_actor_descriptor* descriptor,
                                                 uint32_t index, uasset_name_ref* out_name,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.tags.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.tags[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return UASSET_OK;
        },
        GSection, "Unexpected WP tag read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_deprecated_layer(const uasset_wp_actor_descriptor* descriptor,
                                                uint32_t index, uasset_name_ref* out_name,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.deprecated_layers.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.deprecated_layers[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return UASSET_OK;
        },
        GSection, "Unexpected WP deprecated layer read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_data_layer(const uasset_wp_actor_descriptor* descriptor,
                                          uint32_t index, uasset_name_ref* out_name,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.data_layers.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.data_layers[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return UASSET_OK;
        },
        GSection, "Unexpected WP data layer read failure");
}

uasset_status uasset_wp_actor_descriptor_get_component_init(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uasset_name_ref* out_type_package,
    uasset_name_ref* out_type_asset, uasset_name_ref* out_name, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_type_package == nullptr || out_type_asset == nullptr ||
                out_name == nullptr || index >= descriptor->state.components.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and outputs are required", GSection);
            }
            const libuasset::WpComponentInit& entry = descriptor->state.components[index];
            out_type_package->index = entry.type_package.index;
            out_type_package->number = entry.type_package.number;
            out_type_asset->index = entry.type_asset.index;
            out_type_asset->number = entry.type_asset.number;
            out_name->index = entry.name.index;
            out_name->number = entry.name.number;
            return UASSET_OK;
        },
        GSection, "Unexpected WP component init read failure");
}

uasset_status uasset_wp_actor_descriptor_get_component_base_class(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index,
    uasset_wp_asset_path_ref* out_base_class, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_base_class == nullptr ||
                index >= descriptor->state.component_base_classes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            *out_base_class = to_public_asset_path(descriptor->state.component_base_classes[index]);
            return UASSET_OK;
        },
        GSection, "Unexpected WP component base class read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_soft_path_subpath(const uasset_wp_actor_descriptor* descriptor,
                                                 uint32_t field, uasset_string* out_subpath,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_subpath == nullptr || field >= 3U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, field and output are required", GSection);
            }
            return make_uasset_string(descriptor->state.soft_path_subpaths[field], out_subpath,
                                      error);
        },
        GSection, "Unexpected WP soft path subpath read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_tail_reason(const uasset_wp_actor_descriptor* descriptor,
                                           uasset_string* out_reason, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_reason == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            return make_uasset_string(descriptor->state.tail_reason, out_reason, error);
        },
        GSection, "Unexpected WP tail reason read failure");
}

uasset_status
uasset_wp_actor_descriptor_get_opaque_tail(const uasset_wp_actor_descriptor* descriptor,
                                           const uint8_t** out_data, size_t* out_size,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and outputs are required", GSection);
            }
            *out_data = descriptor->state.opaque_tail.empty()
                            ? nullptr
                            : descriptor->state.opaque_tail.data();
            *out_size = descriptor->state.opaque_tail.size();
            return UASSET_OK;
        },
        GSection, "Unexpected WP opaque tail read failure");
}

void uasset_wp_actor_descriptor_release(uasset_wp_actor_descriptor* descriptor) {
    delete descriptor;
}

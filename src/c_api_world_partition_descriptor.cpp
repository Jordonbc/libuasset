#include <libuasset/libuasset_world_partition_descriptor.h>

#include <cstring>
#include <new>
#include <string>
#include <utility>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "versioning.h"
#include "world_partition_actor_descriptor.h"
#include "world_partition_metadata.h"

struct lu_wp_actor_descriptor {
    libuasset::WpActorDescriptorState state;
};

namespace {

using libuasset::WpActorDescriptorState;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-actor-descriptor";
constexpr std::uint8_t GStreamCount = 6U;

/** Copies a GUID word array into a handle-owned helper. */
bool same_guid(const libuasset::Guid& left, const libuasset::Guid& right) noexcept {
    return left == right;
}

} // namespace

lu_status lu_actor_metadata_resolve_wp_versions(const lu_actor_metadata* metadata,
                                                lu_world_partition_versions* out_versions,
                                                uint8_t* out_complete, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (metadata == nullptr || out_versions == nullptr || out_complete == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Metadata and outputs are required", GSection);
            }
            lu_world_partition_versions result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            for (const libuasset::ActorMetaDataVersion& entry : metadata->versions) {
                if (same_guid(entry.key,
                              libuasset::kFortniteMainBranchObjectVersionKey)) {
                    result.fortnite_main = entry.version;
                    result.has_fortnite_main = 1U;
                } else if (same_guid(
                               entry.key,
                               libuasset::kFortniteReleaseBranchCustomObjectVersionKey)) {
                    result.fortnite_release = entry.version;
                    result.has_fortnite_release = 1U;
                } else if (same_guid(entry.key, libuasset::kReleaseObjectVersionKey)) {
                    result.release = entry.version;
                    result.has_release = 1U;
                } else if (same_guid(entry.key, libuasset::kEditorObjectVersionKey)) {
                    result.editor = entry.version;
                    result.has_editor = 1U;
                } else if (same_guid(entry.key, libuasset::kBlueprintsObjectVersionKey)) {
                    result.blueprints = entry.version;
                    result.has_blueprints = 1U;
                } else if (same_guid(entry.key, libuasset::kCoreObjectVersionKey)) {
                    result.core = entry.version;
                    result.has_core = 1U;
                } else if (same_guid(entry.key, libuasset::kWorldSettingVersionKey)) {
                    result.world_setting = entry.version;
                    result.has_world_setting = 1U;
                }
            }
            const std::uint8_t present =
                result.has_fortnite_main + result.has_fortnite_season + result.has_ue5_release +
                result.has_ue5_main + result.has_ue5_special + result.has_fortnite_release;
            *out_versions = result;
            *out_complete = present == GStreamCount ? 1U : 0U;
            return LU_OK;
        },
        GSection, "Unexpected WP version resolution failure");
}

lu_status lu_package_decode_world_partition_actor_descriptor(
    const lu_package* package, const uint8_t* data, size_t size,
    const lu_world_partition_versions* versions, lu_wp_actor_descriptor** out_descriptor,
    size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_descriptor == nullptr || out_consumed == nullptr ||
                versions == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs, versions and outputs are required",
                                    GSection);
            }
            if (versions->struct_size != 0U &&
                versions->struct_size < sizeof(lu_world_partition_versions)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Versions struct_size is too small", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::ValueResult<WpActorDescriptorState> decoded =
                libuasset::decode_wp_actor_descriptor(package->package, bytes, *versions);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            lu_wp_actor_descriptor* handle = new lu_wp_actor_descriptor();
            handle->state = std::move(*decoded);
            *out_consumed = static_cast<size_t>(handle->state.info.consumed_offset +
                                                 handle->state.info.opaque_tail_size);
            *out_descriptor = handle;
            return LU_OK;
        },
        GSection, "Unexpected WP actor descriptor decode failure");
}

lu_status lu_wp_actor_descriptor_get_info(const lu_wp_actor_descriptor* descriptor,
                                          lu_wp_actor_descriptor_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            *out = descriptor->state.info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected WP descriptor info read failure");
}

lu_status lu_wp_actor_descriptor_get_reference(const lu_wp_actor_descriptor* descriptor,
                                               uint32_t index, uint32_t out_words[4],
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_words == nullptr ||
                index >= descriptor->state.references.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            for (std::size_t word = 0U; word < 4U; ++word) {
                out_words[word] = descriptor->state.references[index][word];
            }
            return LU_OK;
        },
        GSection, "Unexpected WP reference read failure");
}

lu_status lu_wp_actor_descriptor_get_editor_only_reference(
    const lu_wp_actor_descriptor* descriptor, uint32_t index, uint32_t out_words[4],
    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_words == nullptr ||
                index >= descriptor->state.editor_only_references.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            for (std::size_t word = 0U; word < 4U; ++word) {
                out_words[word] = descriptor->state.editor_only_references[index][word];
            }
            return LU_OK;
        },
        GSection, "Unexpected WP editor-only reference read failure");
}

lu_status lu_wp_actor_descriptor_get_tag(const lu_wp_actor_descriptor* descriptor,
                                         uint32_t index, lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.tags.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.tags[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return LU_OK;
        },
        GSection, "Unexpected WP tag read failure");
}

lu_status lu_wp_actor_descriptor_get_deprecated_layer(const lu_wp_actor_descriptor* descriptor,
                                                      uint32_t index, lu_name_ref* out_name,
                                                      lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.deprecated_layers.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.deprecated_layers[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return LU_OK;
        },
        GSection, "Unexpected WP deprecated layer read failure");
}

lu_status lu_wp_actor_descriptor_get_data_layer(const lu_wp_actor_descriptor* descriptor,
                                                uint32_t index, lu_name_ref* out_name,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_name == nullptr ||
                index >= descriptor->state.data_layers.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and output are required", GSection);
            }
            const libuasset::NameRef& name = descriptor->state.data_layers[index];
            out_name->index = name.index;
            out_name->number = name.number;
            return LU_OK;
        },
        GSection, "Unexpected WP data layer read failure");
}

lu_status lu_wp_actor_descriptor_get_component_init(
    const lu_wp_actor_descriptor* descriptor, uint32_t index, lu_name_ref* out_type_package,
    lu_name_ref* out_type_asset, lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_type_package == nullptr ||
                out_type_asset == nullptr || out_name == nullptr ||
                index >= descriptor->state.components.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, index and outputs are required", GSection);
            }
            const libuasset::WpComponentInit& entry = descriptor->state.components[index];
            out_type_package->index = entry.type_package.index;
            out_type_package->number = entry.type_package.number;
            out_type_asset->index = entry.type_asset.index;
            out_type_asset->number = entry.type_asset.number;
            out_name->index = entry.name.index;
            out_name->number = entry.name.number;
            return LU_OK;
        },
        GSection, "Unexpected WP component init read failure");
}

lu_status lu_wp_actor_descriptor_get_soft_path_subpath(
    const lu_wp_actor_descriptor* descriptor, uint32_t field, lu_string* out_subpath,
    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_subpath == nullptr || field >= 3U) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, field and output are required", GSection);
            }
            return make_lu_string(descriptor->state.soft_path_subpaths[field], out_subpath, error);
        },
        GSection, "Unexpected WP soft path subpath read failure");
}

lu_status lu_wp_actor_descriptor_get_tail_reason(const lu_wp_actor_descriptor* descriptor,
                                                 lu_string* out_reason, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_reason == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            return make_lu_string(descriptor->state.tail_reason, out_reason, error);
        },
        GSection, "Unexpected WP tail reason read failure");
}

lu_status lu_wp_actor_descriptor_get_opaque_tail(const lu_wp_actor_descriptor* descriptor,
                                                 const uint8_t** out_data, size_t* out_size,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (descriptor == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and outputs are required", GSection);
            }
            *out_data = descriptor->state.opaque_tail.empty()
                            ? nullptr
                            : descriptor->state.opaque_tail.data();
            *out_size = descriptor->state.opaque_tail.size();
            return LU_OK;
        },
        GSection, "Unexpected WP opaque tail read failure");
}

void lu_wp_actor_descriptor_release(lu_wp_actor_descriptor* descriptor) {
    delete descriptor;
}

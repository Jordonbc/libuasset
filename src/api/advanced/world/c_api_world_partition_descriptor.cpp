#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_metadata.h"

struct uasset_wp_actor_descriptor {
    libuasset::WpActorDescriptorState state;
};

namespace {

using libuasset::WpActorDescriptorState;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-actor-descriptor";

/** Copies a GUID word array into a handle-owned helper. */
bool same_guid(const libuasset::Guid& left, const libuasset::Guid& right) noexcept {
    return left == right;
}

/** Resolves an FName or FTopLevelAssetPath descriptor reference to text. */
bool resolve_asset_path(const libuasset::Package& package, const uasset_wp_asset_path_ref& ref,
                        std::string& out) {
    out.clear();
    const libuasset::NameRef asset_name{ref.asset_name.index, ref.asset_name.number};
    const libuasset::ValueResult<std::string> asset =
        libuasset::resolve_name_ref(package, asset_name);
    if (!asset) {
        return false;
    }
    if (ref.has_package_name == 0U) {
        out = *asset;
        return !out.empty();
    }
    const libuasset::NameRef package_name{ref.package_name.index, ref.package_name.number};
    const libuasset::ValueResult<std::string> package_text =
        libuasset::resolve_name_ref(package, package_name);
    if (!package_text) {
        return false;
    }
    out = *package_text;
    if (!out.empty()) {
        out.push_back('.');
    }
    out += *asset;
    return !out.empty();
}

} // namespace

uasset_status uasset_actor_metadata_resolve_wp_versions(const uasset_actor_metadata* metadata,
                                                uasset_world_partition_versions* out_versions,
                                                uint8_t* out_complete, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (metadata == nullptr || out_versions == nullptr || out_complete == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Metadata and outputs are required", GSection);
            }
            uasset_world_partition_versions result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            for (const libuasset::ActorMetaDataVersion& entry : metadata->versions) {
                if (same_guid(entry.key, libuasset::kFortniteMainBranchObjectVersionKey)) {
                    result.fortnite_main = entry.version;
                    result.has_fortnite_main = 1U;
                } else if (same_guid(entry.key,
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
            const bool descriptor_streams_ready =
                result.has_fortnite_main != 0U && result.has_fortnite_season != 0U &&
                result.has_ue5_release != 0U && result.has_ue5_main != 0U;
            *out_versions = result;
            *out_complete = descriptor_streams_ready ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected WP version resolution failure");
}

uasset_status uasset_package_validate_actor_registry_metadata(const uasset_package* package,
                                                      uint32_t object_index,
                                                      const uasset_world_partition_versions* versions,
                                                      uasset_actor_registry_metadata_validation* out,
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
            if (versions != nullptr) {
                const libuasset::Status gate_status =
                    libuasset::validate_world_partition_gate_versions(*versions, true);
                if (!gate_status) {
                    return set_error(error, gate_status.error());
                }
            }
            if (gates_current && streams_present && result.has_class_path != 0U) {
                const std::span<const std::uint8_t> descriptor(metadata->descriptor.data(),
                                                               metadata->descriptor.size());
                const libuasset::ValueResult<WpActorDescriptorState> decoded =
                    libuasset::decode_wp_actor_descriptor(package->package, descriptor, *versions);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                const uasset_wp_actor_descriptor_info& info = decoded->info;
                result.consistency_checked = 1U;
                result.has_descriptor_class_fields =
                    (info.has_base_class != 0U || info.has_native_class != 0U) ? 1U : 0U;
                std::string descriptor_path;
                if (info.has_base_class != 0U &&
                    resolve_asset_path(package->package, info.base_class, descriptor_path) &&
                    libuasset::package_ascii_name_equal(class_text, descriptor_path)) {
                    result.class_path_matches_base_class = 1U;
                }
                if (info.has_native_class != 0U &&
                    resolve_asset_path(package->package, info.native_class, descriptor_path) &&
                    libuasset::package_ascii_name_equal(class_text, descriptor_path)) {
                    result.class_path_matches_native_class = 1U;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry metadata validation failure");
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
            if (versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Versions struct_size is too small", GSection);
            }
            const libuasset::Status gate_status =
                libuasset::validate_world_partition_gate_versions(*versions, true);
            if (!gate_status) {
                return set_error(error, gate_status.error());
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::ValueResult<WpActorDescriptorState> decoded =
                libuasset::decode_wp_actor_descriptor(package->package, bytes, *versions);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_wp_actor_descriptor* handle = new uasset_wp_actor_descriptor();
            handle->state = std::move(*decoded);
            *out_consumed = static_cast<size_t>(handle->state.info.consumed_offset +
                                                handle->state.info.opaque_tail_size);
            *out_descriptor = handle;
            return UASSET_OK;
        },
        GSection, "Unexpected WP actor descriptor decode failure");
}

uasset_status uasset_wp_actor_descriptor_get_info(const uasset_wp_actor_descriptor* descriptor,
                                          uasset_wp_actor_descriptor_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            *out = descriptor->state.info;
            out->struct_size = sizeof(*out);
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

uasset_status uasset_wp_actor_descriptor_get_editor_only_reference(const uasset_wp_actor_descriptor* descriptor,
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

uasset_status uasset_wp_actor_descriptor_get_tag(const uasset_wp_actor_descriptor* descriptor, uint32_t index,
                                         uasset_name_ref* out_name, uasset_error* error) {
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

uasset_status uasset_wp_actor_descriptor_get_deprecated_layer(const uasset_wp_actor_descriptor* descriptor,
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

uasset_status uasset_wp_actor_descriptor_get_data_layer(const uasset_wp_actor_descriptor* descriptor,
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

uasset_status uasset_wp_actor_descriptor_get_component_init(const uasset_wp_actor_descriptor* descriptor,
                                                    uint32_t index, uasset_name_ref* out_type_package,
                                                    uasset_name_ref* out_type_asset,
                                                    uasset_name_ref* out_name, uasset_error* error) {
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

uasset_status uasset_wp_actor_descriptor_get_soft_path_subpath(const uasset_wp_actor_descriptor* descriptor,
                                                       uint32_t field, uasset_string* out_subpath,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out_subpath == nullptr || field >= 3U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor, field and output are required", GSection);
            }
            return make_uasset_string(descriptor->state.soft_path_subpaths[field], out_subpath, error);
        },
        GSection, "Unexpected WP soft path subpath read failure");
}

uasset_status uasset_wp_actor_descriptor_get_tail_reason(const uasset_wp_actor_descriptor* descriptor,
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

uasset_status uasset_wp_actor_descriptor_get_opaque_tail(const uasset_wp_actor_descriptor* descriptor,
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

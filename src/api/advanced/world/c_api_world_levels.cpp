// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_levels.h>

#include <array>
#include <cstring>
#include <new>
#include <optional>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_actor_native.h"
#include "world/world_native_decode.h"
#include "world/world_partition_naming.h"
#include "world/world_prefix_layout.h"

struct uasset_world_native {
    std::int32_t persistent_level = 0;
    std::int32_t current_level = 0;
    std::uint32_t archive_mode = 0U;
    std::uint32_t flags = 0U;
    std::uint64_t native_end_offset = 0U;
    std::vector<std::int32_t> levels;
    std::vector<std::int32_t> extra_referenced_objects;
    std::vector<std::int32_t> streaming_levels;
    std::string url;
};

struct uasset_actor_component_native {
    uasset_actor_component_native_info info{};
    std::vector<libuasset::SimpleMemberReference> entries;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-levels";
constexpr std::uint32_t GModeLoadingSaving = 0U;
constexpr std::uint32_t GModeNonLoading = 1U;
constexpr std::uint32_t GModeLegacyEditorViews = 2U;

} // namespace

uasset_status uasset_package_decode_actor_native(const uasset_package* package,
                                                 uint32_t export_index, uint32_t flags,
                                                 uasset_actor_native_info* out_info,
                                                 uasset_string* out_actor_label,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_actor_label == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, info and label output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::ActorNativeDecoded> decoded =
                libuasset::decode_actor_native(package->package, export_index, flags);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_actor_native_info result{};
            result.struct_size = sizeof(result);
            result.flags = flags;
            result.pre_super_owned_component_count =
                static_cast<uint32_t>(decoded->pre_super_owned_components.size());
            result.has_pre_super_owned_components =
                decoded->has_pre_super_owned_components ? 1U : 0U;
            result.has_cooked_label = decoded->has_cooked_label ? 1U : 0U;
            result.is_cooked = decoded->is_cooked ? 1U : 0U;
            result.has_actor_instance_guid = decoded->has_actor_instance_guid ? 1U : 0U;
            for (std::size_t index = 0U; index < 8U; ++index) {
                result.actor_instance_guid_words[index] = decoded->actor_instance_guid_words[index];
            }
            result.opaque_tail_size = static_cast<uint32_t>(decoded->opaque_tail.size());
            const uasset_status transfer =
                make_uasset_string(decoded->actor_label, out_actor_label, error);
            if (transfer != UASSET_OK) {
                return transfer;
            }
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected AActor native decode failure");
}

uasset_status uasset_actor_native_get_pre_super_owned_component(const uasset_package* package,
                                                                uint32_t export_index,
                                                                uint32_t flags, uint32_t index,
                                                                int32_t* out_ref,
                                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_ref == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::ActorNativeDecoded> decoded =
                libuasset::decode_actor_native(package->package, export_index, flags);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (index >= decoded->pre_super_owned_components.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Component index is out of range", GSection);
            }
            *out_ref = decoded->pre_super_owned_components[index];
            return UASSET_OK;
        },
        GSection, "Unexpected AActor native component read failure");
}

uasset_status uasset_package_encode_actor_native(const uasset_package* package,
                                                 const uasset_actor_native_encode_info* info,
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
            if (info->struct_size != sizeof(uasset_actor_native_encode_info)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid uasset_actor_native_encode_info struct_size",
                                    GSection);
            }
            if ((info->super_bytes == nullptr && info->super_size != 0U) ||
                (info->pre_super_owned_component_refs == nullptr &&
                 info->pre_super_owned_component_count != 0U) ||
                (info->opaque_tail == nullptr && info->opaque_tail_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid AActor native encode arrays", GSection);
            }
            libuasset::FString label;
            const libuasset::Status converted =
                libuasset::c_api_detail::copy_public_fstring(info->actor_label, label, GSection,
                                                             nullptr) == UASSET_OK
                    ? libuasset::Status{}
                    : libuasset::Status(std::unexpected(
                          libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                "Invalid AActor ActorLabel FString", GSection)));
            if (!converted) {
                return set_error(error, converted.error());
            }
            libuasset::ActorNativeEncodeInput input;
            input.flags = info->flags;
            input.super_bytes =
                info->super_size == 0U
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(info->super_bytes, info->super_size);
            input.pre_super_owned_components =
                info->pre_super_owned_component_count == 0U
                    ? std::span<const std::int32_t>()
                    : std::span<const std::int32_t>(info->pre_super_owned_component_refs,
                                                    info->pre_super_owned_component_count);
            input.has_cooked_label = info->has_cooked_label != 0U;
            input.is_cooked = info->is_cooked != 0U;
            input.actor_label = &label;
            input.has_actor_instance_guid = info->has_actor_instance_guid != 0U;
            for (std::size_t index = 0U; index < 8U; ++index) {
                input.actor_instance_guid_words[index] = info->actor_instance_guid_words[index];
            }
            input.opaque_tail =
                info->opaque_tail_size == 0U
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(info->opaque_tail, info->opaque_tail_size);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_actor_native(package->package, input);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return libuasset::c_api_detail::publish_uasset_bytes(
                *encoded, out_data, out_size, "Output allocation failed", GSection, error);
        },
        GSection, "Unexpected AActor native encode failure");
}

uasset_status uasset_package_decode_actor_component_native(const uasset_package* package,
                                                           uint32_t export_index, uint32_t flags,
                                                           uasset_actor_component_native** out,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::ComponentNativeDecoded> decoded =
                libuasset::decode_actor_component_native(package->package, export_index, flags);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_actor_component_native> handle;
            try {
                handle = std::make_unique<uasset_actor_component_native>();
            } catch (...) {
                return tagged_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
            }
            handle->info.struct_size = sizeof(handle->info);
            handle->info.flags = flags;
            handle->info.ucs_modified_property_count =
                static_cast<uint32_t>(decoded->ucs_modified_properties.size());
            handle->info.has_ucs_modified_properties =
                decoded->has_ucs_modified_properties ? 1U : 0U;
            handle->info.opaque_tail_size = static_cast<uint32_t>(decoded->opaque_tail.size());
            handle->entries = decoded->ucs_modified_properties;
            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected UActorComponent native decode failure");
}

uasset_status uasset_actor_component_native_get_info(const uasset_actor_component_native* native,
                                                     uasset_actor_component_native_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            *out = native->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected UActorComponent native info read failure");
}

uasset_status uasset_actor_component_native_get_ucs_modified_property(
    const uasset_actor_component_native* native, uint32_t index, int32_t* out_member_parent,
    uasset_name_ref* out_member_name, uint32_t out_member_guid_words[4], uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_member_parent == nullptr || out_member_name == nullptr ||
                out_member_guid_words == nullptr || index >= native->entries.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and outputs are required", GSection);
            }
            const libuasset::SimpleMemberReference& entry = native->entries[index];
            *out_member_parent = entry.member_parent;
            out_member_name->index = entry.member_name.index;
            out_member_name->number = entry.member_name.number;
            for (std::size_t word = 0U; word < 4U; ++word) {
                out_member_guid_words[word] = entry.member_guid_words[word];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected UActorComponent UCS entry read failure");
}

void uasset_actor_component_native_release(uasset_actor_component_native* native) {
    delete native;
}

uasset_status uasset_package_decode_world_settings_native(const uasset_package* package,
                                                          uint32_t export_index,
                                                          uasset_world_settings_native_info* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::WorldSettingsNativeDecoded> decoded =
                libuasset::decode_world_settings_native(package->package, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_world_settings_native_info result{};
            result.struct_size = sizeof(result);
            result.native_size = static_cast<uint32_t>(decoded->native_size);
            result.has_release_version = decoded->has_release_version ? 1U : 0U;
            result.has_enterprise_version = decoded->has_enterprise_version ? 1U : 0U;
            result.has_world_setting_version = decoded->has_world_setting_version ? 1U : 0U;
            result.fixup_convert_hlod_screen_size =
                decoded->fixup_convert_hlod_screen_size ? 1U : 0U;
            result.fixup_bookmark_extensibility = decoded->fixup_bookmark_extensibility ? 1U : 0U;
            result.fixup_deprecated_hierarchical_lod =
                decoded->fixup_deprecated_hierarchical_lod ? 1U : 0U;
            result.release_version = decoded->release_version;
            result.enterprise_version = decoded->enterprise_version;
            result.world_setting_version = decoded->world_setting_version;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected AWorldSettings native decode failure");
}

uasset_status uasset_package_encode_world_settings_native(const uasset_package* package,
                                                          uint8_t** out_data, size_t* out_size,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_world_settings_native(package->package);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return libuasset::c_api_detail::publish_uasset_bytes(
                *encoded, out_data, out_size, "Output allocation failed", GSection, error);
        },
        GSection, "Unexpected AWorldSettings native encode failure");
}

uasset_status uasset_package_decode_world_native_ex(const uasset_package* package,
                                                    uint32_t export_index, uint32_t archive_mode,
                                                    uint32_t flags, uasset_world_native** out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            if (archive_mode == GModeLegacyEditorViews) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Legacy UWorld EditorViews layout is not specified", GSection);
            }
            if (archive_mode != GModeLoadingSaving && archive_mode != GModeNonLoading) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Archive mode value is invalid", GSection);
            }
            if ((flags & ~libuasset::world_prefix_layout::GWorldNativeFlagKnownFlags) != 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "UWorld native flag bits are invalid", GSection);
            }
            const libuasset::Status world =
                libuasset::require_world_export(package->package, export_index);
            if (!world) {
                return set_error(error, world.error());
            }
            const libuasset::ValueResult<libuasset::WorldNativePrefixDecoded> decoded =
                libuasset::decode_world_native_prefix(package->package, export_index, archive_mode,
                                                      flags);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            // Transfer the decoded state into a fresh ABI handle; no failure path
            // may occur after allocation so the handle can never leak.
            std::unique_ptr<uasset_world_native> handle_owner;
            try {
                handle_owner = std::make_unique<uasset_world_native>();
            } catch (...) {
                return tagged_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
            }
            uasset_world_native* handle = handle_owner.get();
            handle->persistent_level = decoded->persistent_level;
            handle->current_level = decoded->current_level;
            handle->archive_mode = archive_mode;
            handle->flags = flags;
            handle->native_end_offset = decoded->native_end_offset;
            handle->levels = std::move(decoded->levels);
            handle->extra_referenced_objects = std::move(decoded->extra_referenced_objects);
            handle->streaming_levels = std::move(decoded->streaming_levels);
            handle->url = std::move(decoded->url);
            *out = handle_owner.release();
            return UASSET_OK;
        },
        GSection, "Unexpected world native decode failure");
}

uasset_status uasset_package_decode_world_native(const uasset_package* package,
                                                 uint32_t export_index, uint32_t archive_mode,
                                                 uasset_world_native** out, uasset_error* error) {
    return uasset_package_decode_world_native_ex(package, export_index, archive_mode, 0U, out,
                                                 error);
}

uint32_t uasset_world_native_extra_referenced_object_count(const uasset_world_native* native) {
    return native == nullptr ? 0U : static_cast<uint32_t>(native->extra_referenced_objects.size());
}

uasset_status uasset_world_native_get_extra_referenced_object(const uasset_world_native* native,
                                                              uint32_t index, int32_t* out_ref,
                                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_ref == nullptr ||
                index >= native->extra_referenced_objects.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            *out_ref = native->extra_referenced_objects[index];
            return UASSET_OK;
        },
        GSection, "Unexpected world extra referenced object read failure");
}

uint32_t uasset_world_native_streaming_level_count(const uasset_world_native* native) {
    return native == nullptr ? 0U : static_cast<uint32_t>(native->streaming_levels.size());
}

uasset_status uasset_world_native_get_streaming_level(const uasset_world_native* native,
                                                      uint32_t index, int32_t* out_ref,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_ref == nullptr ||
                index >= native->streaming_levels.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            *out_ref = native->streaming_levels[index];
            return UASSET_OK;
        },
        GSection, "Unexpected world streaming level read failure");
}

int32_t uasset_world_native_persistent_level(const uasset_world_native* native) {
    return native == nullptr ? 0 : native->persistent_level;
}

uint32_t uasset_world_native_level_count(const uasset_world_native* native) {
    return native == nullptr ? 0U : static_cast<uint32_t>(native->levels.size());
}

uasset_status uasset_world_native_get_level_ref(const uasset_world_native* native, uint32_t index,
                                                int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_ref == nullptr || index >= native->levels.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            *out_ref = native->levels[index];
            return UASSET_OK;
        },
        GSection, "Unexpected world level reference read failure");
}

int32_t uasset_world_native_current_level(const uasset_world_native* native) {
    return native == nullptr ? 0 : native->current_level;
}

uasset_status uasset_world_native_get_url(const uasset_world_native* native, uasset_string* out_url,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_url == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            return make_uasset_string(native->url, out_url, error);
        },
        GSection, "Unexpected world URL read failure");
}

uint64_t uasset_world_native_native_end_offset(const uasset_world_native* native) {
    return native == nullptr ? 0U : native->native_end_offset;
}

void uasset_world_native_release(uasset_world_native* native) {
    delete native;
}

uasset_status uasset_level_native_actors_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint8_t legacy_trans_array,
                                                uasset_level_actors_info* out, size_t* out_consumed,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (legacy_trans_array != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Legacy ULevel TTransArray form is not decoded", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const libuasset::ValueResult<libuasset::LevelActorsDecode> decoded =
                libuasset::decode_level_actors(swapped != 0U, bytes);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_level_actors_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.actor_count = decoded->actor_count;
            result.actors_offset = decoded->actors_offset;
            *out = result;
            *out_consumed = static_cast<size_t>(decoded->consumed);
            return UASSET_OK;
        },
        GSection, "Unexpected ULevel actors decode failure");
}

uasset_status uasset_level_native_actor_ref(const uint8_t* data, size_t size, uint8_t swapped,
                                            uint32_t index, int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_ref == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const libuasset::ValueResult<std::int32_t> ref = libuasset::read_level_actor_ref(
                std::span<const std::uint8_t>(data, size), swapped != 0U, index);
            if (!ref) {
                return set_error(error, ref.error());
            }
            *out_ref = *ref;
            return UASSET_OK;
        },
        GSection, "Unexpected actor reference read failure");
}

uasset_status uasset_actor_instance_guid_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint32_t* out_guid_words, size_t* out_consumed,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_guid_words == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<std::array<std::uint32_t, 8>> words =
                libuasset::decode_actor_instance_guid(swapped != 0U,
                                                      std::span<const std::uint8_t>(data, size));
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            *out_consumed = 32U;
            return UASSET_OK;
        },
        GSection, "Unexpected actor instance GUID decode failure");
}

uasset_status uasset_level_instance_actor_guid_decode(uint8_t swapped, const uint8_t* data,
                                                      size_t size, uint32_t* out_guid_words,
                                                      size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_guid_words == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<std::array<std::uint32_t, 4>> words =
                libuasset::decode_level_instance_actor_guid(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!words) {
                return set_error(error, words.error());
            }
            for (std::size_t index = 0U; index < words->size(); ++index) {
                out_guid_words[index] = (*words)[index];
            }
            *out_consumed = 16U;
            return UASSET_OK;
        },
        GSection, "Unexpected level instance GUID decode failure");
}

uasset_status uasset_level_instance_id_hash(const uint8_t* container_id, size_t container_size,
                                            const uint8_t* actor_fname_bytes,
                                            size_t actor_fname_size, uint64_t* out_hash,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container_id == nullptr || out_hash == nullptr ||
                (actor_fname_bytes == nullptr && actor_fname_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container bytes and output are required", GSection);
            }
            const std::span<const std::uint8_t> container(container_id, container_size);
            const std::span<const std::uint8_t> name =
                actor_fname_bytes == nullptr
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(actor_fname_bytes, actor_fname_size);
            *out_hash = libuasset::level_instance_id_hash(container, name);
            return UASSET_OK;
        },
        GSection, "Unexpected level instance hash failure");
}

uasset_status uasset_package_get_world_setting_custom_version(const uasset_package* package,
                                                              uint8_t* out_found,
                                                              int32_t* out_version,
                                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_found == nullptr || out_version == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const std::optional<std::int32_t> stored =
                package->package.summary.custom_versions.version(
                    libuasset::kWorldSettingVersionKey);
            *out_found = stored.has_value() ? 1U : 0U;
            *out_version = stored.value_or(0);
            return UASSET_OK;
        },
        GSection, "Unexpected world settings custom version lookup failure");
}

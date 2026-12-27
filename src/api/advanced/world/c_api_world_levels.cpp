// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_levels.h>

#include <array>
#include <cstring>
#include <new>
#include <optional>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_native_decode.h"
#include "world/world_partition_naming.h"

struct uasset_world_native {
    std::int32_t persistent_level = 0;
    std::int32_t current_level = 0;
    std::uint32_t archive_mode = 0U;
    std::uint64_t native_end_offset = 0U;
    std::vector<std::int32_t> levels;
    std::string url;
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

uasset_status uasset_package_decode_world_native(const uasset_package* package,
                                                 uint32_t export_index, uint32_t archive_mode,
                                                 uasset_world_native** out, uasset_error* error) {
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
            const libuasset::Status world =
                libuasset::require_world_export(package->package, export_index);
            if (!world) {
                return set_error(error, world.error());
            }
            const libuasset::ValueResult<libuasset::WorldNativePrefixDecoded> decoded =
                libuasset::decode_world_native_prefix(package->package, export_index, archive_mode);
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
            handle->native_end_offset = decoded->native_end_offset;
            handle->levels = std::move(decoded->levels);
            handle->url = std::move(decoded->url);
            *out = handle_owner.release();
            return UASSET_OK;
        },
        GSection, "Unexpected world native decode failure");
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

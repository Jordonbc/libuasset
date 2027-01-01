// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset {

/** Native AActor archive branch flags. */
inline constexpr std::uint32_t GActorNativeFlagPieDuplicate = 0x1U;
inline constexpr std::uint32_t GActorNativeFlagCookedSave = 0x2U;
inline constexpr std::uint32_t GActorNativeFlagCookedLoad = 0x4U;
inline constexpr std::uint32_t GActorNativeFlagMigratingRemoteObjects = 0x8U;
inline constexpr std::uint32_t GActorNativeFlagPersistentArchive = 0x10U;
inline constexpr std::uint32_t GActorNativeFlagKnownFlags = 0x1FU;

/** Decoded AActor native sequence after UObject Super (plus optional pre-Super block). */
struct ActorNativeDecoded {
    bool has_pre_super_owned_components = false;
    std::vector<std::int32_t> pre_super_owned_components;
    bool has_cooked_label = false;
    bool is_cooked = false;
    std::string actor_label;
    bool has_actor_instance_guid = false;
    std::array<std::uint32_t, 8> actor_instance_guid_words{};
    std::vector<std::uint8_t> opaque_tail;
};

/** Structured AActor native encode input. */
struct ActorNativeEncodeInput {
    std::uint32_t flags = 0U;
    std::span<const std::uint8_t> super_bytes;
    std::span<const std::int32_t> pre_super_owned_components;
    bool has_cooked_label = false;
    bool is_cooked = false;
    const FString* actor_label = nullptr;
    bool has_actor_instance_guid = false;
    std::array<std::uint32_t, 8> actor_instance_guid_words{};
    std::span<const std::uint8_t> opaque_tail;
};

/** Decodes the AActor native layout from one Actor export. */
ValueResult<ActorNativeDecoded>
decode_actor_native(const Package& package, std::uint32_t export_index, std::uint32_t flags = 0U);

/** Encodes the AActor native layout and concatenates caller-supplied Super bytes. */
ValueResult<std::vector<std::uint8_t>> encode_actor_native(const Package& package,
                                                           const ActorNativeEncodeInput& input);

/** Native UActorComponent archive flags. */
inline constexpr std::uint32_t GComponentNativeFlagMigratingRemoteObjects = 0x1U;
inline constexpr std::uint32_t GComponentNativeFlagKnownFlags = 0x1U;

/** One FSimpleMemberReference (28 bytes). */
struct SimpleMemberReference {
    std::int32_t member_parent = 0;
    NameRef member_name{};
    std::array<std::uint32_t, 4> member_guid_words{};
};

/** Decoded UActorComponent native sequence after UObject Super. */
struct ComponentNativeDecoded {
    bool has_ucs_modified_properties = false;
    std::vector<SimpleMemberReference> ucs_modified_properties;
    std::vector<std::uint8_t> opaque_tail;
};

/** Structured UActorComponent native encode input. */
struct ComponentNativeEncodeInput {
    std::uint32_t flags = 0U;
    std::span<const std::uint8_t> super_bytes;
    bool has_ucs_modified_properties = false;
    std::span<const SimpleMemberReference> ucs_modified_properties;
    std::span<const std::uint8_t> opaque_tail;
};

/** Decodes the UActorComponent native layout from one Component export. */
ValueResult<ComponentNativeDecoded> decode_actor_component_native(const Package& package,
                                                                  std::uint32_t export_index,
                                                                  std::uint32_t flags = 0U);

/** Encodes the UActorComponent native layout and concatenates Super bytes. */
ValueResult<std::vector<std::uint8_t>>
encode_actor_component_native(const Package& package, const ComponentNativeEncodeInput& input);

/** Decoded AWorldSettings fixup-only native boundary and version gates. */
struct WorldSettingsNativeDecoded {
    std::uint64_t native_size = 0U;
    bool has_release_version = false;
    std::int32_t release_version = 0;
    bool has_enterprise_version = false;
    std::int32_t enterprise_version = 0;
    bool has_world_setting_version = false;
    std::int32_t world_setting_version = 0;
    bool fixup_convert_hlod_screen_size = false;
    bool fixup_bookmark_extensibility = false;
    bool fixup_deprecated_hierarchical_lod = false;
    bool fixup_override_gravity_flag = false;
};

/** Decodes AWorldSettings native bytes (must be empty after Super/lazy marker). */
ValueResult<WorldSettingsNativeDecoded> decode_world_settings_native(const Package& package,
                                                                     std::uint32_t export_index);

/** Encodes AWorldSettings native bytes (always zero native field bytes). */
ValueResult<std::vector<std::uint8_t>> encode_world_settings_native(const Package& package);

} // namespace libuasset

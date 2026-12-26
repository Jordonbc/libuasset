#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/world/world_partition_descriptor.h>

namespace libuasset {

/** FUE5MainStreamObjectVersion thresholds used by actor descriptor decoding. */
constexpr std::int32_t GUe5MainDataLayersGate = 8;
constexpr std::int32_t GUe5MainActorLabelGate = 22;
constexpr std::int32_t GUe5MainArchivePersistentGate = 23;
constexpr std::int32_t GUe5MainHlodInfoGate = 27;
constexpr std::int32_t GUe5MainRemoveBoundsRelevantGate = 75;
constexpr std::int32_t GUe5MainActorAndClassPathsGate = 88;

/** One decoded component descriptor init entry. */
struct WpComponentInit {
    NameRef type_package;
    NameRef type_asset;
    NameRef name;
};

/** Opaque-handle backing state for decoded actor descriptors. */
struct WpActorDescriptorState {
    uasset_wp_actor_descriptor_info info{};
    std::vector<std::array<std::uint32_t, 4>> references;
    std::vector<std::array<std::uint32_t, 4>> editor_only_references;
    std::vector<NameRef> tags;
    std::vector<NameRef> deprecated_layers;
    std::vector<NameRef> data_layers;
    std::vector<WpComponentInit> components;
    std::array<std::string, 3> soft_path_subpaths;
    std::string tail_reason;
    std::vector<std::uint8_t> opaque_tail;
};

/**
 * Decodes a World Partition actor descriptor payload.
 *
 * @param package Package supplying byte order and name validation.
 * @param data Descriptor payload bytes.
 * @param versions Explicit logical gate values.
 * @return Decoded state or structural error.
 */
ValueResult<WpActorDescriptorState>
decode_wp_actor_descriptor(const Package& package, std::span<const std::uint8_t> data,
                           const uasset_world_partition_versions& versions);

} // namespace libuasset

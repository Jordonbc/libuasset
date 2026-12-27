// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "world/world_partition_descriptor.h"

/** Shared backing state for the opaque ActorMetaData C handle. */
struct uasset_actor_metadata {
    std::vector<libuasset::ActorMetaDataVersion> versions;
    std::vector<std::uint8_t> descriptor;
};

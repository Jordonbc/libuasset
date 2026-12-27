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
#include "world/world_partition_descriptor.h"

namespace libuasset {

/** Encodes one ULevel native Actors reference array (count then refs). */
ValueResult<std::vector<std::uint8_t>>
encode_level_native_actors(bool swapped, std::span<const std::int32_t> actor_refs);

/** Encodes FActorInstanceGuid as two consecutive FGuids (eight words). */
ValueResult<std::vector<std::uint8_t>>
encode_actor_instance_guid(bool swapped, std::span<const std::uint32_t, 8> words);

/** Encodes ALevelInstance::LevelInstanceActorGuid as one FGuid (four words). */
ValueResult<std::vector<std::uint8_t>>
encode_level_instance_actor_guid(bool swapped, std::span<const std::uint32_t, 4> words);

/** Encodes a DataLayers flag plus NameRef array (count, then index/number pairs). */
ValueResult<std::vector<std::uint8_t>> encode_wp_data_layer_names(bool swapped, bool flag,
                                                                  std::span<const NameRef> names);

/** Encodes ActorMetaData custom-version container plus descriptor as Base64. */
ValueResult<std::string>
encode_actor_metadata_base64(std::span<const std::uint8_t> descriptor,
                             std::span<const ActorMetaDataVersion> versions);

} // namespace libuasset

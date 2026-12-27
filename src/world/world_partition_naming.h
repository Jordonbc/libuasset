// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/error.h"

namespace libuasset {

/** Actor packaging scheme values matching the public C ABI. */
enum class OfpaPackagingScheme : std::uint32_t {
    original = 0U,
    reduced = 1U,
};

/**
 * Derives the 25-character Base36 key for an actor path.
 *
 * @param actor_path Canonical actor path UTF-8 text.
 * @return Base36 key or error.
 */
ValueResult<std::string> ofpa_actor_key_base36(std::string_view actor_path);

/**
 * Derives the raw FGuid words for an actor path before Base36 formatting.
 *
 * Lowercases ASCII letters, serializes the path as a UTF-16 FString including
 * its trailing NUL, hashes the bytes with MD5, and reads words A..D in
 * little-endian order from the raw digest.
 *
 * @param actor_path Canonical actor path UTF-8 text.
 * @return Four FGuid words in A, B, C, D order or error.
 */
ValueResult<std::array<std::uint32_t, 4>> ofpa_actor_path_guid(std::string_view actor_path);

/**
 * Formats four FGuid words as the 25-character uppercase Base36 GUID key.
 *
 * @param words Four FGuid words in A, B, C, D order.
 * @return Zero-padded 25-character Base36 text.
 */
std::string world_partition_guid_base36(const std::uint32_t* words);

/**
 * Serializes a string as a lowercased UTF-16 FString for hashing.
 *
 * Emits the negative int32 code-unit count including the trailing NUL and
 * UTF-16LE code units. ASCII letters are folded to lowercase.
 *
 * @param text UTF-8 text.
 * @return Serialized bytes or error for invalid UTF-8.
 */
ValueResult<std::string> serialize_lower_wide_fstring(std::string_view text);

/**
 * Formats an external actor/object package path from components.
 */
ValueResult<std::string> ofpa_actor_package_path(std::string_view actor_path,
                                                 std::string_view mount_point,
                                                 std::string_view package_path,
                                                 std::string_view short_name,
                                                 OfpaPackagingScheme scheme, bool external_objects);

/**
 * Infers packaging scheme from a base filename length.
 */
ValueResult<std::uint32_t> ofpa_infer_scheme(std::string_view base_filename);

/**
 * Formats a spatial-hash cell name.
 */
std::string format_spatial_cell_name(std::string_view world_short_name, std::string_view grid_name,
                                     std::int64_t x, std::int64_t y, std::int64_t z,
                                     bool has_data_layer_hash, std::uint32_t data_layer_hash,
                                     bool has_content_bundle_hash,
                                     std::uint32_t content_bundle_hash);

/**
 * Derives a spatial-hash cell GUID words A, B, C, D.
 */
ValueResult<std::array<std::uint32_t, 4>>
spatial_cell_guid(std::string_view grid_name, std::int64_t x, std::int64_t y, std::int64_t z,
                  std::uint32_t data_layer_id, std::uint32_t content_bundle_hash,
                  std::int32_t cell_size);

/**
 * Computes CityHash64 over FGuid serialized words.
 */
std::uint64_t guid_cityhash64(const std::uint32_t* words) noexcept;

/**
 * Computes FLevelInstanceID hash from container bytes and actor FName bytes.
 */
std::uint64_t level_instance_id_hash(std::span<const std::uint8_t> container_id,
                                     std::span<const std::uint8_t> actor_fname_bytes);

/**
 * Applies the FLevelInstanceID hash policy including the game-world package
 * short-name seed variant.
 */
std::uint64_t level_instance_id_hash_policy(std::span<const std::uint8_t> container_id,
                                            std::span<const std::uint8_t> actor_fname_bytes,
                                            std::span<const std::uint8_t> package_short_name_bytes,
                                            bool is_game_world);

} // namespace libuasset

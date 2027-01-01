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
 * Emits the positive int32 code-unit count including the trailing NUL and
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
 * Computes GetTypeHash(FGuid): low 32 bits of CityHash64 over 16 GUID bytes.
 *
 * @param words Four FGuid words in A, B, C, D order.
 * @return 32-bit content-bundle hash; zero for an invalid (all-zero) GUID.
 */
std::uint32_t guid_type_hash(const std::uint32_t* words) noexcept;

/**
 * Computes CityHash64 over FGuid serialized words.
 */
std::uint64_t guid_cityhash64(const std::uint32_t* words) noexcept;

/**
 * Builds a runtime hash-set cell GUID per spec 20.1 section 1.5.
 *
 * MD5 over CellNameID FString, uint32 data-layer hash and FGuid content
 * bundle; then MD5 over that digest, Name FString, int32 HLOD index and
 * int32 cell size.
 */
ValueResult<std::array<std::uint32_t, 4>>
runtime_hash_set_cell_guid(std::string_view cell_name_id, std::uint32_t data_layer_id,
                           const std::uint32_t content_bundle_words[4],
                           std::string_view partition_name, std::int32_t hlod_index,
                           std::int32_t cell_size);

/**
 * Builds a content-bundle external actor package path.
 *
 * `<external_actors_root>/ContentBundle/<guid>/<relative_path>/<split>`, where
 * the trailing split is the actor key split for the persisted scheme.
 */
ValueResult<std::string> ofpa_content_bundle_actor_path(std::string_view external_actors_root,
                                                        std::string_view container_guid_text,
                                                        std::string_view relative_path,
                                                        std::string_view actor_path,
                                                        OfpaPackagingScheme scheme);

/**
 * Builds an external-data-layer (EDL) actor package path.
 *
 * `<external_actors_root>/EDL/<guid>/<object_path_root>/<relative_path>/<split>`.
 */
ValueResult<std::string>
ofpa_edl_actor_path(std::string_view external_actors_root, std::string_view edl_guid_text,
                    std::string_view object_path_root, std::string_view relative_path,
                    std::string_view actor_path, OfpaPackagingScheme scheme);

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

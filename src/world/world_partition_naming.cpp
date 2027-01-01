// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_naming.h"

#include <algorithm>
#include <bit>
#include <limits>

#include "core/ascii_case.h"
#include "core/cityhash64.h"
#include "core/md5.h"
#include "format/binary_types.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-partition";
constexpr std::size_t GBase36Digits = 25U;
constexpr std::uint32_t GBase36 = 36U;
constexpr std::uint32_t GUint32Mask = 0xFFFFFFFFU;
constexpr unsigned GShift32 = 32U;
constexpr unsigned GByteBits = 8U;
constexpr std::size_t GOriginalFilenameLength = 21U;
constexpr std::size_t GReducedFilenameLength = 22U;
constexpr char GBase36Alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr char GHexDigits[] = "0123456789ABCDEF";
/** Largest UTF-16 code unit that also fits one ASCII byte. */
constexpr char16_t GMaxAsciiCodeUnit = 0x7FU;

/** Appends a little-endian 32-bit integer. */
void append_le32(std::string& out, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<char>((value >> (index * GByteBits)) & 0xFFU));
    }
}

/** Appends a little-endian signed 64-bit integer. */
void append_le64(std::string& out, std::uint64_t value) {
    for (std::size_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<char>((value >> (index * GByteBits)) & 0xFFU));
    }
}

/** Reads a little-endian 32-bit integer from digest bytes. */
std::uint32_t read_le32(const std::uint8_t* bytes) noexcept {
    std::uint32_t value = 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        value |= static_cast<std::uint32_t>(bytes[index]) << (index * GByteBits);
    }
    return value;
}

/** Converts UTF-8 to ASCII-lowercased UTF-16 code units. */
ValueResult<std::u16string> lower_wide_units(std::string_view text) {
    ValueResult<std::u16string> converted = utf8_to_utf16(text);
    if (!converted) {
        return std::unexpected(converted.error());
    }
    for (char16_t& unit : *converted) {
        if (unit <= GMaxAsciiCodeUnit) {
            unit = static_cast<char16_t>(ascii_lower(static_cast<char>(unit)));
        }
    }
    return converted;
}

/** Serializes UTF-16 code units as a positive-length FString including NUL. */
std::string serialize_wide_units(const std::u16string& units) {
    if (units.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return {};
    }
    std::string bytes;
    append_le32(bytes, static_cast<std::uint32_t>(units.size() + 1U));
    for (const char16_t unit : units) {
        bytes.push_back(static_cast<char>(unit & 0xFFU));
        bytes.push_back(static_cast<char>((unit >> GByteBits) & 0xFFU));
    }
    bytes.push_back('\0');
    bytes.push_back('\0');
    return bytes;
}

/** Formats one unsigned 128-bit value as zero-padded base36. */
std::string format_base36(std::uint64_t hi, std::uint64_t lo) {
    std::string digits;
    digits.reserve(GBase36Digits);
    if (hi == 0U && lo == 0U) {
        digits.push_back('0');
    }
    while (hi != 0U || lo != 0U) {
        std::uint64_t quotient_hi = 0U;
        std::uint64_t quotient_lo = 0U;
        std::uint64_t remainder = 0U;
        // Divide the 128-bit value by 36 from the most significant 32-bit limb.
        std::uint64_t current = hi;
        quotient_hi = current / GBase36;
        remainder = current % GBase36;
        current = (remainder << GShift32) | (lo >> GShift32);
        const std::uint64_t mid = current / GBase36;
        remainder = current % GBase36;
        quotient_lo = (mid << GShift32);
        current = (remainder << GShift32) | (lo & GUint32Mask);
        const std::uint64_t low = current / GBase36;
        remainder = current % GBase36;
        quotient_lo |= low;
        digits.push_back(GBase36Alphabet[remainder]);
        hi = quotient_hi;
        lo = quotient_lo;
    }
    std::reverse(digits.begin(), digits.end());
    if (digits.size() < GBase36Digits) {
        digits.insert(digits.begin(), GBase36Digits - digits.size(), '0');
    }
    return digits;
}

/** Formats a 32-bit value as uppercase hexadecimal without prefix. */
std::string upper_hex32(std::uint32_t value) {
    std::string text;
    bool started = false;
    for (int shift = 28; shift >= 0; shift -= 4) {
        const std::uint32_t nibble = (value >> static_cast<unsigned>(shift)) & 0xFU;
        if (nibble != 0U || started || shift == 0) {
            text.push_back(GHexDigits[nibble]);
            started = true;
        }
    }
    return text;
}

} // namespace

ValueResult<std::string> serialize_lower_wide_fstring(std::string_view text) {
    ValueResult<std::u16string> units = lower_wide_units(text);
    if (!units) {
        return std::unexpected(units.error());
    }
    std::string bytes = serialize_wide_units(*units);
    if (bytes.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Lowercased wide string length exceeds the positive FString length range", GSection));
    }
    return bytes;
}

ValueResult<std::array<std::uint32_t, 4>> ofpa_actor_path_guid(std::string_view actor_path) {
    ValueResult<std::string> serialized = serialize_lower_wide_fstring(actor_path);
    if (!serialized) {
        return std::unexpected(serialized.error());
    }
    const std::span<const std::uint8_t> bytes(
        reinterpret_cast<const std::uint8_t*>(serialized->data()), serialized->size());
    const std::array<std::uint8_t, 16> digest = md5_digest(bytes);
    return std::array<std::uint32_t, 4>{read_le32(digest.data()), read_le32(digest.data() + 4U),
                                        read_le32(digest.data() + 8U),
                                        read_le32(digest.data() + 12U)};
}

std::string world_partition_guid_base36(const std::uint32_t* words) {
    const std::uint64_t hi = (static_cast<std::uint64_t>(words[0]) << GShift32) | words[1];
    const std::uint64_t lo = (static_cast<std::uint64_t>(words[2]) << GShift32) | words[3];
    return format_base36(hi, lo);
}

ValueResult<std::string> ofpa_actor_key_base36(std::string_view actor_path) {
    ValueResult<std::array<std::uint32_t, 4>> words = ofpa_actor_path_guid(actor_path);
    if (!words) {
        return std::unexpected(words.error());
    }
    return world_partition_guid_base36(words->data());
}

ValueResult<std::string>
ofpa_actor_package_path(std::string_view actor_path, std::string_view mount_point,
                        std::string_view package_path, std::string_view short_name,
                        OfpaPackagingScheme scheme, bool external_objects) {
    if (actor_path.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Actor path is empty", GSection));
    }
    if (mount_point.empty() || short_name.empty()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mount point and short name are required", GSection));
    }
    if (external_objects && scheme != OfpaPackagingScheme::reduced) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "External object packages require the Reduced scheme",
                                          GSection));
    }
    ValueResult<std::string> key = ofpa_actor_key_base36(actor_path);
    if (!key) {
        return std::unexpected(key.error());
    }
    const std::string_view root_dir =
        external_objects ? "__ExternalObjects__" : "__ExternalActors__";
    std::string path;
    path.append(mount_point);
    path.append(root_dir);
    path.push_back('/');
    path.append(package_path);
    path.append(short_name);
    path.push_back('/');
    if (scheme == OfpaPackagingScheme::original) {
        path.append(key->substr(0U, 2U));
        path.push_back('/');
        path.append(key->substr(2U, 2U));
        path.push_back('/');
        path.append(key->substr(4U));
    } else {
        path.append(key->substr(0U, 1U));
        path.push_back('/');
        path.append(key->substr(1U, 2U));
        path.push_back('/');
        path.append(key->substr(3U));
    }
    return path;
}

ValueResult<std::uint32_t> ofpa_infer_scheme(std::string_view base_filename) {
    if (base_filename.size() == GOriginalFilenameLength) {
        return static_cast<std::uint32_t>(OfpaPackagingScheme::original);
    }
    if (base_filename.size() == GReducedFilenameLength) {
        return static_cast<std::uint32_t>(OfpaPackagingScheme::reduced);
    }
    return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                      "External actor filename length is neither 21 nor 22",
                                      GSection));
}

std::string format_spatial_cell_name(std::string_view world_short_name, std::string_view grid_name,
                                     std::int64_t x, std::int64_t y, std::int64_t z,
                                     bool has_data_layer_hash, std::uint32_t data_layer_hash,
                                     bool has_content_bundle_hash,
                                     std::uint32_t content_bundle_hash) {
    std::string name;
    name.append(world_short_name);
    name.push_back('_');
    name.append(grid_name);
    name.push_back('_');
    name.push_back('L');
    name.append(std::to_string(z));
    name.append("_X");
    name.append(std::to_string(x));
    name.append("_Y");
    name.append(std::to_string(y));
    if (has_data_layer_hash) {
        name.append("_DL");
        name.append(upper_hex32(data_layer_hash));
    }
    if (has_content_bundle_hash) {
        name.append("_CB");
        name.append(upper_hex32(content_bundle_hash));
    }
    return name;
}

ValueResult<std::array<std::uint32_t, 4>>
spatial_cell_guid(std::string_view grid_name, std::int64_t x, std::int64_t y, std::int64_t z,
                  std::uint32_t data_layer_id, std::uint32_t content_bundle_hash,
                  std::int32_t cell_size) {
    ValueResult<std::string> grid = serialize_lower_wide_fstring(grid_name);
    if (!grid) {
        return std::unexpected(grid.error());
    }
    std::string input = *grid;
    append_le64(input, static_cast<std::uint64_t>(x));
    append_le64(input, static_cast<std::uint64_t>(y));
    append_le64(input, static_cast<std::uint64_t>(z));
    append_le32(input, data_layer_id);
    append_le32(input, content_bundle_hash);
    const std::span<const std::uint8_t> first_bytes(
        reinterpret_cast<const std::uint8_t*>(input.data()), input.size());
    const std::array<std::uint8_t, 16> intermediate = md5_digest(first_bytes);
    std::string second_input(reinterpret_cast<const char*>(intermediate.data()),
                             intermediate.size());
    append_le32(second_input, static_cast<std::uint32_t>(cell_size));
    const std::span<const std::uint8_t> second_bytes(
        reinterpret_cast<const std::uint8_t*>(second_input.data()), second_input.size());
    const std::array<std::uint8_t, 16> digest = md5_digest(second_bytes);
    return std::array<std::uint32_t, 4>{read_le32(digest.data()), read_le32(digest.data() + 4U),
                                        read_le32(digest.data() + 8U),
                                        read_le32(digest.data() + 12U)};
}

std::uint32_t guid_type_hash(const std::uint32_t* words) noexcept {
    bool valid = false;
    for (std::size_t index = 0U; index < 4U; ++index) {
        valid = valid || words[index] != 0U;
    }
    if (!valid) {
        return 0U;
    }
    return static_cast<std::uint32_t>(guid_cityhash64(words) & GUint32Mask);
}

ValueResult<std::array<std::uint32_t, 4>>
runtime_hash_set_cell_guid(std::string_view cell_name_id, std::uint32_t data_layer_id,
                           const std::uint32_t content_bundle_words[4],
                           std::string_view partition_name, std::int32_t hlod_index,
                           std::int32_t cell_size) {
    if (content_bundle_words == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Content bundle GUID is required", GSection));
    }
    ValueResult<std::u16string> cell_units = utf8_to_utf16(cell_name_id);
    if (!cell_units) {
        return std::unexpected(cell_units.error());
    }
    std::string input = serialize_wide_units(*cell_units);
    if (input.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Cell name ID length exceeds the positive FString length range", GSection));
    }
    append_le32(input, data_layer_id);
    for (std::size_t index = 0U; index < 4U; ++index) {
        append_le32(input, content_bundle_words[index]);
    }
    const std::span<const std::uint8_t> first_bytes(
        reinterpret_cast<const std::uint8_t*>(input.data()), input.size());
    const std::array<std::uint8_t, 16> intermediate = md5_digest(first_bytes);
    ValueResult<std::u16string> partition_units = utf8_to_utf16(partition_name);
    if (!partition_units) {
        return std::unexpected(partition_units.error());
    }
    const std::string partition = serialize_wide_units(*partition_units);
    if (partition.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Partition name length exceeds the positive FString length range", GSection));
    }
    std::string second_input(reinterpret_cast<const char*>(intermediate.data()),
                             intermediate.size());
    second_input.append(partition);
    append_le32(second_input, static_cast<std::uint32_t>(hlod_index));
    append_le32(second_input, static_cast<std::uint32_t>(cell_size));
    const std::span<const std::uint8_t> second_bytes(
        reinterpret_cast<const std::uint8_t*>(second_input.data()), second_input.size());
    const std::array<std::uint8_t, 16> digest = md5_digest(second_bytes);
    return std::array<std::uint32_t, 4>{read_le32(digest.data()), read_le32(digest.data() + 4U),
                                        read_le32(digest.data() + 8U),
                                        read_le32(digest.data() + 12U)};
}

namespace {

/** Appends the scheme-specific key split after a directory path. */
void append_actor_key_split(std::string& path, const std::string& key, OfpaPackagingScheme scheme) {
    if (scheme == OfpaPackagingScheme::original) {
        path.append(key.substr(0U, 2U));
        path.push_back('/');
        path.append(key.substr(2U, 2U));
        path.push_back('/');
        path.append(key.substr(4U));
    } else {
        path.append(key.substr(0U, 1U));
        path.push_back('/');
        path.append(key.substr(1U, 2U));
        path.push_back('/');
        path.append(key.substr(3U));
    }
}

} // namespace

ValueResult<std::string> ofpa_content_bundle_actor_path(std::string_view external_actors_root,
                                                        std::string_view container_guid_text,
                                                        std::string_view relative_path,
                                                        std::string_view actor_path,
                                                        OfpaPackagingScheme scheme) {
    if (external_actors_root.empty() || container_guid_text.empty() || relative_path.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "External actors root, content bundle GUID and relative path are required", GSection));
    }
    if (actor_path.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Actor path is empty", GSection));
    }
    ValueResult<std::string> key = ofpa_actor_key_base36(actor_path);
    if (!key) {
        return std::unexpected(key.error());
    }
    std::string path(external_actors_root);
    path.append("/ContentBundle/");
    path.append(container_guid_text);
    path.push_back('/');
    path.append(relative_path);
    path.push_back('/');
    append_actor_key_split(path, *key, scheme);
    return path;
}

ValueResult<std::string>
ofpa_edl_actor_path(std::string_view external_actors_root, std::string_view edl_guid_text,
                    std::string_view object_path_root, std::string_view relative_path,
                    std::string_view actor_path, OfpaPackagingScheme scheme) {
    if (external_actors_root.empty() || edl_guid_text.empty() || object_path_root.empty() ||
        relative_path.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "External actors root, EDL GUID, object path root and relative path are required",
            GSection));
    }
    if (actor_path.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Actor path is empty", GSection));
    }
    ValueResult<std::string> key = ofpa_actor_key_base36(actor_path);
    if (!key) {
        return std::unexpected(key.error());
    }
    std::string path(external_actors_root);
    path.append("/EDL/");
    path.append(edl_guid_text);
    path.push_back('/');
    path.append(object_path_root);
    path.push_back('/');
    path.append(relative_path);
    path.push_back('/');
    append_actor_key_split(path, *key, scheme);
    return path;
}

std::uint64_t guid_cityhash64(const std::uint32_t* words) noexcept {
    std::array<std::uint8_t, 16> bytes{};
    for (std::size_t word_index = 0U; word_index < 4U; ++word_index) {
        for (std::size_t byte_index = 0U; byte_index < 4U; ++byte_index) {
            bytes[word_index * 4U + byte_index] =
                static_cast<std::uint8_t>((words[word_index] >> (byte_index * GByteBits)) & 0xFFU);
        }
    }
    return cityhash64_16(bytes);
}

std::uint64_t level_instance_id_hash_policy(std::span<const std::uint8_t> container_id,
                                            std::span<const std::uint8_t> actor_fname_bytes,
                                            std::span<const std::uint8_t> package_short_name_bytes,
                                            bool is_game_world) {
    std::string seed_input;
    if (!actor_fname_bytes.empty()) {
        seed_input.assign(reinterpret_cast<const char*>(actor_fname_bytes.data()),
                          actor_fname_bytes.size());
    }
    if (is_game_world && !package_short_name_bytes.empty()) {
        seed_input.append(reinterpret_cast<const char*>(package_short_name_bytes.data()),
                          package_short_name_bytes.size());
    }
    const std::span<const std::uint8_t> seed_bytes(
        reinterpret_cast<const std::uint8_t*>(seed_input.data()), seed_input.size());
    const std::uint64_t seed = cityhash64(seed_bytes);
    return cityhash64_with_seed(container_id, seed);
}

std::uint64_t level_instance_id_hash(std::span<const std::uint8_t> container_id,
                                     std::span<const std::uint8_t> actor_fname_bytes) {
    return level_instance_id_hash_policy(container_id, actor_fname_bytes, {}, false);
}

} // namespace libuasset

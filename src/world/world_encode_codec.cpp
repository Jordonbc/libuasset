// SPDX-License-Identifier: MPL-2.0

#include "world/world_encode_codec.h"

#include <limits>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "core/base64.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-serialization";
constexpr const char* GEncodeSection = "world-encode";
constexpr std::size_t GWordCount = 4U;
constexpr std::size_t GActorInstanceGuidWords = 8U;
constexpr std::uint32_t GMaxActorMetadataVersions = 1024U;
constexpr std::size_t GActorMetadataEntryBytes = 20U;
constexpr std::size_t GMaxEntries = 1U << 20;

/** Builds a structured world encode error with optional path/limit. */
Error encode_error(ErrorCategory category, std::string message, const char* section,
                   const char* path = nullptr, const char* limit = nullptr) {
    Error error = make_error(category, std::move(message), section);
    if (path != nullptr) {
        error.path = path;
    }
    if (limit != nullptr) {
        error.limit = limit;
    }
    return error;
}

std::size_t bounded_entries() noexcept {
    return bounded_limit(effective_max_entries(ParseLimits{}), GMaxEntries);
}

Status validate_count(std::size_t count, const char* path, const char* section) {
    if (count > bounded_entries() ||
        count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            std::string(path) + " exceeds limit", section, path));
    }
    return {};
}

void append_u32_le(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_level_native_actors(bool swapped, std::span<const std::int32_t> actor_refs) {
    const Status count = validate_count(actor_refs.size(), "actor_count", GSection);
    if (!count) {
        return std::unexpected(count.error());
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(actor_refs.size()));
    for (const std::int32_t ref : actor_refs) {
        writer.write_i32(ref);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_actor_instance_guid(bool swapped, std::span<const std::uint32_t, 8> words) {
    BinaryWriter writer(swapped);
    for (std::size_t guid_index = 0U; guid_index < GActorInstanceGuidWords / GWordCount;
         ++guid_index) {
        const std::size_t offset = guid_index * GWordCount;
        writer.write_guid(
            Guid{words[offset], words[offset + 1U], words[offset + 2U], words[offset + 3U]});
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_level_instance_actor_guid(bool swapped, std::span<const std::uint32_t, 4> words) {
    BinaryWriter writer(swapped);
    writer.write_guid(Guid{words[0], words[1], words[2], words[3]});
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>> encode_wp_data_layer_names(bool swapped, bool flag,
                                                                  std::span<const NameRef> names) {
    const Status count = validate_count(names.size(), "count", GSection);
    if (!count) {
        return std::unexpected(count.error());
    }
    BinaryWriter writer(swapped);
    writer.write_bool32(flag);
    writer.write_i32(static_cast<std::int32_t>(names.size()));
    for (const NameRef& name : names) {
        writer.write_name_ref(name);
    }
    return writer.take_bytes();
}

ValueResult<std::string>
encode_actor_metadata_base64(std::span<const std::uint8_t> descriptor,
                             std::span<const ActorMetaDataVersion> versions) {
    if (versions.size() > GMaxActorMetadataVersions) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "ActorMetaData version count exceeds limit",
                                            GEncodeSection));
    }
    std::vector<std::uint8_t> bytes;
    bytes.reserve(4U + versions.size() * GActorMetadataEntryBytes + descriptor.size());
    std::set<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>> seen;
    append_u32_le(bytes, static_cast<std::uint32_t>(versions.size()));
    for (const ActorMetaDataVersion& entry : versions) {
        if (entry.version < 0) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_version,
                                                "ActorMetaData custom version is negative",
                                                GEncodeSection));
        }
        const std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t> key(
            entry.key.a, entry.key.b, entry.key.c, entry.key.d);
        if (!seen.emplace(key).second) {
            return std::unexpected(encode_error(ErrorCategory::malformed_structure,
                                                "ActorMetaData custom version key is duplicated",
                                                GEncodeSection));
        }
        for (const std::uint32_t word : {entry.key.a, entry.key.b, entry.key.c, entry.key.d}) {
            append_u32_le(bytes, word);
        }
        append_u32_le(bytes, static_cast<std::uint32_t>(entry.version));
    }
    if (!descriptor.empty()) {
        bytes.insert(bytes.end(), descriptor.begin(), descriptor.end());
    }
    return encode_base64(bytes);
}

} // namespace libuasset

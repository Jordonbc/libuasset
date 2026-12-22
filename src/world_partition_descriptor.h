#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "binary_types.h"
#include "error.h"

namespace libuasset {

/** One decoded ActorMetaData custom-version entry. */
struct ActorMetaDataVersion {
    /** Custom-version key GUID. */
    Guid key;
    /** Stored numeric version. */
    std::int32_t version = 0;
};

/** Decoded ActorMetaData tag wrapper content. */
struct ActorMetaDataParsed {
    /** Embedded custom-version entries in wire order. */
    std::vector<ActorMetaDataVersion> versions;
    /** Opaque actor descriptor payload bytes. */
    std::vector<std::uint8_t> descriptor;
};

/**
 * Parses the Base64 ActorMetaData tag wrapper.
 *
 * @param base64 Base64 tag text.
 * @return Parsed versions and descriptor payload or error.
 */
ValueResult<ActorMetaDataParsed> parse_actor_metadata_base64(std::string_view base64);

/**
 * Validates ActorMetaData custom-version entries against documented maxima.
 *
 * @param versions Entries to validate.
 * @param out_opaque_reason Receives a human-readable classification reason.
 * @return Empty Status when structurally acceptable (including unknown keys),
 *         or unsupported_version for negative/newer-than-supported known keys.
 */
Status validate_actor_metadata_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        std::string& out_opaque_reason);

} // namespace libuasset

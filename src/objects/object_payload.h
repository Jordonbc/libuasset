#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/objects/object_payload.h>

namespace libuasset {

/** Owned object payload framing snapshot backing the public C ABI. */
struct ObjectPayloadSnapshot {
    /** Public framing record. */
    uasset_object_payload_info info{};
    /** Resolved class path text; empty when class_index is the exact UClass sentinel. */
    std::string class_path;
    /** Exact copy of the export payload bytes for read-only boundary access. */
    std::vector<std::uint8_t> payload_bytes;
};

/**
 * Decodes the documented UObject payload framing of one export.
 *
 * @param package Loaded package supplying export entries and versions.
 * @param export_index Export table index.
 * @return Snapshot or malformed/unsupported Error.
 */
ValueResult<ObjectPayloadSnapshot> decode_object_payload(const Package& package,
                                                         std::uint32_t export_index);

} // namespace libuasset

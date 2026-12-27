// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "objects/native_object.h"
#include "package/package.h"

namespace libuasset::blueprint_kismet {

/** Verified export-payload-relative Kismet bytecode framing offsets. */
struct BytecodeOffsets {
    /** Payload-relative ScriptBytecodeSize field offset. */
    std::uint64_t sizes_offset = 0U;
    /** Payload-relative bytecode blob start offset. */
    std::uint64_t bytecode_offset = 0U;
    /** Payload-relative bytecode blob end offset. */
    std::uint64_t bytecode_end_offset = 0U;
};

/**
 * Derives and verifies export-payload-relative script size and bytecode offsets.
 *
 * Computes the fixed class layout tail from the decoded native object summary,
 * then validates the stored size window and blob against the decoded values.
 *
 * @param package Loaded package supplying payload bytes and byte order.
 * @param export_index Export table index.
 * @param info Decoded native object summary describing the object layout.
 * @param stored_bytes Exact stored bytecode blob.
 * @param out Receives verified offsets on success.
 * @return True when the offsets were derived and verified.
 */
bool derive_bytecode_offsets(const Package& package, std::uint32_t export_index,
                             const NativeObjectInfo& info,
                             std::span<const std::uint8_t> stored_bytes, BytecodeOffsets& out);

} // namespace libuasset::blueprint_kismet

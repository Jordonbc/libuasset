// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/object_property_frame.h"
#include "property/object_values.h"

namespace libuasset {

/** Retained snapshot frame together with its exact owned stream bytes. */
struct ObjectSnapshotBinding {
    ObjectPropertyFrameRead frame;
    std::vector<std::uint8_t> raw;
    /** Originating package identity (address identity of the snapshot owner). */
    const Package* package_identity = nullptr;
    /** Digest of package metadata that controls name/wire interpretation. */
    std::uint64_t interpretation_digest = 0U;
};

/**
 * Computes the interpretation dependency digest for one package.
 *
 * @param package Package whose versions, names and object table affect decoding.
 * @return Deterministic digest over those interpretation inputs.
 */
std::uint64_t snapshot_interpretation_digest(const Package& package);

/**
 * Validates retained snapshot storage and retained frame bounds.
 *
 * Empty streams containing only the None terminator are valid; no-value
 * BoolProperty and skipped entries use their tag-only framing.
 *
 * @param package Originating package that built the snapshot.
 * @param snapshot Caller-owned object property snapshot.
 * @return Validated binding or a preservation/malformed error.
 */
ValueResult<ObjectSnapshotBinding> retain_object_snapshot(const Package& package,
                                                          const ObjectPropertySnapshot& snapshot);

/**
 * Re-reads one authoritative frame and requires its complete stream and
 * interpretation metadata to match the retained snapshot.
 *
 * @param package Live package supplying the current export.
 * @param expected Retained snapshot binding.
 * @return Current frame reusing the retained raw bytes, or a stale error.
 */
ValueResult<ObjectPropertyFrameRead>
read_matching_object_stream(const Package& package, const ObjectSnapshotBinding& expected);

/**
 * Re-checks one selected tag+value position and retained bytes after stream match.
 *
 * @param expected Retained snapshot binding.
 * @param current Current frame returned by read_matching_object_stream.
 * @param ordinal Selected property ordinal.
 * @return Empty Status when the selected property is unchanged.
 */
Status verify_selected_object_entry(const ObjectSnapshotBinding& expected,
                                    const ObjectPropertyFrameRead& current, std::uint32_t ordinal);

} // namespace libuasset

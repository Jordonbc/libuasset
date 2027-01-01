// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "blueprint/blueprint_format.h"
#include "blueprint/blueprint_graph_semantic.h"
#include "blueprint/blueprint_node_native.h"
#include "core/error.h"
#include "package/package.h"

namespace libuasset::blueprint_reconstruction {

/** Blueprint graph role arrays resolved by identity from reflected tags. */
enum class Role : std::uint32_t {
    ubergraph_pages = 0U,
    function_graphs = 1U,
    event_graphs = 2U,
    delegate_signature_graphs = 3U,
    macro_graphs = 4U,
    count = 5U
};

/** Per-role overall classification. */
enum class RoleState : std::uint32_t {
    absent = 0U,
    empty = 1U,
    resolved = 2U,
    mixed = 3U,
    unsupported = 4U,
    malformed = 5U
};

/** Per-reference classification within a role array. */
enum class EntryState : std::uint32_t {
    local_graph = 0U,
    local_non_graph = 1U,
    unresolved_ref = 2U,
    malformed_ref = 3U
};

/** One resolved graph role reference entry. */
struct RoleEntry {
    /** Per-entry classification. */
    EntryState state = EntryState::malformed_ref;
    /** Stored raw package reference; zero for malformed elements. */
    std::int32_t raw_ref = 0;
    /** Resolved local export index, or UINT32_MAX when not a local graph. */
    std::uint32_t export_index = UINT32_MAX;
    /** Class family resolution for local non-graph or graph references. */
    blueprint_native::ClassResolution classification;
    /** Semantic network for a local graph entry (default when not decoded). */
    blueprint_semantic::Network network;
};

/** One resolved Blueprint graph role array. */
struct RoleData {
    /** Overall role state. */
    RoleState state = RoleState::absent;
    /** True when the reflected tag was present. */
    bool has_property = false;
    /** Resolved entries in wire order. */
    std::vector<RoleEntry> entries;
};

/** Complete Blueprint graph reconstruction snapshot. */
struct Reconstruction {
    /** Blueprint export index. */
    std::uint32_t blueprint_export_index = 0U;
    /** Blueprint object kind (uasset_blueprint_object_kind values). */
    std::uint32_t blueprint_kind = 0U;
    /** Resolved Blueprint export class path. */
    std::string class_path;
    /** Five role arrays indexed by Role ordinal. */
    std::vector<RoleData> roles;
};

/**
 * Resolves a Blueprint-family export's graph role arrays by reflected identity.
 *
 * The export must be UBlueprint/UAnimBlueprint/UWidgetBlueprint. Missing or
 * empty role arrays, malformed/unsupported tag shapes, and unresolved or
 * non-graph references become explicit role/entry states rather than errors.
 */
ValueResult<Reconstruction> decode_reconstruction(const Package& package,
                                                  std::uint32_t export_index,
                                                  const BlueprintFormat& format);

} // namespace libuasset::blueprint_reconstruction

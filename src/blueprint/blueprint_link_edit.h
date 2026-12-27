// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "blueprint/blueprint_format.h"
#include "core/error.h"
#include "package/package.h"

namespace libuasset::blueprint_link_edit {

/** Private pin identity used by graph link editing. */
struct PinIdentity {
    std::int32_t owning_node = 0;
    Guid pin_id;
};

/** Private identity remap entry. */
struct IdentityMapEntry {
    PinIdentity old_identity;
    PinIdentity new_identity;
};

/** Private directed link update. */
struct LinkUpdate {
    PinIdentity from;
    PinIdentity to;
};

/**
 * Parses, validates, remaps and edits one optimized Pins array.
 *
 * @param package Package supplying import/export tables.
 * @param pins_bytes Borrowed pins array bytes.
 * @param format Validated Blueprint format snapshot.
 * @param graph_pins Optional graph pin universe.
 * @param updates Requested link additions.
 * @param identity_map Requested pin identity remaps.
 * @return Edited pins array bytes or invalid_argument/malformed_property Error.
 */
ValueResult<std::vector<std::uint8_t>>
edit_pin_links(const Package& package, std::span<const std::uint8_t> pins_bytes,
               const BlueprintFormat& format, std::span<const PinIdentity> graph_pins,
               std::span<const LinkUpdate> updates, std::span<const IdentityMapEntry> identity_map);

} // namespace libuasset::blueprint_link_edit

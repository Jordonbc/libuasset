// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "package/package.h"
#include "property/ftext_history_internal.h"

namespace libuasset::ftext_detail {

/** Version-gated Base headers and FString ranges. */
struct BaseLayout {
    uint32_t flags = 0;
    StringPosition name_space;
    StringPosition key;
    StringPosition source;
    StringPosition dev_notes;
    bool has_dev_notes = false;
};

/** Exact None layout and optional invariant FString range. */
struct NoneLayout {
    uint32_t flags = 0;
    bool marker_serialized = false;
    std::optional<StringPosition> invariant_string;
};

/** A fully validated StringTableEntry history with an editable key range. */
struct TableLayout {
    uint32_t flags;
    NameRef table_id;
    StringPosition key;
};

/** Validate the entire Base history before exposing or modifying a field. */
ValueResult<BaseLayout> parse_base_layout(const Package& package, std::span<const uint8_t> wire);

/** Validate None using only the stored custom-version entry and u32 marker. */
ValueResult<NoneLayout> parse_none_layout(const Package& package, std::span<const uint8_t> wire);

/** Validate exactly one table ID and key after the common FText prefix. */
ValueResult<TableLayout> parse_table_layout(const Package& package, std::span<const uint8_t> wire);

} // namespace libuasset::ftext_detail

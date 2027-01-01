// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "blueprint/blueprint_format.h"
#include "core/error.h"
#include "package/package.h"

namespace libuasset::blueprint_objects {

/** One decoded FEditorTags TSortedMap entry. */
struct EditorTagEntry {
    /** Stored FName key reference. */
    NameRef name{};
    /** Resolved key text. */
    std::string name_text;
    /** Decoded FString value text. */
    std::string value;
};

/**
 * Decodes one FEditorTags body: int32 Num + Num (FName, FString) records.
 * Entries are re-sorted by resolved key text on load; duplicate keys and
 * trailing bytes are malformed. out_consumed receives the exact byte length.
 */
ValueResult<std::vector<EditorTagEntry>> decode_editor_tags(const Package& package,
                                                            std::span<const std::uint8_t> bytes,
                                                            bool swapped,
                                                            std::size_t& out_consumed);

/** Encodes FEditorTags entries sorted by key text (same order as load re-sort). */
ValueResult<std::vector<std::uint8_t>>
encode_editor_tags(const Package& package, std::span<const EditorTagEntry> entries, bool swapped);

} // namespace libuasset::blueprint_objects

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

/** Verified object property stream framing and its parsed root stream. */
struct ObjectPropertyFrameRead {
    uint32_t export_index = 0;
    std::uint64_t stream_offset = 0;
    std::uint64_t stream_length = 0;
    std::uint64_t native_tail_offset = 0;
    Guid lazy_guid{};
    bool class_stream = false;
    bool is_class_default_object = false;
    bool has_lazy_guid_marker = false;
    bool has_lazy_guid = false;
    TaggedPropertyStream parsed;
};

/** Discovers the authoritative tagged root stream of one export. */
ValueResult<ObjectPropertyFrameRead> read_export_property_frame(const Package& package,
                                                                uint32_t export_index);

/** Reads one UObject lazy GUID annotation, returning the byte after it. */
ValueResult<std::uint64_t> read_lazy_guid_annotation(std::span<const std::uint8_t> payload,
                                                     bool swapped, std::uint64_t end_offset,
                                                     Guid& guid, bool& has_guid);

} // namespace libuasset

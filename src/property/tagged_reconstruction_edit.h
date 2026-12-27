// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "core/error.h"
#include "package/package.h"
#include "property/known_tagged_struct_value.h"
#include "property/properties.h"
#include "property/tagged_stream_writer.h"

namespace libuasset {

/** Private proven shape of one exact same-extent nested struct body. */
using TaggedStructShape = property_detail::KnownTaggedStructShape;

/** Proved complete ordinary UObject export payload and its authoritative script. */
struct TaggedReconstructionFrame {
    std::span<const std::uint8_t> payload;
    TaggedPropertyStream stream;
    std::size_t script_size = 0;

    std::span<const std::uint8_t> script() const noexcept {
        return payload.first(script_size);
    }

    std::span<const std::uint8_t> whole_tag(std::size_t ordinal) const noexcept {
        const TaggedPropertyTag& tag = stream.properties[ordinal];
        const std::size_t start = static_cast<std::size_t>(tag.tag_offset);
        const std::size_t end = static_cast<std::size_t>(tag.value_offset + tag.value_size);
        return script().subspan(start, end - start);
    }
};

/** Opens one ordinary complete UObject export without opaque framing bytes. */
ValueResult<TaggedReconstructionFrame> open_tagged_reconstruction_frame(const Package& source,
                                                                        std::uint32_t export_index);

/** True when ordinal selects a non-terminating property in the proved frame. */
bool is_tagged_value_ordinal(const TaggedReconstructionFrame& frame,
                             std::uint32_t ordinal) noexcept;

/**
 * Proves one reconstruction target in the frame. Non-struct targets prove the
 * complete stream; struct targets prove the exact same-extent nested shape.
 */
ValueResult<std::optional<TaggedStructShape>>
prove_tagged_edit_target(const Package& source, const TaggedReconstructionFrame& frame,
                         std::uint32_t ordinal);

/** Replaces same-extent struct bytes while preserving tags, offsets and layout. */
Status replace_stationary_tagged_struct(Package& source, std::uint32_t export_index,
                                        const TaggedReconstructionFrame& frame,
                                        const TaggedPropertyTag& tag,
                                        const TaggedStructShape& expected,
                                        std::span<const std::uint8_t> bytes);

/** Reconstructs one selected tagged value and preflights the ordinary writer. */
Status reconstruct_tagged_value(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                                TaggedReconstructionFrame& frame,
                                std::span<const std::uint8_t> bytes);

/** Resizes one proved standard StrProperty wire value through reconstruction. */
Status resize_tagged_fstring(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                             std::span<const std::uint8_t> wire);

/** Stream-level edit kind applied to one proved ordinary UObject frame. */
enum class TaggedStreamEditKind : std::uint8_t {
    /** Replace one existing non-terminating property entry. */
    replace = 0U,
    /** Insert one entry at the selected ordinal. */
    insert = 1U,
    /** Remove one existing non-terminating property entry. */
    remove = 2U,
};

/** Edits one root stream entry under exact offset-independent UObject proof. */
Status edit_tagged_stream(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                          TaggedStreamEditKind operation, const PropertyTagDescriptor* descriptor,
                          std::span<const std::uint8_t> value);

} // namespace libuasset

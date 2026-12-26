#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/numeric_types.h"
#include "package/package.h"
#include "property/properties.h"
#include <libuasset/advanced/property/tagged.h>

namespace libuasset {

/** Private caller-declared tagged stream range in one export payload. */
struct PropertyStreamRange {
std::uint64_t offset = 0;
std::uint64_t length = 0;
std::uint32_t export_index = 0;
std::uint8_t class_stream = 0;
};

/** Parsed caller-declared tagged stream and its export payload. */
struct ParsedPropertyStreamView {
    std::span<const std::uint8_t> payload;
    TaggedPropertyStream stream;
    std::uint64_t offset = 0;
};

/** Parses and validates one exact caller-declared tagged stream range. */
ValueResult<ParsedPropertyStreamView>
parse_property_stream_range(const Package& package, PropertyStreamRange range);

/** C boundary translation for legacy private callers using the public range shape. */
ValueResult<ParsedPropertyStreamView>
parse_property_stream_range(const Package& package, const uasset_tagged_stream_range& range);

/** Located inline bool bit in an export payload. */
struct BoolPropertyField {
    std::span<const std::uint8_t> export_bytes;
    std::size_t offset = 0;
    std::uint8_t mask = 0;
};

/** Located numeric scalar in an export payload. */
struct NumericPropertyField {
    std::span<const std::uint8_t> export_bytes;
    const c_api_detail::NumericType* type = nullptr;
    std::size_t offset = 0;
};

/** Locates a supported inline BoolProperty by discovered root-stream ordinal. */
ValueResult<BoolPropertyField> locate_bool_property_field(const Package& package,
                                                          uint32_t export_index, uint32_t ordinal);

/** Locates a supported inline BoolProperty in a caller-declared stream range. */
ValueResult<BoolPropertyField> locate_bool_property_field(const Package& package,
                                                          const uasset_tagged_stream_range& range,
                                                          uint32_t ordinal);

/** Locates a supported plain numeric scalar by discovered root-stream ordinal. */
ValueResult<NumericPropertyField>
locate_numeric_property_field(const Package& package, uint32_t export_index, uint32_t ordinal);

/** Locates a supported plain numeric scalar in a caller-declared stream range. */
ValueResult<NumericPropertyField> locate_numeric_property_field(const Package& package,
                                                                const uasset_tagged_stream_range& range,
                                                                uint32_t ordinal);

/** Commits replacement export bytes while preserving recorded script offsets. */
Status commit_export_payload(Package& package, uint32_t export_index,
                             std::vector<std::uint8_t> replacement);

/** Copies current export payload bytes into a mutable replacement buffer. */
std::vector<std::uint8_t> copy_export_payload(std::span<const std::uint8_t> payload);

} // namespace libuasset

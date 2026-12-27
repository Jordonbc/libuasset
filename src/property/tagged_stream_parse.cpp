// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_stream_parse.h"

#include <string>

namespace libuasset {

ValueResult<TaggedPropertyStream>
parse_exact_tagged_stream(std::span<const std::uint8_t> bytes, bool class_stream,
                          const VersionView& versions, const NameTable& names,
                          const ParseLimits& limits, bool swapped, std::string_view section) {
    Diagnostics diagnostics;
    const auto parsed = parse_tagged_property_stream(bytes, class_stream, versions, names, limits,
                                                     diagnostics, swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != bytes.size()) {
        if (section.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tagged stream length does not end at None"));
        }
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Tagged stream length does not end at None",
                                          std::string(section)));
    }
    return std::move(*parsed);
}

} // namespace libuasset

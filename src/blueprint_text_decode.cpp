#include <span>
#include <string>

#include "blueprint_decode.h"
#include "blueprint_value_node.h"

namespace libuasset {

ValueResult<std::string> materialize_blueprint_pin_text(const Package& package,
                                                        std::span<const std::uint8_t> body,
                                                        const DecodedBlueprintTextSpan& span,
                                                        const BlueprintFormat& format) {
    if (!span.present) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Blueprint pin text span is not present",
                                          "blueprint"));
    }
    if (span.offset > body.size() || span.size > body.size() - span.offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Blueprint pin text span exceeds the pin body",
                                          "blueprint", span.offset));
    }
    return blueprint_value::materialize_ftext_bytes(
        package, body.subspan(static_cast<std::size_t>(span.offset),
                              static_cast<std::size_t>(span.size)),
        format.swapped);
}

} // namespace libuasset

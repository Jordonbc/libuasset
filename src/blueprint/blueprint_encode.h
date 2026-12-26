#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/blueprint/blueprint.h>

namespace libuasset::blueprint_encode {

/** Encodes one inline FEdGraphTerminalType record. */
ValueResult<std::vector<std::uint8_t>>
encode_terminal_type(const Package& package, const uasset_blueprint_terminal_type_desc& terminal,
                     const BlueprintFormat& format);

/** Encodes one FEdGraphPinType record. */
ValueResult<std::vector<std::uint8_t>> encode_pin_type(const Package& package,
                                                       const uasset_blueprint_pin_type_desc& pin_type,
                                                       const BlueprintFormat& format);

/** Encodes one single pin reference record. */
ValueResult<std::vector<std::uint8_t>> encode_pin_ref(const Package& package,
                                                      const uasset_blueprint_pin_ref& reference,
                                                      const BlueprintFormat& format);

/** Encodes one pin reference array. */
ValueResult<std::vector<std::uint8_t>>
encode_pin_ref_array(const Package& package, std::span<const uasset_blueprint_pin_ref> entries,
                     const BlueprintFormat& format);

/** Encodes one UEdGraphPin::Serialize body. */
ValueResult<std::vector<std::uint8_t>>
encode_pin(const Package& package, const uasset_blueprint_pin_desc& pin, const BlueprintFormat& format);

/** Encodes an owning-node optimized Pins array. */
ValueResult<std::vector<std::uint8_t>>
encode_pin_array(const Package& package, std::span<const uasset_blueprint_pin_array_entry> entries,
                 const BlueprintFormat& format);

} // namespace libuasset::blueprint_encode

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Class-aware offset-independence proof shared by authoring and the writer.
 *
 * Accepts only complete ordinary exact CoreUObject.Object frames: exact tagged
 * script stream (None terminated), reconstructable value proof, exact lazy GUID
 * marker framing for non-CDO, and exact script end with no native tail for
 * CDO. Unsupported/native/opaque/blueprint layouts fail closed.
 *
 * @param package Package/context supplying names, versions and class tables.
 * @param entry Export metadata including class/flags/script span.
 * @param payload Complete export payload bytes.
 * @return Empty Status or a preservation/unsupported error.
 */
Status prove_authoring_grounded_payload(const Package& package, const ExportEntry& entry,
                                        std::span<const std::uint8_t> payload);

} // namespace libuasset

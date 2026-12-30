// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Request to construct one ordinary UObject payload from a tagged script. */
struct OrdinaryObjectPayloadRequest {
    /** Complete tagged script-property stream including its None terminator. */
    std::span<const std::uint8_t> script;
    /** True for a CDO payload (no lazy GUID marker is emitted). */
    bool class_default_object = false;
    /** Optional nonzero lazy-object GUID annotation for non-CDO objects. */
    std::optional<Guid> lazy_guid;
};

/**
 * Builds a complete ordinary UObject export payload from a validated script.
 *
 * Reuses compose_object_payload's exact marker framing. The script must parse
 * as an exact class-stream tagged property stream and be completely proved
 * reconstructable; opaque, native-prefix/tail, unknown tag/flag and blocked
 * blueprint/kismet layouts are rejected. No arbitrary raw body is accepted.
 *
 * @param package Package supplying versions, names, limits and byte order.
 * @param request Script and marker request.
 * @return Complete payload bytes or an unsupported/preservation Error.
 */
ValueResult<std::vector<std::uint8_t>>
author_ordinary_object_payload(const Package& package, const OrdinaryObjectPayloadRequest& request);

} // namespace libuasset

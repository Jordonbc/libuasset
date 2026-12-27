// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/blueprint/blueprint.h>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_internal.h"
#include "blueprint/blueprint_format.h"

namespace libuasset::c_api_blueprint_detail {

/**
 * Resolves the public Blueprint format for package-aware decoders.
 *
 * When format is non-NULL it is copied verbatim (the caller's explicit-format
 * decoder path validates struct_size and flags). When format is NULL the
 * format is derived from the package through uasset_package_blueprint_format;
 * because the framework and UE5 stream GUID keys are not enumerated, a
 * package-derived format is fail-closed unresolved and returns
 * UASSET_ERROR_SCHEMA_UNRESOLVED naming the first missing stream. Callers
 * that can decode without stream gates must pass an explicit format. No
 * version value is guessed.
 */
inline uasset_status resolve_public_blueprint_format(const uasset_package& package,
                                                     const uasset_blueprint_format* format,
                                                     uasset_blueprint_format& out,
                                                     uasset_error* error) {
    if (format != nullptr) {
        out = *format;
        return UASSET_OK;
    }
    return uasset_package_blueprint_format(&package, &out, error);
}

} // namespace libuasset::c_api_blueprint_detail

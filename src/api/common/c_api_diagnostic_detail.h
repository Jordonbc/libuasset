// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <cstring>

#include <libuasset/advanced/package/metadata.h>

#include "api/common/c_api_internal.h"

namespace libuasset::c_api_detail {

/**
 * Builds a public diagnostic info record from an internal diagnostic.
 *
 * The returned structure is zero-initialized before fields are copied,
 * including structured custom-version context, so callers can stage it while
 * string allocations are still in progress.
 *
 * @param diagnostic Internal diagnostic to convert.
 * @return Populated public diagnostic info record.
 */
inline uasset_diagnostic_info make_diagnostic_info(const Diagnostic& diagnostic) {
    uasset_diagnostic_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_diagnostic_info));
    if (diagnostic.severity == Severity::info) {
        info.severity = UASSET_SEVERITY_INFO;
    } else if (diagnostic.severity == Severity::warning) {
        info.severity = UASSET_SEVERITY_WARNING;
    } else {
        info.severity = UASSET_SEVERITY_ERROR;
    }
    info.has_offset = diagnostic.has_offset ? 1U : 0U;
    info.no_output = diagnostic.no_output ? 1U : 0U;
    info.offset = diagnostic.offset;
    copy_c_string(info.path, sizeof(info.path), diagnostic.path);
    copy_c_string(info.limit, sizeof(info.limit), diagnostic.limit);
    if (diagnostic.custom_version.present) {
        info.has_custom_version = 1U;
        std::memcpy(info.custom_version_key_words, diagnostic.custom_version.key_words,
                    sizeof(info.custom_version_key_words));
        info.custom_version_stored = diagnostic.custom_version.stored_version;
        info.custom_version_bound = diagnostic.custom_version.allowed_bound;
        info.has_custom_version_bound = diagnostic.custom_version.has_allowed_bound ? 1U : 0U;
    }
    return info;
}

} // namespace libuasset::c_api_detail

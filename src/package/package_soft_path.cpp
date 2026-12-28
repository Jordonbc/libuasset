// SPDX-License-Identifier: MPL-2.0

#include "package/package_soft_path.h"

#include <string>
#include <string_view>
#include <utility>

namespace libuasset {

namespace {

/** Returns the index of the earliest '.' or ':' separator, or npos. */
std::size_t package_component_cut_position(std::string_view path) noexcept {
    std::size_t cut = std::string_view::npos;
    const std::size_t dot = path.find('.');
    const std::size_t colon = path.find(':');
    if (dot != std::string_view::npos) {
        cut = dot;
    }
    if (colon != std::string_view::npos && (cut == std::string_view::npos || colon < cut)) {
        cut = colon;
    }
    return cut;
}

} // namespace

std::string package_component_from_path(std::string_view path) {
    const std::size_t cut = package_component_cut_position(path);
    return std::string(cut == std::string_view::npos ? path : path.substr(0U, cut));
}

Status package_extract_soft_path_package(const Package& package, const SoftObjectPath& path,
                                         bool empty_for_none, std::string& out_package) {
    out_package.clear();
    if (path.variant == SoftObjectPath::Variant::modern_direct ||
        path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        const NameRef& reference = path.variant == SoftObjectPath::Variant::modern_direct
                                       ? path.package_name
                                       : path.legacy_asset_path;
        if (package.names.is_none(reference)) {
            return {};
        }
        ValueResult<std::string> name = resolve_name_ref(package, reference);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (!empty_for_none || *name != "None") {
            out_package = std::move(*name);
        }
        return {};
    }
    std::string full = path.legacy_full_path.to_utf8();
    const std::size_t cut = package_component_cut_position(full);
    if (cut != std::string_view::npos) {
        full.resize(cut);
    }
    if (!empty_for_none || full != "None") {
        out_package = std::move(full);
    }
    return {};
}

} // namespace libuasset

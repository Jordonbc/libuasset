// SPDX-License-Identifier: MPL-2.0

#include "package/package_lookup.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "package/package_util.h"

namespace libuasset {
namespace {

/** Records a matching object while preserving the first match and total count. */
void record_object_match(PackageLookupMatch& match, bool is_export, std::uint32_t index) noexcept {
    if (match.match_count == 0U) {
        match.is_export = is_export;
        match.index = index;
    }
    ++match.match_count;
}

} // namespace

PackageLookupMatch find_name_matches(const Package& package, std::string_view name) {
    PackageLookupMatch match;
    const std::vector<NameEntry>& entries = package.names.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].name.to_utf8() == name) {
            if (match.match_count == 0U) {
                match.index = static_cast<std::uint32_t>(index);
            }
            ++match.match_count;
        }
    }
    return match;
}

ValueResult<PackageLookupMatch> find_object_name_matches(const Package& package,
                                                         std::string_view name) {
    PackageLookupMatch match;
    for (std::size_t index = 0U; index < package.imports.entries().size(); ++index) {
        ValueResult<std::string> text =
            resolve_name_ref(package, package.imports.entries()[index].object_name);
        if (!text) {
            return std::unexpected(text.error());
        }
        if (*text == name) {
            record_object_match(match, false, static_cast<std::uint32_t>(index));
        }
    }
    for (std::size_t index = 0U; index < package.exports.entries().size(); ++index) {
        ValueResult<std::string> text =
            resolve_name_ref(package, package.exports.entries()[index].object_name);
        if (!text) {
            return std::unexpected(text.error());
        }
        if (*text == name) {
            record_object_match(match, true, static_cast<std::uint32_t>(index));
        }
    }
    return match;
}

ValueResult<PackageLookupMatch> find_object_path_matches(const Package& package,
                                                         std::string_view path) {
    PackageLookupMatch match;
    for (std::size_t index = 0U; index < package.imports.entries().size(); ++index) {
        if (index > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 1U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Import index exceeds the package index range",
                                              "package-semantic"));
        }
        const std::int32_t reference = -static_cast<std::int32_t>(index) - 1;
        ValueResult<std::string> resolved = resolve_object_path(package, reference);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        if (object_paths_equal(*resolved, path)) {
            record_object_match(match, false, static_cast<std::uint32_t>(index));
        }
    }
    for (std::size_t index = 0U; index < package.exports.entries().size(); ++index) {
        if (index > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export index exceeds supported range",
                                              "object-reference"));
        }
        ValueResult<std::string> resolved =
            resolve_export_object_path(package, static_cast<std::uint32_t>(index));
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        if (object_paths_equal(*resolved, path)) {
            record_object_match(match, true, static_cast<std::uint32_t>(index));
        }
    }
    return match;
}

} // namespace libuasset

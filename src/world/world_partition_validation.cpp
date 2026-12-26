#include "world/world_partition_validation.h"

#include <algorithm>
#include <cstddef>
#include <vector>

#include "package/package_object_class.h"
#include "package/package_tables.h"

namespace libuasset {
namespace {

constexpr std::size_t GMaxClassChainDepth = 128U;

} // namespace

std::string package_component_from_path(std::string_view path) {
    std::size_t cut = std::string::npos;
    const std::size_t dot = path.find('.');
    const std::size_t colon = path.find(':');
    if (dot != std::string::npos) {
        cut = dot;
    }
    if (colon != std::string::npos && (cut == std::string::npos || colon < cut)) {
        cut = colon;
    }
    return std::string(cut == std::string::npos ? path : path.substr(0U, cut));
}

bool has_descriptor_gate_streams(const uasset_world_partition_versions& versions) noexcept {
    return versions.has_fortnite_main != 0U && versions.has_fortnite_season != 0U &&
           versions.has_ue5_release != 0U && versions.has_ue5_main != 0U;
}

bool class_ref_is_or_derives(const Package& package, std::int32_t class_ref,
                             std::string_view base_path,
                             const ClassSuperResolver& next_super) {
    std::vector<std::int32_t> visited;
    std::int32_t current = class_ref;
    while (current != 0 && visited.size() < GMaxClassChainDepth) {
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
            return false;
        }
        visited.push_back(current);
        const ValueResult<std::string> path = resolve_object_path(package, current, {});
        if (path && package_ascii_name_equal(*path, base_path)) {
            return true;
        }
        const std::optional<std::int32_t> next = next_super(current);
        if (!next) {
            return false;
        }
        current = *next;
    }
    return false;
}

bool export_class_is_or_derives(const Package& package, std::uint32_t export_index,
                                std::string_view base_path,
                                const ClassSuperResolver& next_super) {
    if (export_index >= package.exports.entries().size()) {
        return false;
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    return class_ref_is_or_derives(package, entry.class_index, base_path, next_super);
}

} // namespace libuasset

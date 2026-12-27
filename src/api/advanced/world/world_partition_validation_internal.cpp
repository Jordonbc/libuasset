// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/world/world_partition_validation_internal.h"

#include <cstddef>
#include <cstring>
#include <optional>
#include <string>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "world/world_partition_validation.h"

namespace libuasset::c_api_detail {
namespace {

/** Returns the next export super reference for a class chain walk. */
std::optional<std::int32_t> next_super_reference(const uasset_package* package,
                                                 const uasset_object_graph* graph,
                                                 std::int32_t current) {
    if (current <= 0) {
        return std::nullopt;
    }
    const std::size_t index = static_cast<std::size_t>(current - 1);
    if (graph != nullptr) {
        uasset_object_graph_node_info node;
        std::memset(&node, 0, sizeof(node));
        if (uasset_object_graph_get_export_node(graph, static_cast<std::uint32_t>(index), &node,
                                                nullptr) != UASSET_OK) {
            return std::nullopt;
        }
        return node.super_ref;
    }
    if (index >= package->package.exports.entries().size()) {
        return std::nullopt;
    }
    return package->package.exports.entries()[index].super_index;
}

ClassSuperResolver make_super_resolver(const uasset_package* package,
                                       const uasset_object_graph* graph) {
    return [package, graph](std::int32_t current) {
        return next_super_reference(package, graph, current);
    };
}

} // namespace

WorldPartitionVersions
translate_world_partition_versions(const uasset_world_partition_versions& versions) noexcept {
    WorldPartitionVersions result;
    result.has_fortnite_main = versions.has_fortnite_main != 0U;
    result.has_fortnite_season = versions.has_fortnite_season != 0U;
    result.has_ue5_release = versions.has_ue5_release != 0U;
    result.has_ue5_main = versions.has_ue5_main != 0U;
    result.has_ue5_special = versions.has_ue5_special != 0U;
    result.has_fortnite_release = versions.has_fortnite_release != 0U;
    result.has_release = versions.has_release != 0U;
    result.has_editor = versions.has_editor != 0U;
    result.has_blueprints = versions.has_blueprints != 0U;
    result.has_core = versions.has_core != 0U;
    result.has_world_setting = versions.has_world_setting != 0U;
    result.fortnite_main = versions.fortnite_main;
    result.fortnite_season = versions.fortnite_season;
    result.ue5_release = versions.ue5_release;
    result.ue5_main = versions.ue5_main;
    result.ue5_special = versions.ue5_special;
    result.fortnite_release = versions.fortnite_release;
    result.release = versions.release;
    result.editor = versions.editor;
    result.blueprints = versions.blueprints;
    result.core = versions.core;
    result.world_setting = versions.world_setting;
    return result;
}

uasset_world_partition_versions
to_public_world_partition_versions(const WorldPartitionVersions& versions) noexcept {
    uasset_world_partition_versions result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.has_fortnite_main = versions.has_fortnite_main ? 1U : 0U;
    result.has_fortnite_season = versions.has_fortnite_season ? 1U : 0U;
    result.has_ue5_release = versions.has_ue5_release ? 1U : 0U;
    result.has_ue5_main = versions.has_ue5_main ? 1U : 0U;
    result.has_ue5_special = versions.has_ue5_special ? 1U : 0U;
    result.has_fortnite_release = versions.has_fortnite_release ? 1U : 0U;
    result.has_release = versions.has_release ? 1U : 0U;
    result.has_editor = versions.has_editor ? 1U : 0U;
    result.has_blueprints = versions.has_blueprints ? 1U : 0U;
    result.has_core = versions.has_core ? 1U : 0U;
    result.has_world_setting = versions.has_world_setting ? 1U : 0U;
    result.fortnite_main = versions.fortnite_main;
    result.fortnite_season = versions.fortnite_season;
    result.ue5_release = versions.ue5_release;
    result.ue5_main = versions.ue5_main;
    result.ue5_special = versions.ue5_special;
    result.fortnite_release = versions.fortnite_release;
    result.release = versions.release;
    result.editor = versions.editor;
    result.blueprints = versions.blueprints;
    result.core = versions.core;
    result.world_setting = versions.world_setting;
    return result;
}

uasset_status resolve_name_text(const uasset_package* package, uasset_name_ref name,
                                std::string& out, uasset_error* error) {
    return guard_c_api_operation(
        error, "package", "Unexpected display name resolution failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            const NameRef reference{name.index, name.number};
            const ValueResult<std::string> resolved = resolve_name_ref(package->package, reference);
            if (!resolved) {
                return set_error(error, resolved.error());
            }
            out = *resolved;
            return UASSET_OK;
        });
}

bool class_ref_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
                             std::int32_t class_ref, const char* base_path) {
    if (package == nullptr || base_path == nullptr) {
        return false;
    }
    return libuasset::class_ref_is_or_derives(package->package, class_ref, base_path,
                                              make_super_resolver(package, graph));
}

bool export_class_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
                                std::uint32_t export_index, const char* base_path) {
    if (package == nullptr || base_path == nullptr) {
        return false;
    }
    return libuasset::export_class_is_or_derives(package->package, export_index, base_path,
                                                 make_super_resolver(package, graph));
}

} // namespace libuasset::c_api_detail

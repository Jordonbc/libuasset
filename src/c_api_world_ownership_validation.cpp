#include "libuasset/libuasset_world_ownership_validation.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_metadata.h"
#include "libuasset/libuasset_object_graph.h"
#include "libuasset/libuasset_world.h"
#include "libuasset/libuasset_world_actor_members.h"
#include "libuasset/libuasset_world_levels.h"
#include "libuasset/libuasset_world_partition.h"

/** One owned read-side ownership finding. */
struct WorldOwnershipFinding {
    lu_world_ownership_finding_info info{};
    std::string detail;
};

/** Opaque read-only world ownership validation report. */
struct lu_world_ownership_report {
    lu_world_ownership_summary summary{};
    std::vector<WorldOwnershipFinding> findings;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-ownership-validation";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr const char* GLevelClassPath = "/Script/Engine.Level";
constexpr const char* GActorClassPath = "/Script/Engine.Actor";
constexpr const char* GActorComponentClassPath = "/Script/Engine.ActorComponent";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";
constexpr const char* GAssetUserDataClassPath = "/Script/Engine.AssetUserData";
constexpr std::size_t GMaxOuterChainDepth = 1024U;
constexpr std::size_t GMaxClassChainDepth = 128U;

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

bool paths_equal(const char* left, const char* right) {
    std::uint8_t equal = 0U;
    return lu_object_paths_equal(left, right, &equal, nullptr) == LU_OK && equal != 0U;
}

bool resolve_reference_text(const lu_package* package, int32_t package_index,
                            std::string& out_text) {
    lu_string text{nullptr, 0U};
    const lu_status status = lu_package_resolve_reference(
        const_cast<lu_package*>(package), package_index, &text, nullptr);
    if (status != LU_OK) {
        return false;
    }
    if (text.data == nullptr) {
        out_text.clear();
    } else {
        out_text.assign(text.data, text.length);
    }
    lu_string_release(&text);
    return true;
}

bool get_export_entry(const lu_package* package, uint32_t export_index, lu_export_info& out) {
    std::memset(&out, 0, sizeof(out));
    return lu_package_get_export(const_cast<lu_package*>(package), export_index, &out, nullptr) ==
           LU_OK;
}

bool get_import_entry(const lu_package* package, uint32_t import_index, lu_import_info& out) {
    std::memset(&out, 0, sizeof(out));
    return lu_package_get_import(const_cast<lu_package*>(package), import_index, &out, nullptr) ==
           LU_OK;
}

bool classify_reference(const lu_package* package, int32_t package_index,
                        lu_reference_kind& out_kind, int32_t& out_resolved) {
    out_kind = LU_REFERENCE_INVALID;
    out_resolved = -1;
    return lu_package_classify_reference(const_cast<lu_package*>(package), package_index,
                                         &out_kind, &out_resolved, nullptr) == LU_OK;
}

/** Resolves a class reference through local SuperIndex chains when available. */
bool class_ref_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                             int32_t class_ref, const char* base_path) {
    std::vector<int32_t> visited;
    int32_t current = class_ref;
    while (current != 0 && visited.size() < GMaxClassChainDepth) {
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
            return false;
        }
        visited.push_back(current);
        std::string path;
        if (resolve_reference_text(package, current, path) &&
            paths_equal(path.c_str(), base_path)) {
            return true;
        }
        if (current <= 0) {
            return false;
        }
        lu_object_graph_node_info node;
        std::memset(&node, 0, sizeof(node));
        if (lu_object_graph_get_export_node(graph, static_cast<uint32_t>(current - 1), &node,
                                            nullptr) != LU_OK) {
            return false;
        }
        current = node.super_ref;
    }
    return false;
}

bool export_class_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                                uint32_t export_index, const char* base_path) {
    lu_export_info entry;
    if (!get_export_entry(package, export_index, entry)) {
        return false;
    }
    return class_ref_is_or_derives(package, graph, entry.class_index, base_path);
}

bool package_is_external_actor_package(const lu_package* package) {
    lu_string name{nullptr, 0U};
    if (lu_package_get_package_name(const_cast<lu_package*>(package), &name, nullptr) != LU_OK) {
        return false;
    }
    std::string package_name;
    if (name.data != nullptr) {
        package_name.assign(name.data, name.length);
    }
    lu_string_release(&name);
    if (package_name.empty()) {
        return false;
    }
    std::uint32_t kind = LU_OFPA_PACKAGE_NONE;
    std::uint32_t scheme = 0U;
    std::uint8_t has_scheme = 0U;
    lu_string prefix{nullptr, 0U};
    lu_string base{nullptr, 0U};
    const lu_status status = lu_ofpa_classify_package_path(
        package_name.c_str(), &kind, &scheme, &has_scheme, &prefix, &base, nullptr);
    lu_string_release(&prefix);
    lu_string_release(&base);
    if (status != LU_OK) {
        return false;
    }
    return kind == LU_OFPA_PACKAGE_EXTERNAL_ACTORS || kind == LU_OFPA_PACKAGE_CONTENT_BUNDLE ||
           kind == LU_OFPA_PACKAGE_EDL;
}

void add_finding(lu_world_ownership_report& report, lu_world_ownership_finding_kind kind,
                 uint32_t source_export, int32_t source_package, int32_t target_package,
                 uint32_t target_export, bool unresolved_external, std::string detail) {
    WorldOwnershipFinding finding;
    finding.info.struct_size = sizeof(finding.info);
    finding.info.kind = static_cast<std::uint32_t>(kind);
    finding.info.source_export_index = source_export;
    finding.info.target_export_index = target_export;
    finding.info.source_package_index = source_package;
    finding.info.target_package_index = target_package;
    finding.info.is_unresolved_external = unresolved_external ? 1U : 0U;
    finding.detail = std::move(detail);
    report.findings.push_back(std::move(finding));
    ++report.summary.finding_count;
    if (kind == LU_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID ||
        kind == LU_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC) {
        ++report.summary.outer_chain_finding_count;
        report.summary.has_outer_chain_findings = 1U;
    } else if (unresolved_external) {
        ++report.summary.unresolved_external_finding_count;
        report.summary.has_unresolved_external_findings = 1U;
    } else {
        ++report.summary.relationship_finding_count;
        report.summary.has_relationship_findings = 1U;
    }
}

void validate_outer_chains(const lu_package* package, const lu_object_graph* graph,
                           lu_world_ownership_report& report) {
    const uint32_t export_count = lu_package_export_count(const_cast<lu_package*>(package));
    for (uint32_t index = 0U; index < export_count; ++index) {
        lu_export_info entry;
        if (!get_export_entry(package, index, entry)) {
            continue;
        }
        lu_reference_kind kind = LU_REFERENCE_INVALID;
        int32_t resolved = -1;
        if (!classify_reference(package, entry.outer_index, kind, resolved) ||
            kind == LU_REFERENCE_INVALID) {
            add_finding(report, LU_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID, index,
                        static_cast<int32_t>(index) + 1, entry.outer_index,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Export outer index is outside the package tables");
            continue;
        }
        uint32_t count = 0U;
        if (lu_object_graph_get_outer_chain(graph, static_cast<int32_t>(index) + 1, nullptr, 0U,
                                            &count, nullptr) != LU_OK) {
            add_finding(report, LU_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC, index,
                        static_cast<int32_t>(index) + 1, entry.outer_index,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Export outer chain contains a cycle or invalid reference");
        }
    }
    const uint32_t import_count = lu_package_import_count(const_cast<lu_package*>(package));
    for (uint32_t index = 0U; index < import_count; ++index) {
        lu_import_info entry;
        if (!get_import_entry(package, index, entry)) {
            continue;
        }
        const int32_t package_index = -static_cast<int32_t>(index) - 1;
        lu_reference_kind kind = LU_REFERENCE_INVALID;
        int32_t resolved = -1;
        if (!classify_reference(package, entry.outer_index, kind, resolved) ||
            kind == LU_REFERENCE_INVALID) {
            add_finding(report, LU_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, package_index, entry.outer_index,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Import outer index is outside the package tables");
            continue;
        }
        uint32_t count = 0U;
        if (lu_object_graph_get_outer_chain(graph, package_index, nullptr, 0U, &count, nullptr) !=
            LU_OK) {
            add_finding(report, LU_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, package_index, entry.outer_index,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Import outer chain contains a cycle or invalid reference");
        }
    }
}

void validate_world_export(const lu_package* package, const lu_object_graph* graph,
                           uint32_t export_index, lu_world_ownership_report& report) {
    lu_world_prefix_info prefix;
    std::memset(&prefix, 0, sizeof(prefix));
    if (lu_package_decode_world_prefix(const_cast<lu_package*>(package), export_index, &prefix,
                                       nullptr) != LU_OK ||
        prefix.has_persistent_level == 0U) {
        return;
    }
    const int32_t ref = prefix.persistent_level;
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == LU_REFERENCE_INVALID) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                    static_cast<int32_t>(export_index) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "UWorld PersistentLevel reference is outside the package tables");
        return;
    }
    if (kind == LU_REFERENCE_NULL) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_MISSING,
                    export_index, static_cast<int32_t>(export_index) + 1, 0,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "UWorld PersistentLevel reference is null");
        return;
    }
    if (kind == LU_REFERENCE_IMPORT) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    export_index, static_cast<int32_t>(export_index) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                    "UWorld PersistentLevel references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GLevelClassPath)) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export,
                    false, "UWorld PersistentLevel target is not a ULevel export");
    }
}

void validate_level_export(const lu_package* package, const lu_object_graph* graph,
                           uint32_t export_index, lu_world_ownership_report& report) {
    lu_export_info entry;
    if (get_export_entry(package, export_index, entry)) {
        lu_reference_kind outer_kind = LU_REFERENCE_INVALID;
        int32_t outer_resolved = -1;
        if (classify_reference(package, entry.outer_index, outer_kind, outer_resolved)) {
            if (outer_kind == LU_REFERENCE_NULL) {
                add_finding(report, LU_WORLD_OWNERSHIP_FINDING_LEVEL_OUTER_NOT_WORLD,
                            export_index, static_cast<int32_t>(export_index) + 1,
                            entry.outer_index, LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                            "ULevel export outer is null rather than a UWorld export");
            } else if (outer_kind == LU_REFERENCE_IMPORT) {
                add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1,
                            entry.outer_index, LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "ULevel export outer references an external imported package");
            } else if (outer_kind == LU_REFERENCE_EXPORT) {
                const uint32_t target_export = static_cast<uint32_t>(outer_resolved);
                if (!export_class_is_or_derives(package, graph, target_export, GWorldClassPath)) {
                    add_finding(report, LU_WORLD_OWNERSHIP_FINDING_LEVEL_OUTER_NOT_WORLD,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, target_export, false,
                                "ULevel export outer target is not a UWorld export");
                }
            }
        }
    }
    lu_level_reflected_info info;
    std::memset(&info, 0, sizeof(info));
    if (lu_package_decode_level_reflected(package, export_index, &info, nullptr) != LU_OK ||
        info.has_world_settings == 0U) {
        return;
    }
    const int32_t ref = info.world_settings_ref;
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == LU_REFERENCE_INVALID) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                    static_cast<int32_t>(export_index) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "ULevel WorldSettings reference is outside the package tables");
        return;
    }
    if (kind == LU_REFERENCE_NULL) {
        return;
    }
    if (kind == LU_REFERENCE_IMPORT) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    export_index, static_cast<int32_t>(export_index) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                    "ULevel WorldSettings references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GWorldSettingsClassPath)) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_LEVEL_WORLD_SETTINGS_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export,
                    false, "ULevel WorldSettings target is not a UWorldSettings export");
    }
}

void validate_actor_reference(const lu_package* package, const lu_object_graph* graph,
                              uint32_t actor_export, const char* field_name, int32_t ref,
                              lu_world_ownership_report& report) {
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == LU_REFERENCE_INVALID) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    std::string("AActor ") + field_name + " reference is outside package tables");
        return;
    }
    if (kind == LU_REFERENCE_NULL) {
        return;
    }
    if (kind == LU_REFERENCE_IMPORT) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    actor_export, static_cast<int32_t>(actor_export) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                    std::string("AActor ") + field_name +
                        " references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GActorClassPath)) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_ACTOR_CHILD_NOT_ACTOR, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref, target_export, false,
                    std::string("AActor ") + field_name + " target is not an actor export");
    }
}

void validate_actor_component_reference(const lu_package* package, const lu_object_graph* graph,
                                        uint32_t actor_export, const char* field_name,
                                        int32_t ref, lu_world_ownership_report& report) {
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == LU_REFERENCE_INVALID) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    std::string("AActor ") + field_name + " reference is outside package tables");
        return;
    }
    if (kind == LU_REFERENCE_NULL) {
        return;
    }
    if (kind == LU_REFERENCE_IMPORT) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    actor_export, static_cast<int32_t>(actor_export) + 1, ref,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                    std::string("AActor ") + field_name +
                        " references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GActorComponentClassPath)) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_ACTOR_COMPONENT_NOT_COMPONENT, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref, target_export, false,
                    std::string("AActor ") + field_name + " target is not a component export");
    }
}

void validate_actor_export(const lu_package* package, const lu_object_graph* graph,
                           uint32_t export_index, bool external_actor_package,
                           lu_world_ownership_report& report) {
    lu_export_info entry;
    if (get_export_entry(package, export_index, entry)) {
        lu_reference_kind outer_kind = LU_REFERENCE_INVALID;
        int32_t outer_resolved = -1;
        if (classify_reference(package, entry.outer_index, outer_kind, outer_resolved)) {
            if (outer_kind == LU_REFERENCE_NULL) {
                if (!external_actor_package) {
                    add_finding(report, LU_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                                "AActor top-level outer is not in an external actor package");
                }
            } else if (outer_kind == LU_REFERENCE_IMPORT) {
                add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1,
                            entry.outer_index, LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "AActor outer references an external imported package");
            } else if (outer_kind == LU_REFERENCE_EXPORT) {
                const uint32_t target_export = static_cast<uint32_t>(outer_resolved);
                if (!export_class_is_or_derives(package, graph, target_export, GLevelClassPath)) {
                    add_finding(report, LU_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, target_export, false,
                                "AActor outer target is not a ULevel export");
                }
            }
        }
    }
    lu_actor_fields* fields = nullptr;
    if (lu_package_decode_actor_fields(package, export_index, &fields, nullptr) == LU_OK &&
        fields != nullptr) {
        lu_actor_fields_info info;
        std::memset(&info, 0, sizeof(info));
        if (lu_actor_fields_get_info(fields, &info, nullptr) == LU_OK) {
            if (info.has_root_component != 0U) {
                validate_actor_component_reference(package, graph, export_index, "RootComponent",
                                                   info.root_component_ref, report);
            }
            if (info.has_parent_component != 0U) {
                validate_actor_component_reference(package, graph, export_index, "ParentComponent",
                                                   info.parent_component_ref, report);
            }
        }
        lu_actor_fields_release(fields);
    }
    lu_actor_member_arrays* arrays = nullptr;
    if (lu_package_decode_actor_member_arrays(package, export_index, &arrays, nullptr) == LU_OK &&
        arrays != nullptr) {
        lu_actor_member_arrays_info info;
        std::memset(&info, 0, sizeof(info));
        if (lu_actor_member_arrays_get_info(arrays, &info, nullptr) == LU_OK) {
            for (uint32_t index = 0U; index < info.children_count; ++index) {
                int32_t ref = 0;
                if (lu_actor_member_arrays_get_child(arrays, index, &ref, nullptr) == LU_OK) {
                    validate_actor_reference(package, graph, export_index, "Children", ref,
                                             report);
                }
            }
            for (uint32_t index = 0U; index < info.instance_components_count; ++index) {
                int32_t ref = 0;
                if (lu_actor_member_arrays_get_instance_component(arrays, index, &ref, nullptr) ==
                    LU_OK) {
                    validate_actor_component_reference(package, graph, export_index,
                                                       "InstanceComponents", ref, report);
                }
            }
            for (uint32_t index = 0U; index < info.blueprint_created_components_count; ++index) {
                int32_t ref = 0;
                if (lu_actor_member_arrays_get_blueprint_created_component(arrays, index, &ref,
                                                                           nullptr) == LU_OK) {
                    validate_actor_component_reference(package, graph, export_index,
                                                       "BlueprintCreatedComponents", ref, report);
                }
            }
        }
        lu_actor_member_arrays_release(arrays);
    }
}

void validate_component_outer(const lu_package* package, const lu_object_graph* graph,
                              uint32_t export_index, lu_world_ownership_report& report) {
    lu_export_info entry;
    if (!get_export_entry(package, export_index, entry)) {
        return;
    }
    lu_reference_kind outer_kind = LU_REFERENCE_INVALID;
    int32_t outer_resolved = -1;
    if (!classify_reference(package, entry.outer_index, outer_kind, outer_resolved) ||
        outer_kind == LU_REFERENCE_INVALID) {
        return;
    }
    if (outer_kind == LU_REFERENCE_NULL) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR, export_index,
                    static_cast<int32_t>(export_index) + 1, 0, LU_WORLD_OWNERSHIP_NO_EXPORT,
                    false, "UActorComponent outer is null rather than an actor subobject chain");
        return;
    }
    if (outer_kind == LU_REFERENCE_IMPORT) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE, export_index,
                    static_cast<int32_t>(export_index) + 1, entry.outer_index,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                    "UActorComponent outer references an external imported package");
        return;
    }
    bool found_actor = false;
    bool reported_external = false;
    std::vector<int32_t> visited;
    int32_t current = outer_resolved + 1;
    while (current != 0 && visited.size() < GMaxOuterChainDepth) {
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
            break;
        }
        visited.push_back(current);
        if (current < 0) {
            add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                        export_index, static_cast<int32_t>(export_index) + 1, current,
                        LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                        "UActorComponent outer chain reaches an external imported package");
            reported_external = true;
            break;
        }
        const uint32_t target_export = static_cast<uint32_t>(current - 1);
        if (export_class_is_or_derives(package, graph, target_export, GActorClassPath)) {
            found_actor = true;
            break;
        }
        lu_export_info target;
        if (!get_export_entry(package, target_export, target)) {
            break;
        }
        lu_reference_kind next_kind = LU_REFERENCE_INVALID;
        int32_t next_resolved = -1;
        if (!classify_reference(package, target.outer_index, next_kind, next_resolved) ||
            next_kind == LU_REFERENCE_INVALID) {
            break;
        }
        if (next_kind == LU_REFERENCE_NULL) {
            current = 0;
        } else if (next_kind == LU_REFERENCE_IMPORT) {
            current = target.outer_index;
        } else {
            current = next_resolved + 1;
        }
    }
    if (!found_actor && !reported_external) {
        add_finding(report, LU_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR, export_index,
                    static_cast<int32_t>(export_index) + 1, entry.outer_index,
                    LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "UActorComponent outer chain does not reach an actor export");
    }
}

void validate_component_export(const lu_package* package, const lu_object_graph* graph,
                               uint32_t export_index, lu_world_ownership_report& report) {
    validate_component_outer(package, graph, export_index, report);
    lu_actor_component_member_arrays* arrays = nullptr;
    if (lu_package_decode_actor_component_member_arrays(package, export_index, &arrays,
                                                        nullptr) != LU_OK ||
        arrays == nullptr) {
        return;
    }
    lu_actor_component_member_arrays_info info;
    std::memset(&info, 0, sizeof(info));
    if (lu_actor_component_member_arrays_get_info(arrays, &info, nullptr) == LU_OK) {
        for (uint32_t index = 0U; index < info.asset_user_data_count; ++index) {
            int32_t ref = 0;
            if (lu_actor_component_member_arrays_get_asset_user_data(arrays, index, &ref,
                                                                     nullptr) != LU_OK) {
                continue;
            }
            lu_reference_kind kind = LU_REFERENCE_INVALID;
            int32_t resolved = -1;
            if (!classify_reference(package, ref, kind, resolved) ||
                kind == LU_REFERENCE_INVALID) {
                add_finding(report, LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                            static_cast<int32_t>(export_index) + 1, ref,
                            LU_WORLD_OWNERSHIP_NO_EXPORT, false,
                            "UActorComponent AssetUserData reference is outside package tables");
                continue;
            }
            if (kind == LU_REFERENCE_NULL) {
                continue;
            }
            if (kind == LU_REFERENCE_IMPORT) {
                add_finding(report, LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1, ref,
                            LU_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "UActorComponent AssetUserData references an external imported "
                            "package");
                continue;
            }
            const uint32_t target_export = static_cast<uint32_t>(resolved);
            if (!export_class_is_or_derives(package, graph, target_export,
                                            GAssetUserDataClassPath)) {
                add_finding(
                    report,
                    LU_WORLD_OWNERSHIP_FINDING_COMPONENT_ASSET_USER_DATA_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export,
                    false,
                    "UActorComponent AssetUserData target is not an asset user data export");
            }
        }
    }
    lu_actor_component_member_arrays_release(arrays);
}

} // namespace

lu_status lu_package_validate_world_ownership(const lu_package* package,
                                              lu_world_ownership_report** out_report,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            lu_object_graph* raw_graph = nullptr;
            const lu_status graph_status = lu_package_build_object_graph(package, &raw_graph, error);
            if (graph_status != LU_OK) {
                return graph_status;
            }
            std::unique_ptr<lu_object_graph, decltype(&lu_object_graph_release)> graph(
                raw_graph, &lu_object_graph_release);
            lu_world_ownership_report report;
            report.summary.struct_size = sizeof(report.summary);
            report.summary.export_count = lu_package_export_count(const_cast<lu_package*>(package));
            report.summary.import_count = lu_package_import_count(const_cast<lu_package*>(package));
            const bool external_actor_package = package_is_external_actor_package(package);
            report.summary.package_is_external_actor_package =
                external_actor_package ? 1U : 0U;

            validate_outer_chains(package, graph.get(), report);

            for (uint32_t index = 0U; index < report.summary.export_count; ++index) {
                if (export_class_is_or_derives(package, graph.get(), index, GWorldClassPath)) {
                    ++report.summary.world_export_count;
                    validate_world_export(package, graph.get(), index, report);
                }
                if (export_class_is_or_derives(package, graph.get(), index, GLevelClassPath)) {
                    ++report.summary.level_export_count;
                    validate_level_export(package, graph.get(), index, report);
                }
                if (export_class_is_or_derives(package, graph.get(), index, GActorClassPath)) {
                    ++report.summary.actor_export_count;
                    validate_actor_export(package, graph.get(), index, external_actor_package,
                                          report);
                }
                if (export_class_is_or_derives(package, graph.get(), index,
                                               GActorComponentClassPath)) {
                    ++report.summary.actor_component_export_count;
                    validate_component_export(package, graph.get(), index, report);
                }
            }

            std::unique_ptr<lu_world_ownership_report> result =
                std::make_unique<lu_world_ownership_report>(std::move(report));
            *out_report = result.release();
            return LU_OK;
        },
        GSection, "Unexpected world ownership validation failure");
}

uint32_t lu_world_ownership_report_finding_count(const lu_world_ownership_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->findings.size());
}

lu_status lu_world_ownership_report_get_summary(const lu_world_ownership_report* report,
                                                lu_world_ownership_summary* out,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report handle and output are required");
            }
            *out = report->summary;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected world ownership summary read failure");
}

lu_status lu_world_ownership_report_get_finding(const lu_world_ownership_report* report,
                                                uint32_t index,
                                                lu_world_ownership_finding_info* out_info,
                                                lu_string* out_detail, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || out_detail == nullptr ||
                index >= report->findings.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report handle, index and outputs are required");
            }
            const WorldOwnershipFinding& finding = report->findings[index];
            lu_string detail{nullptr, 0U};
            const lu_status status = make_lu_string(finding.detail, &detail, error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = finding.info;
            out_info->struct_size = sizeof(*out_info);
            *out_detail = detail;
            return LU_OK;
        },
        GSection, "Unexpected world ownership finding read failure");
}

void lu_world_ownership_report_release(lu_world_ownership_report* report) { delete report; }

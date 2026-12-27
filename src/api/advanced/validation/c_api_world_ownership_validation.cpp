// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_ownership_validation.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/world/world_partition_validation_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/world/world.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

/** One owned read-side ownership finding. */
struct WorldOwnershipFinding {
    uasset_world_ownership_finding_info info{};
    std::string detail;
};

/** Opaque read-only world ownership validation report. */
struct uasset_world_ownership_report {
    uasset_world_ownership_summary summary{};
    std::vector<WorldOwnershipFinding> findings;
};

namespace {

using libuasset::c_api_detail::export_class_is_or_derives;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-ownership-validation";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr const char* GLevelClassPath = "/Script/Engine.Level";
constexpr const char* GActorClassPath = "/Script/Engine.Actor";
constexpr const char* GActorComponentClassPath = "/Script/Engine.ActorComponent";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";
constexpr const char* GAssetUserDataClassPath = "/Script/Engine.AssetUserData";
constexpr std::size_t GMaxOuterChainDepth = 1024U;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

bool get_export_entry(const uasset_package* package, uint32_t export_index,
                      uasset_export_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_package_get_export(const_cast<uasset_package*>(package), export_index, &out,
                                     nullptr) == UASSET_OK;
}

bool get_import_entry(const uasset_package* package, uint32_t import_index,
                      uasset_import_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_package_get_import(const_cast<uasset_package*>(package), import_index, &out,
                                     nullptr) == UASSET_OK;
}

bool classify_reference(const uasset_package* package, int32_t package_index,
                        uasset_reference_kind& out_kind, int32_t& out_resolved) {
    out_kind = UASSET_REFERENCE_INVALID;
    out_resolved = -1;
    return uasset_package_classify_reference(const_cast<uasset_package*>(package), package_index,
                                             &out_kind, &out_resolved, nullptr) == UASSET_OK;
}

bool package_is_external_actor_package(const uasset_package* package) {
    OwnedUassetString name;
    if (uasset_package_get_package_name(const_cast<uasset_package*>(package), name.out(),
                                        nullptr) != UASSET_OK) {
        return false;
    }
    std::string package_name;
    const uasset_string& name_value = name.value();
    if (name_value.data != nullptr) {
        package_name.assign(name_value.data, name_value.length);
    }
    if (package_name.empty()) {
        return false;
    }
    std::uint32_t kind = UASSET_OFPA_PACKAGE_NONE;
    std::uint32_t scheme = 0U;
    std::uint8_t has_scheme = 0U;
    OwnedUassetString prefix;
    OwnedUassetString base;
    const uasset_status status = uasset_ofpa_classify_package_path(
        package_name.c_str(), &kind, &scheme, &has_scheme, prefix.out(), base.out(), nullptr);
    if (status != UASSET_OK) {
        return false;
    }
    return kind == UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS ||
           kind == UASSET_OFPA_PACKAGE_CONTENT_BUNDLE || kind == UASSET_OFPA_PACKAGE_EDL;
}

void add_finding(uasset_world_ownership_report& report, uasset_world_ownership_finding_kind kind,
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
    if (kind == UASSET_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID ||
        kind == UASSET_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC) {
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

void validate_outer_chains(const uasset_package* package, const uasset_object_graph* graph,
                           uasset_world_ownership_report& report) {
    const uint32_t export_count = uasset_package_export_count(const_cast<uasset_package*>(package));
    for (uint32_t index = 0U; index < export_count; ++index) {
        uasset_export_info entry;
        if (!get_export_entry(package, index, entry)) {
            continue;
        }
        uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
        int32_t resolved = -1;
        if (!classify_reference(package, entry.outer_index, kind, resolved) ||
            kind == UASSET_REFERENCE_INVALID) {
            add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID, index,
                        static_cast<int32_t>(index) + 1, entry.outer_index,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Export outer index is outside the package tables");
            continue;
        }
        uint32_t count = 0U;
        if (uasset_object_graph_get_outer_chain(graph, static_cast<int32_t>(index) + 1, nullptr, 0U,
                                                &count, nullptr) != UASSET_OK) {
            add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC, index,
                        static_cast<int32_t>(index) + 1, entry.outer_index,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Export outer chain contains a cycle or invalid reference");
        }
    }
    const uint32_t import_count = uasset_package_import_count(const_cast<uasset_package*>(package));
    for (uint32_t index = 0U; index < import_count; ++index) {
        uasset_import_info entry;
        if (!get_import_entry(package, index, entry)) {
            continue;
        }
        const int32_t package_index = -static_cast<int32_t>(index) - 1;
        uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
        int32_t resolved = -1;
        if (!classify_reference(package, entry.outer_index, kind, resolved) ||
            kind == UASSET_REFERENCE_INVALID) {
            add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, package_index, entry.outer_index,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Import outer index is outside the package tables");
            continue;
        }
        uint32_t count = 0U;
        if (uasset_object_graph_get_outer_chain(graph, package_index, nullptr, 0U, &count,
                                                nullptr) != UASSET_OK) {
            add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, package_index, entry.outer_index,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                        "Import outer chain contains a cycle or invalid reference");
        }
    }
}

void validate_world_export(const uasset_package* package, const uasset_object_graph* graph,
                           uint32_t export_index, uasset_world_ownership_report& report) {
    uasset_world_prefix_info prefix;
    std::memset(&prefix, 0, sizeof(prefix));
    if (uasset_package_decode_world_prefix(const_cast<uasset_package*>(package), export_index,
                                           &prefix, nullptr) != UASSET_OK ||
        prefix.has_persistent_level == 0U) {
        return;
    }
    const int32_t ref = prefix.persistent_level;
    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == UASSET_REFERENCE_INVALID) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                    static_cast<int32_t>(export_index) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT,
                    false, "UWorld PersistentLevel reference is outside the package tables");
        return;
    }
    if (kind == UASSET_REFERENCE_NULL) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_MISSING,
                    export_index, static_cast<int32_t>(export_index) + 1, 0,
                    UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "UWorld PersistentLevel reference is null");
        return;
    }
    if (kind == UASSET_REFERENCE_IMPORT) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    export_index, static_cast<int32_t>(export_index) + 1, ref,
                    UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                    "UWorld PersistentLevel references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GLevelClassPath)) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export, false,
                    "UWorld PersistentLevel target is not a ULevel export");
    }
}

void validate_level_export(const uasset_package* package, const uasset_object_graph* graph,
                           uint32_t export_index, uasset_world_ownership_report& report) {
    uasset_export_info entry;
    if (get_export_entry(package, export_index, entry)) {
        uasset_reference_kind outer_kind = UASSET_REFERENCE_INVALID;
        int32_t outer_resolved = -1;
        if (classify_reference(package, entry.outer_index, outer_kind, outer_resolved)) {
            if (outer_kind == UASSET_REFERENCE_NULL) {
                add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_LEVEL_OUTER_NOT_WORLD,
                            export_index, static_cast<int32_t>(export_index) + 1, entry.outer_index,
                            UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                            "ULevel export outer is null rather than a UWorld export");
            } else if (outer_kind == UASSET_REFERENCE_IMPORT) {
                add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1, entry.outer_index,
                            UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "ULevel export outer references an external imported package");
            } else if (outer_kind == UASSET_REFERENCE_EXPORT) {
                const uint32_t target_export = static_cast<uint32_t>(outer_resolved);
                if (!export_class_is_or_derives(package, graph, target_export, GWorldClassPath)) {
                    add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_LEVEL_OUTER_NOT_WORLD,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, target_export, false,
                                "ULevel export outer target is not a UWorld export");
                }
            }
        }
    }
    uasset_level_reflected_info info;
    std::memset(&info, 0, sizeof(info));
    if (uasset_package_decode_level_reflected(package, export_index, &info, nullptr) != UASSET_OK ||
        info.has_world_settings == 0U) {
        return;
    }
    const int32_t ref = info.world_settings_ref;
    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == UASSET_REFERENCE_INVALID) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                    static_cast<int32_t>(export_index) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT,
                    false, "ULevel WorldSettings reference is outside the package tables");
        return;
    }
    if (kind == UASSET_REFERENCE_NULL) {
        return;
    }
    if (kind == UASSET_REFERENCE_IMPORT) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    export_index, static_cast<int32_t>(export_index) + 1, ref,
                    UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                    "ULevel WorldSettings references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GWorldSettingsClassPath)) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_LEVEL_WORLD_SETTINGS_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export, false,
                    "ULevel WorldSettings target is not a UWorldSettings export");
    }
}

void validate_actor_reference(const uasset_package* package, const uasset_object_graph* graph,
                              uint32_t actor_export, const char* field_name, int32_t ref,
                              uasset_world_ownership_report& report) {
    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == UASSET_REFERENCE_INVALID) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT,
                    false,
                    std::string("AActor ") + field_name + " reference is outside package tables");
        return;
    }
    if (kind == UASSET_REFERENCE_NULL) {
        return;
    }
    if (kind == UASSET_REFERENCE_IMPORT) {
        add_finding(
            report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE, actor_export,
            static_cast<int32_t>(actor_export) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
            std::string("AActor ") + field_name + " references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GActorClassPath)) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_CHILD_NOT_ACTOR, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref, target_export, false,
                    std::string("AActor ") + field_name + " target is not an actor export");
    }
}

void validate_actor_component_reference(const uasset_package* package,
                                        const uasset_object_graph* graph, uint32_t actor_export,
                                        const char* field_name, int32_t ref,
                                        uasset_world_ownership_report& report) {
    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    int32_t resolved = -1;
    if (!classify_reference(package, ref, kind, resolved) || kind == UASSET_REFERENCE_INVALID) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, actor_export,
                    static_cast<int32_t>(actor_export) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT,
                    false,
                    std::string("AActor ") + field_name + " reference is outside package tables");
        return;
    }
    if (kind == UASSET_REFERENCE_NULL) {
        return;
    }
    if (kind == UASSET_REFERENCE_IMPORT) {
        add_finding(
            report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE, actor_export,
            static_cast<int32_t>(actor_export) + 1, ref, UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
            std::string("AActor ") + field_name + " references an external imported package");
        return;
    }
    const uint32_t target_export = static_cast<uint32_t>(resolved);
    if (!export_class_is_or_derives(package, graph, target_export, GActorComponentClassPath)) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_COMPONENT_NOT_COMPONENT,
                    actor_export, static_cast<int32_t>(actor_export) + 1, ref, target_export, false,
                    std::string("AActor ") + field_name + " target is not a component export");
    }
}

void validate_actor_export(const uasset_package* package, const uasset_object_graph* graph,
                           uint32_t export_index, bool external_actor_package,
                           uasset_world_ownership_report& report) {
    uasset_export_info entry;
    if (get_export_entry(package, export_index, entry)) {
        uasset_reference_kind outer_kind = UASSET_REFERENCE_INVALID;
        int32_t outer_resolved = -1;
        if (classify_reference(package, entry.outer_index, outer_kind, outer_resolved)) {
            if (outer_kind == UASSET_REFERENCE_NULL) {
                if (!external_actor_package) {
                    add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                                "AActor top-level outer is not in an external actor package");
                }
            } else if (outer_kind == UASSET_REFERENCE_IMPORT) {
                add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1, entry.outer_index,
                            UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "AActor outer references an external imported package");
            } else if (outer_kind == UASSET_REFERENCE_EXPORT) {
                const uint32_t target_export = static_cast<uint32_t>(outer_resolved);
                if (!export_class_is_or_derives(package, graph, target_export, GLevelClassPath)) {
                    add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED,
                                export_index, static_cast<int32_t>(export_index) + 1,
                                entry.outer_index, target_export, false,
                                "AActor outer target is not a ULevel export");
                }
            }
        }
    }
    uasset_actor_fields* fields = nullptr;
    if (uasset_package_decode_actor_fields(package, export_index, &fields, nullptr) == UASSET_OK &&
        fields != nullptr) {
        uasset_actor_fields_info info;
        std::memset(&info, 0, sizeof(info));
        if (uasset_actor_fields_get_info(fields, &info, nullptr) == UASSET_OK) {
            if (info.has_root_component != 0U) {
                validate_actor_component_reference(package, graph, export_index, "RootComponent",
                                                   info.root_component_ref, report);
            }
            if (info.has_parent_component != 0U) {
                validate_actor_component_reference(package, graph, export_index, "ParentComponent",
                                                   info.parent_component_ref, report);
            }
        }
        uasset_actor_fields_release(fields);
    }
    uasset_actor_member_arrays* arrays = nullptr;
    if (uasset_package_decode_actor_member_arrays(package, export_index, &arrays, nullptr) ==
            UASSET_OK &&
        arrays != nullptr) {
        uasset_actor_member_arrays_info info;
        std::memset(&info, 0, sizeof(info));
        if (uasset_actor_member_arrays_get_info(arrays, &info, nullptr) == UASSET_OK) {
            for (uint32_t index = 0U; index < info.children_count; ++index) {
                int32_t ref = 0;
                if (uasset_actor_member_arrays_get_child(arrays, index, &ref, nullptr) ==
                    UASSET_OK) {
                    validate_actor_reference(package, graph, export_index, "Children", ref, report);
                }
            }
            for (uint32_t index = 0U; index < info.instance_components_count; ++index) {
                int32_t ref = 0;
                if (uasset_actor_member_arrays_get_instance_component(arrays, index, &ref,
                                                                      nullptr) == UASSET_OK) {
                    validate_actor_component_reference(package, graph, export_index,
                                                       "InstanceComponents", ref, report);
                }
            }
            for (uint32_t index = 0U; index < info.blueprint_created_components_count; ++index) {
                int32_t ref = 0;
                if (uasset_actor_member_arrays_get_blueprint_created_component(
                        arrays, index, &ref, nullptr) == UASSET_OK) {
                    validate_actor_component_reference(package, graph, export_index,
                                                       "BlueprintCreatedComponents", ref, report);
                }
            }
        }
        uasset_actor_member_arrays_release(arrays);
    }
}

void validate_component_outer(const uasset_package* package, const uasset_object_graph* graph,
                              uint32_t export_index, uasset_world_ownership_report& report) {
    uasset_export_info entry;
    if (!get_export_entry(package, export_index, entry)) {
        return;
    }
    uasset_reference_kind outer_kind = UASSET_REFERENCE_INVALID;
    int32_t outer_resolved = -1;
    if (!classify_reference(package, entry.outer_index, outer_kind, outer_resolved) ||
        outer_kind == UASSET_REFERENCE_INVALID) {
        return;
    }
    if (outer_kind == UASSET_REFERENCE_NULL) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR, export_index,
                    static_cast<int32_t>(export_index) + 1, 0, UASSET_WORLD_OWNERSHIP_NO_EXPORT,
                    false, "UActorComponent outer is null rather than an actor subobject chain");
        return;
    }
    if (outer_kind == UASSET_REFERENCE_IMPORT) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                    export_index, static_cast<int32_t>(export_index) + 1, entry.outer_index,
                    UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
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
            add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                        export_index, static_cast<int32_t>(export_index) + 1, current,
                        UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                        "UActorComponent outer chain reaches an external imported package");
            reported_external = true;
            break;
        }
        const uint32_t target_export = static_cast<uint32_t>(current - 1);
        if (export_class_is_or_derives(package, graph, target_export, GActorClassPath)) {
            found_actor = true;
            break;
        }
        uasset_export_info target;
        if (!get_export_entry(package, target_export, target)) {
            break;
        }
        uasset_reference_kind next_kind = UASSET_REFERENCE_INVALID;
        int32_t next_resolved = -1;
        if (!classify_reference(package, target.outer_index, next_kind, next_resolved) ||
            next_kind == UASSET_REFERENCE_INVALID) {
            break;
        }
        if (next_kind == UASSET_REFERENCE_NULL) {
            current = 0;
        } else if (next_kind == UASSET_REFERENCE_IMPORT) {
            current = target.outer_index;
        } else {
            current = next_resolved + 1;
        }
    }
    if (!found_actor && !reported_external) {
        add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR, export_index,
                    static_cast<int32_t>(export_index) + 1, entry.outer_index,
                    UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                    "UActorComponent outer chain does not reach an actor export");
    }
}

void validate_component_export(const uasset_package* package, const uasset_object_graph* graph,
                               uint32_t export_index, uasset_world_ownership_report& report) {
    validate_component_outer(package, graph, export_index, report);
    uasset_actor_component_member_arrays* arrays = nullptr;
    if (uasset_package_decode_actor_component_member_arrays(package, export_index, &arrays,
                                                            nullptr) != UASSET_OK ||
        arrays == nullptr) {
        return;
    }
    uasset_actor_component_member_arrays_info info;
    std::memset(&info, 0, sizeof(info));
    if (uasset_actor_component_member_arrays_get_info(arrays, &info, nullptr) == UASSET_OK) {
        for (uint32_t index = 0U; index < info.asset_user_data_count; ++index) {
            int32_t ref = 0;
            if (uasset_actor_component_member_arrays_get_asset_user_data(arrays, index, &ref,
                                                                         nullptr) != UASSET_OK) {
                continue;
            }
            uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
            int32_t resolved = -1;
            if (!classify_reference(package, ref, kind, resolved) ||
                kind == UASSET_REFERENCE_INVALID) {
                add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID, export_index,
                            static_cast<int32_t>(export_index) + 1, ref,
                            UASSET_WORLD_OWNERSHIP_NO_EXPORT, false,
                            "UActorComponent AssetUserData reference is outside package tables");
                continue;
            }
            if (kind == UASSET_REFERENCE_NULL) {
                continue;
            }
            if (kind == UASSET_REFERENCE_IMPORT) {
                add_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                            export_index, static_cast<int32_t>(export_index) + 1, ref,
                            UASSET_WORLD_OWNERSHIP_NO_EXPORT, true,
                            "UActorComponent AssetUserData references an external imported "
                            "package");
                continue;
            }
            const uint32_t target_export = static_cast<uint32_t>(resolved);
            if (!export_class_is_or_derives(package, graph, target_export,
                                            GAssetUserDataClassPath)) {
                add_finding(
                    report, UASSET_WORLD_OWNERSHIP_FINDING_COMPONENT_ASSET_USER_DATA_CLASS_MISMATCH,
                    export_index, static_cast<int32_t>(export_index) + 1, ref, target_export, false,
                    "UActorComponent AssetUserData target is not an asset user data export");
            }
        }
    }
    uasset_actor_component_member_arrays_release(arrays);
}

} // namespace

uasset_status uasset_package_validate_world_ownership(const uasset_package* package,
                                                      uasset_world_ownership_report** out_report,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_object_graph* raw_graph = nullptr;
            const uasset_status graph_status =
                uasset_package_build_object_graph(package, &raw_graph, error);
            if (graph_status != UASSET_OK) {
                return graph_status;
            }
            std::unique_ptr<uasset_object_graph, decltype(&uasset_object_graph_release)> graph(
                raw_graph, &uasset_object_graph_release);
            uasset_world_ownership_report report;
            report.summary.struct_size = sizeof(report.summary);
            report.summary.export_count =
                uasset_package_export_count(const_cast<uasset_package*>(package));
            report.summary.import_count =
                uasset_package_import_count(const_cast<uasset_package*>(package));
            const bool external_actor_package = package_is_external_actor_package(package);
            report.summary.package_is_external_actor_package = external_actor_package ? 1U : 0U;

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

            std::unique_ptr<uasset_world_ownership_report> result =
                std::make_unique<uasset_world_ownership_report>(std::move(report));
            *out_report = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected world ownership validation failure");
}

uint32_t uasset_world_ownership_report_finding_count(const uasset_world_ownership_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->findings.size());
}

uasset_status uasset_world_ownership_report_get_summary(const uasset_world_ownership_report* report,
                                                        uasset_world_ownership_summary* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report handle and output are required");
            }
            *out = report->summary;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected world ownership summary read failure");
}

uasset_status uasset_world_ownership_report_get_finding(
    const uasset_world_ownership_report* report, uint32_t index,
    uasset_world_ownership_finding_info* out_info, uasset_string* out_detail, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || out_detail == nullptr ||
                index >= report->findings.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report handle, index and outputs are required");
            }
            const WorldOwnershipFinding& finding = report->findings[index];
            OwnedUassetString detail;
            const uasset_status status = make_uasset_string(finding.detail, detail.out(), error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = finding.info;
            out_info->struct_size = sizeof(*out_info);
            *out_detail = detail.release();
            return UASSET_OK;
        },
        GSection, "Unexpected world ownership finding read failure");
}

void uasset_world_ownership_report_release(uasset_world_ownership_report* report) {
    delete report;
}

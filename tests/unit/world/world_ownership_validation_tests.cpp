// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_ownership_validation.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ENGINE,
    N_WORLD,
    N_LEVEL,
    N_ACTOR,
    N_ACTOR_COMPONENT,
    N_WORLD_SETTINGS,
    N_ASSET_USER_DATA,
    N_WORLD_EXPORT,
    N_LEVEL_EXPORT,
    N_SETTINGS_EXPORT,
    N_ACTOR_A,
    N_ACTOR_B,
    N_COMPONENT_EXPORT,
    N_USER_DATA_EXPORT,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_ROOT_COMPONENT,
    N_PARENT_COMPONENT,
    N_CHILDREN,
    N_INSTANCE_COMPONENTS,
    N_BLUEPRINT_CREATED_COMPONENTS,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "/Script/Engine",
                                     "World",
                                     "Level",
                                     "Actor",
                                     "ActorComponent",
                                     "WorldSettings",
                                     "AssetUserData",
                                     "WorldExport",
                                     "LevelExport",
                                     "SettingsExport",
                                     "ActorA",
                                     "ActorB",
                                     "ComponentExport",
                                     "UserDataExport",
                                     "ObjectProperty",
                                     "ArrayProperty",
                                     "RootComponent",
                                     "ParentComponent",
                                     "Children",
                                     "InstanceComponents",
                                     "BlueprintCreatedComponents"};

enum ClassImportIndex : std::uint32_t {
    CI_WORLD = 0,
    CI_LEVEL,
    CI_ACTOR,
    CI_ACTOR_COMPONENT,
    CI_WORLD_SETTINGS,
    CI_ASSET_USER_DATA
};

constexpr const char* GExternalActorPackagePath =
    "/Game/__ExternalActors__/Maps/Map/5K/6U/13DYS1L4SFVIB861F35D7";

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

void put_object_property(std::vector<std::uint8_t>& out, std::uint32_t field, std::int32_t ref,
                         bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, 4U, swapped);
    out.push_back(0U);
    put_i32(out, ref, swapped);
}

void put_object_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                               const std::int32_t* refs, std::size_t count, bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(4U + count * 4U), swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(count), swapped);
    for (std::size_t index = 0U; index < count; ++index) {
        put_i32(out, refs[index], swapped);
    }
}

std::vector<std::uint8_t> build_payload(const std::vector<std::uint8_t>& tags, bool swapped,
                                        std::size_t& script_end) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    put_none(payload, swapped);
    script_end = payload.size();
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        payload.push_back(0U);
    }
    return payload;
}

std::vector<std::uint8_t> build_empty_payload(bool swapped, std::size_t& script_end) {
    std::vector<std::uint8_t> tags;
    return build_payload(tags, swapped, script_end);
}

std::vector<std::uint8_t> build_world_payload(std::int32_t persistent_level, bool swapped,
                                              std::size_t& script_end) {
    // Four-byte script placeholder, absent lazy-GUID marker, then the current
    // UWorld native layout: PersistentLevel, ExtraReferencedObjects, StreamingLevels.
    std::vector<std::uint8_t> payload;
    put_i32(payload, 0, swapped);
    put_i32(payload, 0, swapped);
    script_end = payload.size();
    put_i32(payload, 0, swapped);
    put_i32(payload, persistent_level, swapped);
    put_i32(payload, 0, swapped);
    put_i32(payload, 0, swapped);
    return payload;
}

std::vector<std::uint8_t> build_level_payload(std::int32_t settings_ref, bool swapped,
                                              std::size_t& script_end) {
    std::vector<std::uint8_t> tags;
    put_object_property(tags, N_WORLD_SETTINGS, settings_ref, swapped);
    return build_payload(tags, swapped, script_end);
}

std::vector<std::uint8_t> build_actor_payload(std::int32_t root_ref,
                                              const std::vector<std::int32_t>& children,
                                              const std::vector<std::int32_t>& instance_components,
                                              const std::vector<std::int32_t>& blueprint_components,
                                              bool swapped, std::size_t& script_end) {
    std::vector<std::uint8_t> tags;
    put_object_property(tags, N_ROOT_COMPONENT, root_ref, swapped);
    put_object_array_property(tags, N_CHILDREN, children.data(), children.size(), swapped);
    put_object_array_property(tags, N_INSTANCE_COMPONENTS, instance_components.data(),
                              instance_components.size(), swapped);
    put_object_array_property(tags, N_BLUEPRINT_CREATED_COMPONENTS, blueprint_components.data(),
                              blueprint_components.size(), swapped);
    return build_payload(tags, swapped, script_end);
}

std::vector<std::uint8_t> build_component_payload(const std::vector<std::int32_t>& asset_user_data,
                                                  bool swapped, std::size_t& script_end) {
    std::vector<std::uint8_t> tags;
    put_object_array_property(tags, N_ASSET_USER_DATA, asset_user_data.data(),
                              asset_user_data.size(), swapped);
    return build_payload(tags, swapped, script_end);
}

PackageOwner make_package(bool swapped, const char* package_name) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(package.get(), GNames[name], &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    const std::uint32_t class_names[] = {N_WORLD,           N_LEVEL,          N_ACTOR,
                                         N_ACTOR_COMPONENT, N_WORLD_SETTINGS, N_ASSET_USER_DATA};
    for (std::uint32_t class_index = 0U; class_index < 6U; ++class_index) {
        uasset_import_info imported;
        std::memset(&imported, 0, sizeof(imported));
        imported.class_package.index = static_cast<std::int32_t>(N_CORE);
        imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
        imported.object_name.index = static_cast<std::int32_t>(class_names[class_index]);
        imported.package_name.index = static_cast<std::int32_t>(N_ENGINE);
        imported.has_package_name = 1U;
        imported.outer_index = 0;
        if (uasset_package_add_import(package.get(), &imported, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    if (package_name != nullptr) {
        libuasset::ValueResult<libuasset::FString> parsed =
            libuasset::FString::from_ascii(package_name);
        if (!parsed) {
            return PackageOwner(nullptr, uasset_package_release);
        }
        package->package.summary.package_name = *parsed;
    }
    return package;
}

uint32_t add_export(uasset_package* package, std::uint32_t class_import, int32_t outer_index,
                    std::uint32_t object_name, const std::vector<std::uint8_t>& payload,
                    std::size_t script_end, std::size_t script_start = 0U) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<std::int32_t>(class_import) - 1;
    entry.outer_index = outer_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    if (script_end > 0U) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = static_cast<std::int64_t>(script_start);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    }
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package, &entry, payload.data(), payload.size(), &export_index,
                                  nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    return export_index;
}

bool has_finding(const uasset_world_ownership_report* report, std::uint32_t kind,
                 uasset_world_ownership_finding_info* out_info = nullptr,
                 std::string* out_detail = nullptr) {
    const std::uint32_t count = uasset_world_ownership_report_finding_count(report);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_world_ownership_finding_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_string detail{nullptr, 0U};
        if (uasset_world_ownership_report_get_finding(report, index, &info, &detail, nullptr) !=
            UASSET_OK) {
            continue;
        }
        const bool match = info.kind == kind;
        if (match) {
            if (out_info != nullptr) {
                *out_info = info;
            }
            if (out_detail != nullptr) {
                *out_detail = detail.data != nullptr ? std::string(detail.data, detail.length)
                                                     : std::string();
            }
        }
        uasset_string_release(&detail);
        if (match) {
            return true;
        }
    }
    return false;
}

void test_valid_world_ownership(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/TestMap");
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::size_t script_end = 0U;
    std::vector<std::uint8_t> world_payload = build_world_payload(2, swapped, script_end);
    CHECK(add_export(package.get(), CI_WORLD, 0, N_WORLD_EXPORT, world_payload, script_end, 4U) ==
          0U);
    std::vector<std::uint8_t> level_payload = build_level_payload(3, swapped, script_end);
    CHECK(add_export(package.get(), CI_LEVEL, 1, N_LEVEL_EXPORT, level_payload, script_end) == 1U);
    std::vector<std::uint8_t> empty_payload = build_empty_payload(swapped, script_end);
    CHECK(add_export(package.get(), CI_WORLD_SETTINGS, 1, N_SETTINGS_EXPORT, empty_payload,
                     script_end) == 2U);
    std::vector<std::uint8_t> actor_payload =
        build_actor_payload(5, {6}, {5}, {5}, swapped, script_end);
    CHECK(add_export(package.get(), CI_ACTOR, 2, N_ACTOR_A, actor_payload, script_end) == 3U);
    std::vector<std::uint8_t> component_payload = build_component_payload({7}, swapped, script_end);
    CHECK(add_export(package.get(), CI_ACTOR_COMPONENT, 4, N_COMPONENT_EXPORT, component_payload,
                     script_end) == 4U);
    std::vector<std::uint8_t> actor_b_payload = build_empty_payload(swapped, script_end);
    CHECK(add_export(package.get(), CI_ACTOR, 2, N_ACTOR_B, actor_b_payload, script_end) == 5U);
    std::vector<std::uint8_t> user_data_payload = build_empty_payload(swapped, script_end);
    CHECK(add_export(package.get(), CI_ASSET_USER_DATA, 5, N_USER_DATA_EXPORT, user_data_payload,
                     script_end) == 6U);

    uasset_world_ownership_report* report = nullptr;
    CHECK(uasset_package_validate_world_ownership(package.get(), &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_world_ownership_summary summary;
        std::memset(&summary, 0x5A, sizeof(summary));
        CHECK(uasset_world_ownership_report_get_summary(report, &summary, nullptr) == UASSET_OK);
        CHECK(summary.struct_size == sizeof(summary) && summary.export_count == 7U &&
              summary.import_count == 6U && summary.world_export_count == 1U &&
              summary.level_export_count == 1U && summary.actor_export_count == 2U &&
              summary.actor_component_export_count == 1U && summary.finding_count == 0U &&
              summary.outer_chain_finding_count == 0U &&
              summary.unresolved_external_finding_count == 0U &&
              summary.relationship_finding_count == 0U &&
              summary.package_is_external_actor_package == 0U &&
              summary.has_outer_chain_findings == 0U &&
              summary.has_unresolved_external_findings == 0U &&
              summary.has_relationship_findings == 0U);
        uasset_world_ownership_report_release(report);
    }
}

void test_unresolved_external_findings(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/TestMap");
    CHECK(package != nullptr);
    if (package != nullptr) {
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> payload = build_world_payload(-1, swapped, script_end);
        CHECK(add_export(package.get(), CI_WORLD, 0, N_WORLD_EXPORT, payload, script_end, 4U) ==
              0U);
        uasset_world_ownership_report* report = nullptr;
        CHECK(uasset_package_validate_world_ownership(package.get(), &report, nullptr) ==
              UASSET_OK);
        CHECK(report != nullptr);
        if (report != nullptr) {
            uasset_world_ownership_finding_info info;
            std::string detail;
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                              &info, &detail));
            CHECK(info.source_export_index == 0U && info.target_package_index == -1 &&
                  info.is_unresolved_external == 1U &&
                  detail.find("PersistentLevel") != std::string::npos);
            uasset_world_ownership_summary summary;
            CHECK(uasset_world_ownership_report_get_summary(report, &summary, nullptr) ==
                  UASSET_OK);
            CHECK(summary.unresolved_external_finding_count == 1U &&
                  summary.has_unresolved_external_findings == 1U);
            uasset_world_ownership_report_release(report);
        }
    }

    PackageOwner external_package = make_package(swapped, GExternalActorPackagePath);
    CHECK(external_package != nullptr);
    if (external_package != nullptr) {
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> actor_payload =
            build_actor_payload(0, {-1}, {0}, {0}, swapped, script_end);
        CHECK(add_export(external_package.get(), CI_ACTOR, 0, N_ACTOR_A, actor_payload,
                         script_end) == 0U);
        std::vector<std::uint8_t> component_payload =
            build_component_payload({-1}, swapped, script_end);
        CHECK(add_export(external_package.get(), CI_ACTOR_COMPONENT, 1, N_COMPONENT_EXPORT,
                         component_payload, script_end) == 1U);
        uasset_world_ownership_report* report = nullptr;
        CHECK(uasset_package_validate_world_ownership(external_package.get(), &report, nullptr) ==
              UASSET_OK);
        CHECK(report != nullptr);
        if (report != nullptr) {
            uasset_world_ownership_summary summary;
            CHECK(uasset_world_ownership_report_get_summary(report, &summary, nullptr) ==
                  UASSET_OK);
            CHECK(summary.package_is_external_actor_package == 1U &&
                  summary.unresolved_external_finding_count == 2U &&
                  summary.has_unresolved_external_findings == 1U &&
                  !has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED));
            uasset_world_ownership_finding_info info;
            std::string detail;
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE,
                              &info, &detail));
            CHECK(info.is_unresolved_external == 1U);
            uasset_world_ownership_report_release(report);
        }
    }
}

void test_outer_chain_findings(bool swapped) {
    PackageOwner invalid_package = make_package(swapped, "/Game/Maps/TestMap");
    CHECK(invalid_package != nullptr);
    if (invalid_package != nullptr) {
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> empty_payload = build_empty_payload(swapped, script_end);
        CHECK(add_export(invalid_package.get(), CI_ACTOR, 99, N_ACTOR_A, empty_payload,
                         script_end) == 0U);
        uasset_world_ownership_report* report = nullptr;
        CHECK(uasset_package_validate_world_ownership(invalid_package.get(), &report, nullptr) ==
              UASSET_OK);
        CHECK(report != nullptr);
        if (report != nullptr) {
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID));
            uasset_world_ownership_summary summary;
            CHECK(uasset_world_ownership_report_get_summary(report, &summary, nullptr) ==
                  UASSET_OK);
            CHECK(summary.outer_chain_finding_count == 1U &&
                  summary.has_outer_chain_findings == 1U);
            uasset_world_ownership_report_release(report);
        }
    }

    PackageOwner cycle_package = make_package(swapped, "/Game/Maps/TestMap");
    CHECK(cycle_package != nullptr);
    if (cycle_package != nullptr) {
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> empty_payload = build_empty_payload(swapped, script_end);
        CHECK(add_export(cycle_package.get(), CI_ACTOR, 2, N_ACTOR_A, empty_payload, script_end) ==
              0U);
        CHECK(add_export(cycle_package.get(), CI_ACTOR, 1, N_ACTOR_B, empty_payload, script_end) ==
              1U);
        uasset_world_ownership_report* report = nullptr;
        CHECK(uasset_package_validate_world_ownership(cycle_package.get(), &report, nullptr) ==
              UASSET_OK);
        CHECK(report != nullptr);
        if (report != nullptr) {
            CHECK(
                has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC));
            uasset_world_ownership_report_release(report);
        }
    }
}

void test_relationship_mismatches(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/TestMap");
    CHECK(package != nullptr);
    if (package != nullptr) {
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> empty_payload = build_empty_payload(swapped, script_end);
        CHECK(add_export(package.get(), CI_ACTOR, 0, N_ACTOR_B, empty_payload, script_end) == 0U);
        std::vector<std::uint8_t> world_payload = build_world_payload(1, swapped, script_end);
        CHECK(add_export(package.get(), CI_WORLD, 0, N_WORLD_EXPORT, world_payload, script_end,
                         4U) == 1U);
        std::vector<std::uint8_t> level_payload = build_level_payload(1, swapped, script_end);
        CHECK(add_export(package.get(), CI_LEVEL, 1, N_LEVEL_EXPORT, level_payload, script_end) ==
              2U);
        std::vector<std::uint8_t> actor_payload =
            build_actor_payload(4, {3}, {4}, {3}, swapped, script_end);
        CHECK(add_export(package.get(), CI_ACTOR, 3, N_ACTOR_A, actor_payload, script_end) == 3U);
        std::vector<std::uint8_t> component_payload =
            build_component_payload({4}, swapped, script_end);
        CHECK(add_export(package.get(), CI_ACTOR_COMPONENT, 2, N_COMPONENT_EXPORT,
                         component_payload, script_end) == 4U);
        uasset_world_ownership_report* report = nullptr;
        CHECK(uasset_package_validate_world_ownership(package.get(), &report, nullptr) ==
              UASSET_OK);
        CHECK(report != nullptr);
        if (report != nullptr) {
            CHECK(has_finding(
                report, UASSET_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_CLASS_MISMATCH));
            CHECK(has_finding(report,
                              UASSET_WORLD_OWNERSHIP_FINDING_LEVEL_WORLD_SETTINGS_CLASS_MISMATCH));
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED));
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR));
            CHECK(has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_CHILD_NOT_ACTOR));
            CHECK(
                has_finding(report, UASSET_WORLD_OWNERSHIP_FINDING_ACTOR_COMPONENT_NOT_COMPONENT));
            CHECK(has_finding(
                report, UASSET_WORLD_OWNERSHIP_FINDING_COMPONENT_ASSET_USER_DATA_CLASS_MISMATCH));
            uasset_world_ownership_summary summary;
            CHECK(uasset_world_ownership_report_get_summary(report, &summary, nullptr) ==
                  UASSET_OK);
            CHECK(summary.relationship_finding_count > 0U &&
                  summary.has_relationship_findings == 1U);
            uasset_world_ownership_report_release(report);
        }
    }
}

void test_argument_errors() {
    uasset_world_ownership_report* report = nullptr;
    CHECK(uasset_package_validate_world_ownership(nullptr, &report, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    PackageOwner package = make_package(false, "/Game/Maps/TestMap");
    CHECK(package != nullptr);
    if (package != nullptr) {
        CHECK(uasset_package_validate_world_ownership(package.get(), nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    CHECK(uasset_world_ownership_report_finding_count(nullptr) == 0U);
    CHECK(uasset_world_ownership_report_get_summary(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_ownership_report_get_finding(nullptr, 0U, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_ownership_report_release(nullptr);
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_valid_world_ownership(is_swapped);
        test_unresolved_external_findings(is_swapped);
        test_outer_chain_findings(is_swapped);
        test_relationship_mismatches(is_swapped);
    }
    test_argument_errors();
    return GFailures == 0 ? 0 : 1;
}

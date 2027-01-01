// SPDX-License-Identifier: MPL-2.0

#include "support/world/class_ancestry_fixture.h"
#include "world/class_ancestry.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace {

using namespace class_ancestry_fixture;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr const char* GLocalPath = "/Game/Local";
constexpr const char* GExternalPath = "/Game/Ext";
constexpr const char* GActorPath = "/Script/Engine.Actor";
constexpr const char* GActorComponentPath = "/Script/Engine.ActorComponent";
constexpr const char* GSceneComponentPath = "/Script/Engine.SceneComponent";

struct ContextOwner {
    uasset_external_schema_context* context = nullptr;

    ~ContextOwner() {
        uasset_external_schema_context_release(context);
    }
};

bool create_context(ContextOwner& owner, std::uint32_t max_inheritance_depth) {
    if (max_inheritance_depth == 0U) {
        return uasset_external_schema_context_create(nullptr, &owner.context, nullptr) == UASSET_OK;
    }
    uasset_external_schema_context_limits limits;
    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits);
    limits.max_inheritance_depth = max_inheritance_depth;
    return uasset_external_schema_context_create(&limits, &owner.context, nullptr) == UASSET_OK;
}

uasset_status resolve_ref(const Fixture& fixture, std::int32_t class_reference,
                          const char* base_path, uasset_external_schema_context* context,
                          uasset_class_ancestry_info& info, uasset_error* error = nullptr) {
    std::memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    return uasset_package_resolve_class_ancestry(fixture.package.get(), class_reference, base_path,
                                                 context, &info, error);
}

uasset_status resolve_export(const Fixture& fixture, std::uint32_t export_index,
                             const char* base_path, uasset_external_schema_context* context,
                             uasset_class_ancestry_info& info, uasset_error* error = nullptr) {
    std::memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    return uasset_package_resolve_export_class_ancestry(fixture.package.get(), export_index,
                                                        base_path, context, &info, error);
}

void test_local_direct_and_chain(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));

    uasset_class_ancestry_info info;
    CHECK(resolve_ref(fixture, actor, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH);
    CHECK(info.depth == 0U && info.matched_via_import_path == 1U);
    CHECK(info.terminal_is_import == 1U && info.terminal_export_index == UINT32_MAX);
    CHECK(info.terminal_package == fixture.package.get() && info.terminal_package_id == 0U);
    CHECK(info.used_table_super == 0U && info.used_payload_super == 0U &&
          info.payload_verified == 0U);

    std::uint32_t mid_index = 0U;
    CHECK(add_uclass_export(fixture, "MidClass", actor, actor, mid_index));
    const std::int32_t mid_ref = static_cast<std::int32_t>(mid_index) + 1;
    std::uint32_t derived_index = 0U;
    CHECK(add_uclass_export(fixture, "DerivedClass", mid_ref, mid_ref, derived_index));

    CHECK(resolve_export(fixture, derived_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 2U);
    CHECK(info.matched_via_import_path == 1U && info.terminal_is_import == 1U);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 1U);

    // Exact export subject match is compatible at depth zero.
    CHECK(resolve_export(fixture, derived_index, "/Game/Local.DerivedClass", nullptr, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U &&
          info.terminal_export_index == derived_index && info.terminal_is_import == 0U &&
          info.terminal_package == fixture.package.get() && info.terminal_package_id == 0U);

    // Case-insensitive canonical path comparison.
    CHECK(resolve_export(fixture, derived_index, "/game/local.derivedclass", nullptr, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U);

    // Chain root is confirmed incompatible.
    std::uint32_t root_index = 0U;
    CHECK(add_uclass_export(fixture, "RootClass", 0, 0, root_index));
    CHECK(resolve_export(fixture, root_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_INCOMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_CHAIN_ROOT);
    CHECK(info.depth == 0U && info.terminal_export_index == root_index &&
          info.terminal_is_import == 0U);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 1U);

    // Raw class reference to a chain root whose path equals base still matches directly.
    CHECK(resolve_export(fixture, root_index, "/Game/Local.RootClass", nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U);
}

void test_object_instances_and_class_subject(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    std::int32_t component = 0;
    std::int32_t scene = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));
    CHECK(add_object_import(fixture, "/Script/Engine", "ActorComponent", false, component));
    CHECK(add_object_import(fixture, "/Script/Engine", "SceneComponent", false, scene));

    std::uint32_t instance_index = 0U;
    CHECK(add_raw_export(fixture, actor, "ActorInstance", {}, 0, instance_index));

    uasset_class_ancestry_info info;
    // Export helper classifies an instance by its class_index ancestry.
    CHECK(resolve_export(fixture, instance_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 0U &&
          info.matched_via_import_path == 1U && info.terminal_is_import == 1U);

    // Raw class reference to a non-class export is not compatible.
    CHECK(resolve_ref(fixture, static_cast<std::int32_t>(instance_index) + 1, GActorPath, nullptr,
                      info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_NOT_A_CLASS);
    CHECK(info.terminal_export_index == instance_index && info.terminal_is_import == 0U);

    // Component base paths are arbitrary canonical paths; no hardcoded list is needed.
    CHECK(resolve_export(fixture, instance_index, GActorComponentPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);

    // A local class export is the subject itself, not its imported metaclass.
    std::uint32_t class_index = 0U;
    CHECK(add_uclass_export(fixture, "CustomActor", actor, actor, class_index));
    CHECK(resolve_export(fixture, class_index, "/Game/Local.CustomActor", nullptr, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U);
    CHECK(resolve_export(fixture, class_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 1U);
    (void)scene;

    // A class_index-zero export is an exact UClass subject.
    std::uint32_t zero_class_index = 0U;
    CHECK(add_export_entry(fixture, 0, "ZeroClass",
                           class_res_fixture::make_class_or_struct_payload(
                               swapped, fixture.package.get(), fixture.names, actor, {}, true),
                           0, actor, zero_class_index));
    CHECK(zero_class_index != UINT32_MAX);
    CHECK(resolve_export(fixture, zero_class_index, "/Game/Local.ZeroClass", nullptr, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U &&
          info.terminal_export_index == zero_class_index && info.terminal_is_import == 0U);
    CHECK(resolve_export(fixture, zero_class_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 1U &&
          info.terminal_is_import == 1U);
}

void test_live_instance_class_ancestry(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    std::int32_t scene = 0;
    std::int32_t level = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));
    CHECK(add_object_import(fixture, "/Script/Engine", "SceneComponent", false, scene));
    CHECK(add_object_import(fixture, "/Script/Engine", "Level", false, level));

    const auto resolve_instance = [&](std::uint32_t export_index, const char* base_path,
                                      libuasset::ClassAncestryResult& out) {
        out = libuasset::resolve_export_instance_class_ancestry(
            fixture.package->package, fixture.package.get(), export_index, base_path, nullptr);
    };

    // A UClass export whose super chain reaches Actor is not a live Actor.
    std::uint32_t actor_class = 0U;
    CHECK(add_uclass_export(fixture, "CustomActor", actor, actor, actor_class));
    libuasset::ClassAncestryResult instance;
    resolve_instance(actor_class, GActorPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state == libuasset::ClassAncestryState::unresolved);
    CHECK(instance.reason == libuasset::ClassAncestryReason::import_package_unregistered);
    CHECK(instance.state != libuasset::ClassAncestryState::confirmed_compatible);

    // Class-object ancestry API remains correct for the same class export.
    uasset_class_ancestry_info class_info;
    CHECK(resolve_export(fixture, actor_class, GActorPath, nullptr, class_info) == UASSET_OK);
    CHECK(class_info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);

    // A class under SceneComponent or Level super is likewise not a live instance.
    std::uint32_t scene_class = 0U;
    CHECK(add_uclass_export(fixture, "CustomScene", scene, scene, scene_class));
    resolve_instance(scene_class, GSceneComponentPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state != libuasset::ClassAncestryState::confirmed_compatible);

    std::uint32_t level_class = 0U;
    CHECK(add_uclass_export(fixture, "CustomLevel", level, level, level_class));
    resolve_instance(level_class, "/Script/Engine.Level", instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state != libuasset::ClassAncestryState::confirmed_compatible);

    // A BlueprintGeneratedClass export resolves via its metaclass, not its super chain.
    std::uint32_t bp_class = 0U;
    CHECK(add_blueprint_class_export(fixture, "BP_ActorLike", "/Script/Engine",
                                     "BlueprintGeneratedClass", actor, actor, bp_class));
    resolve_instance(bp_class, GActorPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state != libuasset::ClassAncestryState::confirmed_compatible);

    // A class_index-zero exact UClass is an instance of UClass only, never Actor.
    std::uint32_t zero_class = 0U;
    CHECK(add_export_entry(fixture, 0, "ZeroCustomActor",
                           class_res_fixture::make_class_or_struct_payload(
                               swapped, fixture.package.get(), fixture.names, actor, {}, true),
                           0, actor, zero_class));
    resolve_instance(zero_class, GActorPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state == libuasset::ClassAncestryState::confirmed_incompatible);
    CHECK(instance.reason == libuasset::ClassAncestryReason::chain_root);
    resolve_instance(zero_class, "/Script/CoreUObject.Class", instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state == libuasset::ClassAncestryState::confirmed_compatible);
    CHECK(instance.reason == libuasset::ClassAncestryReason::base_match);
    CHECK(instance.depth == 0U);

    // Ordinary instance exports still resolve through their class_index.
    std::uint32_t actor_instance = 0U;
    CHECK(add_raw_export(fixture, actor, "LiveActor", {}, 0, actor_instance));
    resolve_instance(actor_instance, GActorPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state == libuasset::ClassAncestryState::confirmed_compatible);
    CHECK(instance.reason == libuasset::ClassAncestryReason::base_match);

    std::uint32_t custom_instance = 0U;
    CHECK(add_raw_export(fixture, static_cast<std::int32_t>(actor_class) + 1, "CustomActorInstance",
                         {}, 0, custom_instance));
    resolve_instance(custom_instance, GActorPath, instance);
    CHECK(instance.error.category == libuasset::ErrorCategory::none);
    CHECK(instance.state == libuasset::ClassAncestryState::confirmed_compatible);
}

void test_blueprint_generated_class_chain(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));
    std::uint32_t bp_index = 0U;
    CHECK(add_blueprint_class_export(fixture, "BP_Character", "/Script/Engine",
                                     "BlueprintGeneratedClass", actor, actor, bp_index));
    CHECK(bp_index != UINT32_MAX);
    uasset_class_ancestry_info info;
    CHECK(resolve_export(fixture, bp_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 1U);
    CHECK(info.terminal_is_import == 1U && info.used_table_super == 1U &&
          info.used_payload_super == 1U && info.payload_verified == 1U);
    CHECK(resolve_export(fixture, bp_index, "/Game/Local.BP_Character", nullptr, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 0U);
}

void test_imports_and_external_context(bool swapped) {
    Fixture local = create_fixture(swapped, GLocalPath);
    Fixture external = create_fixture(swapped, GExternalPath);
    CHECK(local.package != nullptr && external.package != nullptr);
    if (local.package == nullptr || external.package == nullptr) {
        return;
    }
    std::uint32_t ext_base = 0U;
    CHECK(add_uclass_export(external, "ExtBase", 0, 0, ext_base));
    const std::int32_t ext_base_ref = static_cast<std::int32_t>(ext_base) + 1;
    std::uint32_t ext_derived = 0U;
    CHECK(add_uclass_export(external, "ExtDerived", ext_base_ref, ext_base_ref, ext_derived));

    std::int32_t imported = 0;
    CHECK(add_object_import(local, GExternalPath, "ExtDerived", false, imported));

    uasset_class_ancestry_info info;
    // Direct import path match works without any context and needs no registration.
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtDerived", nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 0U);
    CHECK(info.matched_via_import_path == 1U && info.terminal_is_import == 1U);
    CHECK(info.terminal_export_index == UINT32_MAX &&
          info.terminal_package == local.package.get() && info.terminal_package_id == 0U);

    // Without a context an imported custom class cannot follow its parent.
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtBase", nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);
    CHECK(info.terminal_is_import == 1U && info.depth == 0U);

    ContextOwner context;
    CHECK(create_context(context, 0U));
    CHECK(uasset_external_schema_context_add_package(context.context, GExternalPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtBase", context.context, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 1U);
    CHECK(info.terminal_export_index == ext_base && info.terminal_is_import == 0U);
    CHECK(info.terminal_package == external.package.get() && info.terminal_package_id != 0U);
    CHECK(info.matched_via_import_path == 0U && info.used_table_super == 1U &&
          info.used_payload_super == 1U && info.payload_verified == 1U);
    const std::uint64_t first_id = info.terminal_package_id;

    // Removing and re-adding observes fresh registration state with no stale result.
    CHECK(uasset_external_schema_context_remove_package(context.context, GExternalPath, nullptr) ==
          UASSET_OK);
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtBase", context.context, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);
    CHECK(uasset_external_schema_context_add_package(context.context, GExternalPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtBase", context.context, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE &&
          info.terminal_package_id != first_id);
    CHECK(uasset_external_schema_context_clear(context.context, nullptr) == UASSET_OK);
    CHECK(resolve_ref(local, imported, "/Game/Ext.ExtBase", context.context, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);
}

void test_import_failures_and_cycles(bool swapped) {
    Fixture local = create_fixture(swapped, GLocalPath);
    CHECK(local.package != nullptr);
    if (local.package == nullptr) {
        return;
    }
    std::int32_t missing_import = 0;
    CHECK(add_object_import(local, GExternalPath, "MissingClass", false, missing_import));
    std::int32_t ambiguous_import = 0;
    CHECK(add_object_import(local, GExternalPath, "DupClass", false, ambiguous_import));
    std::int32_t cycle_import = 0;
    CHECK(add_object_import(local, GExternalPath, "ExtCycle", false, cycle_import));

    // Unregistered package.
    uasset_class_ancestry_info info;
    CHECK(resolve_ref(local, missing_import, "/Game/Ext.Base", nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);

    ContextOwner context;
    CHECK(create_context(context, 0U));
    {
        Fixture empty_external = create_fixture(swapped, GExternalPath);
        CHECK(uasset_external_schema_context_add_package(context.context, GExternalPath,
                                                         empty_external.package.get(),
                                                         nullptr) == UASSET_OK);
        CHECK(resolve_ref(local, missing_import, "/Game/Ext.Base", context.context, info) ==
              UASSET_OK);
        CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
              info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_MISSING);
        CHECK(info.terminal_is_import == 1U);
        CHECK(uasset_external_schema_context_clear(context.context, nullptr) == UASSET_OK);
    }

    Fixture external = create_fixture(swapped, GExternalPath);
    CHECK(external.package != nullptr);
    if (external.package == nullptr) {
        return;
    }
    std::uint32_t dup_a = 0U;
    std::uint32_t dup_b = 0U;
    CHECK(add_uclass_export(external, "DupClass", 0, 0, dup_a));
    CHECK(add_uclass_export(external, "DupClass", 0, 0, dup_b));
    CHECK(uasset_external_schema_context_add_package(context.context, GExternalPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    CHECK(resolve_ref(local, ambiguous_import, "/Game/Ext.Base", context.context, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_AMBIGUOUS);
    CHECK(info.terminal_is_import == 1U);

    // Cycle across local and external packages.
    Fixture local_cycle = create_fixture(swapped, GLocalPath);
    Fixture external_cycle = create_fixture(swapped, GExternalPath);
    CHECK(local_cycle.package != nullptr && external_cycle.package != nullptr);
    if (local_cycle.package == nullptr || external_cycle.package == nullptr) {
        return;
    }
    std::int32_t local_to_external = 0;
    CHECK(add_object_import(local_cycle, GExternalPath, "ExtCycle", false, local_to_external));
    std::uint32_t local_class = 0U;
    CHECK(add_uclass_export(local_cycle, "LocalCycle", local_to_external, local_to_external,
                            local_class));
    std::int32_t external_to_local = 0;
    CHECK(add_object_import(external_cycle, GLocalPath, "LocalCycle", false, external_to_local));
    std::uint32_t external_class = 0U;
    CHECK(add_uclass_export(external_cycle, "ExtCycle", external_to_local, external_to_local,
                            external_class));
    CHECK(uasset_external_schema_context_clear(context.context, nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(
              context.context, GExternalPath, external_cycle.package.get(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(
              context.context, GLocalPath, local_cycle.package.get(), nullptr) == UASSET_OK);
    CHECK(resolve_export(local_cycle, local_class, "/Script/Engine.Actor", context.context, info) ==
          UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_CYCLE);
    CHECK(info.terminal_export_index == local_class && info.terminal_is_import == 0U);
    (void)cycle_import;

    // Depth limit with an explicit context budget.
    ContextOwner shallow;
    CHECK(create_context(shallow, 2U));
    Fixture chain = create_fixture(swapped, GLocalPath);
    CHECK(chain.package != nullptr);
    if (chain.package == nullptr) {
        return;
    }
    std::uint32_t base_index = 0U;
    CHECK(add_uclass_export(chain, "DepthBase", 0, 0, base_index));
    const std::int32_t base_ref = static_cast<std::int32_t>(base_index) + 1;
    std::uint32_t mid_index = 0U;
    CHECK(add_uclass_export(chain, "DepthMid", base_ref, base_ref, mid_index));
    const std::int32_t mid_ref = static_cast<std::int32_t>(mid_index) + 1;
    std::uint32_t top_index = 0U;
    CHECK(add_uclass_export(chain, "DepthTop", mid_ref, mid_ref, top_index));
    CHECK(resolve_export(chain, top_index, "/No.Match", shallow.context, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_DEPTH_LIMIT);
    CHECK(info.terminal_export_index == mid_index && info.depth == 1U);
}

void test_super_relation_provenance(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    std::int32_t other = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));
    CHECK(add_object_import(fixture, "/Script/Engine", "ActorComponent", false, other));

    uasset_class_ancestry_info info;
    // Both non-null but different semantic targets contradict.
    std::uint32_t mismatch_index = 0U;
    CHECK(add_uclass_export(fixture, "MismatchClass", actor, other, mismatch_index));
    CHECK(resolve_export(fixture, mismatch_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_SUPER_RELATION_CONTRADICTION);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 0U);
    CHECK(info.terminal_export_index == mismatch_index && info.depth == 0U);

    // One-side null contradictions preserve provenance and are not verified.
    std::uint32_t table_only_index = 0U;
    CHECK(add_uclass_export(fixture, "TableOnlyClass", actor, 0, table_only_index));
    CHECK(resolve_export(fixture, table_only_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_SUPER_RELATION_CONTRADICTION);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 0U);
    std::uint32_t payload_only_index = 0U;
    CHECK(add_uclass_export(fixture, "PayloadOnlyClass", 0, actor, payload_only_index));
    CHECK(resolve_export(fixture, payload_only_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          info.reason == UASSET_CLASS_ANCESTRY_REASON_SUPER_RELATION_CONTRADICTION);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 0U);

    // Unsupported native payload version falls back to the table SuperIndex.
    Fixture old_version = create_fixture(swapped, GLocalPath);
    CHECK(old_version.package != nullptr);
    if (old_version.package == nullptr) {
        return;
    }
    old_version.package->package.summary.versions.ue5 = 999;
    std::int32_t old_actor = 0;
    CHECK(add_object_import(old_version, "/Script/Engine", "Actor", false, old_actor));
    std::uint32_t old_index = 0U;
    CHECK(add_uclass_export(old_version, "OldClass", old_actor, old_actor, old_index));
    CHECK(resolve_export(old_version, old_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 1U);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 0U &&
          info.payload_verified == 0U);

    // Legacy pre-FProperties payloads decode through the legacy layout, so
    // their SuperStruct is verified against the table entry.
    Fixture legacy = create_fixture(swapped, GLocalPath);
    CHECK(legacy.package != nullptr);
    if (legacy.package == nullptr) {
        return;
    }
    CHECK(!legacy.package->package.summary.custom_versions.entries().empty());
    legacy.package->package.summary.custom_versions.entries()[0].version = 3;
    std::int32_t legacy_actor = 0;
    CHECK(add_object_import(legacy, "/Script/Engine", "Actor", false, legacy_actor));
    std::uint32_t legacy_index = 0U;
    CHECK(add_uclass_export(legacy, "LegacyClass", legacy_actor, legacy_actor, legacy_index));
    CHECK(resolve_export(legacy, legacy_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);
    CHECK(info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH && info.depth == 1U);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 1U &&
          info.payload_verified == 1U);

    // Unavailable payload also falls back to the table SuperIndex.
    std::uint32_t clear_index = 0U;
    CHECK(add_uclass_export(fixture, "NoPayloadClass", actor, actor, clear_index));
    clear_export_payload(fixture, clear_index);
    CHECK(resolve_export(fixture, clear_index, GActorPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE && info.depth == 1U);
    CHECK(info.used_table_super == 1U && info.used_payload_super == 0U &&
          info.payload_verified == 0U);
}

void test_malformed_import_chains(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));

    const std::uint32_t cycle_import_index = uasset_package_import_count(fixture.package.get());
    const std::int32_t cycle_outer = -static_cast<std::int32_t>(cycle_import_index) - 1;
    std::int32_t cycle_ref = 0;
    CHECK(add_plain_import(fixture, "CycleImport", cycle_outer, cycle_ref));
    CHECK(cycle_ref == cycle_outer);

    std::int32_t out_of_range_ref = 0;
    CHECK(add_plain_import(fixture, "OutOfRangeImport", 999, out_of_range_ref));

    // A top-level import with no package segment identifies no package object.
    std::int32_t bad_shape_ref = 0;
    CHECK(add_plain_import(fixture, "ShapeImport", 0, bad_shape_ref));

    const auto expect_malformed = [&](std::int32_t reference) {
        uasset_class_ancestry_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info);
        const uasset_class_ancestry_info sentinel = info;
        uasset_error error;
        std::memset(&error, 0xA5, sizeof(error));
        const uasset_status status = uasset_package_resolve_class_ancestry(
            fixture.package.get(), reference, GActorPath, nullptr, &info, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(error.no_output == 1U);
        CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    };
    expect_malformed(cycle_ref);
    expect_malformed(out_of_range_ref);
    expect_malformed(bad_shape_ref);

    // A malformed import chain used as a class super is also a structured error.
    std::uint32_t bad_super_user = 0U;
    CHECK(add_uclass_export(fixture, "BadImportSuper", cycle_ref, cycle_ref, bad_super_user));
    uasset_class_ancestry_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_class_ancestry_info sentinel = info;
    uasset_error error;
    CHECK(uasset_package_resolve_export_class_ancestry(fixture.package.get(), bad_super_user,
                                                       GActorPath, nullptr, &info,
                                                       &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE && error.no_output == 1U);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
}

void test_object_reference_resolution(bool swapped) {
    Fixture local = create_fixture(swapped, GLocalPath);
    CHECK(local.package != nullptr);
    if (local.package == nullptr) {
        return;
    }
    std::uint32_t local_export = 0U;
    CHECK(add_uclass_export(local, "LocalClass", 0, 0, local_export));
    const std::int32_t local_ref = static_cast<std::int32_t>(local_export) + 1;

    libuasset::ObjectReferenceResolution resolved = libuasset::resolve_object_reference(
        local.package->package, local.package.get(), local_ref, nullptr);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::resolved_local_export);
    CHECK(resolved.package == &local.package->package && resolved.handle == local.package.get() &&
          resolved.package_id == 0U);
    CHECK(resolved.export_index == local_export && resolved.package_path == GLocalPath &&
          resolved.object_path == "/Game/Local.LocalClass");
    CHECK(resolved.error.category == libuasset::ErrorCategory::none);

    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(), 0,
                                                   nullptr);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::null_reference);
    CHECK(resolved.package == nullptr && resolved.export_index == UINT32_MAX &&
          resolved.package_id == UINT64_MAX &&
          resolved.error.category == libuasset::ErrorCategory::none);

    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(), 999,
                                                   nullptr);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::malformed);
    CHECK(resolved.error.category == libuasset::ErrorCategory::invalid_argument);

    Fixture external = create_fixture(swapped, GExternalPath);
    CHECK(external.package != nullptr);
    if (external.package == nullptr) {
        return;
    }
    std::uint32_t ext_export = 0U;
    CHECK(add_uclass_export(external, "ExtTarget", 0, 0, ext_export));
    std::uint32_t dup_a = 0U;
    std::uint32_t dup_b = 0U;
    CHECK(add_uclass_export(external, "DupObject", 0, 0, dup_a));
    CHECK(add_uclass_export(external, "DupObject", 0, 0, dup_b));

    std::int32_t imported = 0;
    std::int32_t missing_import = 0;
    std::int32_t ambiguous_import = 0;
    CHECK(add_object_import(local, GExternalPath, "ExtTarget", false, imported));
    CHECK(add_object_import(local, GExternalPath, "MissingObject", false, missing_import));
    CHECK(add_object_import(local, GExternalPath, "DupObject", false, ambiguous_import));

    ContextOwner context;
    CHECK(create_context(context, 0U));
    CHECK(uasset_external_schema_context_add_package(context.context, GExternalPath,
                                                     external.package.get(), nullptr) == UASSET_OK);

    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(),
                                                   imported, context.context);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::resolved_external_export);
    CHECK(resolved.package == &external.package->package &&
          resolved.handle == external.package.get() && resolved.package_id != 0U);
    CHECK(resolved.export_index == ext_export && resolved.package_path == GExternalPath &&
          resolved.registered_package_path == GExternalPath &&
          resolved.object_path == "/Game/Ext.ExtTarget");
    CHECK(resolved.error.category == libuasset::ErrorCategory::none);
    const std::uint64_t external_id = resolved.package_id;

    // Context absent or empty observes unregistered package.
    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(),
                                                   imported, nullptr);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::unregistered_package);
    CHECK(resolved.package == nullptr && resolved.package_id == UINT64_MAX &&
          resolved.export_index == UINT32_MAX && resolved.package_path == GExternalPath &&
          resolved.object_path == "/Game/Ext.ExtTarget");
    CHECK(resolved.error.category == libuasset::ErrorCategory::none);

    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(),
                                                   missing_import, context.context);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::export_missing);
    CHECK(resolved.package == &external.package->package && resolved.package_id == external_id &&
          resolved.export_index == UINT32_MAX && resolved.package_path == GExternalPath &&
          resolved.object_path == "/Game/Ext.MissingObject");
    CHECK(resolved.error.category == libuasset::ErrorCategory::none);

    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(),
                                                   ambiguous_import, context.context);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::export_ambiguous);
    CHECK(resolved.package == &external.package->package && resolved.package_id == external_id &&
          resolved.export_index == UINT32_MAX && resolved.package_path == GExternalPath &&
          resolved.object_path == "/Game/Ext.DupObject");
    CHECK(resolved.error.category == libuasset::ErrorCategory::none);

    const std::uint32_t cycle_import_index = uasset_package_import_count(local.package.get());
    const std::int32_t cycle_outer = -static_cast<std::int32_t>(cycle_import_index) - 1;
    std::int32_t cycle_ref = 0;
    CHECK(add_plain_import(local, "CycleObject", cycle_outer, cycle_ref));
    resolved = libuasset::resolve_object_reference(local.package->package, local.package.get(),
                                                   cycle_ref, context.context);
    CHECK(resolved.status == libuasset::ObjectReferenceStatus::malformed);
    CHECK(resolved.error.category == libuasset::ErrorCategory::malformed_structure &&
          !resolved.error.message.empty());
    CHECK(resolved.package == nullptr && resolved.export_index == UINT32_MAX);
}

void test_errors_and_validation(bool swapped) {
    Fixture fixture = create_fixture(swapped, GLocalPath);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    std::int32_t actor = 0;
    CHECK(add_object_import(fixture, "/Script/Engine", "Actor", false, actor));

    uasset_class_ancestry_info info;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));

    // Malformed stored SuperIndex is a structured error, not semantic fallback.
    std::uint32_t bad_super_index = 0U;
    CHECK(add_export_entry(fixture, class_res_fixture::GClassImportReference, "BadSuper",
                           class_res_fixture::make_class_or_struct_payload(
                               swapped, fixture.package.get(), fixture.names, 0, {}, true),
                           0, 999, bad_super_index));
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_class_ancestry_info sentinel = info;
    CHECK(uasset_package_resolve_export_class_ancestry(fixture.package.get(), bad_super_index,
                                                       GActorPath, nullptr, &info,
                                                       &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);

    // Malformed payload is an error and must not fall back to the table super.
    std::uint32_t bad_payload_index = 0U;
    CHECK(add_raw_export(fixture, class_res_fixture::GClassImportReference, "BadPayload", {1U, 2U},
                         0, bad_payload_index));
    CHECK(resolve_export(fixture, bad_payload_index, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);

    // Out-of-range payload SuperStruct is malformed payload data.
    std::uint32_t bad_payload_super_index = 0U;
    CHECK(add_uclass_export(fixture, "BadPayloadSuper", 0, 999, bad_payload_super_index));
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_class_ancestry_info payload_super_sentinel = info;
    CHECK(uasset_package_resolve_export_class_ancestry(
              fixture.package.get(), bad_payload_super_index, GActorPath, nullptr, &info, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&info, &payload_super_sentinel, sizeof(info)) == 0);

    // Malformed class index in stored export data.
    std::uint32_t bad_class_index = 0U;
    CHECK(add_raw_export(fixture, 999, "BadClass", {}, 0, bad_class_index));
    CHECK(resolve_export(fixture, bad_class_index, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    // ClassIndex zero with a non-UClass payload fails closed.
    std::uint32_t zero_bad_payload = 0U;
    CHECK(add_raw_export(fixture, 0, "ZeroBadPayload", {1U, 2U}, 0, zero_bad_payload));
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_class_ancestry_info zero_sentinel = info;
    CHECK(uasset_package_resolve_export_class_ancestry(fixture.package.get(), zero_bad_payload,
                                                       GActorPath, nullptr, &info,
                                                       &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&info, &zero_sentinel, sizeof(info)) == 0);
    libuasset::ClassAncestryResult zero_instance =
        libuasset::resolve_export_instance_class_ancestry(
            fixture.package->package, fixture.package.get(), zero_bad_payload, GActorPath, nullptr);
    CHECK(zero_instance.error.category != libuasset::ErrorCategory::none);

    // ClassIndex zero with a UScriptStruct payload fails as non-class/malformed.
    std::uint32_t zero_struct_payload = 0U;
    CHECK(add_export_entry(fixture, 0, "ZeroStructPayload",
                           class_res_fixture::make_class_or_struct_payload(
                               swapped, fixture.package.get(), fixture.names, 0, {}, false),
                           0, 0, zero_struct_payload));
    CHECK(resolve_export(fixture, zero_struct_payload, GActorPath, nullptr, info, &error) !=
          UASSET_OK);

    // Invalid and out-of-range API references are argument errors.
    CHECK(resolve_ref(fixture, 0, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(resolve_ref(fixture, 999, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(resolve_ref(fixture, -999, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(resolve_export(fixture, 999, GActorPath, nullptr, info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(resolve_ref(fixture, actor, "", nullptr, info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(resolve_ref(fixture, actor, "NotCanonical", nullptr, info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    // struct_size validation and unchanged output on failure.
    const std::uint32_t saved_size = info.struct_size;
    (void)saved_size;
    std::memset(&info, 0x33, sizeof(info));
    info.struct_size = sizeof(info) - 1U;
    const uasset_class_ancestry_info small_sentinel = info;
    CHECK(uasset_package_resolve_class_ancestry(fixture.package.get(), actor, GActorPath, nullptr,
                                                &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &small_sentinel, sizeof(info)) == 0);

    // Zero struct_size is accepted and populated on success.
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_resolve_class_ancestry(fixture.package.get(), actor, GActorPath, nullptr,
                                                &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE);

    // Null argument validation.
    CHECK(uasset_package_resolve_class_ancestry(nullptr, actor, GActorPath, nullptr, &info,
                                                nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_class_ancestry(fixture.package.get(), actor, nullptr, nullptr,
                                                &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_class_ancestry(fixture.package.get(), actor, GActorPath, nullptr,
                                                nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_export_class_ancestry(nullptr, 0U, GActorPath, nullptr, &info,
                                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_export_class_ancestry(fixture.package.get(), 0U, nullptr, nullptr,
                                                       &info,
                                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    // Missing target paths are never compatible.
    std::uint32_t root_index = 0U;
    CHECK(add_uclass_export(fixture, "Unrelated", 0, 0, root_index));
    CHECK(resolve_export(fixture, root_index, GSceneComponentPath, nullptr, info) == UASSET_OK);
    CHECK(info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_INCOMPATIBLE);
    (void)GSceneComponentPath;
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_local_direct_and_chain(is_swapped);
        test_object_instances_and_class_subject(is_swapped);
        test_live_instance_class_ancestry(is_swapped);
        test_blueprint_generated_class_chain(is_swapped);
        test_imports_and_external_context(is_swapped);
        test_import_failures_and_cycles(is_swapped);
        test_super_relation_provenance(is_swapped);
        test_malformed_import_chains(is_swapped);
        test_object_reference_resolution(is_swapped);
        test_errors_and_validation(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

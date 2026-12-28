// SPDX-License-Identifier: MPL-2.0

#include "support/world/world_semantics_context_fixture.h"

namespace {

using namespace world_semantics_context_test;
using namespace world_scene_semantics_test;

constexpr const char* GExtPath = "/Game/Ext";

std::uint32_t add_actors_level(PackageBuilder& builder, const WorldNames& names,
                               std::int32_t level_class, const std::vector<std::int32_t>& refs,
                               const char* object_name) {
    Bytes tags;
    Bytes array;
    world_scene_fixture::put_object_ref_array(array, refs, builder.swapped);
    world_scene_fixture::put_array_tag(tags, names.actors, names.array_property,
                                       names.object_property, array, builder.swapped);
    world_scene_fixture::put_none_tag(tags, builder.swapped);
    return builder.add_tagged_export(level_class, object_name, 0, tags);
}

void test_context_ownership(bool swapped) {
    PackageBuilder external(swapped);
    set_package_path(external, GExtPath);
    std::int32_t ext_actor = external.add_class_import("/Script/Engine", "Actor");
    std::int32_t ext_level = external.add_class_import("/Script/Engine", "Level");
    std::int32_t ext_component = external.add_class_import("/Script/Engine", "ActorComponent");
    std::int32_t ext_scene = external.add_class_import("/Script/Engine", "SceneComponent");
    const std::uint32_t ext_actor_class =
        add_local_class(external, "ExternalActor", ext_actor, ext_actor);
    const std::uint32_t ext_level_class =
        add_local_class(external, "ExternalLevel", ext_level, ext_level);
    const std::uint32_t ext_component_class =
        add_local_class(external, "ExternalActorComponent", ext_component, ext_component);
    const std::uint32_t ext_scene_class =
        add_local_class(external, "ExternalSceneComponent", ext_scene, ext_scene);
    CHECK(ext_actor_class != UINT32_MAX && ext_level_class != UINT32_MAX &&
          ext_component_class != UINT32_MAX && ext_scene_class != UINT32_MAX);

    PackageBuilder local(swapped);
    WorldNames names = add_world_names(local);
    std::int32_t imported_actor = local.add_class_import(GExtPath, "ExternalActor");
    std::int32_t imported_level = local.add_class_import(GExtPath, "ExternalLevel");
    std::int32_t imported_component = local.add_class_import(GExtPath, "ExternalActorComponent");
    std::int32_t imported_scene = local.add_class_import(GExtPath, "ExternalSceneComponent");
    const std::uint32_t local_actor_class =
        add_local_class(local, "DerivedActor", imported_actor, imported_actor);
    const std::uint32_t local_level_class =
        add_local_class(local, "DerivedLevel", imported_level, imported_level);
    const std::uint32_t local_component_class =
        add_local_class(local, "DerivedActorComponent", imported_component, imported_component);
    const std::uint32_t local_scene_class =
        add_local_class(local, "DerivedSceneComponent", imported_scene, imported_scene);
    CHECK(local_actor_class != UINT32_MAX && local_level_class != UINT32_MAX &&
          local_component_class != UINT32_MAX && local_scene_class != UINT32_MAX);

    const std::uint32_t level_export =
        add_actors_level(local, names, export_ref(local_level_class), {}, "DerivedLevelExport");
    CHECK(level_export != UINT32_MAX);
    const std::uint32_t actor_export = local.add_tagged_export(
        export_ref(local_actor_class), "DerivedActorExport", export_ref(level_export), {});
    const std::uint32_t root_scene = local.add_tagged_export(
        export_ref(local_scene_class), "DerivedRootScene", export_ref(actor_export), {});
    const std::uint32_t component_export = local.add_tagged_export(
        export_ref(local_component_class), "DerivedComponent", export_ref(actor_export), {});

    ContextOwner context;
    CHECK(create_context(context));
    CHECK(add_context_package(context, GExtPath, external.package.get()));

    uasset_actor_containment_info containment;
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment);
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              nullptr, &containment, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(containment.struct_size == sizeof(containment));
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              context.context, &containment,
                                                              nullptr) == UASSET_OK);
    CHECK(containment.state == UASSET_ACTOR_CONTAINMENT_LOCAL_LEVEL &&
          containment.has_local_level_outer == 1U &&
          containment.outer_export_index == level_export &&
          containment.outer_ref == export_ref(level_export));

    uasset_component_owner_info owner;
    std::memset(&owner, 0x5A, sizeof(owner));
    owner.struct_size = sizeof(owner);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            nullptr, &owner, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner,
                                                            nullptr) == UASSET_OK);
    CHECK(owner.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR && owner.has_actor_export == 1U &&
          owner.actor_export_index == actor_export && owner.actor_ref == export_ref(actor_export));

    // The same owner query also accepts a proved SceneComponent start object.
    const std::uint32_t scene_component_export = local.add_tagged_export(
        export_ref(local_scene_class), "DerivedSceneComponentExport", export_ref(actor_export), {});
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(),
                                                            scene_component_export, context.context,
                                                            &owner, nullptr) == UASSET_OK);
    CHECK(owner.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
          owner.actor_export_index == actor_export);

    const std::uint32_t owned_root =
        local.add_tagged_export(export_ref(local_scene_class), "DerivedOwnedRoot", 0, {});
    Bytes owned_root_tags;
    world_scene_fixture::put_object_tag(owned_root_tags, names.root_component,
                                        names.object_property, export_ref(owned_root), swapped);
    world_scene_fixture::put_none_tag(owned_root_tags, swapped);
    const std::uint32_t final_actor =
        local.add_tagged_export(export_ref(local_actor_class), "DerivedFinalActor",
                                export_ref(level_export), owned_root_tags);
    // The owned root component's outer points back to the actor under test.
    local.package->package.exports.entries()[owned_root].outer_index = export_ref(final_actor);

    uasset_actor_root_info root;
    std::memset(&root, 0x5A, sizeof(root));
    root.struct_size = sizeof(root);
    CHECK(uasset_package_resolve_actor_root_component_with_context(local.package.get(), final_actor,
                                                                   nullptr, &root, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) == UASSET_OK);
    CHECK(root.state == UASSET_ACTOR_ROOT_CONFIRMED && root.has_root_export == 1U &&
          root.root_export_index == owned_root && root.root_ref == export_ref(owned_root));

    // A foreign owner still yields LOCAL_UNPROVED even when ancestry resolves.
    const std::uint32_t foreign_scene = local.add_tagged_export(
        export_ref(local_scene_class), "DerivedForeignScene", export_ref(actor_export), {});
    Bytes foreign_tags;
    world_scene_fixture::put_object_tag(foreign_tags, names.root_component, names.object_property,
                                        export_ref(foreign_scene), swapped);
    world_scene_fixture::put_none_tag(foreign_tags, swapped);
    const std::uint32_t foreign_actor =
        local.add_tagged_export(export_ref(local_actor_class), "DerivedForeignRootActor",
                                export_ref(level_export), foreign_tags);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), foreign_actor, context.context, &root, nullptr) == UASSET_OK);
    CHECK(root.state == UASSET_ACTOR_ROOT_LOCAL_UNPROVED && root.has_root_export == 0U &&
          root.root_ref == export_ref(foreign_scene));

    // Class objects whose super chains reach Actor/Component/Level are never
    // accepted as live instances, even with context resolving their ancestry.
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment);
    const uasset_actor_containment_info class_containment_unchanged = containment;
    CHECK(class_rejection(uasset_package_query_actor_containment_with_context(
        local.package.get(), local_actor_class, context.context, &containment, nullptr)));
    CHECK(std::memcmp(&containment, &class_containment_unchanged, sizeof(containment)) == 0);
    std::memset(&owner, 0x5A, sizeof(owner));
    owner.struct_size = sizeof(owner);
    const uasset_component_owner_info class_owner_unchanged = owner;
    CHECK(class_rejection(uasset_package_query_component_owner_with_context(
        local.package.get(), local_component_class, context.context, &owner, nullptr)));
    CHECK(std::memcmp(&owner, &class_owner_unchanged, sizeof(owner)) == 0);
    std::memset(&root, 0x5A, sizeof(root));
    root.struct_size = sizeof(root);
    const uasset_actor_root_info class_root_unchanged = root;
    CHECK(class_rejection(uasset_package_resolve_actor_root_component_with_context(
        local.package.get(), local_actor_class, context.context, &root, nullptr)));
    CHECK(std::memcmp(&root, &class_root_unchanged, sizeof(root)) == 0);
    uasset_level_actor_list* class_list = nullptr;
    CHECK(class_rejection(uasset_package_decode_level_reflected_actors_with_context(
        local.package.get(), local_level_class, context.context, &class_list, nullptr)));
    CHECK(class_list == nullptr);

    // Explicit context API argument and struct_size validation.
    uasset_actor_containment_info zero_containment;
    std::memset(&zero_containment, 0, sizeof(zero_containment));
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              context.context, &zero_containment,
                                                              nullptr) == UASSET_OK);
    CHECK(zero_containment.struct_size == sizeof(zero_containment));
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment) - 1U;
    const uasset_actor_containment_info small_containment = containment;
    CHECK(uasset_package_query_actor_containment_with_context(
              local.package.get(), actor_export, context.context, &containment, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&containment, &small_containment, sizeof(containment)) == 0);
    CHECK(uasset_package_query_actor_containment_with_context(nullptr, 0U, context.context,
                                                              &containment, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_actor_containment_with_context(
              local.package.get(), 9999U, context.context, &containment, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              context.context, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    std::memset(&owner, 0, sizeof(owner));
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner,
                                                            nullptr) == UASSET_OK);
    std::memset(&owner, 0x5A, sizeof(owner));
    owner.struct_size = sizeof(owner) - 1U;
    const uasset_component_owner_info small_owner = owner;
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&owner, &small_owner, sizeof(owner)) == 0);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    std::memset(&root, 0, sizeof(root));
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) == UASSET_OK);
    std::memset(&root, 0x5A, sizeof(root));
    root.struct_size = sizeof(root) - 1U;
    const uasset_actor_root_info small_root = root;
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&root, &small_root, sizeof(root)) == 0);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    // Restore full destination struct sizes before context invalidation checks.
    std::memset(&owner, 0, sizeof(owner));
    owner.struct_size = sizeof(owner);
    std::memset(&root, 0, sizeof(root));
    root.struct_size = sizeof(root);

    // Context removal, clearing and re-registration must not return stale proofs.
    CHECK(uasset_external_schema_context_remove_package(context.context, GExtPath, nullptr) ==
          UASSET_OK);
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment);
    CHECK(uasset_package_query_actor_containment_with_context(
              local.package.get(), actor_export, context.context, &containment, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(add_context_package(context, GExtPath, external.package.get()));
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              context.context, &containment,
                                                              nullptr) == UASSET_OK);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner,
                                                            nullptr) == UASSET_OK);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_clear(context.context, nullptr) == UASSET_OK);
    CHECK(uasset_package_query_actor_containment_with_context(
              local.package.get(), actor_export, context.context, &containment, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(add_context_package(context, GExtPath, external.package.get()));
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(), actor_export,
                                                              context.context, &containment,
                                                              nullptr) == UASSET_OK);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(), component_export,
                                                            context.context, &owner,
                                                            nullptr) == UASSET_OK);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), final_actor, context.context, &root, nullptr) == UASSET_OK);
    (void)component_export;
    (void)root_scene;
}

void test_class_exports_are_not_live_instances(bool swapped) {
    PackageBuilder builder(swapped);
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);
    const std::uint32_t actor_class =
        add_local_class(builder, "ClassWithActorSuper", engine.actor, engine.actor);
    const std::uint32_t component_class = add_local_class(
        builder, "ClassWithComponentSuper", engine.actor_component, engine.actor_component);
    const std::uint32_t scene_class = add_local_class(
        builder, "ClassWithSceneSuper", engine.scene_component, engine.scene_component);
    const std::uint32_t level_class =
        add_local_class(builder, "ClassWithLevelSuper", engine.level, engine.level);
    CHECK(actor_class != UINT32_MAX && component_class != UINT32_MAX && scene_class != UINT32_MAX &&
          level_class != UINT32_MAX);
    Bytes actors_tags;
    Bytes empty_array;
    world_scene_fixture::put_object_ref_array(empty_array, {}, swapped);
    world_scene_fixture::put_array_tag(actors_tags, names.actors, names.array_property,
                                       names.object_property, empty_array, swapped);
    world_scene_fixture::put_none_tag(actors_tags, swapped);
    const std::uint32_t class_tagged_level =
        builder.add_tagged_export(engine.level, "ClassDerivedLevelInstance", 0, actors_tags);

    uasset_actor_containment_info containment;
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment);
    const uasset_actor_containment_info containment_unchanged = containment;
    CHECK(class_rejection(uasset_package_query_actor_containment(builder.package.get(), actor_class,
                                                                 &containment, nullptr)));
    CHECK(class_rejection(uasset_package_query_actor_containment_with_context(
        builder.package.get(), actor_class, nullptr, &containment, nullptr)));
    CHECK(std::memcmp(&containment, &containment_unchanged, sizeof(containment)) == 0);

    uasset_component_owner_info owner;
    std::memset(&owner, 0x5A, sizeof(owner));
    owner.struct_size = sizeof(owner);
    const uasset_component_owner_info owner_unchanged = owner;
    CHECK(class_rejection(uasset_package_query_component_owner(builder.package.get(),
                                                               component_class, &owner, nullptr)));
    CHECK(class_rejection(uasset_package_query_component_owner_with_context(
        builder.package.get(), scene_class, nullptr, &owner, nullptr)));
    CHECK(std::memcmp(&owner, &owner_unchanged, sizeof(owner)) == 0);

    uasset_actor_root_info root;
    std::memset(&root, 0x5A, sizeof(root));
    root.struct_size = sizeof(root);
    const uasset_actor_root_info root_unchanged = root;
    CHECK(class_rejection(uasset_package_resolve_actor_root_component(
        builder.package.get(), actor_class, &root, nullptr)));
    CHECK(class_rejection(uasset_package_resolve_actor_root_component_with_context(
        builder.package.get(), actor_class, nullptr, &root, nullptr)));
    CHECK(std::memcmp(&root, &root_unchanged, sizeof(root)) == 0);

    uasset_level_actor_membership_info membership;
    std::memset(&membership, 0x5A, sizeof(membership));
    membership.struct_size = sizeof(membership);
    const uasset_level_actor_membership_info membership_unchanged = membership;
    CHECK(class_rejection(uasset_package_query_level_actor_membership(
        builder.package.get(), level_class, nullptr, &membership, nullptr)));
    CHECK(std::memcmp(&membership, &membership_unchanged, sizeof(membership)) == 0);

    uasset_level_actor_list* list = nullptr;
    CHECK(class_rejection(uasset_package_decode_level_reflected_actors(
        builder.package.get(), level_class, &list, nullptr)));
    CHECK(list == nullptr);
    CHECK(class_rejection(uasset_package_decode_level_reflected_actors_with_context(
        builder.package.get(), level_class, nullptr, &list, nullptr)));
    CHECK(list == nullptr);
    // A non-class export whose class is the class-under-Level export is still
    // a live Level instance only when its own class instance ancestry resolves.
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              builder.package.get(), class_tagged_level, nullptr, &list, nullptr) == UASSET_OK);
    uasset_level_actor_list_release(list);
}

void test_imported_outer_and_root(bool swapped) {
    PackageBuilder external(swapped);
    set_package_path(external, GExtPath);
    std::int32_t ext_actor = external.add_class_import("/Script/Engine", "Actor");
    const std::uint32_t ext_actor_class =
        add_local_class(external, "ExternalActor", ext_actor, ext_actor);
    CHECK(ext_actor_class != UINT32_MAX);

    PackageBuilder local(swapped);
    WorldNames names = add_world_names(local);
    EngineClasses engine = add_engine_classes(local);
    std::int32_t imported_actor = local.add_class_import(GExtPath, "ExternalActor");
    const std::uint32_t import_outer_actor =
        local.add_tagged_export(engine.actor, "ImportedOuterActor", imported_actor, {});
    const std::uint32_t import_outer_component = local.add_tagged_export(
        engine.actor_component, "ImportedOuterComponent", imported_actor, {});
    const std::uint32_t level_export = local.add_tagged_export(engine.level, "LevelExport", 0, {});
    Bytes root_tags;
    world_scene_fixture::put_object_tag(root_tags, names.root_component, names.object_property,
                                        imported_actor, swapped);
    world_scene_fixture::put_none_tag(root_tags, swapped);
    const std::uint32_t import_root_actor = local.add_tagged_export(
        engine.actor, "ImportedRootActor", export_ref(level_export), root_tags);

    ContextOwner context;
    CHECK(create_context(context));
    CHECK(add_context_package(context, GExtPath, external.package.get()));

    uasset_actor_containment_info containment;
    std::memset(&containment, 0x5A, sizeof(containment));
    containment.struct_size = sizeof(containment);
    CHECK(uasset_package_query_actor_containment_with_context(local.package.get(),
                                                              import_outer_actor, context.context,
                                                              &containment, nullptr) == UASSET_OK);
    CHECK(containment.state == UASSET_ACTOR_CONTAINMENT_UNKNOWN &&
          containment.has_local_level_outer == 0U && containment.outer_ref == imported_actor);

    uasset_component_owner_info owner;
    std::memset(&owner, 0x5A, sizeof(owner));
    owner.struct_size = sizeof(owner);
    CHECK(uasset_package_query_component_owner_with_context(local.package.get(),
                                                            import_outer_component, context.context,
                                                            &owner, nullptr) == UASSET_OK);
    CHECK(owner.state == UASSET_COMPONENT_OWNER_UNRESOLVED_IMPORT && owner.has_actor_export == 0U &&
          owner.actor_ref == imported_actor);

    uasset_actor_root_info root;
    std::memset(&root, 0x5A, sizeof(root));
    root.struct_size = sizeof(root);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              local.package.get(), import_root_actor, context.context, &root, nullptr) ==
          UASSET_OK);
    CHECK(root.state == UASSET_ACTOR_ROOT_IMPORT && root.has_root_export == 0U &&
          root.root_ref == imported_actor);
}

void test_cycles_depth_and_malformed(bool swapped) {
    PackageBuilder cycle(swapped);
    const std::uint32_t cycle_a = add_local_class(cycle, "CycleA", 2, 2);
    const std::uint32_t cycle_b = add_local_class(cycle, "CycleB", 1, 1);
    CHECK(cycle_a == 0U && cycle_b == 1U);
    const std::uint32_t cycle_actor =
        cycle.add_tagged_export(export_ref(cycle_a), "CycleActor", 0, {});
    uasset_actor_containment_info sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    sentinel.struct_size = sizeof(sentinel);
    const uasset_actor_containment_info unchanged = sentinel;
    CHECK(uasset_package_query_actor_containment_with_context(cycle.package.get(), cycle_actor,
                                                              nullptr, &sentinel, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);

    // Depth budget is supplied by the context.
    PackageBuilder depth(swapped);
    add_world_names(depth);
    EngineClasses depth_engine = add_engine_classes(depth);
    const std::uint32_t base_class =
        add_local_class(depth, "DepthBase", depth_engine.actor, depth_engine.actor);
    const std::uint32_t mid_class =
        add_local_class(depth, "DepthMid", export_ref(base_class), export_ref(base_class));
    const std::uint32_t top_class =
        add_local_class(depth, "DepthTop", export_ref(mid_class), export_ref(mid_class));
    const std::uint32_t depth_actor =
        depth.add_tagged_export(export_ref(top_class), "DepthActor", 0, {});
    ContextOwner shallow;
    CHECK(create_context(shallow, 2U));
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    sentinel.struct_size = sizeof(sentinel);
    CHECK(uasset_package_query_actor_containment_with_context(
              depth.package.get(), depth_actor, shallow.context, &sentinel, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(uasset_package_query_actor_containment_with_context(
              depth.package.get(), depth_actor, nullptr, &sentinel, nullptr) == UASSET_OK);
    CHECK(sentinel.state == UASSET_ACTOR_CONTAINMENT_OTHER);

    // Malformed native class payload is a structured error, not silence.
    PackageBuilder malformed(swapped);
    add_world_names(malformed);
    EngineClasses malformed_engine = add_engine_classes(malformed);
    const std::uint32_t bad_name = malformed.add_name("MalformedClass");
    const std::uint32_t bad_class =
        malformed.add_export(world_scene_fixture::GClassMetaclassImportReference, bad_name, 0,
                             Bytes{1U, 2U}, 0, malformed_engine.actor);
    const std::uint32_t bad_actor =
        malformed.add_tagged_export(export_ref(bad_class), "BadActor", 0, {});
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    sentinel.struct_size = sizeof(sentinel);
    const uasset_actor_containment_info malformed_unchanged = sentinel;
    CHECK(uasset_package_query_actor_containment_with_context(malformed.package.get(), bad_actor,
                                                              nullptr, &sentinel, nullptr) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&sentinel, &malformed_unchanged, sizeof(sentinel)) == 0);

    // Contradictory table/payload super relations fail closed as unproved.
    PackageBuilder contradictory(swapped);
    add_world_names(contradictory);
    EngineClasses contradictory_engine = add_engine_classes(contradictory);
    const std::uint32_t mismatch_class =
        add_local_class(contradictory, "MismatchActorClass", contradictory_engine.actor,
                        contradictory_engine.actor_component);
    const std::uint32_t mismatch_actor =
        contradictory.add_tagged_export(export_ref(mismatch_class), "MismatchActor", 0, {});
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    sentinel.struct_size = sizeof(sentinel);
    CHECK(uasset_package_query_actor_containment_with_context(
              contradictory.package.get(), mismatch_actor, nullptr, &sentinel, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);

    // Cyclic component outer chains remain malformed structure with context.
    PackageBuilder outer_cycle(swapped);
    add_world_names(outer_cycle);
    EngineClasses outer_cycle_engine = add_engine_classes(outer_cycle);
    const std::uint32_t component_a =
        outer_cycle.add_tagged_export(outer_cycle_engine.actor_component, "OuterCycleA", 2, {});
    const std::uint32_t component_b =
        outer_cycle.add_tagged_export(outer_cycle_engine.actor_component, "OuterCycleB", 1, {});
    (void)component_b;
    uasset_component_owner_info owner_sentinel;
    std::memset(&owner_sentinel, 0x5A, sizeof(owner_sentinel));
    owner_sentinel.struct_size = sizeof(owner_sentinel);
    const uasset_component_owner_info owner_unchanged = owner_sentinel;
    CHECK(uasset_package_query_component_owner_with_context(outer_cycle.package.get(), component_a,
                                                            nullptr, &owner_sentinel, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&owner_sentinel, &owner_unchanged, sizeof(owner_sentinel)) == 0);
}

void test_malformed_competing_component_proof(bool swapped) {
    PackageBuilder builder(swapped);
    set_package_path(builder, "/Script/Engine");
    (void)add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);
    const std::uint32_t malformed_name = builder.add_name("ActorComponent");
    CHECK(malformed_name != UINT32_MAX);
    const std::uint32_t malformed_class =
        builder.add_export(world_scene_fixture::GClassMetaclassImportReference, malformed_name, 0,
                           Bytes{1U, 2U}, 0, engine.actor);
    const std::uint32_t target_component = builder.add_tagged_export(
        export_ref(malformed_class), "MalformedCompetingComponent", 0, {});
    uasset_component_owner_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_component_owner_info unchanged = info;
    CHECK(uasset_package_query_component_owner(builder.package.get(), target_component, &info,
                                               nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&info, &unchanged, sizeof(info)) == 0);
    ContextOwner context;
    CHECK(create_context(context));
    CHECK(uasset_package_query_component_owner_with_context(builder.package.get(), target_component,
                                                            context.context, &info, nullptr) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&info, &unchanged, sizeof(info)) == 0);
}

void test_null_context_matches_legacy(bool swapped) {
    PackageBuilder builder(swapped);
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);
    const std::uint32_t level_export =
        builder.add_tagged_export(engine.level, "LevelExport", 0, {});
    const std::uint32_t actor_export =
        builder.add_tagged_export(engine.actor, "LegacyActor", export_ref(level_export), {});
    const std::uint32_t component_export = builder.add_tagged_export(
        engine.actor_component, "LegacyComponent", export_ref(actor_export), {});
    const std::uint32_t root_actor_index =
        static_cast<std::uint32_t>(uasset_package_export_count(builder.package.get()));
    const std::uint32_t root_scene_index = root_actor_index + 1U;
    Bytes root_tags;
    world_scene_fixture::put_object_tag(root_tags, names.root_component, names.object_property,
                                        export_ref(root_scene_index), swapped);
    world_scene_fixture::put_none_tag(root_tags, swapped);
    const std::uint32_t root_actor =
        builder.add_tagged_export(engine.actor, "LegacyRootedActor", 0, root_tags);
    CHECK(root_actor == root_actor_index);
    const std::uint32_t scene_export =
        builder.add_tagged_export(engine.scene_component, "LegacyRoot", export_ref(root_actor), {});
    CHECK(scene_export == root_scene_index);

    uasset_actor_containment_info containment_old;
    uasset_actor_containment_info containment_new;
    std::memset(&containment_old, 0, sizeof(containment_old));
    std::memset(&containment_new, 0, sizeof(containment_new));
    CHECK(uasset_package_query_actor_containment(builder.package.get(), actor_export,
                                                 &containment_old, nullptr) == UASSET_OK);
    CHECK(uasset_package_query_actor_containment_with_context(builder.package.get(), actor_export,
                                                              nullptr, &containment_new,
                                                              nullptr) == UASSET_OK);
    CHECK(std::memcmp(&containment_old, &containment_new, sizeof(containment_old)) == 0);

    uasset_component_owner_info owner_old;
    uasset_component_owner_info owner_new;
    std::memset(&owner_old, 0, sizeof(owner_old));
    std::memset(&owner_new, 0, sizeof(owner_new));
    CHECK(uasset_package_query_component_owner(builder.package.get(), component_export, &owner_old,
                                               nullptr) == UASSET_OK);
    CHECK(uasset_package_query_component_owner_with_context(
              builder.package.get(), component_export, nullptr, &owner_new, nullptr) == UASSET_OK);
    CHECK(std::memcmp(&owner_old, &owner_new, sizeof(owner_old)) == 0);

    uasset_actor_root_info root_old;
    uasset_actor_root_info root_new;
    std::memset(&root_old, 0, sizeof(root_old));
    std::memset(&root_new, 0, sizeof(root_new));
    CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), root_actor, &root_old,
                                                      nullptr) == UASSET_OK);
    CHECK(uasset_package_resolve_actor_root_component_with_context(
              builder.package.get(), root_actor, nullptr, &root_new, nullptr) == UASSET_OK);
    CHECK(std::memcmp(&root_old, &root_new, sizeof(root_old)) == 0);
}

void test_membership_evidence(bool swapped) {
    PackageBuilder builder(swapped);
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);

    const std::uint32_t actor_export =
        builder.add_tagged_export(engine.actor, "MemberActor", 0, {});
    const std::vector<std::int32_t> refs = {export_ref(actor_export), 0, engine.actor_component,
                                            export_ref(actor_export)};
    const std::uint32_t stored_level =
        add_actors_level(builder, names, engine.level, refs, "StoredLevel");
    const std::uint32_t empty_level =
        add_actors_level(builder, names, engine.level, {}, "EmptyLevel");
    const std::uint32_t absent_level =
        builder.add_tagged_export(engine.level, "AbsentLevel", 0, {});
    Bytes skipped_tags;
    world_scene_fixture::put_array_tag(skipped_tags, names.actors, names.array_property,
                                       names.object_property, {}, swapped,
                                       world_scene_fixture::GTagFlagSkipped);
    world_scene_fixture::put_none_tag(skipped_tags, swapped);
    const std::uint32_t skipped_level =
        builder.add_tagged_export(engine.level, "SkippedLevel", 0, skipped_tags);

    uasset_level_actor_membership_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), stored_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED &&
          info.reflected_count == refs.size() &&
          info.reflected_provenance == UASSET_LEVEL_ACTOR_PROVENANCE_REFLECTED &&
          info.native_state == UASSET_LEVEL_ACTOR_NATIVE_STATE_UNAVAILABLE &&
          info.native_blocker == UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_ABSENT &&
          info.native_count == 0U && info.reserved == 0U);

    // Reflected list API preserves order, nulls, imports and duplicates.
    uasset_level_actor_list* list = nullptr;
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              builder.package.get(), stored_level, nullptr, &list, nullptr) == UASSET_OK);
    CHECK(list != nullptr);
    if (list != nullptr) {
        uasset_level_actor_list_info list_info;
        std::memset(&list_info, 0, sizeof(list_info));
        CHECK(uasset_level_actor_list_get_info(list, &list_info, nullptr) == UASSET_OK);
        CHECK(list_info.state == UASSET_LEVEL_ACTOR_LIST_STORED &&
              list_info.actor_count == refs.size());
        for (std::uint32_t index = 0U; index < refs.size(); ++index) {
            std::int32_t value = -99;
            CHECK(uasset_level_actor_list_get_actor_ref(list, index, &value, nullptr) == UASSET_OK);
            CHECK(value == refs[index]);
        }
        uasset_level_actor_list_release(list);
    }

    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), empty_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED && info.reflected_count == 0U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), absent_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_ABSENT && info.reflected_count == 0U &&
          info.reflected_provenance == UASSET_LEVEL_ACTOR_PROVENANCE_REFLECTED);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), skipped_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_SKIPPED && info.reflected_count == 0U);

    // FReleaseObjectVersion gate states keep reflected evidence independent.
    add_release_version(builder, 2);
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), stored_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED &&
          info.native_blocker == UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_LEGACY_TRANS_ARRAY_UNSUPPORTED);

    builder.package->package.summary.custom_versions.entries().back().version = 3;
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), stored_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.native_blocker == UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_VERIFIED_BYTE_RANGE_REQUIRED &&
          info.native_count == 0U);

    add_release_version(builder, 3);
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), stored_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.native_blocker == UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_CONFLICT);

    builder.package->package.summary.custom_versions.entries().clear();
    add_release_version(builder, -1);
    CHECK(uasset_package_query_level_actor_membership(builder.package.get(), stored_level, nullptr,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.native_blocker == UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_INVALID);

    // Context may prove a custom or BPGC Level class ancestry.
    PackageBuilder custom(swapped);
    WorldNames custom_names = add_world_names(custom);
    EngineClasses custom_engine = add_engine_classes(custom);
    std::int32_t imported_level = custom.add_class_import(GExtPath, "ExternalLevel");
    const std::uint32_t local_level_class =
        add_local_class(custom, "ContextLevel", imported_level, imported_level);
    const std::uint32_t bpgc_level =
        add_bpgc_class(custom, "BPGC_Level", custom_engine.level, custom_engine.level);
    CHECK(local_level_class != UINT32_MAX && bpgc_level != UINT32_MAX);
    const std::uint32_t context_level = add_actors_level(
        custom, custom_names, export_ref(local_level_class), {}, "ContextLevelExport");
    const std::uint32_t bpgc_level_export =
        add_actors_level(custom, custom_names, export_ref(bpgc_level), {}, "BpgcLevelExport");

    PackageBuilder external(swapped);
    set_package_path(external, GExtPath);
    std::int32_t ext_level = external.add_class_import("/Script/Engine", "Level");
    const std::uint32_t ext_level_class =
        add_local_class(external, "ExternalLevel", ext_level, ext_level);
    CHECK(ext_level_class != UINT32_MAX);

    ContextOwner context;
    CHECK(create_context(context));
    CHECK(add_context_package(context, GExtPath, external.package.get()));
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_level_actor_membership_info unchanged = info;
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), context_level, nullptr,
                                                      &info,
                                                      nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&info, &unchanged, sizeof(info)) == 0);
    CHECK(uasset_package_query_level_actor_membership(
              custom.package.get(), context_level, context.context, &info, nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED && info.reflected_count == 0U);
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), bpgc_level_export,
                                                      context.context, &info,
                                                      nullptr) == UASSET_OK);
    CHECK(info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED);

    // Context removal, clearing and re-registration must not return stale proofs.
    CHECK(uasset_external_schema_context_remove_package(context.context, GExtPath, nullptr) ==
          UASSET_OK);
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_level_actor_membership_info stale_unchanged = info;
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), context_level,
                                                      context.context, &info,
                                                      nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&info, &stale_unchanged, sizeof(info)) == 0);
    uasset_level_actor_list* stale_list = reinterpret_cast<uasset_level_actor_list*>(0x1);
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              custom.package.get(), context_level, context.context, &stale_list, nullptr) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(stale_list == reinterpret_cast<uasset_level_actor_list*>(0x1));
    CHECK(add_context_package(context, GExtPath, external.package.get()));
    CHECK(uasset_package_query_level_actor_membership(
              custom.package.get(), context_level, context.context, &info, nullptr) == UASSET_OK);
    uasset_level_actor_list* reacquired_list = nullptr;
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              custom.package.get(), context_level, context.context, &reacquired_list, nullptr) ==
          UASSET_OK);
    uasset_level_actor_list_release(reacquired_list);
    CHECK(uasset_external_schema_context_clear(context.context, nullptr) == UASSET_OK);
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), context_level,
                                                      context.context, &info,
                                                      nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(add_context_package(context, GExtPath, external.package.get()));
    CHECK(uasset_package_query_level_actor_membership(
              custom.package.get(), context_level, context.context, &info, nullptr) == UASSET_OK);

    // Wrong class, malformed tags and argument validation keep output unchanged.
    const std::uint32_t wrong_export =
        custom.add_tagged_export(custom_engine.actor, "NotALevel", 0, {});
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    const uasset_level_actor_membership_info wrong_unchanged = info;
    const uasset_status wrong_status = uasset_package_query_level_actor_membership(
        custom.package.get(), wrong_export, context.context, &info, nullptr);
    CHECK(class_rejection(wrong_status) && std::memcmp(&info, &wrong_unchanged, sizeof(info)) == 0);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_level_actor_membership(
              custom.package.get(), context_level, context.context, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED);
    CHECK(uasset_package_query_level_actor_membership(nullptr, 0U, nullptr, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), 9999U, nullptr, &info,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), context_level, nullptr,
                                                      nullptr,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info) - 1U;
    const uasset_level_actor_membership_info small_unchanged = info;
    CHECK(uasset_package_query_level_actor_membership(custom.package.get(), context_level,
                                                      context.context, &info,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &small_unchanged, sizeof(info)) == 0);
    uasset_level_actor_list* sentinel_list = reinterpret_cast<uasset_level_actor_list*>(0x1);
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              custom.package.get(), context_level, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              custom.package.get(), context_level, context.context, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_level_reflected_actors_with_context(
              custom.package.get(), 9999U, context.context, &sentinel_list, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_list == reinterpret_cast<uasset_level_actor_list*>(0x1));
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_context_ownership(is_swapped);
        test_class_exports_are_not_live_instances(is_swapped);
        test_imported_outer_and_root(is_swapped);
        test_cycles_depth_and_malformed(is_swapped);
        test_malformed_competing_component_proof(is_swapped);
        test_null_context_matches_legacy(is_swapped);
        test_membership_evidence(is_swapped);
    }
    return world_scene_semantics_test::GFailures == 0 ? 0 : 1;
}

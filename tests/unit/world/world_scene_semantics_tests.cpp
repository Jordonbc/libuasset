// SPDX-License-Identifier: MPL-2.0

#include "support/world/world_scene_semantics_support.h"

namespace {

using namespace world_scene_semantics_test;

// ----------------------------------------------------------------------------------------------
// Level reflected actors
// ----------------------------------------------------------------------------------------------

void test_level_reflected_actors(bool swapped, bool subclass) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);
    std::int32_t level_class = engine.level;
    if (subclass) {
        const std::uint32_t class_index = builder.add_class_export("SubLevelClass", engine.level);
        CHECK(class_index != UINT32_MAX);
        level_class = static_cast<std::int32_t>(class_index) + 1;
    }

    const std::uint32_t actor_export =
        builder.add_tagged_export(engine.actor, "ActorInstance", 0, {});
    CHECK(actor_export != UINT32_MAX);
    const std::int32_t local_ref = static_cast<std::int32_t>(actor_export) + 1;
    const std::int32_t import_ref = engine.actor_component;
    const std::vector<std::int32_t> refs = {local_ref, 0, import_ref, local_ref};

    Bytes tags;
    Bytes array;
    world_scene_fixture::put_object_ref_array(array, refs, swapped);
    world_scene_fixture::put_array_tag(tags, names.actors, names.array_property,
                                       names.object_property, array, swapped);
    world_scene_fixture::put_none_tag(tags, swapped);
    const std::uint32_t level_export =
        builder.add_tagged_export(level_class, "LevelExport", 0, tags);
    CHECK(level_export != UINT32_MAX);

    uasset_level_actor_list* list = nullptr;
    CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), level_export, &list,
                                                       nullptr) == UASSET_OK);
    CHECK(list != nullptr);
    if (list != nullptr) {
        uasset_level_actor_list_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_level_actor_list_get_info(list, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.state == UASSET_LEVEL_ACTOR_LIST_STORED &&
              info.actor_count == 4U);
        std::int32_t value = -99;
        for (std::size_t index = 0U; index < refs.size(); ++index) {
            CHECK(uasset_level_actor_list_get_actor_ref(list, static_cast<std::uint32_t>(index),
                                                        &value, nullptr) == UASSET_OK);
            CHECK(value == refs[index]);
        }
        value = -99;
        CHECK(uasset_level_actor_list_get_actor_ref(list, 4U, &value, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              value == -99);
        CHECK(uasset_level_actor_list_get_actor_ref(list, 0U, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_level_actor_list_release(list);
    }
    uasset_level_actor_list_release(nullptr);
    CHECK(uasset_level_actor_list_get_info(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    // Empty stored array.
    {
        Bytes empty_tags;
        Bytes empty_array;
        world_scene_fixture::put_object_ref_array(empty_array, {}, swapped);
        world_scene_fixture::put_array_tag(empty_tags, names.actors, names.array_property,
                                           names.object_property, empty_array, swapped);
        world_scene_fixture::put_none_tag(empty_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "EmptyLevel", 0, empty_tags);
        uasset_level_actor_list* handle = nullptr;
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_level_actor_list_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_level_actor_list_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.state == UASSET_LEVEL_ACTOR_LIST_STORED && info.actor_count == 0U);
            std::int32_t value = 7;
            CHECK(uasset_level_actor_list_get_actor_ref(handle, 0U, &value, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT &&
                  value == 7);
            uasset_level_actor_list_release(handle);
        }
    }

    // Absent array.
    {
        Bytes empty_tags;
        world_scene_fixture::put_none_tag(empty_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "AbsentLevel", 0, empty_tags);
        uasset_level_actor_list* handle = nullptr;
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_level_actor_list_info info;
            std::memset(&info, 0x5A, sizeof(info));
            info.struct_size = 0U;
            CHECK(uasset_level_actor_list_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.state == UASSET_LEVEL_ACTOR_LIST_ABSENT && info.actor_count == 0U);
            uasset_level_actor_list_release(handle);
        }
    }

    // Skipped array tag.
    {
        Bytes skipped_tags;
        world_scene_fixture::put_array_tag(skipped_tags, names.actors, names.array_property,
                                           names.object_property, {}, swapped,
                                           world_scene_fixture::GTagFlagSkipped);
        world_scene_fixture::put_none_tag(skipped_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "SkippedLevel", 0, skipped_tags);
        uasset_level_actor_list* handle = nullptr;
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_level_actor_list_info info;
            std::memset(&info, 0x5A, sizeof(info));
            info.struct_size = 0U;
            CHECK(uasset_level_actor_list_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.state == UASSET_LEVEL_ACTOR_LIST_SKIPPED && info.actor_count == 0U);
            uasset_level_actor_list_release(handle);
        }
    }

    // Duplicate Actors tags.
    {
        Bytes duplicate_tags;
        Bytes packed;
        world_scene_fixture::put_object_ref_array(packed, {local_ref}, swapped);
        world_scene_fixture::put_array_tag(duplicate_tags, names.actors, names.array_property,
                                           names.object_property, packed, swapped);
        world_scene_fixture::put_array_tag(duplicate_tags, names.actors, names.array_property,
                                           names.object_property, packed, swapped);
        world_scene_fixture::put_none_tag(duplicate_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "DuplicateActorsLevel", 0, duplicate_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x1);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x1));
    }

    // Indexed tag (ArrayIndex flag set with a singleton value).
    {
        Bytes indexed_tags;
        world_scene_fixture::put_name(indexed_tags, names.actors, swapped);
        world_scene_fixture::put_name(indexed_tags, names.array_property, swapped);
        world_scene_fixture::put32(indexed_tags, 1U, swapped);
        world_scene_fixture::put_name(indexed_tags, names.object_property, swapped);
        world_scene_fixture::put32(indexed_tags, 0U, swapped);
        Bytes packed;
        world_scene_fixture::put_object_ref_array(packed, {local_ref}, swapped);
        world_scene_fixture::put_i32(indexed_tags, static_cast<std::int32_t>(packed.size()),
                                     swapped);
        indexed_tags.push_back(world_scene_fixture::GTagFlagArrayIndex);
        world_scene_fixture::put_i32(indexed_tags, 1, swapped);
        indexed_tags.insert(indexed_tags.end(), packed.begin(), packed.end());
        world_scene_fixture::put_none_tag(indexed_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "IndexedActorsLevel", 0, indexed_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x2);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x2));
    }

    // Wrong inner type even when empty.
    {
        Bytes wrong_tags;
        world_scene_fixture::put_array_tag(wrong_tags, names.actors, names.array_property,
                                           names.name_property, {}, swapped);
        world_scene_fixture::put_none_tag(wrong_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "WrongInnerLevel", 0, wrong_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x3);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x3));
    }

    // Wrong root property type.
    {
        Bytes wrong_tags;
        world_scene_fixture::put_leaf_tag(wrong_tags, names.actors, names.float_property, swapped,
                                          Bytes(4U, 0U));
        world_scene_fixture::put_none_tag(wrong_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "WrongRootLevel", 0, wrong_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x4);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x4));
    }

    // Out-of-range positive and negative references.
    for (std::int32_t bad_ref : {999, -999}) {
        Bytes bad_tags;
        Bytes bad_array;
        world_scene_fixture::put_object_ref_array(bad_array, {bad_ref}, swapped);
        world_scene_fixture::put_array_tag(bad_tags, names.actors, names.array_property,
                                           names.object_property, bad_array, swapped);
        world_scene_fixture::put_none_tag(bad_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "BadRefLevel", 0, bad_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x5);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x5));
    }

    // Unknown flags / binary-native flag rejection.
    for (std::uint8_t flag :
         {world_scene_fixture::GTagFlagBinaryOrNative, world_scene_fixture::GTagFlagUnknown}) {
        Bytes flagged_tags;
        Bytes flagged_array;
        world_scene_fixture::put_object_ref_array(flagged_array, {local_ref}, swapped);
        world_scene_fixture::put_array_tag(flagged_tags, names.actors, names.array_property,
                                           names.object_property, flagged_array, swapped, flag);
        world_scene_fixture::put_none_tag(flagged_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "FlaggedLevel", 0, flagged_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x6);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x6));
    }

    // Experimental overridable extension form is unsupported.
    {
        Bytes override_tags;
        Bytes packed;
        world_scene_fixture::put_object_ref_array(packed, {local_ref}, swapped);
        world_scene_fixture::put_name(override_tags, names.actors, swapped);
        world_scene_fixture::put_name(override_tags, names.array_property, swapped);
        world_scene_fixture::put32(override_tags, 1U, swapped);
        world_scene_fixture::put_name(override_tags, names.object_property, swapped);
        world_scene_fixture::put32(override_tags, 0U, swapped);
        world_scene_fixture::put_i32(override_tags, static_cast<std::int32_t>(packed.size()),
                                     swapped);
        override_tags.push_back(0x04U);                          // HasExtensions.
        override_tags.push_back(0x02U);                          // Overridable.
        override_tags.push_back(1U);                             // OverriddenPropertyOperation.
        world_scene_fixture::put_i32(override_tags, 1, swapped); // ExperimentalOverridableLogic.
        override_tags.insert(override_tags.end(), packed.begin(), packed.end());
        world_scene_fixture::put_none_tag(override_tags, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(level_class, "OverrideActorsLevel", 0, override_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0xA);
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0xA));
    }

    // Wrong export class.
    {
        Bytes class_tags;
        world_scene_fixture::put_none_tag(class_tags, swapped);
        const std::uint32_t wrong_export =
            builder.add_tagged_export(engine.actor, "NotALevel", 0, class_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x7);
        const uasset_status wrong_status = uasset_package_decode_level_reflected_actors(
            builder.package.get(), wrong_export, &sentinel, nullptr);
        CHECK(class_rejection(wrong_status) &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x7));
    }

    // Unresolved Level class ancestry -> schema unresolved.
    {
        PackageBuilder unresolved(swapped);
        add_world_names(unresolved);
        add_engine_classes(unresolved);
        const std::int32_t imported_base = unresolved.add_class_import("/Game/Ext", "BaseLevel");
        const std::uint32_t local_class =
            unresolved.add_class_export("UnprovedLevelClass", imported_base);
        Bytes unresolved_tags;
        world_scene_fixture::put_none_tag(unresolved_tags, swapped);
        const std::uint32_t export_index = unresolved.add_tagged_export(
            static_cast<std::int32_t>(local_class) + 1, "UnprovedLevel", 0, unresolved_tags);
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x9);
        CHECK(uasset_package_decode_level_reflected_actors(unresolved.package.get(), export_index,
                                                           &sentinel, nullptr) ==
                  UASSET_ERROR_SCHEMA_UNRESOLVED &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x9));
    }

    // Invalid package/export/index.
    {
        uasset_level_actor_list* sentinel = reinterpret_cast<uasset_level_actor_list*>(0x8);
        CHECK(uasset_package_decode_level_reflected_actors(nullptr, 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x8));
        CHECK(uasset_package_decode_level_reflected_actors(builder.package.get(), 9999U, &sentinel,
                                                           nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel == reinterpret_cast<uasset_level_actor_list*>(0x8));
        CHECK(uasset_package_decode_level_reflected_actors(
                  builder.package.get(), 0U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

// ----------------------------------------------------------------------------------------------
// Ownership queries
// ----------------------------------------------------------------------------------------------

void test_actor_containment(bool swapped) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);

    const std::uint32_t level_export =
        builder.add_tagged_export(engine.level, "LevelExport", 0, {});
    CHECK(level_export == 0U);
    const std::uint32_t local_actor = builder.add_tagged_export(engine.actor, "LocalActor", 1, {});
    const std::uint32_t top_level_actor =
        builder.add_tagged_export(engine.actor, "TopLevelActor", 0, {});
    const std::uint32_t imported_outer_actor =
        builder.add_tagged_export(engine.actor, "ImportedOuterActor", engine.actor_component, {});
    const std::uint32_t local_other_class = builder.add_class_export("LocalOtherClass", 0);
    CHECK(local_other_class != UINT32_MAX);
    const std::uint32_t non_level_host = builder.add_tagged_export(
        static_cast<std::int32_t>(local_other_class) + 1, "NotALevel", 0, {});
    const std::uint32_t other_local_outer_actor = builder.add_tagged_export(
        engine.actor, "OtherLocalOuterActor", static_cast<std::int32_t>(non_level_host) + 1, {});

    uasset_actor_containment_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = 0U;
    CHECK(uasset_package_query_actor_containment(builder.package.get(), local_actor, &info,
                                                 nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.state == UASSET_ACTOR_CONTAINMENT_LOCAL_LEVEL &&
          info.has_local_level_outer == 1U && info.outer_export_index == level_export &&
          info.outer_ref == 1);

    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_package_query_actor_containment(builder.package.get(), top_level_actor, &info,
                                                 nullptr) == UASSET_OK);
    CHECK(info.state == UASSET_ACTOR_CONTAINMENT_OTHER && info.has_local_level_outer == 0U &&
          info.outer_ref == 0 && info.outer_export_index == 0U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_actor_containment(builder.package.get(), imported_outer_actor, &info,
                                                 nullptr) == UASSET_OK);
    CHECK(info.state == UASSET_ACTOR_CONTAINMENT_UNKNOWN && info.has_local_level_outer == 0U &&
          info.outer_ref == engine.actor_component);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_actor_containment(builder.package.get(), other_local_outer_actor,
                                                 &info, nullptr) == UASSET_OK);
    CHECK(info.state == UASSET_ACTOR_CONTAINMENT_OTHER && info.has_local_level_outer == 0U &&
          info.outer_export_index == non_level_host &&
          info.outer_ref == static_cast<std::int32_t>(non_level_host) + 1);

    CHECK(uasset_package_query_actor_containment(nullptr, 0U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_actor_containment(builder.package.get(), 999U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_query_actor_containment(builder.package.get(), local_actor, nullptr,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_actor_containment_info sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_actor_containment_info unchanged = sentinel;
    const uasset_status wrong_actor_status = uasset_package_query_actor_containment(
        builder.package.get(), level_export, &sentinel, nullptr);
    CHECK(class_rejection(wrong_actor_status) &&
          std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);

    const std::uint32_t invalid_outer_actor =
        builder.add_tagged_export(engine.actor, "InvalidOuterActor", 999, {});
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    CHECK(uasset_package_query_actor_containment(builder.package.get(), invalid_outer_actor,
                                                 &sentinel,
                                                 nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);

    // Cyclic actor outer chain is malformed structure.
    {
        PackageBuilder cycle(swapped);
        add_world_names(cycle);
        EngineClasses cycle_engine = add_engine_classes(cycle);
        const std::uint32_t first =
            cycle.add_tagged_export(cycle_engine.actor, "CycleActorA", 2, {});
        const std::uint32_t second =
            cycle.add_tagged_export(cycle_engine.actor, "CycleActorB", 1, {});
        (void)second;
        uasset_actor_containment_info cycle_sentinel;
        std::memset(&cycle_sentinel, 0x5A, sizeof(cycle_sentinel));
        const uasset_actor_containment_info cycle_unchanged = cycle_sentinel;
        CHECK(uasset_package_query_actor_containment(cycle.package.get(), first, &cycle_sentinel,
                                                     nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::memcmp(&cycle_sentinel, &cycle_unchanged, sizeof(cycle_sentinel)) == 0);
    }

    {
        PackageBuilder external(swapped);
        add_world_names(external);
        EngineClasses external_engine = add_engine_classes(external);
        CHECK(world_scene_fixture::set_package_name(
            external.package.get(),
            "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7"));
        const std::uint32_t actor =
            external.add_tagged_export(external_engine.actor, "ExtActor", 0, {});
        uasset_actor_containment_info external_info;
        std::memset(&external_info, 0, sizeof(external_info));
        CHECK(uasset_package_query_actor_containment(external.package.get(), actor, &external_info,
                                                     nullptr) == UASSET_OK);
        CHECK(external_info.state == UASSET_ACTOR_CONTAINMENT_EXTERNAL_PACKAGE &&
              external_info.has_local_level_outer == 0U && external_info.outer_ref == 0 &&
              external_info.outer_export_index == 0U);

        // Main package top-level actor stays OTHER.
        const std::uint32_t same_top_level =
            external.add_tagged_export(external_engine.actor, "ExtTopActor", 0, {});
        CHECK(world_scene_fixture::set_package_name(external.package.get(), "/Game/Map/MainMap"));
        CHECK(uasset_package_query_actor_containment(external.package.get(), same_top_level,
                                                     &external_info, nullptr) == UASSET_OK);
        CHECK(external_info.state == UASSET_ACTOR_CONTAINMENT_OTHER);
    }
}

void test_component_owner(bool swapped) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);

    const std::uint32_t actor_export = builder.add_tagged_export(engine.actor, "OwnerActor", 0, {});
    const std::int32_t actor_ref = static_cast<std::int32_t>(actor_export) + 1;

    const std::uint32_t direct_component =
        builder.add_tagged_export(engine.actor_component, "DirectComponent", actor_ref, {});
    const std::uint32_t nested_component =
        builder.add_tagged_export(engine.actor_component, "NestedComponent", actor_ref, {});

    uasset_component_owner_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = 0U;
    CHECK(uasset_package_query_component_owner(builder.package.get(), direct_component, &info,
                                               nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
          info.has_actor_export == 1U && info.actor_export_index == actor_export &&
          info.actor_ref == actor_ref);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_query_component_owner(builder.package.get(), nested_component, &info,
                                               nullptr) == UASSET_OK);
    CHECK(info.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
          info.actor_export_index == actor_export);

    // Nested subobject outer chain: subobject -> component -> actor.
    {
        const std::uint32_t subobject =
            builder.add_tagged_export(world_scene_fixture::GObjectClassImportReference, "SubObject",
                                      static_cast<std::int32_t>(nested_component) + 1, {});
        const std::uint32_t deep_component = builder.add_tagged_export(
            engine.actor_component, "DeepComponent", static_cast<std::int32_t>(subobject) + 1, {});
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_query_component_owner(builder.package.get(), deep_component, &info,
                                                   nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
              info.actor_export_index == actor_export && info.actor_ref == actor_ref);
    }

    // Import encountered before any local actor: direct and via local intermediate.
    {
        const std::uint32_t import_outer_component = builder.add_tagged_export(
            engine.actor_component, "ImportOuterComponent", engine.actor_component, {});
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_query_component_owner(builder.package.get(), import_outer_component,
                                                   &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_COMPONENT_OWNER_UNRESOLVED_IMPORT &&
              info.has_actor_export == 0U && info.actor_ref == engine.actor_component);
        const std::uint32_t via_local =
            builder.add_tagged_export(engine.actor_component, "ViaLocalImport",
                                      static_cast<std::int32_t>(import_outer_component) + 1, {});
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_query_component_owner(builder.package.get(), via_local, &info,
                                                   nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_COMPONENT_OWNER_UNRESOLVED_IMPORT &&
              info.has_actor_export == 0U && info.actor_ref == engine.actor_component);
    }

    // Null-ending component chain.
    {
        const std::uint32_t null_component =
            builder.add_tagged_export(engine.actor_component, "NullOuterComponent", 0, {});
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_query_component_owner(builder.package.get(), null_component, &info,
                                                   nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_COMPONENT_OWNER_NOT_ACTOR && info.has_actor_export == 0U);
    }

    // Component outer pointing to a non-actor local object, ending at null.
    {
        const std::uint32_t non_actor =
            builder.add_tagged_export(engine.scene_component, "NonActor", 0, {});
        const std::uint32_t non_actor_component =
            builder.add_tagged_export(engine.actor_component, "NonActorComponent",
                                      static_cast<std::int32_t>(non_actor) + 1, {});
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_query_component_owner(builder.package.get(), non_actor_component,
                                                   &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_COMPONENT_OWNER_LOCAL_UNPROVED && info.has_actor_export == 0U &&
              info.actor_ref == static_cast<std::int32_t>(non_actor) + 1);
    }

    // Invalid export class, invalid index, wrong outer.
    {
        uasset_component_owner_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_component_owner_info unchanged = sentinel;
        const uasset_status wrong_component_status = uasset_package_query_component_owner(
            builder.package.get(), actor_export, &sentinel, nullptr);
        CHECK(class_rejection(wrong_component_status) &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
        CHECK(uasset_package_query_component_owner(builder.package.get(), direct_component, nullptr,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_query_component_owner(nullptr, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);

        const std::uint32_t invalid_outer_component =
            builder.add_tagged_export(engine.actor_component, "InvalidOuterComponent", 999, {});
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        CHECK(uasset_package_query_component_owner(builder.package.get(), invalid_outer_component,
                                                   &sentinel,
                                                   nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }

    // Cyclic outer chain.
    {
        PackageBuilder cycle(swapped);
        add_world_names(cycle);
        EngineClasses cycle_engine = add_engine_classes(cycle);
        const std::uint32_t first =
            cycle.add_tagged_export(cycle_engine.actor_component, "CycleFirst", 2, {});
        const std::uint32_t second =
            cycle.add_tagged_export(cycle_engine.actor_component, "CycleSecond", 1, {});
        (void)second;
        uasset_component_owner_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_component_owner_info unchanged = sentinel;
        CHECK(uasset_package_query_component_owner(cycle.package.get(), first, &sentinel,
                                                   nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }

    // Unresolved actor class ancestry -> schema unresolved error.
    {
        PackageBuilder unproved(swapped);
        add_world_names(unproved);
        EngineClasses unproved_engine = add_engine_classes(unproved);
        const std::int32_t imported_base = unproved.add_class_import("/Game/Ext", "BaseActor");
        const std::uint32_t local_class =
            unproved.add_class_export("UnprovedActorClass", imported_base);
        const std::uint32_t actor = unproved.add_tagged_export(
            static_cast<std::int32_t>(local_class) + 1, "UnprovedActor", 0, {});
        const std::uint32_t component =
            unproved.add_tagged_export(unproved_engine.actor_component, "UnprovedActorComponent",
                                       static_cast<std::int32_t>(actor) + 1, {});
        uasset_component_owner_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        CHECK(uasset_package_query_component_owner(unproved.package.get(), component, &sentinel,
                                                   nullptr) == UASSET_OK &&
              sentinel.state == UASSET_COMPONENT_OWNER_LOCAL_UNPROVED &&
              sentinel.has_actor_export == 0U &&
              sentinel.actor_ref == static_cast<std::int32_t>(actor) + 1);
    }
}

// ----------------------------------------------------------------------------------------------
// Actor root component
// ----------------------------------------------------------------------------------------------

void test_actor_root_component(bool swapped) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);

    const std::uint32_t actor_export = builder.add_tagged_export(engine.actor, "RootActor", 0, {});
    const std::int32_t actor_ref = static_cast<std::int32_t>(actor_export) + 1;
    const std::uint32_t scene_export =
        builder.add_tagged_export(engine.scene_component, "RootScene", actor_ref, {});

    // CONFIRMED: local SceneComponent owned by this actor.
    {
        const std::uint32_t actor_index =
            static_cast<std::uint32_t>(uasset_package_export_count(builder.package.get())) + 1U;
        const std::uint32_t owner_actor_ref = actor_index + 1U;
        const std::uint32_t owned_scene =
            builder.add_tagged_export(engine.scene_component, "ConfirmedRootScene",
                                      static_cast<std::int32_t>(owner_actor_ref), {});
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property,
                                            static_cast<std::int32_t>(owned_scene) + 1, swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "ConfirmedRootActor", 0, tags);
        CHECK(actor == actor_index);
        CHECK(actor + 1U == owner_actor_ref);
        uasset_actor_root_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 0U;
        const uasset_status root_status = uasset_package_resolve_actor_root_component(
            builder.package.get(), actor, &info, nullptr);
        CHECK(root_status == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.state == UASSET_ACTOR_ROOT_CONFIRMED &&
              info.has_root_export == 1U && info.root_export_index == owned_scene &&
              info.root_ref == static_cast<std::int32_t>(owned_scene) + 1);
    }

    // ABSENT.
    {
        Bytes tags;
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "AbsentRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_ABSENT && info.has_root_export == 0U &&
              info.root_ref == 0);
    }

    // SKIPPED.
    {
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property, 0,
                                            swapped, world_scene_fixture::GTagFlagSkipped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "SkippedRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_SKIPPED && info.has_root_export == 0U &&
              info.root_ref == 0);
    }

    // NULL stored reference.
    {
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property, 0,
                                            swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "NullRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_NULL && info.has_root_export == 0U &&
              info.root_ref == 0);
    }

    // IMPORT stored reference.
    {
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property,
                                            engine.scene_component, swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "ImportRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_IMPORT && info.has_root_export == 0U &&
              info.root_ref == engine.scene_component);
    }

    // Root component outered to another actor -> LOCAL_UNPROVED.
    {
        const std::uint32_t other_actor =
            builder.add_tagged_export(engine.actor, "OtherActor", 0, {});
        const std::uint32_t foreign_scene = builder.add_tagged_export(
            engine.scene_component, "ForeignScene", static_cast<std::int32_t>(other_actor) + 1, {});
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property,
                                            static_cast<std::int32_t>(foreign_scene) + 1, swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "ForeignRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_LOCAL_UNPROVED && info.has_root_export == 0U &&
              info.root_export_index == 0U &&
              info.root_ref == static_cast<std::int32_t>(foreign_scene) + 1);
    }

    // Root component class ActorComponent (not SceneComponent) -> LOCAL_UNPROVED.
    {
        const std::uint32_t plain_component =
            builder.add_tagged_export(engine.actor_component, "PlainComponent",
                                      static_cast<std::int32_t>(actor_export) + 1, {});
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property,
                                            static_cast<std::int32_t>(plain_component) + 1,
                                            swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "PlainClassRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_LOCAL_UNPROVED && info.has_root_export == 0U);
    }

    // Unresolved class ancestry of candidate root -> LOCAL_UNPROVED.
    {
        const std::int32_t imported_base =
            builder.add_class_import("/Game/Ext", "UnresolvedSceneBase");
        const std::uint32_t class_export =
            builder.add_class_export("UnresolvedSceneClass", imported_base);
        const std::uint32_t unproved_scene =
            builder.add_tagged_export(static_cast<std::int32_t>(class_export) + 1, "UnprovedScene",
                                      static_cast<std::int32_t>(actor_export) + 1, {});
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.root_component, names.object_property,
                                            static_cast<std::int32_t>(unproved_scene) + 1, swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "UnresolvedClassRootActor", 0, tags);
        uasset_actor_root_info info;
        std::memset(&info, 0, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_LOCAL_UNPROVED && info.has_root_export == 0U);
    }

    // Duplicate, indexed, wrong-type tags fail with outputs unchanged.
    {
        Bytes duplicate_tags;
        world_scene_fixture::put_object_tag(duplicate_tags, names.root_component,
                                            names.object_property,
                                            static_cast<std::int32_t>(scene_export) + 1, swapped);
        world_scene_fixture::put_object_tag(duplicate_tags, names.root_component,
                                            names.object_property, 0, swapped);
        world_scene_fixture::put_none_tag(duplicate_tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "DuplicateRootActor", 0, duplicate_tags);
        uasset_actor_root_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_actor_root_info unchanged = sentinel;
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &sentinel,
                                                          nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }
    {
        Bytes indexed_tags;
        world_scene_fixture::put_name(indexed_tags, names.root_component, swapped);
        world_scene_fixture::put_name(indexed_tags, names.object_property, swapped);
        world_scene_fixture::put32(indexed_tags, 0U, swapped);
        world_scene_fixture::put_i32(indexed_tags, 4, swapped);
        indexed_tags.push_back(world_scene_fixture::GTagFlagArrayIndex);
        world_scene_fixture::put_i32(indexed_tags, 0, swapped);
        world_scene_fixture::put_i32(indexed_tags, static_cast<std::int32_t>(scene_export) + 1,
                                     swapped);
        world_scene_fixture::put_none_tag(indexed_tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "IndexedRootActor", 0, indexed_tags);
        uasset_actor_root_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_actor_root_info unchanged = sentinel;
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &sentinel,
                                                          nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }
    {
        Bytes wrong_tags;
        world_scene_fixture::put_leaf_tag(wrong_tags, names.root_component, names.float_property,
                                          swapped, Bytes(4U, 0U));
        world_scene_fixture::put_none_tag(wrong_tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "WrongTypeRootActor", 0, wrong_tags);
        uasset_actor_root_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_actor_root_info unchanged = sentinel;
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &sentinel,
                                                          nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }

    // ParentComponent and InstanceComponents must not substitute for RootComponent.
    {
        Bytes non_root_tags;
        world_scene_fixture::put_object_tag(non_root_tags, names.parent_component,
                                            names.object_property,
                                            static_cast<std::int32_t>(scene_export) + 1, swapped);
        Bytes instance_array;
        world_scene_fixture::put_object_ref_array(
            instance_array, {static_cast<std::int32_t>(scene_export) + 1}, swapped);
        world_scene_fixture::put_array_tag(non_root_tags, names.instance_components,
                                           names.array_property, names.object_property,
                                           instance_array, swapped);
        world_scene_fixture::put_none_tag(non_root_tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "NoRootFallbackActor", 0, non_root_tags);
        uasset_actor_root_info info;
        std::memset(&info, 0, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_ACTOR_ROOT_ABSENT && info.has_root_export == 0U);
    }

    // Invalid package/export and wrong class.
    {
        uasset_actor_root_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_actor_root_info unchanged = sentinel;
        CHECK(uasset_package_resolve_actor_root_component(nullptr, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), 999U, &sentinel,
                                                          nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor_export,
                                                          nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        const uasset_status wrong_root_status = uasset_package_resolve_actor_root_component(
            builder.package.get(), scene_export, &sentinel, nullptr);
        CHECK(class_rejection(wrong_root_status) &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }
}

// ----------------------------------------------------------------------------------------------
// Scene component fields
// ----------------------------------------------------------------------------------------------

void test_scene_component_fields(bool swapped) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);

    const std::uint32_t parent_export =
        builder.add_tagged_export(engine.scene_component, "ParentComponentScene", 0, {});
    const std::uint32_t child_export =
        builder.add_tagged_export(engine.scene_component, "ChildComponentScene", 0, {});

    SceneFieldsSpec spec;
    spec.attach_parent = true;
    spec.attach_parent_ref = static_cast<std::int32_t>(parent_export) + 1;
    spec.attach_socket_name = true;
    spec.socket_index = builder.add_name("Socket");
    spec.socket_number = 0U;
    spec.relative_location = true;
    spec.location[0] = 10.5;
    spec.location[1] = -2.25;
    spec.location[2] = 3.75;
    spec.rotation = true;
    spec.rotation_is_quat = true;
    spec.quat[0] = 0.0;
    spec.quat[1] = 0.0;
    spec.quat[2] = 0.3826834323650898;
    spec.quat[3] = 0.9238795325112867;
    spec.use_scale = true;
    spec.scale[0] = 2.0;
    spec.scale[1] = 2.0;
    spec.scale[2] = 2.0;
    spec.absolute_location = true;
    spec.absolute_location_value = false;
    spec.absolute_rotation = true;
    spec.absolute_rotation_value = true;
    spec.absolute_scale = false;
    spec.attach_children = true;
    spec.children = {static_cast<std::int32_t>(child_export) + 1, 0, engine.scene_component};

    Bytes tags;
    append_scene_fields(tags, names, spec, swapped);
    const std::uint32_t export_index =
        builder.add_tagged_export(engine.scene_component, "SceneExport", 0, tags);
    CHECK(export_index != UINT32_MAX);

    uasset_scene_component_fields* fields = nullptr;
    CHECK(uasset_package_decode_scene_component_fields(builder.package.get(), export_index, &fields,
                                                       nullptr) == UASSET_OK);
    CHECK(fields != nullptr);
    if (fields != nullptr) {
        uasset_scene_component_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 0U;
        CHECK(uasset_scene_component_fields_get_info(fields, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) &&
              info.attach_parent_state == UASSET_SCENE_FIELD_PRESENT &&
              info.attach_socket_name_state == UASSET_SCENE_FIELD_PRESENT &&
              info.relative_location_state == UASSET_SCENE_FIELD_PRESENT &&
              info.relative_rotation_state == UASSET_SCENE_FIELD_PRESENT &&
              info.relative_scale3d_state == UASSET_SCENE_FIELD_PRESENT &&
              info.absolute_location_state == UASSET_SCENE_FIELD_PRESENT &&
              info.absolute_rotation_state == UASSET_SCENE_FIELD_PRESENT &&
              info.absolute_scale_state == UASSET_SCENE_FIELD_ABSENT &&
              info.attach_children_state == UASSET_SCENE_FIELD_PRESENT);
        CHECK(info.rotation_representation == UASSET_SCENE_ROTATION_QUATERNION &&
              info.attach_child_count == 3U);
        CHECK(info.has_attach_parent_ref == 1U &&
              info.attach_parent_ref == static_cast<std::int32_t>(parent_export) + 1 &&
              info.attach_parent_ref_kind == UASSET_REFERENCE_EXPORT);
        CHECK(info.attach_socket_name.index == static_cast<std::int32_t>(spec.socket_index) &&
              info.attach_socket_name.number == 0U && info.is_socket_name_none == 0U);
        CHECK(info.relative_location_decoded == 1U && near(info.relative_location[0], 10.5) &&
              near(info.relative_location[1], -2.25) && near(info.relative_location[2], 3.75));
        CHECK(info.relative_rotation_decoded == 1U &&
              near(info.relative_rotation[2], 0.3826834323650898) &&
              near(info.relative_rotation[3], 0.9238795325112867));
        CHECK(info.relative_scale3d_decoded == 1U && near(info.relative_scale3d[0], 2.0) &&
              near(info.relative_scale3d[2], 2.0));
        CHECK(info.absolute_location_value == 0U && info.absolute_rotation_value == 1U &&
              info.absolute_scale_value == 0U);
        CHECK(info.attach_children_decoded == 1U);
        std::int32_t ref = -99;
        CHECK(uasset_scene_component_fields_get_attach_child(fields, 0U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == static_cast<std::int32_t>(child_export) + 1);
        CHECK(uasset_scene_component_fields_get_attach_child(fields, 1U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == 0);
        CHECK(uasset_scene_component_fields_get_attach_child(fields, 2U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == engine.scene_component);
        ref = -7;
        CHECK(uasset_scene_component_fields_get_attach_child(fields, 3U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              ref == -7);
        CHECK(uasset_scene_component_fields_get_info(fields, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_scene_component_fields_release(fields);
    }
    uasset_scene_component_fields_release(nullptr);

    // Rotator representation and explicit false flags.
    {
        SceneFieldsSpec rot_spec;
        rot_spec.relative_location = true;
        rot_spec.location[0] = 1.0;
        rot_spec.location[1] = 2.0;
        rot_spec.location[2] = 3.0;
        rot_spec.rotation = true;
        rot_spec.rotation_is_quat = false;
        rot_spec.rotator[0] = 10.0;
        rot_spec.rotator[1] = 20.0;
        rot_spec.rotator[2] = 30.0;
        rot_spec.absolute_location = true;
        rot_spec.absolute_location_value = false;
        Bytes rot_tags;
        append_scene_fields(rot_tags, names, rot_spec, swapped);
        const std::uint32_t rot_export =
            builder.add_tagged_export(engine.scene_component, "RotatorScene", 0, rot_tags);
        uasset_scene_component_fields* handle = nullptr;
        CHECK(uasset_package_decode_scene_component_fields(builder.package.get(), rot_export,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_scene_component_fields_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_scene_component_fields_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.relative_rotation_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.rotation_representation == UASSET_SCENE_ROTATION_ROTATOR &&
                  near(info.relative_rotation[0], 10.0) && near(info.relative_rotation[1], 20.0) &&
                  near(info.relative_rotation[2], 30.0) && near(info.relative_rotation[3], 0.0));
            CHECK(info.relative_scale3d_state == UASSET_SCENE_FIELD_ABSENT &&
                  info.relative_scale3d_decoded == 0U && near(info.relative_scale3d[0], 0.0) &&
                  near(info.relative_scale3d[1], 0.0) && near(info.relative_scale3d[2], 0.0));
            CHECK(info.absolute_location_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.absolute_location_value == 0U);
            CHECK(info.attach_parent_state == UASSET_SCENE_FIELD_ABSENT &&
                  info.has_attach_parent_ref == 0U && info.attach_parent_ref == 0);
            CHECK(info.attach_socket_name_state == UASSET_SCENE_FIELD_ABSENT &&
                  info.is_socket_name_none == 0U);
            CHECK(info.attach_children_state == UASSET_SCENE_FIELD_ABSENT &&
                  info.attach_children_decoded == 0U && info.attach_child_count == 0U);
            uasset_scene_component_fields_release(handle);
        }
    }

    // Float32 (pre-LWC) vector axes are widened to doubles without fabrication.
    {
        Bytes float_vector_tags;
        const float location[3] = {1.5F, -2.5F, 4.25F};
        const std::uint32_t axes[3] = {names.x_axis, names.y_axis, names.z_axis};
        const Bytes float_vec = world_scene_fixture::axes_value_float(
            location, 3U, axes, names.float32_property, swapped);
        world_scene_fixture::put_struct_tag(float_vector_tags, names.relative_location,
                                            names.struct_property, names.vector, float_vec,
                                            swapped);
        world_scene_fixture::put_none_tag(float_vector_tags, swapped);
        const std::uint32_t float_export = builder.add_tagged_export(
            engine.scene_component, "FloatVectorScene", 0, float_vector_tags);
        uasset_scene_component_fields* handle = nullptr;
        const uasset_status float_status = uasset_package_decode_scene_component_fields(
            builder.package.get(), float_export, &handle, nullptr);
        CHECK(float_status == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_scene_component_fields_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_scene_component_fields_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.relative_location_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.relative_location_decoded == 1U && near(info.relative_location[0], 1.5) &&
                  near(info.relative_location[1], -2.5) && near(info.relative_location[2], 4.25));
            uasset_scene_component_fields_release(handle);
        }
    }

    // Actual unnumbered "None" socket; stored null attach parent; skipped field.
    {
        Bytes none_tags;
        world_scene_fixture::put_object_tag(none_tags, names.attach_parent, names.object_property,
                                            0, swapped);
        world_scene_fixture::put_name_tag(none_tags, names.attach_socket_name, names.name_property,
                                          world_scene_fixture::GNoneNameIndex, 0U, swapped);
        world_scene_fixture::put_bool_tag(none_tags, names.absolute_scale, names.bool_property,
                                          false, swapped, world_scene_fixture::GTagFlagSkipped);
        world_scene_fixture::put_none_tag(none_tags, swapped);
        const std::uint32_t none_export =
            builder.add_tagged_export(engine.scene_component, "NoneSocketScene", 0, none_tags);
        uasset_scene_component_fields* handle = nullptr;
        CHECK(uasset_package_decode_scene_component_fields(builder.package.get(), none_export,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_scene_component_fields_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_scene_component_fields_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.attach_parent_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.has_attach_parent_ref == 1U && info.attach_parent_ref == 0 &&
                  info.attach_parent_ref_kind == UASSET_REFERENCE_NULL);
            CHECK(info.attach_socket_name_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.attach_socket_name.index ==
                      static_cast<std::int32_t>(world_scene_fixture::GNoneNameIndex) &&
                  info.attach_socket_name.number == 0U && info.is_socket_name_none == 1U);
            CHECK(info.absolute_scale_state == UASSET_SCENE_FIELD_SKIPPED &&
                  info.absolute_scale_value == 0U);
            uasset_scene_component_fields_release(handle);
        }
    }

    // Numbered "None" FName is not the None socket.
    {
        SceneFieldsSpec numbered_spec;
        numbered_spec.attach_socket_name = true;
        numbered_spec.socket_index = world_scene_fixture::GNoneNameIndex;
        numbered_spec.socket_number = 1U;
        Bytes numbered_tags;
        append_scene_fields(numbered_tags, names, numbered_spec, swapped);
        const std::uint32_t numbered_export = builder.add_tagged_export(
            engine.scene_component, "NumberedNoneScene", 0, numbered_tags);
        uasset_scene_component_fields* handle = nullptr;
        CHECK(uasset_package_decode_scene_component_fields(builder.package.get(), numbered_export,
                                                           &handle, nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_scene_component_fields_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_scene_component_fields_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.attach_socket_name_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.attach_socket_name.number == 1U && info.is_socket_name_none == 0U);
            uasset_scene_component_fields_release(handle);
        }
    }

    // Errors: duplicate tags, indexed tags, wrong struct owner, missing axis, wrong type.
    auto expect_error = [&](const char* name, const Bytes& error_tags, uasset_status expected) {
        const std::uint32_t export_index =
            builder.add_tagged_export(engine.scene_component, name, 0, error_tags);
        uasset_scene_component_fields* sentinel =
            reinterpret_cast<uasset_scene_component_fields*>(0x1);
        const uasset_status status = uasset_package_decode_scene_component_fields(
            builder.package.get(), export_index, &sentinel, nullptr);
        CHECK(status == expected &&
              sentinel == reinterpret_cast<uasset_scene_component_fields*>(0x1));
    };
    {
        // Duplicate RelativeLocation.
        Bytes dup;
        const Bytes vec = make_vector_value(names, 1.0, 2.0, 3.0, swapped);
        world_scene_fixture::put_struct_tag(dup, names.relative_location, names.struct_property,
                                            names.vector, vec, swapped);
        world_scene_fixture::put_struct_tag(dup, names.relative_location, names.struct_property,
                                            names.vector, vec, swapped);
        world_scene_fixture::put_none_tag(dup, swapped);
        expect_error("DuplicateScene", dup, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Wrong struct owner prefix.
        Bytes wrong_owner;
        const Bytes vec = make_vector_value(names, 1.0, 2.0, 3.0, swapped);
        world_scene_fixture::put_struct_tag_with_owner_prefix(
            wrong_owner, names.relative_location, names.struct_property, names.vector,
            builder.add_name("CoreUObject"), vec, swapped);
        world_scene_fixture::put_none_tag(wrong_owner, swapped);
        expect_error("WrongOwnerScene", wrong_owner, UASSET_ERROR_SCHEMA_UNRESOLVED);
    }
    {
        // Missing axis (only X and Y).
        Bytes missing_axis;
        Bytes value;
        Bytes number_x;
        world_scene_fixture::put_f64(number_x, 1.0, swapped);
        world_scene_fixture::put_leaf_tag(value, names.x_axis, names.float_property, swapped,
                                          number_x);
        Bytes number_y;
        world_scene_fixture::put_f64(number_y, 2.0, swapped);
        world_scene_fixture::put_leaf_tag(value, names.y_axis, names.float_property, swapped,
                                          number_y);
        world_scene_fixture::put_struct_tag(missing_axis, names.relative_location,
                                            names.struct_property, names.vector, value, swapped);
        world_scene_fixture::put_none_tag(missing_axis, swapped);
        expect_error("MissingAxisScene", missing_axis, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Wrong axis name.
        Bytes wrong_axis;
        Bytes value;
        const std::uint32_t bad_axes[3] = {names.x_axis, names.y_axis, names.roll};
        const double numbers[3] = {1.0, 2.0, 3.0};
        value =
            world_scene_fixture::axes_value(numbers, 3U, bad_axes, names.float_property, swapped);
        world_scene_fixture::put_struct_tag(wrong_axis, names.relative_location,
                                            names.struct_property, names.vector, value, swapped);
        world_scene_fixture::put_none_tag(wrong_axis, swapped);
        expect_error("WrongAxisScene", wrong_axis, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Wrong property type for AttachParent.
        Bytes wrong_type;
        world_scene_fixture::put_leaf_tag(wrong_type, names.attach_parent, names.float_property,
                                          swapped, Bytes(4U, 0U));
        world_scene_fixture::put_none_tag(wrong_type, swapped);
        expect_error("WrongTypeScene", wrong_type, UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    {
        // Invalid attach parent reference.
        Bytes invalid_ref;
        world_scene_fixture::put_object_tag(invalid_ref, names.attach_parent, names.object_property,
                                            999, swapped);
        world_scene_fixture::put_none_tag(invalid_ref, swapped);
        expect_error("InvalidRefScene", invalid_ref, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Unsupported struct identity.
        Bytes unsupported_struct;
        const std::uint32_t custom_struct = builder.add_name("MyCustomStruct");
        const Bytes vec = make_vector_value(names, 1.0, 2.0, 3.0, swapped);
        world_scene_fixture::put_struct_tag(unsupported_struct, names.relative_location,
                                            names.struct_property, custom_struct, vec, swapped);
        world_scene_fixture::put_none_tag(unsupported_struct, swapped);
        expect_error("UnsupportedStructScene", unsupported_struct,
                     UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    {
        // Extra value bytes.
        Bytes extra_bytes;
        Bytes padded = make_vector_value(names, 1.0, 2.0, 3.0, swapped);
        padded.push_back(0xAAU);
        world_scene_fixture::put_struct_tag(extra_bytes, names.relative_location,
                                            names.struct_property, names.vector, padded, swapped);
        world_scene_fixture::put_none_tag(extra_bytes, swapped);
        expect_error("PaddedVectorScene", extra_bytes, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Array-indexed scene field tag.
        Bytes indexed;
        world_scene_fixture::put_name(indexed, names.attach_parent, swapped);
        world_scene_fixture::put_name(indexed, names.object_property, swapped);
        world_scene_fixture::put32(indexed, 0U, swapped);
        world_scene_fixture::put_i32(indexed, 4, swapped);
        indexed.push_back(world_scene_fixture::GTagFlagArrayIndex);
        world_scene_fixture::put_i32(indexed, 0, swapped);
        world_scene_fixture::put_i32(indexed, 0, swapped);
        world_scene_fixture::put_none_tag(indexed, swapped);
        expect_error("IndexedSceneField", indexed, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        // Binary/native serialized scene struct form is unsupported.
        Bytes native_form;
        const Bytes vec = make_vector_value(names, 1.0, 2.0, 3.0, swapped);
        world_scene_fixture::put_struct_tag(native_form, names.relative_location,
                                            names.struct_property, names.vector, vec, swapped,
                                            world_scene_fixture::GTagFlagBinaryOrNative);
        world_scene_fixture::put_none_tag(native_form, swapped);
        expect_error("BinaryNativeVectorScene", native_form, UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    {
        // Invalid package/export/index.
        uasset_scene_component_fields* sentinel =
            reinterpret_cast<uasset_scene_component_fields*>(0x2);
        CHECK(uasset_package_decode_scene_component_fields(nullptr, 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel == reinterpret_cast<uasset_scene_component_fields*>(0x2));
        CHECK(uasset_package_decode_scene_component_fields(builder.package.get(), 999U, &sentinel,
                                                           nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel == reinterpret_cast<uasset_scene_component_fields*>(0x2));
        CHECK(uasset_package_decode_scene_component_fields(
                  builder.package.get(), 0U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}
} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_level_reflected_actors(is_swapped, false);
        test_level_reflected_actors(is_swapped, true);
        test_actor_containment(is_swapped);
        test_component_owner(is_swapped);
        test_actor_root_component(is_swapped);
        test_scene_component_fields(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

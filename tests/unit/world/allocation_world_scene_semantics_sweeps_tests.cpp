// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "support/world/world_allocation_sweep_support.h"
#include "support/world/world_scene_fixture.h"

using world_allocation::NoopCleanup;
using world_allocation::NoopVerify;
using world_allocation::sweep_checked_case_with;

namespace {

using world_scene_fixture::Bytes;
using world_scene_fixture::PackageBuilder;
using world_scene_fixture::PackageOwner;

/** Name-table indices used by the synthetic scene-semantics fixture. */
struct SweepNames {
    uint32_t level = UINT32_MAX;
    uint32_t actor = UINT32_MAX;
    uint32_t scene_component = UINT32_MAX;
    uint32_t object_property = UINT32_MAX;
    uint32_t array_property = UINT32_MAX;
    uint32_t name_property = UINT32_MAX;
    uint32_t bool_property = UINT32_MAX;
    uint32_t struct_property = UINT32_MAX;
    uint32_t double_property = UINT32_MAX;
    uint32_t vector = UINT32_MAX;
    uint32_t rotator = UINT32_MAX;
    uint32_t actors = UINT32_MAX;
    uint32_t root_component = UINT32_MAX;
    uint32_t attach_parent = UINT32_MAX;
    uint32_t attach_socket_name = UINT32_MAX;
    uint32_t relative_location = UINT32_MAX;
    uint32_t relative_rotation = UINT32_MAX;
    uint32_t relative_scale3d = UINT32_MAX;
    uint32_t absolute_location = UINT32_MAX;
    uint32_t absolute_rotation = UINT32_MAX;
    uint32_t absolute_scale = UINT32_MAX;
    uint32_t attach_children = UINT32_MAX;
    uint32_t x_axis = UINT32_MAX;
    uint32_t y_axis = UINT32_MAX;
    uint32_t z_axis = UINT32_MAX;
    uint32_t pitch = UINT32_MAX;
    uint32_t yaw = UINT32_MAX;
    uint32_t roll = UINT32_MAX;
};

SweepNames add_sweep_names(PackageBuilder& builder) {
    SweepNames names;
    names.level = builder.add_name("Level");
    names.actor = builder.add_name("Actor");
    names.scene_component = builder.add_name("SceneComponent");
    names.object_property = builder.add_name("ObjectProperty");
    names.array_property = builder.add_name("ArrayProperty");
    names.name_property = builder.add_name("NameProperty");
    names.bool_property = builder.add_name("BoolProperty");
    names.struct_property = builder.add_name("StructProperty");
    names.double_property = builder.add_name("DoubleProperty");
    names.vector = builder.add_name("Vector");
    names.rotator = builder.add_name("Rotator");
    names.actors = builder.add_name("Actors");
    names.root_component = builder.add_name("RootComponent");
    names.attach_parent = builder.add_name("AttachParent");
    names.attach_socket_name = builder.add_name("AttachSocketName");
    names.relative_location = builder.add_name("RelativeLocation");
    names.relative_rotation = builder.add_name("RelativeRotation");
    names.relative_scale3d = builder.add_name("RelativeScale3D");
    names.absolute_location = builder.add_name("bAbsoluteLocation");
    names.absolute_rotation = builder.add_name("bAbsoluteRotation");
    names.absolute_scale = builder.add_name("bAbsoluteScale");
    names.attach_children = builder.add_name("AttachChildren");
    names.x_axis = builder.add_name("X");
    names.y_axis = builder.add_name("Y");
    names.z_axis = builder.add_name("Z");
    names.pitch = builder.add_name("Pitch");
    names.yaw = builder.add_name("Yaw");
    names.roll = builder.add_name("Roll");
    return names;
}

/** Encodes one tagged StructProperty vector/rotator value in double precision. */
Bytes make_axes_value(const SweepNames& names, const double* values, const uint32_t* axes,
                      std::size_t count) {
    return world_scene_fixture::axes_value(values, count, axes, names.double_property, false);
}

/** Synthetic package with proved Level, Actor and SceneComponent exports. */
struct SceneSweepFixture {
    PackageOwner package{nullptr, uasset_package_release};
    SweepNames names{};
    std::int32_t scene_class = 0;
    std::uint32_t level_export = UINT32_MAX;
    std::uint32_t actor_export = UINT32_MAX;
    std::uint32_t scene_export = UINT32_MAX;

    bool valid() const noexcept {
        return package != nullptr && level_export != UINT32_MAX && actor_export != UINT32_MAX &&
               scene_export != UINT32_MAX;
    }
};

SceneSweepFixture make_scene_sweep_fixture() {
    SceneSweepFixture fixture;
    PackageBuilder builder(false);
    if (!builder.valid()) {
        return fixture;
    }
    fixture.names = add_sweep_names(builder);
    const SweepNames& names = fixture.names;
    const std::int32_t level_class = builder.add_engine_class_import("Level");
    const std::int32_t actor_class = builder.add_engine_class_import("Actor");
    const std::int32_t actor_component_class = builder.add_engine_class_import("ActorComponent");
    fixture.scene_class = builder.add_engine_class_import("SceneComponent");
    if (level_class == 0 || actor_class == 0 || actor_component_class == 0 ||
        fixture.scene_class == 0) {
        return fixture;
    }

    // Export 0: Level with a stored reflected Actors array.
    Bytes level_tags;
    Bytes actor_refs;
    world_scene_fixture::put_object_ref_array(actor_refs, {2, 0, fixture.scene_class, 2}, false);
    world_scene_fixture::put_array_tag(level_tags, names.actors, names.array_property,
                                       names.object_property, actor_refs, false);
    world_scene_fixture::put_none_tag(level_tags, false);
    fixture.level_export = builder.add_tagged_export(level_class, "LevelExport", 0, level_tags);

    // Export 1: Actor contained by Level 0, with RootComponent pointing to SceneComponent 2.
    Bytes actor_tags;
    world_scene_fixture::put_object_tag(actor_tags, names.root_component, names.object_property, 3,
                                        false);
    world_scene_fixture::put_none_tag(actor_tags, false);
    fixture.actor_export = builder.add_tagged_export(actor_class, "ActorExport", 1, actor_tags);

    // Export 2: SceneComponent owned by Actor 1, with the full reflected field profile.
    Bytes scene_tags;
    world_scene_fixture::put_object_tag(scene_tags, names.attach_parent, names.object_property, 0,
                                        false);
    world_scene_fixture::put_name_tag(scene_tags, names.attach_socket_name, names.name_property, 0U,
                                      0U, false);
    const uint32_t xyz[3] = {names.x_axis, names.y_axis, names.z_axis};
    const uint32_t pyr[3] = {names.pitch, names.yaw, names.roll};
    const double location[3] = {1.0, 2.0, 3.0};
    const double rotation[3] = {0.0, 0.0, 0.0};
    const double scale[3] = {1.0, 1.0, 1.0};
    world_scene_fixture::put_struct_tag(scene_tags, names.relative_location, names.struct_property,
                                        names.vector, make_axes_value(names, location, xyz, 3U),
                                        false);
    world_scene_fixture::put_struct_tag(scene_tags, names.relative_rotation, names.struct_property,
                                        names.rotator, make_axes_value(names, rotation, pyr, 3U),
                                        false);
    world_scene_fixture::put_struct_tag(scene_tags, names.relative_scale3d, names.struct_property,
                                        names.vector, make_axes_value(names, scale, xyz, 3U),
                                        false);
    world_scene_fixture::put_bool_tag(scene_tags, names.absolute_location, names.bool_property,
                                      false, false);
    world_scene_fixture::put_bool_tag(scene_tags, names.absolute_rotation, names.bool_property,
                                      false, false);
    world_scene_fixture::put_bool_tag(scene_tags, names.absolute_scale, names.bool_property, false,
                                      false);
    Bytes children;
    world_scene_fixture::put_object_ref_array(children, {0, fixture.scene_class}, false);
    world_scene_fixture::put_array_tag(scene_tags, names.attach_children, names.array_property,
                                       names.object_property, children, false);
    world_scene_fixture::put_none_tag(scene_tags, false);
    fixture.scene_export =
        builder.add_tagged_export(fixture.scene_class, "SceneExport", 2, scene_tags);

    if (fixture.level_export == UINT32_MAX || fixture.actor_export == UINT32_MAX ||
        fixture.scene_export == UINT32_MAX) {
        return SceneSweepFixture{};
    }
    fixture.package = std::move(builder.package);
    return fixture;
}

struct LevelActorsOutput {
    uasset_level_actor_list* list = nullptr;
};

struct SceneFieldsOutput {
    uasset_scene_component_fields* fields = nullptr;
};

void test_swept_decoders(const SceneSweepFixture& fixture) {
    sweep_checked_case_with<LevelActorsOutput>(
        "uasset_package_decode_level_reflected_actors", LevelActorsOutput{},
        [&fixture](LevelActorsOutput& outputs, uasset_error* error) {
            return uasset_package_decode_level_reflected_actors(
                fixture.package.get(), fixture.level_export, &outputs.list, error);
        },
        [](const LevelActorsOutput& outputs) {
            CHECK(outputs.list != nullptr);
            uasset_level_actor_list_info info{};
            CHECK(uasset_level_actor_list_get_info(outputs.list, &info, nullptr) == UASSET_OK);
            CHECK(info.state == UASSET_LEVEL_ACTOR_LIST_STORED && info.actor_count == 4U);
        },
        [](LevelActorsOutput& outputs) { uasset_level_actor_list_release(outputs.list); });

    sweep_checked_case_with<SceneFieldsOutput>(
        "uasset_package_decode_scene_component_fields", SceneFieldsOutput{},
        [&fixture](SceneFieldsOutput& outputs, uasset_error* error) {
            return uasset_package_decode_scene_component_fields(
                fixture.package.get(), fixture.scene_export, &outputs.fields, error);
        },
        [](const SceneFieldsOutput& outputs) {
            CHECK(outputs.fields != nullptr);
            uasset_scene_component_fields_info info{};
            CHECK(uasset_scene_component_fields_get_info(outputs.fields, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.attach_parent_state == UASSET_SCENE_FIELD_PRESENT &&
                  info.rotation_representation == UASSET_SCENE_ROTATION_ROTATOR &&
                  info.attach_child_count == 2U);
        },
        [](SceneFieldsOutput& outputs) { uasset_scene_component_fields_release(outputs.fields); });
}

void test_swept_queries(const SceneSweepFixture& fixture) {
    struct ContainmentOutput {
        uasset_actor_containment_info info{};
    };
    sweep_checked_case_with<ContainmentOutput>(
        "uasset_package_query_actor_containment", ContainmentOutput{},
        [&fixture](ContainmentOutput& outputs, uasset_error* error) {
            return uasset_package_query_actor_containment(
                fixture.package.get(), fixture.actor_export, &outputs.info, error);
        },
        [&fixture](const ContainmentOutput& outputs) {
            CHECK(outputs.info.state == UASSET_ACTOR_CONTAINMENT_LOCAL_LEVEL &&
                  outputs.info.has_local_level_outer == 1U &&
                  outputs.info.outer_export_index == fixture.level_export);
        },
        NoopCleanup{});

    struct OwnerOutput {
        uasset_component_owner_info info{};
    };
    sweep_checked_case_with<OwnerOutput>(
        "uasset_package_query_component_owner", OwnerOutput{},
        [&fixture](OwnerOutput& outputs, uasset_error* error) {
            return uasset_package_query_component_owner(fixture.package.get(), fixture.scene_export,
                                                        &outputs.info, error);
        },
        [&fixture](const OwnerOutput& outputs) {
            CHECK(outputs.info.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
                  outputs.info.has_actor_export == 1U &&
                  outputs.info.actor_export_index == fixture.actor_export);
        },
        NoopCleanup{});

    struct RootOutput {
        uasset_actor_root_info info{};
    };
    sweep_checked_case_with<RootOutput>(
        "uasset_package_resolve_actor_root_component", RootOutput{},
        [&fixture](RootOutput& outputs, uasset_error* error) {
            return uasset_package_resolve_actor_root_component(
                fixture.package.get(), fixture.actor_export, &outputs.info, error);
        },
        [&fixture](const RootOutput& outputs) {
            CHECK(outputs.info.state == UASSET_ACTOR_ROOT_CONFIRMED &&
                  outputs.info.has_root_export == 1U &&
                  outputs.info.root_export_index == fixture.scene_export);
        },
        NoopCleanup{});

    struct TransformOutput {
        uasset_scene_component_world_transform_info info{};
    };
    sweep_checked_case_with<TransformOutput>(
        "uasset_package_resolve_scene_component_world_transform", TransformOutput{},
        [&fixture](TransformOutput& outputs, uasset_error* error) {
            return uasset_package_resolve_scene_component_world_transform(
                fixture.package.get(), fixture.scene_export, &outputs.info, error);
        },
        [](const TransformOutput& outputs) {
            CHECK(outputs.info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
                  outputs.info.has_world_transform == 1U &&
                  outputs.info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_NONE);
        },
        NoopCleanup{});
}

} // namespace

int main() {
    const SceneSweepFixture fixture = make_scene_sweep_fixture();
    CHECK(fixture.valid());
    if (fixture.valid()) {
        test_swept_decoders(fixture);
        test_swept_queries(fixture);
    }
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_scene_semantics_sweeps_tests\n");
        return 0;
    }
    return 1;
}

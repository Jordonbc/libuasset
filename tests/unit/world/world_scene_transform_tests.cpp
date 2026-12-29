// SPDX-License-Identifier: MPL-2.0

#include "support/world/world_scene_semantics_support.h"

namespace {

using namespace world_scene_semantics_test;

// ----------------------------------------------------------------------------------------------
// World transform resolver
// ----------------------------------------------------------------------------------------------

struct TransformCase {
    PackageBuilder* builder = nullptr;
    WorldNames names{};
    EngineClasses engine{};
};

std::uint32_t add_scene_export(TransformCase& tc, const char* name, const SceneFieldsSpec& spec,
                               std::int32_t class_index = 0) {
    Bytes tags;
    append_scene_fields(tags, tc.names, spec, tc.builder->swapped);
    const std::int32_t class_ref = class_index != 0 ? class_index : tc.engine.scene_component;
    return tc.builder->add_tagged_export(class_ref, name, 0, tags);
}

SceneFieldsSpec root_spec() {
    SceneFieldsSpec spec;
    spec.attach_parent = true;
    spec.attach_parent_ref = 0;
    spec.attach_socket_name = true;
    spec.socket_index = world_scene_fixture::GNoneNameIndex;
    spec.socket_number = 0U;
    spec.relative_location = true;
    spec.location[0] = 1.0;
    spec.location[1] = 2.0;
    spec.location[2] = 3.0;
    spec.rotation = true;
    spec.rotation_is_quat = true;
    spec.quat[0] = 0.0;
    spec.quat[1] = 0.0;
    spec.quat[2] = 0.0;
    spec.quat[3] = 1.0;
    spec.use_scale = true;
    spec.scale[0] = 1.0;
    spec.scale[1] = 1.0;
    spec.scale[2] = 1.0;
    return spec;
}

SceneFieldsSpec child_spec(std::int32_t parent_export) {
    SceneFieldsSpec spec = root_spec();
    spec.attach_parent_ref = parent_export + 1;
    spec.absolute_location = true;
    spec.absolute_location_value = false;
    spec.absolute_rotation = true;
    spec.absolute_rotation_value = false;
    spec.absolute_scale = true;
    spec.absolute_scale_value = false;
    return spec;
}

void test_world_transform(bool swapped) {
    PackageBuilder builder(swapped);
    if (!builder.valid()) {
        CHECK(false);
        return;
    }
    WorldNames names = add_world_names(builder);
    EngineClasses engine = add_engine_classes(builder);
    TransformCase tc{&builder, names, engine};

    // Explicit-null parent equals local TRS.
    {
        const std::uint32_t root = add_scene_export(tc, "RootScene", root_spec());
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 0U;
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), root,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_NONE &&
              info.has_world_transform == 1U &&
              info.blocker_export_index == UASSET_SCENE_TRANSFORM_NO_EXPORT &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_NONE);
        CHECK(near(info.world_translation[0], 1.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 3.0));
        CHECK(near(info.world_scale[0], 1.0) && near(info.world_scale[1], 1.0) &&
              near(info.world_scale[2], 1.0));
        CHECK(near(info.world_rotation[0], 0.0) && near(info.world_rotation[1], 0.0) &&
              near(info.world_rotation[2], 0.0) && near(info.world_rotation[3], 1.0));
        CHECK(info.rotation_representation == UASSET_SCENE_ROTATION_QUATERNION &&
              info.local_rotation_is_quaternion == 1U);
        CHECK(near(info.local_translation[0], 1.0) && near(info.local_scale[0], 1.0));
    }

    // Noncommuting parent/child composition with a uniform parent scale.
    {
        // Parent: T=(10, 0, 0), R=quat Z+90 deg (0,0,s,c), S=(2,2,2).
        // Child:  T=(1, 0, 0), R=quat X+90 deg (s,0,0,c), S=(0.5,0.5,0.5).
        const double s = std::sqrt(0.5);
        SceneFieldsSpec parent_spec = root_spec();
        parent_spec.location[0] = 10.0;
        parent_spec.location[1] = 0.0;
        parent_spec.location[2] = 0.0;
        parent_spec.quat[0] = 0.0;
        parent_spec.quat[1] = 0.0;
        parent_spec.quat[2] = s;
        parent_spec.quat[3] = s;
        parent_spec.scale[0] = 2.0;
        parent_spec.scale[1] = 2.0;
        parent_spec.scale[2] = 2.0;
        const std::uint32_t parent = add_scene_export(tc, "ChainParent", parent_spec);
        SceneFieldsSpec child = child_spec(static_cast<std::int32_t>(parent));
        child.location[0] = 1.0;
        child.location[1] = 0.0;
        child.location[2] = 0.0;
        child.quat[0] = s;
        child.quat[1] = 0.0;
        child.quat[2] = 0.0;
        child.quat[3] = s;
        child.scale[0] = 0.5;
        child.scale[1] = 0.5;
        child.scale[2] = 0.5;
        const std::uint32_t chain_child = add_scene_export(tc, "ChainChild", child);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), chain_child, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE && info.has_world_transform == 1U);
        // P.t + rotate(P.q, P.s * L.t) = (10,0,0) + rotate(Z+90,(2,0,0)) = (10,2,0).
        CHECK(near(info.world_translation[0], 10.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 0.0));
        // P.q * L.q = qZ(+90) * qX(+90) = (0.5, 0.5, 0.5, 0.5).
        CHECK(near(info.world_rotation[0], 0.5) && near(info.world_rotation[1], 0.5) &&
              near(info.world_rotation[2], 0.5) && near(info.world_rotation[3], 0.5));
        CHECK(near(info.world_scale[0], 1.0) && near(info.world_scale[1], 1.0) &&
              near(info.world_scale[2], 1.0));
        CHECK(info.rotation_representation == UASSET_SCENE_ROTATION_QUATERNION &&
              info.local_rotation_is_quaternion == 1U);
    }

    // All absolute flags true with an unknown parent succeeds using local channels.
    {
        SceneFieldsSpec spec = child_spec(0);
        spec.attach_parent_ref = engine.scene_component;
        spec.absolute_location_value = true;
        spec.absolute_rotation_value = true;
        spec.absolute_scale_value = true;
        spec.location[0] = 4.0;
        spec.location[1] = 5.0;
        spec.location[2] = 6.0;
        spec.rotation_is_quat = false;
        spec.rotator[0] = 0.0;
        spec.rotator[1] = 90.0;
        spec.rotator[2] = 0.0;
        spec.scale[0] = 3.0;
        spec.scale[1] = 3.0;
        spec.scale[2] = 3.0;
        const std::uint32_t export_index = add_scene_export(tc, "AbsoluteAllScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 4.0) && near(info.world_translation[1], 5.0) &&
              near(info.world_translation[2], 6.0) && near(info.world_scale[0], 3.0));
        const double s = std::sqrt(0.5);
        CHECK(near(info.world_rotation[0], 0.0) && near(info.world_rotation[1], 0.0) &&
              near(info.world_rotation[2], s) && near(info.world_rotation[3], s));
        CHECK(info.rotation_representation == UASSET_SCENE_ROTATION_ROTATOR &&
              info.local_rotation_is_quaternion == 0U);
        CHECK(near(info.local_rotation[1], 90.0));
    }

    // Missing / skipped AttachParent for inherited channel => blockers.
    {
        SceneFieldsSpec spec = root_spec();
        spec.attach_parent = false;
        const std::uint32_t absent_export = add_scene_export(tc, "AbsentParentScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), absent_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_ABSENT &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT &&
              info.blocker_export_index == absent_export && info.has_world_transform == 0U &&
              near(info.world_translation[0], 0.0) && near(info.world_rotation[3], 0.0));
        CHECK(near(info.local_translation[0], 1.0) && near(info.local_scale[0], 1.0));
    }
    {
        Bytes tags;
        world_scene_fixture::put_object_tag(tags, names.attach_parent, names.object_property, 0,
                                            swapped, world_scene_fixture::GTagFlagSkipped);
        world_scene_fixture::put_name_tag(tags, names.attach_socket_name, names.name_property,
                                          world_scene_fixture::GNoneNameIndex, 0U, swapped);
        world_scene_fixture::put_struct_tag(
            tags, names.relative_location, names.struct_property, names.vector,
            make_vector_value(names, 1.0, 2.0, 3.0, swapped), swapped);
        world_scene_fixture::put_struct_tag(
            tags, names.relative_rotation, names.struct_property, names.quat,
            make_quat_value(names, 0.0, 0.0, 0.0, 1.0, swapped), swapped);
        world_scene_fixture::put_struct_tag(
            tags, names.relative_scale3d, names.struct_property, names.vector,
            make_vector_value(names, 1.0, 1.0, 1.0, swapped), swapped);
        world_scene_fixture::put_none_tag(tags, swapped);
        const std::uint32_t skipped_export =
            builder.add_tagged_export(engine.scene_component, "SkippedParentScene", 0, tags);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), skipped_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_SKIPPED &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
    }

    // Missing absolute flag on a non-null parent edge.
    {
        const std::uint32_t parent = add_scene_export(tc, "FlagParentScene", root_spec());
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent));
        spec.absolute_location = false;
        const std::uint32_t export_index = add_scene_export(tc, "MissingFlagScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_ABSOLUTE_FLAG_ABSENT &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ABSOLUTE_LOCATION &&
              info.blocker_export_index == export_index);
    }

    // Named socket blocks inheritance; numbered None too.
    for (std::uint32_t number : {0U, 1U}) {
        const std::uint32_t parent = add_scene_export(tc, "SocketParentScene", root_spec());
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent));
        spec.socket_index = builder.add_name("AttachedSocket");
        spec.socket_number = number;
        const std::uint32_t export_index = add_scene_export(tc, "SocketScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_SOCKET_NAME);
        SceneFieldsSpec numbered = child_spec(static_cast<std::int32_t>(parent));
        numbered.socket_index = world_scene_fixture::GNoneNameIndex;
        numbered.socket_number = 1U;
        const std::uint32_t numbered_export = add_scene_export(tc, "NumberedSocketScene", numbered);
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), numbered_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN);
    }

    // Imported parent blocks inheritance, but not when all inherited channels are absolute.
    {
        SceneFieldsSpec imported = child_spec(0);
        imported.attach_parent_ref = engine.scene_component;
        const std::uint32_t export_index = add_scene_export(tc, "ImportedParentScene", imported);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        SceneFieldsSpec absolute = imported;
        absolute.absolute_location_value = true;
        absolute.absolute_rotation_value = true;
        absolute.absolute_scale_value = true;
        const std::uint32_t absolute_export =
            add_scene_export(tc, "ImportedAbsoluteScene", absolute);
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), absolute_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
    }

    // Cycles: self and A->B->A report CYCLE without error.
    {
        PackageBuilder cycle(swapped);
        WorldNames cycle_names = add_world_names(cycle);
        EngineClasses cycle_engine = add_engine_classes(cycle);
        TransformCase cycle_tc{&cycle, cycle_names, cycle_engine};
        SceneFieldsSpec self = child_spec(0);
        const std::uint32_t self_export = add_scene_export(cycle_tc, "SelfCycleScene", self);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        const uasset_status cycle_status = uasset_package_resolve_scene_component_world_transform(
            cycle.package.get(), self_export, &info, nullptr);
        CHECK(cycle_status == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_CYCLE &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        // A->B->A: export 1 references export 2 and export 2 references export 1.
        SceneFieldsSpec a = child_spec(1);
        SceneFieldsSpec b = child_spec(0);
        const std::uint32_t a_export = add_scene_export(cycle_tc, "CycleA", a);
        const std::uint32_t b_export = add_scene_export(cycle_tc, "CycleB", b);
        (void)b_export;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(cycle.package.get(), a_export,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_CYCLE);
    }

    // Nonuniform parent scale blocks inherited rotation/scale with a deterministic blocker.
    {
        SceneFieldsSpec non_uniform = root_spec();
        non_uniform.scale[0] = 2.0;
        non_uniform.scale[1] = 3.0;
        non_uniform.scale[2] = 4.0;
        const std::uint32_t non_uniform_parent =
            add_scene_export(tc, "NonuniformParentScaled", non_uniform);
        SceneFieldsSpec inheriting = child_spec(static_cast<std::int32_t>(non_uniform_parent));
        const std::uint32_t inheriting_export =
            add_scene_export(tc, "InheritingNonuniformScene", inheriting);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), inheriting_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_UNSUPPORTED_COMPOSITION &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION &&
              info.blocker_export_index == inheriting_export);
        CHECK(std::isfinite(info.world_translation[0]) && info.has_world_transform == 0U);
    }

    // Zero-norm quaternion and non-finite values block as invalid numerics.
    {
        SceneFieldsSpec zero_quat = root_spec();
        zero_quat.quat[0] = 0.0;
        zero_quat.quat[1] = 0.0;
        zero_quat.quat[2] = 0.0;
        zero_quat.quat[3] = 0.0;
        const std::uint32_t zero_export = add_scene_export(tc, "ZeroQuatScene", zero_quat);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), zero_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_INVALID_NUMERICS &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION);
        SceneFieldsSpec inf = root_spec();
        inf.location[0] = std::numeric_limits<double>::infinity();
        const std::uint32_t inf_export = add_scene_export(tc, "InfLocationScene", inf);
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), inf_export, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_INVALID_NUMERICS &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_LOCATION);
        CHECK(std::isfinite(info.world_translation[0]));
    }

    // Actor root does not override attachment; AttachChildren contradictions are not used as truth.
    {
        const std::uint32_t actor_index =
            static_cast<std::uint32_t>(uasset_package_export_count(builder.package.get()));
        const std::uint32_t isolated_ref = actor_index + 2U;
        Bytes actor_root_tags;
        world_scene_fixture::put_object_tag(actor_root_tags, names.root_component,
                                            names.object_property,
                                            static_cast<std::int32_t>(isolated_ref), swapped);
        world_scene_fixture::put_none_tag(actor_root_tags, swapped);
        const std::uint32_t actor =
            builder.add_tagged_export(engine.actor, "RootedActor", 0, actor_root_tags);
        CHECK(actor == actor_index);
        SceneFieldsSpec no_parent = root_spec();
        no_parent.attach_parent_ref = 0;
        no_parent.absolute_location = false;
        no_parent.absolute_rotation = false;
        no_parent.absolute_scale = false;
        Bytes isolated_tags;
        append_scene_fields(isolated_tags, names, no_parent, swapped);
        const std::uint32_t isolated =
            builder.add_tagged_export(engine.scene_component, "AttachChildrenOnlyScene",
                                      static_cast<std::int32_t>(actor) + 1, isolated_tags);
        CHECK(isolated + 1U == isolated_ref);
        uasset_actor_root_info root_info;
        std::memset(&root_info, 0, sizeof(root_info));
        root_info.struct_size = sizeof(root_info);
        CHECK(uasset_package_resolve_actor_root_component(builder.package.get(), actor, &root_info,
                                                          nullptr) == UASSET_OK &&
              root_info.state == UASSET_ACTOR_ROOT_CONFIRMED &&
              root_info.root_export_index == isolated);
        SceneFieldsSpec declared_child = child_spec(static_cast<std::int32_t>(isolated));
        declared_child.location[0] = 0.0;
        declared_child.location[1] = 0.0;
        declared_child.location[2] = 0.0;
        declared_child.attach_children = true;
        declared_child.children = {static_cast<std::int32_t>(isolated) + 1,
                                   static_cast<std::int32_t>(isolated) + 1};
        const std::uint32_t child = add_scene_export(tc, "FalseChildScene", declared_child);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), isolated, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 1.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 3.0));
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), child,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 1.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 3.0));
    }

    // Unproved parent class blocks with PARENT_UNPROVED.
    {
        const std::int32_t imported_base =
            builder.add_class_import("/Game/Ext", "UnprovedParentBase");
        const std::uint32_t class_export =
            builder.add_class_export("UnprovedParentClass", imported_base);
        Bytes parent_tags;
        append_scene_fields(parent_tags, names, root_spec(), swapped);
        const std::uint32_t unproved_parent = builder.add_tagged_export(
            static_cast<std::int32_t>(class_export) + 1, "UnprovedParentSceneData", 0, parent_tags);
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(unproved_parent));
        const std::uint32_t child = add_scene_export(tc, "UnprovedParentChild", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), child,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_UNPROVED &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
    }

    // Schema gaps produce BLOCKED, not error: missing local field.
    {
        SceneFieldsSpec spec = root_spec();
        spec.relative_location = false;
        const std::uint32_t export_index = add_scene_export(tc, "MissingLocationScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_FIELD_MISSING &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_LOCATION);
    }

    // Not a proved SceneComponent start export: error with output unchanged.
    {
        uasset_scene_component_world_transform_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        sentinel.struct_size = sizeof(sentinel);
        const uasset_scene_component_world_transform_info unchanged = sentinel;
        const std::uint32_t actor = builder.add_tagged_export(engine.actor, "NotSceneStart", 0, {});
        const uasset_status wrong_start_status =
            uasset_package_resolve_scene_component_world_transform(builder.package.get(), actor,
                                                                   &sentinel, nullptr);
        CHECK(class_rejection(wrong_start_status) &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  nullptr, 0U, &sentinel, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), 9999U,
                                                                     &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), 0U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }

    // Malformed field on the dependency path returns an error with output unchanged.
    {
        Bytes malformed;
        world_scene_fixture::put_leaf_tag(malformed, names.relative_location, names.float_property,
                                          swapped, Bytes(4U, 0U));
        world_scene_fixture::put_none_tag(malformed, swapped);
        const std::uint32_t export_index =
            builder.add_tagged_export(engine.scene_component, "MalformedScene", 0, malformed);
        uasset_scene_component_world_transform_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        sentinel.struct_size = sizeof(sentinel);
        const uasset_scene_component_world_transform_info unchanged = sentinel;
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    }

    // All eight absolute flag combinations on one valid local parent edge.
    {
        const std::uint32_t parent = add_scene_export(tc, "AbsoluteMatrixParent", root_spec());
        for (std::uint8_t mask = 0U; mask < 8U; ++mask) {
            SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent));
            spec.absolute_location_value = (mask & 1U) != 0U;
            spec.absolute_rotation_value = (mask & 2U) != 0U;
            spec.absolute_scale_value = (mask & 4U) != 0U;
            const std::uint32_t export_index = add_scene_export(tc, "AbsoluteMatrixChild", spec);
            uasset_scene_component_world_transform_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_package_resolve_scene_component_world_transform(
                      builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
            CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
                  near(info.world_translation[0], (mask & 1U) != 0U ? 1.0 : 2.0) &&
                  near(info.world_translation[1], (mask & 1U) != 0U ? 2.0 : 4.0) &&
                  near(info.world_translation[2], (mask & 1U) != 0U ? 3.0 : 6.0));
        }
    }

    // Absent and skipped socket names block only when inheritance is needed.
    {
        const std::uint32_t parent = add_scene_export(tc, "SocketAbsentParent", root_spec());
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent));
        spec.attach_socket_name = false;
        const std::uint32_t absent = add_scene_export(tc, "SocketAbsentChild", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), absent,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_SOCKET_NAME &&
              info.blocker_export_index == absent);
        Bytes tags;
        world_scene_fixture::put_name_tag(tags, names.attach_socket_name, names.name_property,
                                          world_scene_fixture::GNoneNameIndex, 0U, swapped,
                                          world_scene_fixture::GTagFlagSkipped);
        append_scene_fields(tags, names, spec, swapped);
        const std::uint32_t skipped =
            builder.add_tagged_export(engine.scene_component, "SocketSkippedChild", 0, tags);
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), skipped,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN &&
              info.blocker_export_index == skipped);
    }

    // Nonuniform parent scale allows translation-only inheritance.
    {
        SceneFieldsSpec nonuniform = root_spec();
        nonuniform.scale[0] = 2.0;
        nonuniform.scale[1] = 3.0;
        nonuniform.scale[2] = 4.0;
        const std::uint32_t parent =
            add_scene_export(tc, "NonuniformTranslationParent", nonuniform);
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent));
        spec.absolute_rotation_value = true;
        spec.absolute_scale_value = true;
        const std::uint32_t child = add_scene_export(tc, "NonuniformTranslationChild", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), child,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 3.0) && near(info.world_translation[1], 8.0) &&
              near(info.world_translation[2], 15.0) && near(info.world_scale[0], 1.0) &&
              near(info.world_scale[1], 1.0) && near(info.world_scale[2], 1.0));
    }

    // Mirrored and singular parent scales block inherited rotation/scale.
    for (double zero_scale : {-1.0, 0.0}) {
        SceneFieldsSpec parent_spec = root_spec();
        parent_spec.scale[0] = zero_scale;
        parent_spec.scale[1] = 1.0;
        parent_spec.scale[2] = 1.0;
        const std::uint32_t parent = add_scene_export(tc, "BadScaleParent", parent_spec);
        const std::uint32_t child =
            add_scene_export(tc, "BadScaleChild", child_spec(static_cast<std::int32_t>(parent)));
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(builder.package.get(), child,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_UNSUPPORTED_COMPOSITION &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION);
    }

    // Non-finite quaternion blocks as invalid numerics.
    {
        SceneFieldsSpec spec = root_spec();
        spec.quat[0] = std::numeric_limits<double>::infinity();
        const std::uint32_t export_index = add_scene_export(tc, "InfQuatScene", spec);
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), export_index, &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_INVALID_NUMERICS &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION &&
              near(info.world_rotation[0], 0.0));
    }

    // Chain node limit at 1024 reports LIMIT on an acyclic deeper chain.
    {
        PackageBuilder deep(swapped);
        WorldNames deep_names = add_world_names(deep);
        EngineClasses deep_engine = add_engine_classes(deep);
        TransformCase deep_tc{&deep, deep_names, deep_engine};
        std::uint32_t previous = add_scene_export(deep_tc, "LimitRoot", root_spec());
        for (std::uint32_t index = 0U; index < 1024U; ++index) {
            previous = add_scene_export(deep_tc, "LimitNode",
                                        child_spec(static_cast<std::int32_t>(previous)));
        }
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_resolve_scene_component_world_transform(deep.package.get(), previous,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_LIMIT &&
              info.blocker_export_index != UASSET_SCENE_TRANSFORM_NO_EXPORT &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
    }

    // struct_size zero is accepted; a too-small nonzero size leaves output unchanged.
    {
        const std::uint32_t root = add_scene_export(tc, "StructSizeScene", root_spec());
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 1U;
        const uasset_scene_component_world_transform_info unchanged = info;
        CHECK(uasset_package_resolve_scene_component_world_transform(
                  builder.package.get(), root, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&info, &unchanged, sizeof(info)) == 0);
    }
}
} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_world_transform(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

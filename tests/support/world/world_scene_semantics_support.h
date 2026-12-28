// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>
#include <libuasset/libuasset.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "support/world/world_scene_fixture.h"

namespace world_scene_semantics_test {

using world_scene_fixture::Bytes;
using world_scene_fixture::PackageBuilder;

inline int GFailures = 0;

inline void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

inline bool near(double left, double right, double tolerance = 1e-9) {
    return std::fabs(left - right) <= tolerance;
}

/** Imported class chains are fail-closed: either a known mismatch or unresolved ancestry. */
inline bool class_rejection(uasset_status status) {
    return status == UASSET_ERROR_UNSUPPORTED_OPERATION || status == UASSET_ERROR_SCHEMA_UNRESOLVED;
}

/** Names shared by the synthetic world scene packages. */
struct WorldNames {
    std::uint32_t level = UINT32_MAX;
    std::uint32_t actor = UINT32_MAX;
    std::uint32_t actor_component = UINT32_MAX;
    std::uint32_t scene_component = UINT32_MAX;
    std::uint32_t object_property = UINT32_MAX;
    std::uint32_t array_property = UINT32_MAX;
    std::uint32_t name_property = UINT32_MAX;
    std::uint32_t bool_property = UINT32_MAX;
    std::uint32_t struct_property = UINT32_MAX;
    std::uint32_t float_property = UINT32_MAX;
    std::uint32_t float32_property = UINT32_MAX;
    std::uint32_t int_property = UINT32_MAX;
    std::uint32_t vector = UINT32_MAX;
    std::uint32_t rotator = UINT32_MAX;
    std::uint32_t quat = UINT32_MAX;
    std::uint32_t actors = UINT32_MAX;
    std::uint32_t root_component = UINT32_MAX;
    std::uint32_t parent_component = UINT32_MAX;
    std::uint32_t instance_components = UINT32_MAX;
    std::uint32_t attach_parent = UINT32_MAX;
    std::uint32_t attach_socket_name = UINT32_MAX;
    std::uint32_t relative_location = UINT32_MAX;
    std::uint32_t relative_rotation = UINT32_MAX;
    std::uint32_t relative_scale3d = UINT32_MAX;
    std::uint32_t absolute_location = UINT32_MAX;
    std::uint32_t absolute_rotation = UINT32_MAX;
    std::uint32_t absolute_scale = UINT32_MAX;
    std::uint32_t attach_children = UINT32_MAX;
    std::uint32_t x_axis = UINT32_MAX;
    std::uint32_t y_axis = UINT32_MAX;
    std::uint32_t z_axis = UINT32_MAX;
    std::uint32_t w_axis = UINT32_MAX;
    std::uint32_t pitch = UINT32_MAX;
    std::uint32_t yaw = UINT32_MAX;
    std::uint32_t roll = UINT32_MAX;
    std::uint32_t socket_name = UINT32_MAX;
};

inline WorldNames add_world_names(PackageBuilder& builder) {
    WorldNames names;
    names.level = builder.add_name("Level");
    names.actor = builder.add_name("Actor");
    names.actor_component = builder.add_name("ActorComponent");
    names.scene_component = builder.add_name("SceneComponent");
    names.object_property = builder.add_name("ObjectProperty");
    names.array_property = builder.add_name("ArrayProperty");
    names.name_property = builder.add_name("NameProperty");
    names.bool_property = builder.add_name("BoolProperty");
    names.struct_property = builder.add_name("StructProperty");
    names.float_property = builder.add_name("DoubleProperty");
    names.float32_property = builder.add_name("FloatProperty");
    names.int_property = builder.add_name("IntProperty");
    names.vector = builder.add_name("Vector");
    names.rotator = builder.add_name("Rotator");
    names.quat = builder.add_name("Quat");
    names.actors = builder.add_name("Actors");
    names.root_component = builder.add_name("RootComponent");
    names.parent_component = builder.add_name("ParentComponent");
    names.instance_components = builder.add_name("InstanceComponents");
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
    names.w_axis = builder.add_name("W");
    names.pitch = builder.add_name("Pitch");
    names.yaw = builder.add_name("Yaw");
    names.roll = builder.add_name("Roll");
    names.socket_name = builder.add_name("Socket");
    return names;
}

struct EngineClasses {
    std::int32_t level = 0;
    std::int32_t actor = 0;
    std::int32_t actor_component = 0;
    std::int32_t scene_component = 0;
};

inline EngineClasses add_engine_classes(PackageBuilder& builder) {
    EngineClasses classes;
    classes.level = builder.add_class_import("/Script/Engine", "Level");
    classes.actor = builder.add_class_import("/Script/Engine", "Actor");
    classes.actor_component = builder.add_class_import("/Script/Engine", "ActorComponent");
    classes.scene_component = builder.add_class_import("/Script/Engine", "SceneComponent");
    return classes;
}

inline Bytes make_vector_value(const WorldNames& names, double x, double y, double z,
                               bool swapped) {
    const double values[3] = {x, y, z};
    const std::uint32_t axes[3] = {names.x_axis, names.y_axis, names.z_axis};
    return world_scene_fixture::axes_value(values, 3U, axes, names.float_property, swapped);
}

inline Bytes make_rotator_value(const WorldNames& names, double pitch, double yaw, double roll,
                                bool swapped) {
    const double values[3] = {pitch, yaw, roll};
    const std::uint32_t axes[3] = {names.pitch, names.yaw, names.roll};
    return world_scene_fixture::axes_value(values, 3U, axes, names.float_property, swapped);
}

inline Bytes make_quat_value(const WorldNames& names, double x, double y, double z, double w,
                             bool swapped) {
    const double values[4] = {x, y, z, w};
    const std::uint32_t axes[4] = {names.x_axis, names.y_axis, names.z_axis, names.w_axis};
    return world_scene_fixture::axes_value(values, 4U, axes, names.float_property, swapped);
}

/** Compact specification for one synthetic scene component tagged frame. */
struct SceneFieldsSpec {
    bool attach_parent = false;
    std::int32_t attach_parent_ref = 0;
    std::uint8_t attach_parent_flags = 0U;
    bool attach_parent_wrong_type = false;
    bool attach_socket_name = false;
    std::uint32_t socket_index = 0U;
    std::uint32_t socket_number = 0U;
    std::uint8_t socket_flags = 0U;
    bool relative_location = false;
    double location[3] = {1.0, 2.0, 3.0};
    bool use_scale = false;
    double scale[3] = {1.0, 1.0, 1.0};
    bool rotation = false;
    bool rotation_is_quat = false;
    double rotator[3] = {0.0, 0.0, 0.0};
    double quat[4] = {0.0, 0.0, 0.0, 1.0};
    bool absolute_location = false;
    bool absolute_location_value = false;
    bool absolute_rotation = false;
    bool absolute_rotation_value = false;
    bool absolute_scale = false;
    bool absolute_scale_value = false;
    bool attach_children = false;
    std::vector<std::int32_t> children;
};

inline void append_scene_fields(Bytes& tags, const WorldNames& names, const SceneFieldsSpec& spec,
                                bool swapped) {
    using namespace world_scene_fixture;
    if (spec.attach_parent_wrong_type) {
        put_leaf_tag(tags, names.attach_parent, names.float_property, swapped,
                     Bytes{1U, 2U, 3U, 4U}, spec.attach_parent_flags);
    } else if (spec.attach_parent) {
        put_object_tag(tags, names.attach_parent, names.object_property, spec.attach_parent_ref,
                       swapped, spec.attach_parent_flags);
    }
    if (spec.attach_socket_name) {
        put_name_tag(tags, names.attach_socket_name, names.name_property, spec.socket_index,
                     spec.socket_number, swapped, spec.socket_flags);
    }
    if (spec.relative_location) {
        put_struct_tag(
            tags, names.relative_location, names.struct_property, names.vector,
            make_vector_value(names, spec.location[0], spec.location[1], spec.location[2], swapped),
            swapped);
    }
    if (spec.rotation) {
        if (spec.rotation_is_quat) {
            put_struct_tag(tags, names.relative_rotation, names.struct_property, names.quat,
                           make_quat_value(names, spec.quat[0], spec.quat[1], spec.quat[2],
                                           spec.quat[3], swapped),
                           swapped);
        } else {
            put_struct_tag(tags, names.relative_rotation, names.struct_property, names.rotator,
                           make_rotator_value(names, spec.rotator[0], spec.rotator[1],
                                              spec.rotator[2], swapped),
                           swapped);
        }
    }
    if (spec.use_scale) {
        put_struct_tag(
            tags, names.relative_scale3d, names.struct_property, names.vector,
            make_vector_value(names, spec.scale[0], spec.scale[1], spec.scale[2], swapped),
            swapped);
    }
    if (spec.absolute_location) {
        put_bool_tag(tags, names.absolute_location, names.bool_property,
                     spec.absolute_location_value, swapped);
    }
    if (spec.absolute_rotation) {
        put_bool_tag(tags, names.absolute_rotation, names.bool_property,
                     spec.absolute_rotation_value, swapped);
    }
    if (spec.absolute_scale) {
        put_bool_tag(tags, names.absolute_scale, names.bool_property, spec.absolute_scale_value,
                     swapped);
    }
    if (spec.attach_children) {
        Bytes array;
        put_object_ref_array(array, spec.children, swapped);
        put_array_tag(tags, names.attach_children, names.array_property, names.object_property,
                      array, swapped);
    }
    put_none_tag(tags, swapped);
}

} // namespace world_scene_semantics_test

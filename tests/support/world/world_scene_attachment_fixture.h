// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixtures for context-aware scene attachment and transform tests.
// All packages are programmatically created; no real assets are read.

#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/world/world_scene_semantics_support.h"
#include "support/world/world_semantics_context_fixture.h"

namespace world_scene_attachment_test {

using world_scene_semantics_test::add_engine_classes;
using world_scene_semantics_test::add_world_names;
using world_scene_semantics_test::append_scene_fields;
using world_scene_semantics_test::Bytes;
using world_scene_semantics_test::EngineClasses;
using world_scene_semantics_test::PackageBuilder;
using world_scene_semantics_test::SceneFieldsSpec;
using world_scene_semantics_test::WorldNames;

/** Owned external schema context reused from the world context fixture. */
struct Context : world_semantics_context_test::ContextOwner {
    uasset_external_schema_context*& value;

    Context() : ContextOwner(), value(context) {
        world_semantics_context_test::create_context(*this);
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
};

/** One programmatic package with shared scene names and engine class imports. */
struct ScenePackage {
    PackageBuilder builder;
    WorldNames names{};
    EngineClasses engine{};

    ScenePackage(const ScenePackage&) = delete;
    ScenePackage& operator=(const ScenePackage&) = delete;
    ScenePackage(ScenePackage&&) noexcept = default;
    ScenePackage& operator=(ScenePackage&&) noexcept = default;

    ScenePackage(bool swapped, const char* package_path) : builder(swapped) {
        if (!builder.valid()) {
            return;
        }
        names = add_world_names(builder);
        engine = add_engine_classes(builder);
        if (!world_scene_fixture::set_package_name(builder.package.get(), package_path)) {
            builder.package.reset();
        }
    }

    bool valid() const noexcept {
        return builder.valid();
    }

    uasset_package* handle() noexcept {
        return builder.package.get();
    }

    const uasset_package* handle() const noexcept {
        return builder.package.get();
    }

    std::uint32_t add_scene(const char* object_name, const SceneFieldsSpec& spec,
                            std::int32_t class_index = 0) {
        Bytes tags;
        append_scene_fields(tags, names, spec, builder.swapped);
        const std::int32_t class_ref = class_index != 0 ? class_index : engine.scene_component;
        return builder.add_tagged_export(class_ref, object_name, 0, tags);
    }

    /** Adds one imported object reference under package_path; returns negative reference. */
    std::int32_t import_object(const char* package_path, const char* object_name) {
        return builder.add_class_import(package_path, object_name);
    }

    std::uint32_t add_wrong_class(const char* object_name) {
        return builder.add_class_export(object_name, 0);
    }

    std::uint32_t add_scene_subclass(const char* object_name) {
        return builder.add_class_export(object_name, engine.scene_component);
    }

    std::uint32_t add_unproved_class(const char* object_name, const char* missing_package,
                                     const char* base_name) {
        const std::int32_t missing_base = builder.add_class_import(missing_package, base_name);
        return builder.add_class_export(object_name, missing_base);
    }

    std::int32_t add_top_level_import(const char* object_name) {
        const std::uint32_t import_index = uasset_package_import_count(builder.package.get());
        const std::uint32_t object_index = builder.add_name(object_name);
        if (object_index == UINT32_MAX) {
            return 0;
        }
        uasset_import_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_package.index =
            static_cast<std::int32_t>(world_scene_fixture::GCorePackageNameIndex);
        info.class_name.index =
            static_cast<std::int32_t>(world_scene_fixture::GClassClassNameIndex);
        info.object_name.index = static_cast<std::int32_t>(object_index);
        info.outer_index = 0;
        if (builder.add_import(info) == UINT32_MAX) {
            return 0;
        }
        return -static_cast<std::int32_t>(import_index) - 1;
    }

    std::int32_t add_cyclic_import(const char* object_name) {
        const std::uint32_t import_index = uasset_package_import_count(builder.package.get());
        const std::int32_t self_ref = -static_cast<std::int32_t>(import_index) - 1;
        const std::uint32_t object_index = builder.add_name(object_name);
        if (object_index == UINT32_MAX) {
            return 0;
        }
        uasset_import_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_package.index =
            static_cast<std::int32_t>(world_scene_fixture::GCorePackageNameIndex);
        info.class_name.index =
            static_cast<std::int32_t>(world_scene_fixture::GClassClassNameIndex);
        info.object_name.index = static_cast<std::int32_t>(object_index);
        info.outer_index = self_ref;
        if (builder.add_import(info) == UINT32_MAX) {
            return 0;
        }
        return self_ref;
    }

    std::uint32_t add_class_scene(const char* object_name, const SceneFieldsSpec& spec,
                                  std::int32_t class_index) {
        return add_scene(object_name, spec, class_index);
    }
};

inline SceneFieldsSpec root_spec() {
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

inline SceneFieldsSpec child_spec(std::int32_t parent_ref) {
    SceneFieldsSpec spec = root_spec();
    spec.attach_parent_ref = parent_ref;
    spec.absolute_location = true;
    spec.absolute_location_value = false;
    spec.absolute_rotation = true;
    spec.absolute_rotation_value = false;
    spec.absolute_scale = true;
    spec.absolute_scale_value = false;
    return spec;
}

/** Parent frame with translation only along X and identity rotation/scale. */
inline SceneFieldsSpec parent_spec() {
    SceneFieldsSpec spec = root_spec();
    spec.location[0] = 10.0;
    spec.location[1] = 0.0;
    spec.location[2] = 0.0;
    return spec;
}

inline void add_boundary(uasset_scene_component_boundary_frame& frame, const char* path, double tx,
                         double ty, double tz) {
    std::memset(&frame, 0, sizeof(frame));
    frame.struct_size = sizeof(frame);
    frame.parent_object_path = path;
    frame.translation[0] = tx;
    frame.translation[1] = ty;
    frame.translation[2] = tz;
    frame.rotation[0] = 0.0;
    frame.rotation[1] = 0.0;
    frame.rotation[2] = 0.0;
    frame.rotation[3] = 1.0;
    frame.scale[0] = 1.0;
    frame.scale[1] = 1.0;
    frame.scale[2] = 1.0;
}

} // namespace world_scene_attachment_test

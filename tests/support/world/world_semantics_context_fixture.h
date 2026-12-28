// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixtures for context-aware world ownership and level actor
// membership tests. All packages are programmatically created; no real assets
// are read.

#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "support/schema/class_resolution_fixture.h"
#include "support/world/world_scene_fixture.h"
#include "support/world/world_scene_semantics_support.h"

namespace world_semantics_context_test {

using world_scene_fixture::Bytes;
using world_scene_fixture::PackageBuilder;
using world_scene_semantics_test::WorldNames;

/** Move-safe owner reusing the shared class-resolution context RAII base. */
class ContextOwner : public class_res_fixture::ContextOwner {
  public:
    ContextOwner() = default;
    ContextOwner(const ContextOwner&) = delete;
    ContextOwner& operator=(const ContextOwner&) = delete;
    ContextOwner(ContextOwner&& other) noexcept {
        context = other.context;
        other.context = nullptr;
    }
    ContextOwner& operator=(ContextOwner&& other) noexcept {
        if (this != &other) {
            uasset_external_schema_context_release(context);
            context = other.context;
            other.context = nullptr;
        }
        return *this;
    }
};

inline bool create_context(ContextOwner& owner, std::uint32_t max_inheritance_depth = 0U) {
    if (max_inheritance_depth == 0U) {
        return uasset_external_schema_context_create(nullptr, &owner.context, nullptr) == UASSET_OK;
    }
    uasset_external_schema_context_limits limits;
    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits);
    limits.max_inheritance_depth = max_inheritance_depth;
    return uasset_external_schema_context_create(&limits, &owner.context, nullptr) == UASSET_OK;
}

inline bool add_context_package(ContextOwner& owner, const char* package_path,
                                const uasset_package* package) {
    return uasset_external_schema_context_add_package(owner.context, package_path, package,
                                                      nullptr) == UASSET_OK;
}

/** Builds one valid synthetic UClass native payload through the shared schema fixture. */
inline Bytes make_native_class_payload(bool swapped, uasset_package* package,
                                       std::int32_t payload_super) {
    class_res_fixture::NameMap names;
    names["None"] = 0U;
    return class_res_fixture::make_class_or_struct_payload(swapped, package, names, payload_super,
                                                           {}, true);
}

/** Adds one local exact UClass export with explicit table and payload supers. */
inline std::uint32_t add_local_class(PackageBuilder& builder, const char* object_name,
                                     std::int32_t table_super, std::int32_t payload_super,
                                     std::int32_t outer_index = 0) {
    const std::uint32_t name_index = builder.add_name(object_name);
    if (name_index == UINT32_MAX) {
        return UINT32_MAX;
    }
    const Bytes payload =
        make_native_class_payload(builder.swapped, builder.package.get(), payload_super);
    return builder.add_export(world_scene_fixture::GClassMetaclassImportReference, name_index,
                              outer_index, payload, 0, table_super);
}

/** Adds one local BlueprintGeneratedClass export with a minimal class script stream. */
inline std::uint32_t add_bpgc_class(PackageBuilder& builder, const char* object_name,
                                    std::int32_t table_super, std::int32_t payload_super,
                                    std::int32_t outer_index = 0) {
    const std::uint32_t name_index = builder.add_name(object_name);
    if (name_index == UINT32_MAX) {
        return UINT32_MAX;
    }
    const std::int32_t bpgc_import =
        builder.add_class_import("/Script/Engine", "BlueprintGeneratedClass");
    if (bpgc_import == 0) {
        return UINT32_MAX;
    }
    const Bytes body =
        make_native_class_payload(builder.swapped, builder.package.get(), payload_super);
    Bytes payload;
    payload.push_back(0U);
    world_scene_fixture::put_name(payload, 0U, builder.swapped);
    payload.insert(payload.end(), body.begin(), body.end());
    return builder.add_export(bpgc_import, name_index, outer_index, payload, 9, table_super);
}

/** Returns the positive raw export reference for one export index. */
inline std::int32_t export_ref(std::uint32_t export_index) {
    return static_cast<std::int32_t>(export_index) + 1;
}

/** Adds one duplicate FReleaseObjectVersion entry to a synthetic package. */
inline void add_release_version(PackageBuilder& builder, std::int32_t version) {
    libuasset::CustomVersionEntry entry;
    entry.key = libuasset::kReleaseObjectVersionKey;
    entry.version = version;
    builder.package->package.summary.custom_versions.add(entry);
}

/** Sets synthetic package name text used by package-dependent queries. */
inline void set_package_path(PackageBuilder& builder, const char* path) {
    (void)world_scene_fixture::set_package_name(builder.package.get(), path);
}

} // namespace world_semantics_context_test

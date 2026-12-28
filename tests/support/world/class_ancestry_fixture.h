// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixtures for authoritative class ancestry resolution tests. All
// packages are programmatically created; no real assets are read.

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_class_ancestry.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/class_resolution_fixture.h"
#include "support/world/world_scene_fixture.h"

namespace class_ancestry_fixture {

using Bytes = std::vector<std::uint8_t>;
using NameMap = class_res_fixture::NameMap;
using PackageOwner = class_res_fixture::PackageOwner;

/** One programmatically created package plus its shared name map. */
struct Fixture {
    /** Owned public package handle. */
    PackageOwner package{nullptr, uasset_package_release};
    /** Name text to table index map for fixture construction. */
    NameMap names;
    /** True for byte-swapped synthetic payloads. */
    bool swapped = false;
};

/** Creates a synthetic package with CoreUObject Package/Class/ScriptStruct imports. */
inline Fixture create_fixture(bool swapped, const char* package_path) {
    Fixture fixture;
    fixture.swapped = swapped;
    fixture.package = class_res_fixture::create_package(swapped, fixture.names);
    if (fixture.package == nullptr) {
        return fixture;
    }
    if (!world_scene_fixture::set_package_name(fixture.package.get(), package_path)) {
        fixture.package.reset();
    }
    return fixture;
}

/** Adds one imported object under an imported package; returns its negative reference. */
inline bool add_object_import(Fixture& fixture, const std::string& package_path,
                              const std::string& object_name, bool script_struct,
                              std::int32_t& out_reference) {
    return class_res_fixture::add_object_import(fixture.package.get(), fixture.names, package_path,
                                                object_name, script_struct, out_reference);
}

/** Adds one raw class import with explicit outer; returns its negative reference. */
inline bool add_plain_import(Fixture& fixture, const std::string& object_name,
                             std::int32_t outer_index, std::int32_t& out_reference) {
    const std::uint32_t import_index = uasset_package_import_count(fixture.package.get());
    if (!external_schema_fixture::add_import(fixture.package.get(), fixture.names,
                                             "/Script/CoreUObject", "Class", object_name,
                                             outer_index, std::nullopt)) {
        return false;
    }
    out_reference = -static_cast<std::int32_t>(import_index) - 1;
    return true;
}

/** Appends one synthetic export with explicit class, super and script offset. */
inline bool add_export_entry(Fixture& fixture, std::int32_t class_index,
                             const std::string& object_name, const Bytes& payload,
                             std::int64_t script_end, std::int32_t table_super,
                             std::uint32_t& out_index) {
    const std::uint32_t object_name_index =
        class_res_fixture::ensure_name(fixture.package.get(), fixture.names, object_name);
    if (object_name_index == UINT32_MAX) {
        return false;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.super_index = table_super;
    entry.object_name.index = static_cast<std::int32_t>(object_name_index);
    entry.object_name.number = 0;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    return uasset_package_add_export(fixture.package.get(), &entry, payload.data(), payload.size(),
                                     &out_index, nullptr) == UASSET_OK;
}

/** Adds one exact UClass export with table and payload super relations. */
inline bool add_uclass_export(Fixture& fixture, const std::string& object_name,
                              std::int32_t table_super, std::int32_t payload_super,
                              std::uint32_t& out_index) {
    const Bytes payload = class_res_fixture::make_class_or_struct_payload(
        fixture.swapped, fixture.package.get(), fixture.names, payload_super, {}, true);
    if (payload.empty()) {
        return false;
    }
    return add_export_entry(fixture, class_res_fixture::GClassImportReference, object_name, payload,
                            0, table_super, out_index);
}

/** Adds one exact UScriptStruct export with table and payload super relations. */
inline bool add_script_struct_export(Fixture& fixture, const std::string& object_name,
                                     std::int32_t table_super, std::int32_t payload_super,
                                     std::uint32_t& out_index) {
    const Bytes payload = class_res_fixture::make_class_or_struct_payload(
        fixture.swapped, fixture.package.get(), fixture.names, payload_super, {}, false);
    if (payload.empty()) {
        return false;
    }
    return add_export_entry(fixture, class_res_fixture::GStructImportReference, object_name,
                            payload, 9, table_super, out_index);
}

/** Adds one BlueprintGeneratedClass export with a minimal class script stream. */
inline bool add_blueprint_class_export(Fixture& fixture, const std::string& object_name,
                                       const std::string& metaclass_package,
                                       const std::string& metaclass_name, std::int32_t table_super,
                                       std::int32_t payload_super, std::uint32_t& out_index) {
    std::int32_t metaclass_ref = 0;
    if (!add_object_import(fixture, metaclass_package, metaclass_name, false, metaclass_ref)) {
        return false;
    }
    const std::uint32_t none_name =
        class_res_fixture::ensure_name(fixture.package.get(), fixture.names, "None");
    if (none_name == UINT32_MAX) {
        return false;
    }
    Bytes body = class_res_fixture::make_class_or_struct_payload(
        fixture.swapped, fixture.package.get(), fixture.names, payload_super, {}, true);
    if (body.empty()) {
        return false;
    }
    Bytes payload;
    payload.push_back(0U);
    external_schema_fixture::put_name(payload, none_name, fixture.swapped);
    payload.insert(payload.end(), body.begin(), body.end());
    return add_export_entry(fixture, metaclass_ref, object_name, payload, 9, table_super,
                            out_index);
}

/** Adds an export with raw opaquely malformed payload bytes. */
inline bool add_raw_export(Fixture& fixture, std::int32_t class_index,
                           const std::string& object_name, const Bytes& payload,
                           std::int32_t table_super, std::uint32_t& out_index) {
    return add_export_entry(fixture, class_index, object_name, payload, 0, table_super, out_index);
}

/** Makes one export payload unavailable as if source payload bytes were absent. */
inline void clear_export_payload(Fixture& fixture, std::uint32_t export_index) {
    if (export_index < fixture.package->package.export_payload_overrides.size()) {
        fixture.package->package.export_payload_overrides[export_index].reset();
    }
}

} // namespace class_ancestry_fixture

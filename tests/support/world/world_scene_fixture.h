// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixture builders for world scene semantics tests. Independent of production codec
// logic and restricted to programmatically created packages and tagged property streams.

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

namespace world_scene_fixture {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint32_t GNoneNameIndex = 0U;
inline constexpr std::uint32_t GCorePackageNameIndex = 1U;
inline constexpr std::uint32_t GPackageClassNameIndex = 2U;
inline constexpr std::uint32_t GClassClassNameIndex = 3U;
inline constexpr std::uint32_t GObjectClassNameIndex = 4U;
inline constexpr std::int32_t GObjectClassImportReference = -2;
inline constexpr std::int32_t GClassMetaclassImportReference = -3;
inline constexpr std::uint8_t GTagFlagArrayIndex = 0x01U;
inline constexpr std::uint8_t GTagFlagBinaryOrNative = 0x08U;
inline constexpr std::uint8_t GTagFlagBoolTrue = 0x10U;
inline constexpr std::uint8_t GTagFlagSkipped = 0x20U;
inline constexpr std::uint8_t GTagFlagUnknown = 0x80U;

inline void put32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

inline void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put32(out, static_cast<std::uint32_t>(value), swapped);
}

inline void put_name(Bytes& out, std::uint32_t index, bool swapped, std::uint32_t number = 0U) {
    put32(out, index, swapped);
    put32(out, number, swapped);
}

inline void put_f32(Bytes& out, float value, bool swapped) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(out, bits, swapped);
}

inline void put_f64(Bytes& out, double value, bool swapped) {
    std::uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    const std::uint32_t low = static_cast<std::uint32_t>(bits & 0xFFFFFFFFULL);
    const std::uint32_t high = static_cast<std::uint32_t>(bits >> 32U);
    if (swapped) {
        put32(out, high, true);
        put32(out, low, true);
    } else {
        put32(out, low, false);
        put32(out, high, false);
    }
}

/** Package builder with a controlled name table, imports and exports. */
struct PackageBuilder {
    PackageOwner package{nullptr, uasset_package_release};
    bool swapped = false;
    std::vector<std::string> names;

    explicit PackageBuilder(bool byte_swapped) : swapped(byte_swapped) {
        package.reset(uasset_package_create(nullptr));
        if (package == nullptr) {
            return;
        }
        package->package.summary.versions.ue4 = 522;
        package->package.summary.versions.ue5 = 1018;
        package->package.summary.byte_swapped = byte_swapped;
        package->package.byte_swapped = byte_swapped;
        add_name("None");
        add_name("/Script/CoreUObject");
        add_name("Package");
        add_name("Class");
        add_name("Object");
        // Import 0: /Script/CoreUObject package.
        uasset_import_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_package.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        info.class_name.index = static_cast<std::int32_t>(GPackageClassNameIndex);
        info.object_name.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        add_import(info);
        // Import 1: Object class import (class pkg/class/obj per spec 06).
        std::memset(&info, 0, sizeof(info));
        info.class_package.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        info.class_name.index = static_cast<std::int32_t>(GClassClassNameIndex);
        info.object_name.index = static_cast<std::int32_t>(GObjectClassNameIndex);
        info.outer_index = -1;
        add_import(info);
        // Import 2: /Script/CoreUObject.Class exact metaclass. Explicit
        // PackageName + outer 0 satisfies is_exact_native_class.
        std::memset(&info, 0, sizeof(info));
        info.class_package.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        info.class_name.index = static_cast<std::int32_t>(GClassClassNameIndex);
        info.object_name.index = static_cast<std::int32_t>(GClassClassNameIndex);
        info.package_name.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        info.has_package_name = 1U;
        info.outer_index = 0;
        add_import(info);
    }

    bool valid() const noexcept {
        return package != nullptr;
    }

    std::uint32_t add_name(const char* name) {
        std::uint32_t index = 0U;
        if (package == nullptr ||
            uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        names.emplace_back(name);
        return index;
    }

    std::uint32_t add_import(const uasset_import_info& info) {
        std::uint32_t index = 0U;
        if (package == nullptr ||
            uasset_package_add_import(package.get(), &info, &index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        return index;
    }

    /** Adds one class import under an optional package import; returns its negative ref. */
    std::int32_t add_class_import(const char* package_path, const char* object_name,
                                  bool script_struct = false) {
        std::uint32_t package_name = UINT32_MAX;
        std::int32_t package_ref = 0;
        if (package_path != nullptr && package_path[0] != '\0') {
            package_name = add_name(package_path);
            if (package_name == UINT32_MAX) {
                return 0;
            }
            const std::uint32_t package_import_index = uasset_package_import_count(package.get());
            uasset_import_info package_info;
            std::memset(&package_info, 0, sizeof(package_info));
            package_info.class_package.index = static_cast<std::int32_t>(GCorePackageNameIndex);
            package_info.class_name.index = static_cast<std::int32_t>(GPackageClassNameIndex);
            package_info.object_name.index = static_cast<std::int32_t>(package_name);
            package_info.has_package_name = 0U;
            if (add_import(package_info) == UINT32_MAX) {
                return 0;
            }
            package_ref = -static_cast<std::int32_t>(package_import_index) - 1;
        }
        const std::uint32_t object_index = add_name(object_name);
        const std::uint32_t class_kind = script_struct
                                             ? add_name("ScriptStruct")
                                             : static_cast<std::uint32_t>(GClassClassNameIndex);
        if (object_index == UINT32_MAX || class_kind == UINT32_MAX) {
            return 0;
        }
        const std::uint32_t import_index = uasset_package_import_count(package.get());
        uasset_import_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_package.index = static_cast<std::int32_t>(GCorePackageNameIndex);
        info.class_name.index = static_cast<std::int32_t>(class_kind);
        info.object_name.index = static_cast<std::int32_t>(object_index);
        info.outer_index = package_ref;
        if (add_import(info) == UINT32_MAX) {
            return 0;
        }
        return -static_cast<std::int32_t>(import_index) - 1;
    }

    /** Adds one class import in /Script/Engine; returns its negative ref. */
    std::int32_t add_engine_class_import(const char* object_name) {
        return add_class_import("/Script/Engine", object_name);
    }

    std::uint32_t add_export(std::int32_t class_index, std::uint32_t object_name,
                             std::int32_t outer_index, const Bytes& payload, std::size_t script_end,
                             std::int32_t super_index = 0) {
        if (package == nullptr) {
            return UINT32_MAX;
        }
        uasset_export_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.class_index = class_index;
        entry.super_index = super_index;
        entry.outer_index = outer_index;
        entry.object_name.index = static_cast<std::int32_t>(object_name);
        entry.first_export_dependency = -1;
        entry.has_script_offsets = script_end > 0U ? 1U : 0U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
        std::uint32_t export_index = 0U;
        if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                      &export_index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        return export_index;
    }

    /** Adds one UClass export whose SuperStruct chain points at super_ref. */
    std::uint32_t add_class_export(const char* object_name, std::int32_t super_ref,
                                   std::int32_t outer_index = 0) {
        Bytes payload;
        // UClass native face payload: UStruct/Class members in wire order, no script offsets.
        put_i32(payload, 0, swapped);               // Lazy GUID marker false.
        put_i32(payload, super_ref, swapped);       // SuperStruct.
        put_i32(payload, 0, swapped);               // Children count.
        put_i32(payload, 0, swapped);               // Properties count.
        put_i32(payload, 0, swapped);               // Script bytecode buffer size.
        put_i32(payload, 0, swapped);               // Serialized script size.
        put_i32(payload, 0, swapped);               // Function map count.
        put_i32(payload, 0, swapped);               // ClassFlags.
        put_i32(payload, 0, swapped);               // ClassWithin.
        put_name(payload, GNoneNameIndex, swapped); // ClassConfigName.
        put_i32(payload, 0, swapped);               // Interfaces count.
        put_i32(payload, 0, swapped);               // ClassGeneratedBy.
        put_i32(payload, 0, swapped);               // bDeprecatedForceScriptOrder.
        put_name(payload, GNoneNameIndex, swapped); // Dummy FName.
        put_i32(payload, 0, swapped);               // bCooked.
        put_i32(payload, 0, swapped);               // ClassDefaultObject.
        const std::uint32_t object_index = add_name(object_name);
        if (object_index == UINT32_MAX) {
            return UINT32_MAX;
        }
        return add_export(GClassMetaclassImportReference, object_index, outer_index, payload, 0,
                          super_ref);
    }

    /** Adds one export with a tagged property stream payload and UObject trailing body. */
    std::uint32_t add_tagged_export(std::int32_t class_index, const char* object_name,
                                    std::int32_t outer_index, const Bytes& tags,
                                    const Bytes& tail = {}) {
        const std::uint32_t object_index = add_name(object_name);
        if (object_index == UINT32_MAX) {
            return UINT32_MAX;
        }
        Bytes payload;
        payload.push_back(0U);
        payload.insert(payload.end(), tags.begin(), tags.end());
        if (tags.empty()) {
            put_name(payload, GNoneNameIndex, swapped);
        }
        const std::size_t script_end = payload.size();
        // Explicit None terminator is included by the caller in tags; script_end
        // marks the end of the root class-control byte plus terminating tag stream.
        // Lazy GUID marker false, then native tail bytes.
        put_i32(payload, 0, swapped);
        payload.insert(payload.end(), tail.begin(), tail.end());
        return add_export(class_index, object_index, outer_index, payload, script_end);
    }
};

/** Writes a non-null package name into the synthetic package summary. */
inline bool set_package_name(uasset_package* package, const char* package_name) {
    if (package == nullptr || package_name == nullptr) {
        return false;
    }
    libuasset::ValueResult<libuasset::FString> parsed =
        libuasset::FString::from_ascii(package_name);
    if (!parsed) {
        return false;
    }
    package->package.summary.package_name = *parsed;
    return true;
}

/** Writes a tagged leaf property with the modern complete type tree (no children). */
inline void put_leaf_tag(Bytes& out, std::uint32_t name, std::uint32_t type, bool swapped,
                         const Bytes& value, std::uint8_t flags = 0U) {
    put_name(out, name, swapped);
    put_name(out, type, swapped);
    put32(out, 0U, swapped);
    const std::size_t stored_size = (flags & GTagFlagSkipped) != 0U ? 0U : value.size();
    put_i32(out, static_cast<std::int32_t>(stored_size), swapped);
    out.push_back(flags);
    if ((flags & GTagFlagSkipped) == 0U) {
        out.insert(out.end(), value.begin(), value.end());
    }
}

inline void put_object_tag(Bytes& out, std::uint32_t name, std::uint32_t object_property,
                           std::int32_t ref, bool swapped, std::uint8_t flags = 0U) {
    Bytes value;
    put_i32(value, ref, swapped);
    put_leaf_tag(out, name, object_property, swapped, value, flags);
}

inline void put_array_tag(Bytes& out, std::uint32_t name, std::uint32_t array_property,
                          std::uint32_t child_property, const Bytes& value, bool swapped,
                          std::uint8_t flags = 0U) {
    put_name(out, name, swapped);
    put_name(out, array_property, swapped);
    put32(out, 1U, swapped);
    put_name(out, child_property, swapped);
    put32(out, 0U, swapped);
    const std::size_t stored_size = (flags & GTagFlagSkipped) != 0U ? 0U : value.size();
    put_i32(out, static_cast<std::int32_t>(stored_size), swapped);
    out.push_back(flags);
    if ((flags & GTagFlagSkipped) == 0U) {
        out.insert(out.end(), value.begin(), value.end());
    }
}

inline void put_bool_tag(Bytes& out, std::uint32_t name, std::uint32_t bool_property, bool value,
                         bool swapped, std::uint8_t flags = 0U) {
    put_name(out, name, swapped);
    put_name(out, bool_property, swapped);
    put32(out, 0U, swapped);
    put_i32(out, 0, swapped);
    out.push_back(static_cast<std::uint8_t>((value ? GTagFlagBoolTrue : 0U) | flags));
}

inline void put_name_tag(Bytes& out, std::uint32_t name, std::uint32_t name_property,
                         std::uint32_t value_index, std::uint32_t value_number, bool swapped,
                         std::uint8_t flags = 0U) {
    Bytes value;
    put_name(value, value_index, swapped, value_number);
    put_leaf_tag(out, name, name_property, swapped, value, flags);
}

/** StructProperty tag with a stock CoreUObject modern complete type tree. */
inline void put_struct_tag(Bytes& out, std::uint32_t name, std::uint32_t struct_property,
                           std::uint32_t struct_type, const Bytes& value, bool swapped,
                           std::uint8_t flags = 0U,
                           std::uint32_t owner_name = GCorePackageNameIndex) {
    put_name(out, name, swapped);
    put_name(out, struct_property, swapped);
    put32(out, 1U, swapped);
    put_name(out, struct_type, swapped);
    put32(out, 1U, swapped);
    put_name(out, owner_name, swapped);
    put32(out, 0U, swapped);
    const std::size_t stored_size = (flags & GTagFlagSkipped) != 0U ? 0U : value.size();
    put_i32(out, static_cast<std::int32_t>(stored_size), swapped);
    out.push_back(flags);
    if ((flags & GTagFlagSkipped) == 0U) {
        out.insert(out.end(), value.begin(), value.end());
    }
}

inline void put_struct_tag_with_owner_prefix(Bytes& out, std::uint32_t name,
                                             std::uint32_t struct_property,
                                             std::uint32_t struct_type,
                                             std::uint32_t owner_package_name_prefix,
                                             const Bytes& value, bool swapped) {
    put_name(out, name, swapped);
    put_name(out, struct_property, swapped);
    put32(out, 1U, swapped);
    put_name(out, struct_type, swapped);
    put32(out, 1U, swapped);
    put_name(out, owner_package_name_prefix, swapped);
    put32(out, 0U, swapped);
    put_i32(out, static_cast<std::int32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

inline void put_none_tag(Bytes& out, bool swapped) {
    put_name(out, GNoneNameIndex, swapped);
}

inline void put_object_ref_array(Bytes& out, const std::vector<std::int32_t>& refs, bool swapped) {
    put32(out, static_cast<std::uint32_t>(refs.size()), swapped);
    for (std::int32_t ref : refs) {
        put_i32(out, ref, swapped);
    }
}

/** Tagged Struct value bytes with explicit axis tags in order. */
inline Bytes axes_value(const double* values, std::size_t count, const std::uint32_t* axis_names,
                        std::uint32_t float_type, bool swapped) {
    Bytes value;
    for (std::size_t index = 0U; index < count; ++index) {
        Bytes number;
        put_f64(number, values[index], swapped);
        put_leaf_tag(value, axis_names[index], float_type, swapped, number);
    }
    put_name(value, GNoneNameIndex, swapped);
    return value;
}

/** Tagged struct value bytes using 32-bit float axis tags (pre-LWC variant). */
inline Bytes axes_value_float(const float* values, std::size_t count,
                              const std::uint32_t* axis_names, std::uint32_t float_type,
                              bool swapped) {
    Bytes value;
    for (std::size_t index = 0U; index < count; ++index) {
        Bytes number;
        put_f32(number, values[index], swapped);
        put_leaf_tag(value, axis_names[index], float_type, swapped, number);
    }
    put_name(value, GNoneNameIndex, swapped);
    return value;
}

} // namespace world_scene_fixture

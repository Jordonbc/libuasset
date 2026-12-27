// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixture builders for world and asset decoding tests. Independent of production code.

#include <cstdint>
#include <cstring>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <memory>
#include <string>
#include <vector>

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/libuasset.h>

namespace world_asset_fixture {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

inline void put32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
}

inline void put64(std::vector<uint8_t>& out, uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
}

inline void putf32(std::vector<uint8_t>& out, float value) {
    uint32_t bits = 0U;
    std::memcpy(&bits, &value, 4U);
    put32(out, bits);
}

inline void putf64(std::vector<uint8_t>& out, double value) {
    uint64_t bits = 0U;
    std::memcpy(&bits, &value, 8U);
    put64(out, bits);
}

inline void put_name(std::vector<uint8_t>& out, int32_t index, int32_t number = 0) {
    put32(out, static_cast<uint32_t>(index));
    put32(out, static_cast<uint32_t>(number));
}

inline void put_bool32(std::vector<uint8_t>& out, bool value) {
    put32(out, value ? 1U : 0U);
}

inline void put_fstring(std::vector<uint8_t>& out, const std::string& text) {
    put32(out, static_cast<uint32_t>(text.size() + 1U));
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

inline void put_utf8_string(std::vector<uint8_t>& out, const std::string& text) {
    put32(out, static_cast<uint32_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
}

inline void put_guid(std::vector<uint8_t>& out, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    put32(out, a);
    put32(out, b);
    put32(out, c);
    put32(out, d);
}

/** Adds a name and returns its index. */
inline uint32_t add_name(uasset_package* package, const char* name) {
    uint32_t index = 0U;
    if (package == nullptr ||
        uasset_package_add_name(package, name, &index, nullptr) != UASSET_OK) {
        return 0xFFFFFFFFU;
    }
    return index;
}

/** Modern tagged property tag header for a leaf type (no children). */
inline void tag_leaf(std::vector<uint8_t>& tags, uint32_t name_index, uint32_t type_index,
                     uint32_t size, uint8_t flags) {
    put_name(tags, static_cast<int32_t>(name_index));
    put_name(tags, static_cast<int32_t>(type_index));
    put32(tags, 0U); // Modern inner count.
    put32(tags, size);
    tags.push_back(flags);
}

inline void tag_bool(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, bool value) {
    tag_leaf(tags, name, type, 0U, value ? 0x10U : 0x00U);
}

inline void tag_int(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value) {
    tag_leaf(tags, name, type, 4U, 0U);
    put32(tags, static_cast<uint32_t>(value));
}

inline void tag_float(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, float value) {
    tag_leaf(tags, name, type, 4U, 0U);
    putf32(tags, value);
}

inline void tag_byte(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, uint8_t value) {
    tag_leaf(tags, name, type, 1U, 0U);
    tags.push_back(value);
}

inline void tag_name(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value_index,
                     int32_t value_number = 0) {
    tag_leaf(tags, name, type, 8U, 0U);
    put_name(tags, value_index, value_number);
}

inline void tag_object(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t ref) {
    tag_leaf(tags, name, type, 4U, 0U);
    put32(tags, static_cast<uint32_t>(ref));
}

/** ArrayProperty tag with one child leaf type and encoded value bytes. */
inline void tag_array(std::vector<uint8_t>& tags, uint32_t name, uint32_t array_type,
                      uint32_t child_type, const std::vector<uint8_t>& value) {
    put_name(tags, static_cast<int32_t>(name));
    put_name(tags, static_cast<int32_t>(array_type));
    put32(tags, 1U); // One child type.
    put_name(tags, static_cast<int32_t>(child_type));
    put32(tags, 0U); // Child inner count.
    put32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

/** Terminator None FName. */
inline void tag_terminator(std::vector<uint8_t>& tags) {
    put_name(tags, 0);
}

/**
 * Builds an export payload: root control byte, tags, None terminator, lazy GUID
 * marker (bool32 false), then native tail bytes.
 */
inline std::vector<uint8_t> build_payload(const std::vector<uint8_t>& tags,
                                          const std::vector<uint8_t>& tail,
                                          std::size_t* out_script_end = nullptr) {
    std::vector<uint8_t> payload;
    payload.push_back(0U); // Root class-control byte.
    payload.insert(payload.end(), tags.begin(), tags.end());
    tag_terminator(payload);
    if (out_script_end != nullptr) {
        *out_script_end = payload.size();
    }
    put_bool32(payload, false); // Lazy GUID marker.
    payload.insert(payload.end(), tail.begin(), tail.end());
    return payload;
}

/**
 * Creates a programmatic package with one import/class and one export.
 * names must include "None" at index 0; additional names are added after.
 * class_package/class_name/object_name are indices into the final name table.
 */
inline PackageOwner make_package(const std::vector<std::string>& names,
                                 uint32_t class_package_index, uint32_t class_name_index,
                                 uint32_t object_name_index, const std::vector<uint8_t>& payload,
                                 int64_t script_end, uint32_t fortnite_main_version = 0xFFFFFFFFU,
                                 bool has_fortnite_main = false) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package)
        return package;
    if (has_fortnite_main) {
        const uasset_custom_version_key key{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
        if (uasset_package_declare_custom_version(package.get(), key,
                                                  static_cast<int32_t>(fortnite_main_version),
                                                  nullptr) != UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
    }
    for (const std::string& name : names) {
        if (add_name(package.get(), name.c_str()) == 0xFFFFFFFFU)
            return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<int32_t>(class_package_index);
    import.class_name.index = static_cast<int32_t>(class_name_index);
    import.object_name.index = static_cast<int32_t>(object_name_index);
    uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<int32_t>(import_index) - 1;
    entry.object_name.index = static_cast<int32_t>(object_name_index);
    entry.first_export_dependency = -1;
    if (script_end > 0) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = script_end;
    }
    uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    return package;
}

/** Creates a package with class path /Script/<pkg>.<Class> using import metadata. */
inline PackageOwner make_class_package(const std::string& package_path,
                                       const std::string& class_name,
                                       const std::vector<uint8_t>& payload, int64_t script_end,
                                       const std::vector<std::string>& extra_names = {},
                                       bool fortnite = false, uint32_t fmb_version = 0U) {
    std::vector<std::string> names = {"None", "/Script/CoreUObject", "Class", package_path,
                                      class_name};
    names.insert(names.end(), extra_names.begin(), extra_names.end());
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package)
        return package;
    if (fortnite) {
        const uasset_custom_version_key key{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
        if (uasset_package_declare_custom_version(
                package.get(), key, static_cast<int32_t>(fmb_version), nullptr) != UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
    }
    for (const std::string& name : names) {
        if (add_name(package.get(), name.c_str()) == 0xFFFFFFFFU)
            return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1; // /Script/CoreUObject
    import.class_name.index = 2;    // Class
    import.object_name.index = 4;   // class_name
    import.package_name.index = 3;  // package_path
    import.has_package_name = 1U;
    uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<int32_t>(import_index) - 1;
    entry.object_name.index = 4; // reuse class name as object name
    entry.first_export_dependency = -1;
    if (script_end > 0) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = script_end;
    }
    uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    return package;
}

} // namespace world_asset_fixture

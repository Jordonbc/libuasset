// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/class_resolution.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/external_schema_fixture.h"

namespace class_res_fixture {

using Bytes = std::vector<std::uint8_t>;
using NameMap = external_schema_fixture::NameMap;
using PackageOwner = external_schema_fixture::PackageOwner;

/** Object flags bit marking one export as a class default object. */
inline constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
/** Import reference for the local UClass import. */
inline constexpr std::int32_t GClassImportReference = -2;
/** Import reference for the local UScriptStruct import. */
inline constexpr std::int32_t GStructImportReference = -3;
/** Element size recorded for synthetic IntProperty schema nodes. */
inline constexpr std::uint32_t GIntElementSize = 4U;
/** Element size recorded for synthetic StructProperty schema nodes. */
inline constexpr std::uint32_t GStructElementSize = 0U;
/** Struct flags word appended to synthetic UScriptStruct payloads. */
inline constexpr std::uint32_t GStructFlagsWord = 0x1234U;
/** Script serialization end offset used by synthetic UScriptStruct exports. */
inline constexpr std::int64_t GStructScriptEndOffset = 9;
/** Serialized value size recorded for synthetic int tags. */
inline constexpr std::int32_t GIntPropertyValueSize = 4;
/** Tag flag bit marking an ArrayIndex field. */
inline constexpr std::uint8_t GTagFlagArrayIndex = 0x01U;
/** Tag flag bit marking SkippedSerialize tags. */
inline constexpr std::uint8_t GTagFlagSkippedSerialize = 0x20U;
/** Opaque trailing payload byte appended to synthetic CDO bodies. */
inline constexpr std::uint8_t GCdoTrailingByte = 0xAAU;

/** RAII owner for an external schema context used by class-resolution tests. */
struct ContextOwner {
    /** Created context handle, or nullptr before creation. */
    uasset_external_schema_context* context = nullptr;

    /** Releases the owned context when leaving scope. */
    ~ContextOwner() {
        uasset_external_schema_context_release(context);
    }
};

/** Ensures one name is present in package and fixture name ordering. */
inline std::uint32_t ensure_name(uasset_package* package, NameMap& names, const std::string& text) {
    return external_schema_fixture::ensure_name(package, names, text);
}

/** Creates a synthetic package with CoreUObject Package/Class/ScriptStruct imports. */
inline PackageOwner create_package(bool swapped, NameMap& names) {
    PackageOwner package = external_schema_fixture::create_package({"None"}, swapped, names);
    if (!package) {
        return package;
    }
    const bool ok =
        external_schema_fixture::add_import(package.get(), names, "/Script/CoreUObject", "Package",
                                            "/Script/CoreUObject", 0, std::nullopt) &&
        external_schema_fixture::add_import(package.get(), names, "/Script/CoreUObject", "Class",
                                            "Class", -1, std::nullopt) &&
        external_schema_fixture::add_import(package.get(), names, "/Script/CoreUObject", "Class",
                                            "ScriptStruct", -1, std::nullopt);
    if (!ok) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Adds a package import plus an object import; returns the object reference. */
inline bool add_object_import(uasset_package* package, NameMap& names,
                              const std::string& package_path, const std::string& object_name,
                              bool script_struct, std::int32_t& out_reference) {
    const std::uint32_t package_import = uasset_package_import_count(package);
    if (!external_schema_fixture::add_import(package, names, "/Script/CoreUObject", "Package",
                                             package_path, 0, std::nullopt)) {
        return false;
    }
    const std::int32_t package_ref = -static_cast<std::int32_t>(package_import) - 1;
    const std::uint32_t object_import = uasset_package_import_count(package);
    if (!external_schema_fixture::add_import(package, names, "/Script/CoreUObject",
                                             script_struct ? "ScriptStruct" : "Class", object_name,
                                             package_ref, std::nullopt)) {
        return false;
    }
    out_reference = -static_cast<std::int32_t>(object_import) - 1;
    return true;
}

/** Description of one synthetic schema property field. */
struct FieldSpec {
    /** Field FName text. */
    std::string name;
    /** Root property type FName text. */
    std::string type_name = "IntProperty";
    /** StructProperty target package reference when present. */
    std::int32_t struct_reference = 0;
    /** True when the node payload carries struct_reference. */
    bool has_struct_reference = false;
    /** Schema ArrayDim value. */
    std::uint32_t array_dim = 1U;
    /** Schema ElementSize value. */
    std::uint32_t element_size = GIntElementSize;
    /** Schema property flags value. */
    std::uint64_t property_flags = 0U;
};

/** Appends one synthetic schema property node payload. */
inline bool append_schema_field(Bytes& out, bool swapped, uasset_package* package, NameMap& names,
                                const FieldSpec& field) {
    const std::uint32_t type_name = ensure_name(package, names, field.type_name);
    const std::uint32_t field_name = ensure_name(package, names, field.name);
    const std::uint32_t none_name = ensure_name(package, names, "None");
    if (type_name == UINT32_MAX || field_name == UINT32_MAX || none_name == UINT32_MAX) {
        return false;
    }
    external_schema_fixture::put_name(out, type_name, swapped);
    external_schema_fixture::put_name(out, field_name, swapped);
    external_schema_fixture::put_u32(out, 0U, swapped);
    external_schema_fixture::put_u32(out, 0U, swapped);
    external_schema_fixture::put_i32(out, static_cast<std::int32_t>(field.array_dim), swapped);
    external_schema_fixture::put_i32(out, static_cast<std::int32_t>(field.element_size), swapped);
    external_schema_fixture::put_u64(out, field.property_flags, swapped);
    external_schema_fixture::put_u16(out, 0U, swapped);
    external_schema_fixture::put_name(out, none_name, swapped);
    out.push_back(0U);
    if (field.has_struct_reference) {
        external_schema_fixture::put_i32(out, field.struct_reference, swapped);
    }
    return true;
}

/** Builds a synthetic UClass or UScriptStruct native payload with fields. */
inline Bytes make_class_or_struct_payload(bool swapped, uasset_package* package, NameMap& names,
                                          std::int32_t super_reference,
                                          const std::vector<FieldSpec>& fields, bool is_class) {
    const std::uint32_t none_name = ensure_name(package, names, "None");
    if (none_name == UINT32_MAX) {
        return {};
    }
    Bytes out;
    if (!is_class) {
        out.push_back(0U);
        external_schema_fixture::put_name(out, none_name, swapped);
    }
    external_schema_fixture::put_i32(out, 0, swapped);               // Lazy GUID marker false.
    external_schema_fixture::put_i32(out, super_reference, swapped); // SuperStruct.
    external_schema_fixture::put_i32(out, 0, swapped);               // Children count.
    external_schema_fixture::put_i32(out, static_cast<std::int32_t>(fields.size()), swapped);
    for (const FieldSpec& field : fields) {
        if (!append_schema_field(out, swapped, package, names, field)) {
            return {};
        }
    }
    external_schema_fixture::put_i32(out, 0, swapped); // Script bytecode buffer size.
    external_schema_fixture::put_i32(out, 0, swapped); // Serialized script size.
    if (!is_class) {
        external_schema_fixture::put_u32(out, GStructFlagsWord, swapped);
        return out;
    }
    external_schema_fixture::put_i32(out, 0, swapped);          // FuncMap count.
    external_schema_fixture::put_u32(out, 0U, swapped);         // ClassFlags.
    external_schema_fixture::put_i32(out, 0, swapped);          // ClassWithin.
    external_schema_fixture::put_name(out, none_name, swapped); // ClassConfigName.
    external_schema_fixture::put_i32(out, 0, swapped);          // Interfaces count.
    external_schema_fixture::put_i32(out, 0, swapped);          // ClassGeneratedBy.
    external_schema_fixture::put_u32(out, 0U, swapped);         // bDeprecatedForceScriptOrder.
    external_schema_fixture::put_name(out, none_name, swapped); // Dummy FName.
    external_schema_fixture::put_u32(out, 0U, swapped);         // bCooked.
    external_schema_fixture::put_i32(out, 0, swapped);          // ClassDefaultObject.
    return out;
}

/** Appends one export with explicit class, script offset and object flags. */
inline bool add_export_with_flags(uasset_package* package, NameMap& names, std::int32_t class_index,
                                  const std::string& object_name, const Bytes& payload,
                                  std::int64_t script_end, std::uint32_t object_flags,
                                  std::uint32_t* out_index, std::int32_t outer_index = 0) {
    const std::uint32_t object_name_index = ensure_name(package, names, object_name);
    if (object_name_index == UINT32_MAX) {
        return false;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.outer_index = outer_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name_index);
    entry.object_flags = object_flags;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                     nullptr) == UASSET_OK;
}

/** Adds a synthetic UClass or UScriptStruct export and returns its index. */
inline bool add_class_export(uasset_package* package, NameMap& names,
                             const std::string& object_name, std::int32_t super_reference,
                             const std::vector<FieldSpec>& fields, std::uint32_t& out_index,
                             bool is_class = true) {
    const Bytes payload = make_class_or_struct_payload(package->package.byte_swapped, package,
                                                       names, super_reference, fields, is_class);
    if (payload.empty()) {
        return false;
    }
    return add_export_with_flags(
        package, names, is_class ? GClassImportReference : GStructImportReference, object_name,
        payload, is_class ? 0 : GStructScriptEndOffset, 0U, &out_index);
}

/** Synthetic tagged property stream payload and script serialization boundary. */
struct TaggedStream {
    /** Export payload bytes including the tagged stream and trailing body. */
    Bytes payload;
    /** Script serialization end offset within payload. */
    std::int64_t script_end = 0;
};

/** Appends one synthetic IntProperty tag with optional skip/array flags. */
inline void append_tag_flags(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                             std::int32_t value, std::uint8_t flags,
                             std::uint32_t array_index = 0U) {
    external_schema_fixture::put_name(out, name, swapped);
    external_schema_fixture::put_name(out, type, swapped);
    external_schema_fixture::put_i32(out, 0, swapped); // Type tree root inner count.
    const bool skipped = (flags & GTagFlagSkippedSerialize) != 0U;
    external_schema_fixture::put_i32(out, skipped ? 0 : GIntPropertyValueSize, swapped);
    out.push_back(flags);
    if ((flags & GTagFlagArrayIndex) != 0U) {
        external_schema_fixture::put_i32(out, static_cast<std::int32_t>(array_index), swapped);
    }
    if (!skipped) {
        external_schema_fixture::put_i32(out, value, swapped);
    }
}

/** Wraps synthetic tag bytes into a class-control-framed tagged stream. */
inline TaggedStream make_tagged_stream(bool swapped, uasset_package* package, NameMap& names,
                                       const Bytes& tags, bool cdo) {
    TaggedStream result;
    const std::uint32_t none_name = ensure_name(package, names, "None");
    result.payload.push_back(0U); // Root class-control byte.
    result.payload.insert(result.payload.end(), tags.begin(), tags.end());
    external_schema_fixture::put_name(result.payload, none_name, swapped);
    result.script_end = static_cast<std::int64_t>(result.payload.size());
    if (!cdo) {
        external_schema_fixture::put_u32(result.payload, 0U, swapped); // Lazy marker false.
    } else {
        result.payload.push_back(GCdoTrailingByte); // Opaque CDO trailing byte.
    }
    return result;
}

} // namespace class_res_fixture

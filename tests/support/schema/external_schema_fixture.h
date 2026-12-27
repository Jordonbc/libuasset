// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

namespace external_schema_fixture {

/** Byte buffer used for synthetic package payloads and tagged streams. */
using Bytes = std::vector<std::uint8_t>;
/** Owned package handle used to keep a fixture package alive. */
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
/** Maps fixture name text to its package name-table index. */
using NameMap = std::map<std::string, std::uint32_t>;

/** Owns a public external schema context for one fixture test. */
struct ContextOwner {
    /** Registered context handle released when the owner is destroyed. */
    uasset_external_schema_context* context = nullptr;

    ~ContextOwner() {
        uasset_external_schema_context_release(context);
    }
};

inline constexpr std::int32_t GUe4Version = 522;
inline constexpr std::int32_t GUe5Version = 1018;
inline constexpr std::int32_t GCurrentCorePropertiesVersion = 4;
inline constexpr std::int64_t GScriptNoneLength = 9;
inline constexpr std::uint32_t GStructFlagsWord = 0x1234U;
inline constexpr std::uint32_t GIntElementSize = 4U;
inline constexpr std::uint32_t GStructElementSize = 0U;
inline constexpr std::int32_t GDataTableClassRef = -3;
inline constexpr std::int32_t GScriptStructImportRef = -2;
inline const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};

/** Ordered name table for synthetic external schema packages. */
inline const std::vector<std::string> GExternalNames{
    "None",        "OuterZero",     "/Script/CoreUObject",
    "Package",     "Class",         "ScriptStruct",
    "ExtraOne",    "IntProperty",   "StructProperty",
    "ValueField",  "SharedStruct",  "ParentField",
    "ChildField",  "ParentStruct",  "ChildStruct",
    "LeafField",   "LeafStruct",    "OuterField",
    "OuterStruct", "MidField",      "MidStruct",
    "BaseStruct",  "DerivedStruct", "/Script/Engine",
    "DataTable",   "Row1",          "/Game/External",
    "ExtraEnd"};

/** Ordered name table for synthetic DataTable payload packages. */
inline const std::vector<std::string> GPayloadNames{
    "None",           "/Script/CoreUObject", "Package",        "Class",          "ScriptStruct",
    "/Script/Engine", "DataTable",           "RowStruct",      "ObjectProperty", "Row1",
    "ValueField",     "IntProperty",         "StructProperty", "SharedStruct",   "ParentField",
    "ChildField",     "ParentStruct",        "ChildStruct",    "LeafField",      "LeafStruct",
    "OuterField",     "OuterStruct",         "MidField",       "MidStruct",      "/Game/External",
    "TableAsset",     "ExtraPayload"};

/** Creates a synthetic package with the supplied ordered UTF-8 names. */
inline PackageOwner create_package(const std::vector<std::string>& ordered_names, bool swapped,
                                   NameMap& names) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (uasset_package_declare_custom_version(
            package.get(), GCoreKey, GCurrentCorePropertiesVersion, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (std::size_t index = 0U; index < ordered_names.size(); ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), ordered_names[index].c_str(), &added, nullptr) !=
                UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
        names[ordered_names[index]] = added;
    }
    return package;
}

/** Returns the index for name text, adding it to the package when absent. */
inline std::uint32_t ensure_name(uasset_package* package, NameMap& names, const std::string& text) {
    const NameMap::const_iterator found = names.find(text);
    if (found != names.end()) {
        return found->second;
    }
    if (package == nullptr) {
        return UINT32_MAX;
    }
    std::uint32_t added = 0U;
    if (uasset_package_add_name(package, text.c_str(), &added, nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    names[text] = added;
    return added;
}

/** Adds one import entry to a synthetic package. */
inline bool add_import(uasset_package* package, NameMap& names, const std::string& class_package,
                       const std::string& class_name, const std::string& object_name,
                       std::int32_t outer_index, const std::optional<std::string>& package_name) {
    const std::uint32_t cp = ensure_name(package, names, class_package);
    const std::uint32_t cn = ensure_name(package, names, class_name);
    const std::uint32_t obj = ensure_name(package, names, object_name);
    if (cp == UINT32_MAX || cn == UINT32_MAX || obj == UINT32_MAX) {
        return false;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(cp);
    import.class_name.index = static_cast<std::int32_t>(cn);
    import.object_name.index = static_cast<std::int32_t>(obj);
    import.outer_index = outer_index;
    if (package_name.has_value()) {
        const std::uint32_t pkg = ensure_name(package, names, *package_name);
        if (pkg == UINT32_MAX) {
            return false;
        }
        import.package_name.index = static_cast<std::int32_t>(pkg);
        import.has_package_name = 1U;
    }
    std::uint32_t added = 0U;
    return uasset_package_add_import(package, &import, &added, nullptr) == UASSET_OK;
}

/** Adds the Package and ScriptStruct imports required by struct fixtures. */
inline bool add_core_imports(uasset_package* package, NameMap& names) {
    return add_import(package, names, "/Script/CoreUObject", "Package", "/Script/CoreUObject", 0,
                      std::nullopt) &&
           add_import(package, names, "/Script/CoreUObject", "Class", "ScriptStruct", -1,
                      std::nullopt);
}

/** Adds core imports plus the DataTable class imports for payload fixtures. */
inline bool add_datatable_imports(uasset_package* package, NameMap& names) {
    return add_core_imports(package, names) &&
           add_import(package, names, "/Script/CoreUObject", "Class", "DataTable", 0,
                      std::string("/Script/Engine"));
}

/** Adds a package import and outer object import for one external schema export. */
inline bool add_imported_object(uasset_package* package, NameMap& names,
                                const std::string& package_path, const std::string& object_name,
                                std::int32_t& out_object_reference) {
    const std::uint32_t package_import_index = uasset_package_import_count(package);
    if (!add_import(package, names, "/Script/CoreUObject", "Package", package_path, 0,
                    std::nullopt)) {
        return false;
    }
    const std::uint32_t object_import_index = uasset_package_import_count(package);
    if (!add_import(package, names, "/Script/CoreUObject", "Class", object_name,
                    -static_cast<std::int32_t>(package_import_index) - 1, std::nullopt)) {
        return false;
    }
    out_object_reference = -static_cast<std::int32_t>(object_import_index) - 1;
    return true;
}

/** Adds one export with raw payload bytes and optional script end offset and outer index. */
inline bool add_export(uasset_package* package, NameMap& names, std::int32_t class_index,
                       const std::string& object_name, const Bytes& payload,
                       std::int64_t script_end, std::uint32_t* out_index,
                       std::int32_t outer_index = 0) {
    const std::uint32_t object_name_index = ensure_name(package, names, object_name);
    if (object_name_index == UINT32_MAX) {
        return false;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name_index);
    entry.outer_index = outer_index;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                     nullptr) == UASSET_OK;
}

/** Appends a 16-bit value in little- or big-endian order. */
inline void put_u16(Bytes& out, std::uint16_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (1U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a 32-bit value in little- or big-endian order. */
inline void put_u32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a signed 32-bit value in little- or big-endian order. */
inline void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends a 64-bit value in little- or big-endian order. */
inline void put_u64(Bytes& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (7U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends one serialized FName reference using an index and number. */
inline void put_name(Bytes& out, std::uint32_t index, bool swapped, std::uint32_t number = 0U) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

/** Appends the common field metadata following a serialized schema field name. */
inline void append_schema_field_body(Bytes& out, bool swapped, std::uint32_t field_name,
                                     std::uint32_t element_size, std::uint32_t none_name) {
    put_name(out, field_name, swapped);
    put_u32(out, 0U, swapped);
    put_u32(out, 0U, swapped);
    put_i32(out, 1, swapped);
    put_i32(out, static_cast<std::int32_t>(element_size), swapped);
    put_u64(out, 0U, swapped);
    put_u16(out, 0U, swapped);
    put_name(out, none_name, swapped);
    out.push_back(0U);
}

/** Field description used to build a synthetic struct schema payload. */
struct FieldSpec {
    /** Serialized field name. */
    std::string name;
    /** Serialized property type name. */
    std::string type_name = "IntProperty";
    /** Raw struct reference for StructProperty fields. */
    std::int32_t struct_reference = 0;
    /** True when the field carries a StructProperty struct reference. */
    bool has_struct_reference = false;
};

/** Builds one synthetic UScriptStruct export payload with optional inheritance. */
inline Bytes make_struct_payload(bool swapped, uasset_package* package, NameMap& names,
                                 std::int32_t super_reference,
                                 const std::vector<FieldSpec>& fields) {
    const std::uint32_t none_name = ensure_name(package, names, "None");
    if (none_name == UINT32_MAX) {
        return {};
    }
    Bytes out;
    out.push_back(0U);
    put_name(out, none_name, swapped);
    put_i32(out, 0, swapped);
    put_i32(out, super_reference, swapped);
    put_i32(out, 0, swapped);
    put_i32(out, static_cast<std::int32_t>(fields.size()), swapped);
    for (const FieldSpec& field : fields) {
        const std::uint32_t type_name = ensure_name(package, names, field.type_name);
        const std::uint32_t field_name = ensure_name(package, names, field.name);
        if (type_name == UINT32_MAX || field_name == UINT32_MAX) {
            return {};
        }
        put_name(out, type_name, swapped);
        append_schema_field_body(out, swapped, field_name,
                                 field.has_struct_reference ? GStructElementSize : GIntElementSize,
                                 none_name);
        if (field.has_struct_reference) {
            put_i32(out, field.struct_reference, swapped);
        }
    }
    put_i32(out, 0, swapped);
    put_i32(out, 0, swapped);
    put_u32(out, GStructFlagsWord, swapped);
    return out;
}

/** Adds one UScriptStruct export whose payload describes the supplied fields. */
inline bool add_struct_export(uasset_package* package, NameMap& names, bool swapped,
                              const std::string& object_name, std::int32_t super_reference,
                              const std::vector<FieldSpec>& fields, std::uint32_t* out_index,
                              std::int32_t outer_index = 0) {
    const Bytes payload = make_struct_payload(swapped, package, names, super_reference, fields);
    if (payload.empty()) {
        return false;
    }
    return add_export(package, names, GScriptStructImportRef, object_name, payload,
                      GScriptNoneLength, out_index, outer_index);
}

/** Appends the common tagged-property leaf header before a value payload. */
inline void append_tag_leaf(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                            std::uint32_t value_size) {
    put_name(out, name, swapped);
    put_name(out, type, swapped);
    put_i32(out, 0, swapped);
    put_i32(out, static_cast<std::int32_t>(value_size), swapped);
    out.push_back(0U);
}

/** Appends one IntProperty tagged value. */
inline void append_tag_int(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                           std::uint32_t value) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_u32(out, value, swapped);
}

/** Appends one ObjectProperty tagged object reference. */
inline void append_tag_object(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                              std::int32_t reference) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_i32(out, reference, swapped);
}

/** Appends one nested StructProperty tagged value with its serialized struct stream. */
inline void append_tag_struct(Bytes& out, bool swapped, std::uint32_t name,
                              std::uint32_t struct_type, std::uint32_t struct_name,
                              std::uint32_t owner_package_name, const Bytes& value) {
    put_name(out, name, swapped);
    put_name(out, struct_type, swapped);
    put_i32(out, 1, swapped);
    put_name(out, struct_name, swapped);
    put_i32(out, 1, swapped);
    put_name(out, owner_package_name, swapped);
    put_i32(out, 0, swapped);
    put_i32(out, static_cast<std::int32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

/** Appends the None terminator that ends a serialized tagged property list. */
inline void append_terminator(Bytes& out, bool swapped, std::uint32_t none_name) {
    put_name(out, none_name, swapped);
}

/** Serialized DataTable export bytes and script boundary. */
struct DataTablePayload {
    /** Complete export payload bytes. */
    Bytes bytes;
    /** Script serialization end offset within bytes. */
    std::int64_t script_end = 0;
};

/** Builds a synthetic single-row DataTable export payload. */
inline DataTablePayload make_datatable_payload(bool swapped, uasset_package* package,
                                               NameMap& names, std::int32_t row_struct_reference,
                                               const Bytes& row_stream) {
    DataTablePayload result;
    const std::uint32_t none_name = ensure_name(package, names, "None");
    const std::uint32_t row_struct_name = ensure_name(package, names, "RowStruct");
    const std::uint32_t object_property = ensure_name(package, names, "ObjectProperty");
    const std::uint32_t row1 = ensure_name(package, names, "Row1");
    result.bytes.push_back(0U);
    append_tag_object(result.bytes, swapped, row_struct_name, object_property,
                      row_struct_reference);
    append_terminator(result.bytes, swapped, none_name);
    result.script_end = static_cast<std::int64_t>(result.bytes.size());
    put_i32(result.bytes, 0, swapped);
    put_i32(result.bytes, 1, swapped);
    put_name(result.bytes, row1, swapped);
    result.bytes.insert(result.bytes.end(), row_stream.begin(), row_stream.end());
    return result;
}

/** Decodes row values through either the local-only or context-aware resolved API. */
inline uasset_status decode_datatable_row(const uasset_package* package,
                                          uasset_external_schema_context* context,
                                          bool local_only_api,
                                          uasset_data_table_row_values** out_values,
                                          uasset_error* error) {
    uasset_data_table_rows* rows = nullptr;
    uasset_error rows_error;
    std::memset(&rows_error, 0, sizeof(rows_error));
    const uasset_status rows_status =
        uasset_package_decode_data_table_rows(package, 0U, &rows, &rows_error);
    if (rows_status != UASSET_OK) {
        if (error != nullptr) {
            *error = rows_error;
        }
        return rows_status;
    }
    const uasset_status value_status =
        local_only_api ? uasset_package_decode_data_table_row_values_resolved(package, rows, 0U,
                                                                              out_values, error)
                       : uasset_package_decode_data_table_row_values_resolved_with_context(
                             package, rows, 0U, context, out_values, error);
    uasset_data_table_rows_release(rows);
    return value_status;
}

/** Builds a tagged property stream containing only the None terminator. */
inline Bytes make_terminator_stream(bool swapped, uasset_package* package, NameMap& names) {
    Bytes stream;
    const std::uint32_t none_name = ensure_name(package, names, "None");
    append_terminator(stream, swapped, none_name);
    return stream;
}

} // namespace external_schema_fixture

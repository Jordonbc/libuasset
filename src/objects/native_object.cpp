#include "objects/native_object.h"

#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

#include "format/binary_io.h"
#include "package/package_object_class.h"
#include "property/properties.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-object";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::uint32_t GFunctionFlagNet = 0x00000040U;
constexpr std::size_t GNameBytes = 8U;
constexpr std::size_t GCountMinimumBytes = 4U;
constexpr std::string_view GClassPath = "/Script/CoreUObject.Class";
constexpr std::string_view GFieldPath = "/Script/CoreUObject.Field";
constexpr std::string_view GStructPath = "/Script/CoreUObject.ScriptStruct";
constexpr std::string_view GFunctionPath = "/Script/CoreUObject.Function";
constexpr std::string_view GBlueprintGeneratedClassPath = "/Script/Engine.BlueprintGeneratedClass";
constexpr std::string_view GEnginePackagePath = "/Script/Engine";
constexpr std::string_view GClassObjectName = "Class";
constexpr std::string_view GFieldObjectName = "Field";
constexpr std::string_view GScriptStructObjectName = "ScriptStruct";
constexpr std::string_view GFunctionObjectName = "Function";
constexpr std::string_view GBlueprintGeneratedClassObjectName = "BlueprintGeneratedClass";

/** Reads a signed count and bounds it against remaining bytes. */
ValueResult<std::int32_t> read_count(BinaryReader& reader, const ParseLimits& limits,
                                     std::uint64_t minimum_bytes, const char* field) {
    const std::uint64_t offset = reader.position();
    std::int32_t count = 0;
    const Status read = reader.read_i32(count);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is truncated", GSection, offset));
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is negative", GSection, offset));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
    if (unsigned_count > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " exceeds configured limits",
                                          GSection, offset));
    }
    if (minimum_bytes != 0U && unsigned_count > reader.remaining() / minimum_bytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " exceeds remaining bytes", GSection,
                                          offset));
    }
    return count;
}

/** Reads and validates one package index field. */
Status read_package_ref(const Package& package, BinaryReader& reader, const char* field,
                        std::int32_t& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_i32(out);
    if (!read) {
        Error error = make_error(ErrorCategory::malformed_property,
                                 std::string(field) + " is truncated", GSection, offset);
        error.path = field;
        return std::unexpected(error);
    }
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(out, export_count, import_count);
    if (!classified.valid) {
        Error error =
            make_error(ErrorCategory::malformed_property,
                       std::string(field) + " package index is out of range", GSection, offset);
        error.path = field;
        return std::unexpected(error);
    }
    return {};
}

/** Reads and validates one FName reference field. */
Status read_name_field(const Package& package, BinaryReader& reader, const char* field,
                       NameRef& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_name_ref(out);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is truncated", GSection, offset));
    }
    const Status valid = package.names.validate_reference(out, package.limits);
    if (!valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " name index is out of range",
                                          GSection, offset));
    }
    return {};
}

/** Reads a strict 32-bit archive boolean field. */
Status read_bool_field(BinaryReader& reader, const char* field, bool& out) {
    const std::uint64_t offset = reader.position();
    const Status read = reader.read_bool32(out);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is malformed", GSection, offset));
    }
    return {};
}

/** Decoded lazy-object GUID marker and its first native field offset. */
struct LazyMarkerRead {
    /** First byte after the marker. */
    std::uint64_t end_offset = 0U;
    /** True when the marker carried a nonzero FGuid. */
    bool has_guid = false;
    /** GUID words in native byte order; zero unless has_guid is true. */
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
};

/** Reads the lazy GUID marker and returns its offset and optional GUID words. */
ValueResult<LazyMarkerRead> read_lazy_marker(std::span<const std::uint8_t> payload,
                                             std::uint64_t start_offset, bool byte_swapped) {
    if (start_offset > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Lazy GUID marker starts beyond payload", GSection));
    }
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(start_offset)), byte_swapped);
    bool has_guid = false;
    const Status marker = reader.read_bool32(has_guid);
    if (!marker) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or malformed lazy GUID marker", GSection,
                                          start_offset));
    }
    LazyMarkerRead result;
    if (has_guid) {
        Guid guid;
        const Status read = reader.read_guid(guid);
        if (!read) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Truncated lazy GUID annotation", GSection,
                                              start_offset + 4U));
        }
        if (guid == Guid{}) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Lazy GUID annotation is zero", GSection,
                                              start_offset + 4U));
        }
        result.has_guid = true;
        result.words[0] = guid.a;
        result.words[1] = guid.b;
        result.words[2] = guid.c;
        result.words[3] = guid.d;
    }
    result.end_offset = start_offset + reader.position();
    return result;
}

/** Builds the unsupported result for an unverified native class dispatch. */
ValueResult<uasset_native_object_kind> unsupported_native_class() {
    return std::unexpected(make_error(
        ErrorCategory::unsupported_operation,
        "Export class does not have a verified supported native object layout", GSection));
}

/** Determines native object kind and exact-UClass status from class identity. */
ValueResult<uasset_native_object_kind> classify_export(const Package& package, const ExportEntry& entry,
                                                   bool& exact_uclass) {
    exact_uclass = false;
    if (entry.class_index == 0) {
        exact_uclass = true;
        return UASSET_NATIVE_OBJECT_CLASS;
    }
    const ValueResult<std::string> path = resolve_object_path(package, entry.class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    if (package_ascii_name_equal(*path, GClassPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GClassObjectName)) {
            return unsupported_native_class();
        }
        exact_uclass = true;
        return UASSET_NATIVE_OBJECT_CLASS;
    }
    if (package_ascii_name_equal(*path, GFieldPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFieldObjectName)) {
            return unsupported_native_class();
        }
        return UASSET_NATIVE_OBJECT_FIELD;
    }
    if (package_ascii_name_equal(*path, GStructPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GScriptStructObjectName)) {
            return unsupported_native_class();
        }
        return UASSET_NATIVE_OBJECT_STRUCT;
    }
    if (package_ascii_name_equal(*path, GFunctionPath)) {
        if (!is_exact_core_uobject_class(package, entry.class_index, GFunctionObjectName)) {
            return unsupported_native_class();
        }
        return UASSET_NATIVE_OBJECT_FUNCTION;
    }
    if (package_ascii_name_equal(*path, GBlueprintGeneratedClassPath)) {
        if (!is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                   GBlueprintGeneratedClassObjectName)) {
            return unsupported_native_class();
        }
        return UASSET_NATIVE_OBJECT_CLASS;
    }
    return unsupported_native_class();
}

/** Reads a count of package-index child references into the snapshot. */
Status read_children(const Package& package, BinaryReader& reader, const ParseLimits& limits,
                     NativeObjectSnapshot& out) {
    const ValueResult<std::int32_t> count =
        read_count(reader, limits, GCountMinimumBytes, "UStruct Children count");
    if (!count) {
        return std::unexpected(count.error());
    }
    out.children.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        std::int32_t reference = 0;
        const Status status =
            read_package_ref(package, reader, "UStruct Children reference", reference);
        if (!status) {
            return status;
        }
        out.children.push_back(reference);
    }
    return {};
}

/** Reads UStruct base fields shared by structs, classes and functions. */
Status read_uobject_struct_base(const Package& package, BinaryReader& reader,
                                const ParseLimits& limits, const VersionView& versions,
                                NativeObjectSnapshot& out, std::span<const std::uint8_t> payload,
                                const SchemaRegistry* registry) {
    if (!versions.ue5_at_least(ue5_version::kInitial)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Pre-UE5 UStruct native layout requires an unspecified FFrameworkObjectVersion gate",
            GSection));
    }
    Status status = read_package_ref(package, reader, "UStruct SuperStruct", out.info.super_struct);
    if (!status) {
        return status;
    }
    status = read_children(package, reader, limits, out);
    if (!status) {
        return status;
    }
    out.info.child_count = static_cast<std::uint32_t>(out.children.size());

    const std::optional<std::int32_t> core_version = versions.custom_version(kCoreObjectVersionKey);
    if (core_version.has_value() && *core_version < custom_version::kCoreFProperties) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Legacy pre-FProperties UStruct schema layout is unsupported", GSection));
    }
    if (reader.position() > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Schema list starts beyond payload", GSection));
    }
    const std::span<const std::uint8_t> remaining =
        payload.subspan(static_cast<std::size_t>(reader.position()));
    ValueResult<ParsedSchemaList> schema = decode_schema_list(package, remaining, true, registry);
    if (!schema) {
        return std::unexpected(schema.error());
    }
    out.info.has_schema_list = 1U;
    out.info.property_count = static_cast<std::uint32_t>(
        schema->nodes.size() > 0U ? schema->nodes[0].info.property_count : 0U);
    const Status skip = reader.skip(schema->consumed);
    if (!skip) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property, "Schema list exceeds payload", GSection));
    }
    out.schema = std::move(*schema);

    const std::uint64_t sizes_offset = reader.position();
    std::int32_t bytecode_size = 0;
    std::int32_t serialized_size = 0;
    if (!reader.read_i32(bytecode_size) || !reader.read_i32(serialized_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated UStruct script size fields", GSection,
                                          sizes_offset));
    }
    if (bytecode_size < 0 || serialized_size < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UStruct script size field is negative", GSection,
                                          sizes_offset));
    }
    const std::uint64_t unsigned_serialized = static_cast<std::uint64_t>(serialized_size);
    if (unsigned_serialized > reader.remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UStruct script bytecode exceeds payload", GSection,
                                          reader.position()));
    }
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(unsigned_serialized);
    if (!bytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated UStruct script bytecode", GSection,
                                          reader.position()));
    }
    out.bytecode.assign(bytes->begin(), bytes->end());
    out.info.has_script_bytecode = 1U;
    out.info.script_bytecode_size = static_cast<std::uint32_t>(bytecode_size);
    out.info.serialized_script_size = static_cast<std::uint32_t>(serialized_size);
    return {};
}

/** Reads UFunction-specific fields after the UStruct base. */
Status read_function_fields(const Package& package, BinaryReader& reader,
                            const VersionView& versions, NativeObjectSnapshot& out,
                            bool duplicate_archive) {
    const std::uint64_t flags_offset = reader.position();
    std::uint32_t function_flags = 0U;
    const Status flags_read = reader.read_u32(function_flags);
    if (!flags_read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UFunction FunctionFlags is truncated", GSection,
                                          flags_offset));
    }
    out.info.has_function_flags = 1U;
    out.info.function_flags = function_flags;
    if ((function_flags & GFunctionFlagNet) != 0U) {
        std::int16_t rep_offset = 0;
        const std::uint64_t offset = reader.position();
        if (!reader.read_i16(rep_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UFunction RepOffset is truncated", GSection,
                                              offset));
        }
        out.info.has_rep_offset = 1U;
        out.info.rep_offset = rep_offset;
    }
    if (versions.ue4_at_least(ue4_version::kSerializeBlueprintEventGraphFastCallsInUFunction)) {
        std::int32_t event_function = 0;
        Status status =
            read_package_ref(package, reader, "UFunction EventGraphFunction", event_function);
        if (!status) {
            return status;
        }
        std::int32_t call_offset = 0;
        const std::uint64_t offset = reader.position();
        if (!reader.read_i32(call_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UFunction EventGraphCallOffset is truncated",
                                              GSection, offset));
        }
        out.info.has_event_graph = 1U;
        out.info.event_graph_function = event_function;
        out.info.event_graph_call_offset = call_offset;
    }
    if (duplicate_archive) {
        const std::uint64_t duplicate_offset = reader.position();
        if (!reader.read_i32(out.info.num_parms) || !reader.read_i32(out.info.parms_size) ||
            !reader.read_i32(out.info.return_value_offset)) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "UFunction duplication-only integer fields are truncated", GSection,
                           duplicate_offset));
        }
        Status status = read_package_ref(package, reader, "UFunction FirstPropertyToInit",
                                         out.info.first_property_to_init);
        if (!status) {
            return status;
        }
        out.info.has_duplicate_fields = 1U;
    }
    return {};
}

/** Reads UClass-specific fields after the UStruct base. */
Status read_class_fields(const Package& package, BinaryReader& reader, const ParseLimits& limits,
                         const VersionView& versions, NativeObjectSnapshot& out) {
    const ValueResult<std::int32_t> func_count =
        read_count(reader, limits, GNameBytes + 4U, "UClass FuncMap count");
    if (!func_count) {
        return std::unexpected(func_count.error());
    }
    out.func_map.reserve(static_cast<std::size_t>(*func_count));
    for (std::int32_t index = 0; index < *func_count; ++index) {
        NameRef function_name;
        Status status = read_name_field(package, reader, "UClass FuncMap name", function_name);
        if (!status) {
            return status;
        }
        std::int32_t function_ref = 0;
        status =
            read_package_ref(package, reader, "UClass FuncMap function reference", function_ref);
        if (!status) {
            return status;
        }
        out.func_map.push_back({{function_name.index, function_name.number}, function_ref});
    }
    out.info.func_map_count = static_cast<std::uint32_t>(out.func_map.size());

    const std::uint64_t class_flags_offset = reader.position();
    if (!reader.read_u32(out.info.class_flags)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UClass ClassFlags is truncated", GSection,
                                          class_flags_offset));
    }
    Status status = read_package_ref(package, reader, "UClass ClassWithin", out.info.class_within);
    if (!status) {
        return status;
    }
    NameRef config_name;
    status = read_name_field(package, reader, "UClass ClassConfigName", config_name);
    if (!status) {
        return status;
    }
    out.info.class_config_name = {config_name.index, config_name.number};

    if (versions.ue4_at_least(ue4_version::kSerializeInterfacesAfterLinking)) {
        const ValueResult<std::int32_t> interface_count =
            read_count(reader, limits, 12U, "UClass Interfaces count");
        if (!interface_count) {
            return std::unexpected(interface_count.error());
        }
        out.interfaces.reserve(static_cast<std::size_t>(*interface_count));
        for (std::int32_t index = 0; index < *interface_count; ++index) {
            uasset_native_object_interface_entry entry{};
            status = read_package_ref(package, reader, "UClass interface class",
                                      entry.interface_class_ref);
            if (!status) {
                return status;
            }
            const std::uint64_t offset = reader.position();
            if (!reader.read_i32(entry.pointer_offset)) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "UClass interface pointer offset is truncated",
                                                  GSection, offset));
            }
            bool implemented = false;
            status = read_bool_field(reader, "UClass interface bImplementedByK2", implemented);
            if (!status) {
                return status;
            }
            entry.implemented_by_k2 = implemented ? 1U : 0U;
            out.interfaces.push_back(entry);
        }
    }
    out.info.interface_count = static_cast<std::uint32_t>(out.interfaces.size());

    status =
        read_package_ref(package, reader, "UClass ClassGeneratedBy", out.info.class_generated_by);
    if (!status) {
        return status;
    }
    out.info.has_class_generated_by = 1U;

    bool deprecated_flag = false;
    status = read_bool_field(reader, "UClass bDeprecatedForceScriptOrder", deprecated_flag);
    if (!status) {
        return status;
    }
    out.info.has_deprecated_force_script_order = 1U;
    out.info.deprecated_force_script_order = deprecated_flag ? 1U : 0U;
    NameRef dummy_name;
    status = read_name_field(package, reader, "UClass dummy FName", dummy_name);
    if (!status) {
        return status;
    }
    out.uclass_dummy_name = dummy_name;
    if (versions.ue4_at_least(ue4_version::kAddedCookedToUClass)) {
        bool cooked = false;
        status = read_bool_field(reader, "UClass bCooked", cooked);
        if (!status) {
            return status;
        }
        out.info.has_is_cooked = 1U;
        out.info.is_cooked = cooked ? 1U : 0U;
    }
    status = read_package_ref(package, reader, "UClass ClassDefaultObject",
                              out.info.class_default_object);
    if (!status) {
        return status;
    }
    out.info.has_class_default_object = 1U;
    out.info.has_cdo_body = reader.remaining() != 0U ? 1U : 0U;
    return {};
}

} // namespace

ValueResult<NativeObjectSnapshot> decode_native_object(const Package& package,
                                                       std::uint32_t export_index,
                                                       const SchemaRegistry* registry,
                                                       bool duplicate_archive) {
    const std::vector<ExportEntry>& exports = package.exports.entries();
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    if ((entry.object_flags & GClassDefaultObjectFlag) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "CDO bodies do not use the UStruct-family native object layout", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    bool exact_uclass = false;
    const ValueResult<uasset_native_object_kind> class_kind =
        classify_export(package, entry, exact_uclass);
    if (!class_kind) {
        return std::unexpected(class_kind.error());
    }
    if (!package.summary.versions.ue5_at_least(ue5_version::kInitial)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Native UStruct-family decoding requires a supported UE5 package", GSection));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    std::uint64_t native_offset = 0U;
    LazyMarkerRead lazy_marker;
    std::span<const std::uint8_t> script_stream_bytes;
    if (exact_uclass) {
        const bool has_offsets =
            package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
        if (entry.has_script_offsets != has_offsets ||
            entry.script_serialization_start_offset != 0 ||
            entry.script_serialization_end_offset != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Exact UClass export has unexpected script bounds",
                                              GSection));
        }
        const ValueResult<LazyMarkerRead> marker =
            read_lazy_marker(payload, 0U, package.byte_swapped);
        if (!marker) {
            return std::unexpected(marker.error());
        }
        lazy_marker = *marker;
        native_offset = lazy_marker.end_offset;
    } else {
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
            !entry.has_script_offsets) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Native object decoding requires authoritative UE5 script offsets", GSection));
        }
        const std::int64_t start = entry.script_serialization_start_offset;
        const std::int64_t end = entry.script_serialization_end_offset;
        if (start < 0 || end <= start || static_cast<std::uint64_t>(end) > payload.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export script offsets are out of range", GSection));
        }
        script_stream_bytes =
            payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
        const std::span<const std::uint8_t>& script_bytes = script_stream_bytes;
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(script_bytes, true, versions, package.names,
                                         package.limits, diagnostics, package.byte_swapped, false);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (parsed->consumed_size != script_bytes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export script stream does not end at None",
                                              GSection));
        }
        const ValueResult<LazyMarkerRead> marker =
            read_lazy_marker(payload, static_cast<std::uint64_t>(end), package.byte_swapped);
        if (!marker) {
            return std::unexpected(marker.error());
        }
        lazy_marker = *marker;
        native_offset = lazy_marker.end_offset;
    }
    NativeObjectSnapshot result;
    result.exact_uclass = exact_uclass;
    if (!exact_uclass) {
        result.script_stream.assign(script_stream_bytes.begin(), script_stream_bytes.end());
    }
    result.info.struct_size = sizeof(result.info);
    result.info.kind = static_cast<std::uint32_t>(*class_kind);
    result.info.native_tail_offset = native_offset;
    result.info.has_lazy_guid = lazy_marker.has_guid ? 1U : 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        result.info.lazy_guid_words[index] = lazy_marker.words[index];
    }
    BinaryReader reader(payload, package.byte_swapped);
    const Status seek = reader.seek(native_offset);
    if (!seek) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native field offset is beyond payload", GSection));
    }
    if (*class_kind != UASSET_NATIVE_OBJECT_FIELD) {
        Status status = read_uobject_struct_base(package, reader, package.limits, versions, result,
                                                 payload, registry);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    Status status;
    switch (*class_kind) {
    case UASSET_NATIVE_OBJECT_FIELD:
        break;
    case UASSET_NATIVE_OBJECT_STRUCT: {
        const std::uint64_t offset = reader.position();
        if (!reader.read_u32(result.info.struct_flags)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UScriptStruct StructFlags is truncated", GSection,
                                              offset));
        }
        result.info.has_struct_flags = 1U;
        break;
    }
    case UASSET_NATIVE_OBJECT_CLASS:
        status = read_class_fields(package, reader, package.limits, versions, result);
        if (!status) {
            return std::unexpected(status.error());
        }
        break;
    case UASSET_NATIVE_OBJECT_FUNCTION:
        status = read_function_fields(package, reader, versions, result, duplicate_archive);
        if (!status) {
            return std::unexpected(status.error());
        }
        break;
    case UASSET_NATIVE_OBJECT_UNKNOWN:
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unknown native object kind", GSection));
    }
    result.info.trailing_offset = reader.position();
    result.info.trailing_size = reader.remaining();
    if (result.info.trailing_size != 0U) {
        const std::size_t start = static_cast<std::size_t>(result.info.trailing_offset);
        result.trailing_bytes.assign(payload.begin() + static_cast<std::ptrdiff_t>(start),
                                     payload.end());
    }
    return result;
}

} // namespace libuasset

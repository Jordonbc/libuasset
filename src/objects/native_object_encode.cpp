#include "objects/native_object.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "schema/schema_list.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-object-encode";
constexpr std::uint32_t GFunctionFlagNet = 0x00000040U;

/** Builds a bounded native-object encode error. */
Error encode_error(ErrorCategory category, const std::string& message, const char* path,
                   const char* limit) {
    Error error = make_error(category, message, GSection);
    error.path = path;
    error.limit = limit;
    return error;
}

/** Validates one serialized package index. */
Status validate_ref(const Package& package, std::int32_t reference, const char* field) {
    const PackageIndexClassification classification =
        classify_package_index(reference, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    if (!classification.valid) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + " package index is out of range",
                                            field, "valid-package-index"));
    }
    return {};
}

/** Writes and validates one package index field. */
Status write_ref(BinaryWriter& writer, const Package& package, std::int32_t reference,
                 const char* field) {
    const Status valid = validate_ref(package, reference, field);
    if (!valid) {
        return valid;
    }
    writer.write_i32(reference);
    return {};
}

/** Validates and writes one FName reference field. */
Status write_name(BinaryWriter& writer, const Package& package, NameRef reference,
                  const char* field) {
    if (package.names.get(reference.index) == nullptr) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + " FName index is out of range",
                                            field, "valid-name-index"));
    }
    writer.write_name_ref(reference);
    return {};
}

/** Checks a vector count fits int32 and the configured section-entry limit. */
Status check_count(const Package& package, std::size_t count, const char* field) {
    if (count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        count > package.limits.max_section_entries) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + " count exceeds limits", field,
                                            "count<=configured-limit"));
    }
    return {};
}

/** Checks an unsigned snapshot field fits a serialized signed int32. */
Status check_int32(std::uint32_t value, const char* field) {
    if (value > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + " exceeds int32", field,
                                            "int32-maximum"));
    }
    return {};
}

/** Validates the supplied or snapshot script stream for one object kind. */
Status validate_script_stream(const Package& package, const NativeObjectSnapshot& snapshot,
                              std::span<const std::uint8_t> script) {
    const bool exact_uclass =
        snapshot.exact_uclass &&
        snapshot.info.kind == static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_CLASS);
    if (snapshot.exact_uclass && !exact_uclass) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Only exact UClass objects skip script properties",
                                            "NativeObject.ExactUClass", "class-kind"));
    }
    if (exact_uclass) {
        if (!script.empty()) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Exact UClass export carries no script stream",
                                                "NativeObject.ScriptStream", "empty"));
        }
        return {};
    }
    if (script.empty()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Non-exact-UClass object requires a script stream",
                                            "NativeObject.ScriptStream", "nonempty"));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != script.size()) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "Script stream does not end at None",
                                            "NativeObject.ScriptStream", "exact-consumed"));
    }
    return {};
}

/** Writes the lazy-object GUID marker. */
Status write_lazy_marker(BinaryWriter& writer, const NativeObjectSnapshot& snapshot) {
    const uasset_native_object_info& info = snapshot.info;
    writer.write_bool32(info.has_lazy_guid != 0U);
    if (info.has_lazy_guid == 0U) {
        return {};
    }
    const Guid guid{info.lazy_guid_words[0], info.lazy_guid_words[1], info.lazy_guid_words[2],
                    info.lazy_guid_words[3]};
    if (guid.is_zero()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Lazy GUID annotation must be nonzero",
                                            "NativeObject.LazyGuid", "nonzero"));
    }
    writer.write_guid(guid);
    return {};
}

/** Writes UField/UStruct base fields including embedded schema list and bytecode. */
Status write_uobject_struct_base(BinaryWriter& writer, const Package& package,
                                 const NativeObjectSnapshot& snapshot) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kInitial)) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "Pre-UE5 UStruct native layout requires an unspecified gate",
                         "NativeObject.Version", "ue5"));
    }
    const uasset_native_object_info& info = snapshot.info;
    const Status super_status =
        write_ref(writer, package, info.super_struct, "UStruct SuperStruct");
    if (!super_status) {
        return super_status;
    }
    if (snapshot.children.size() != info.child_count) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Children count disagrees with child references",
                                            "UStruct.Children", "count-match"));
    }
    const Status count_status = check_count(package, snapshot.children.size(), "UStruct Children");
    if (!count_status) {
        return count_status;
    }
    writer.write_i32(static_cast<std::int32_t>(snapshot.children.size()));
    for (const std::int32_t reference : snapshot.children) {
        const Status child = write_ref(writer, package, reference, "UStruct Children reference");
        if (!child) {
            return child;
        }
    }
    const std::optional<std::int32_t> core_version = versions.custom_version(kCoreObjectVersionKey);
    if (core_version.has_value() && *core_version < custom_version::kCoreFProperties) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "Legacy pre-FProperties UStruct schema layout is unsupported",
                         "UStruct.Schema", "FProperties"));
    }
    if (info.has_schema_list == 0U || snapshot.schema.nodes.empty()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "UStruct schema list is required", "UStruct.Schema",
                                            "present"));
    }
    ValueResult<std::vector<std::uint8_t>> schema_bytes =
        encode_schema_list(package, snapshot.schema.nodes, true);
    if (!schema_bytes) {
        return std::unexpected(schema_bytes.error());
    }
    writer.write_bytes(*schema_bytes);

    if (info.has_script_bytecode == 0U || snapshot.bytecode.size() != info.serialized_script_size) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Script bytecode bytes disagree with serialized size",
                                            "UStruct.Script", "serialized-size=bytecode-size"));
    }
    const Status buffer_size_status = check_int32(info.script_bytecode_size, "ScriptBytecodeSize");
    if (!buffer_size_status) {
        return buffer_size_status;
    }
    const Status stored_size_status =
        check_int32(info.serialized_script_size, "SerializedScriptSize");
    if (!stored_size_status) {
        return stored_size_status;
    }
    writer.write_i32(static_cast<std::int32_t>(info.script_bytecode_size));
    writer.write_i32(static_cast<std::int32_t>(info.serialized_script_size));
    writer.write_bytes(snapshot.bytecode);
    return {};
}

/** Writes UStruct-family subclass-specific fields after the UStruct base. */
Status write_kind_fields(BinaryWriter& writer, const Package& package,
                         const NativeObjectSnapshot& snapshot, bool duplicate_archive) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const uasset_native_object_info& info = snapshot.info;
    switch (static_cast<uasset_native_object_kind>(info.kind)) {
    case UASSET_NATIVE_OBJECT_FIELD:
        return {};
    case UASSET_NATIVE_OBJECT_STRUCT:
        if (info.has_struct_flags == 0U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "UScriptStruct StructFlags is required",
                                                "UScriptStruct.StructFlags", "present"));
        }
        writer.write_u32(info.struct_flags);
        return {};
    case UASSET_NATIVE_OBJECT_CLASS: {
        if (snapshot.func_map.size() != info.func_map_count) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FuncMap count disagrees with entries",
                                                "UClass.FuncMap", "count-match"));
        }
        const Status count_status =
            check_count(package, snapshot.func_map.size(), "UClass FuncMap");
        if (!count_status) {
            return count_status;
        }
        writer.write_i32(static_cast<std::int32_t>(snapshot.func_map.size()));
        for (const uasset_native_object_func_map_entry& entry : snapshot.func_map) {
            const Status name = write_name(writer, package, {entry.name.index, entry.name.number},
                                           "UClass FuncMap name");
            if (!name) {
                return name;
            }
            const Status ref =
                write_ref(writer, package, entry.function_ref, "UClass FuncMap function reference");
            if (!ref) {
                return ref;
            }
        }
        writer.write_u32(info.class_flags);
        const Status within = write_ref(writer, package, info.class_within, "UClass ClassWithin");
        if (!within) {
            return within;
        }
        const Status config = write_name(
            writer, package, {info.class_config_name.index, info.class_config_name.number},
            "UClass ClassConfigName");
        if (!config) {
            return config;
        }
        if (versions.ue4_at_least(ue4_version::kSerializeInterfacesAfterLinking)) {
            if (snapshot.interfaces.size() != info.interface_count) {
                return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                    "Interfaces count disagrees with entries",
                                                    "UClass.Interfaces", "count-match"));
            }
            const Status interface_count =
                check_count(package, snapshot.interfaces.size(), "UClass Interfaces");
            if (!interface_count) {
                return interface_count;
            }
            writer.write_i32(static_cast<std::int32_t>(snapshot.interfaces.size()));
            for (const uasset_native_object_interface_entry& entry : snapshot.interfaces) {
                const Status ref =
                    write_ref(writer, package, entry.interface_class_ref, "UClass interface class");
                if (!ref) {
                    return ref;
                }
                writer.write_i32(entry.pointer_offset);
                writer.write_bool32(entry.implemented_by_k2 != 0U);
            }
        } else if (!snapshot.interfaces.empty() || info.interface_count != 0U) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                                "Interfaces are not serialized before the gate",
                                                "UClass.Interfaces", "empty-before-gate"));
        }
        if (info.has_class_generated_by == 0U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "ClassGeneratedBy presence is required",
                                                "UClass.ClassGeneratedBy", "present"));
        }
        const Status generated =
            write_ref(writer, package, info.class_generated_by, "UClass ClassGeneratedBy");
        if (!generated) {
            return generated;
        }
        if (info.has_deprecated_force_script_order == 0U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "bDeprecatedForceScriptOrder presence is required",
                                                "UClass.DeprecatedForceScriptOrder", "present"));
        }
        writer.write_bool32(info.deprecated_force_script_order != 0U);
        const Status dummy =
            write_name(writer, package, snapshot.uclass_dummy_name, "UClass dummy FName");
        if (!dummy) {
            return dummy;
        }
        if (versions.ue4_at_least(ue4_version::kAddedCookedToUClass)) {
            if (info.has_is_cooked == 0U) {
                return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                    "bCooked presence is required at this version",
                                                    "UClass.bCooked", "present"));
            }
            writer.write_bool32(info.is_cooked != 0U);
        } else if (info.has_is_cooked != 0U) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "bCooked is absent before its version gate",
                                                "UClass.bCooked", "absent"));
        }
        if (info.has_class_default_object == 0U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "ClassDefaultObject reference is required",
                                                "UClass.ClassDefaultObject", "present"));
        }
        return write_ref(writer, package, info.class_default_object, "UClass ClassDefaultObject");
    }
    case UASSET_NATIVE_OBJECT_FUNCTION: {
        if (info.has_function_flags == 0U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FunctionFlags is required",
                                                "UFunction.FunctionFlags", "present"));
        }
        writer.write_u32(info.function_flags);
        if ((info.function_flags & GFunctionFlagNet) != 0U) {
            if (info.has_rep_offset == 0U) {
                return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                    "FUNC_Net requires RepOffset",
                                                    "UFunction.RepOffset", "present"));
            }
            writer.write_i16(info.rep_offset);
        } else if (info.has_rep_offset != 0U) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "RepOffset is present without FUNC_Net",
                                                "UFunction.RepOffset", "absent"));
        }
        if (versions.ue4_at_least(ue4_version::kSerializeBlueprintEventGraphFastCallsInUFunction)) {
            if (info.has_event_graph == 0U) {
                return std::unexpected(
                    encode_error(ErrorCategory::invalid_argument,
                                 "EventGraph fields are required at this version",
                                 "UFunction.EventGraph", "present"));
            }
            const Status event_ref = write_ref(writer, package, info.event_graph_function,
                                               "UFunction EventGraphFunction");
            if (!event_ref) {
                return event_ref;
            }
            writer.write_i32(info.event_graph_call_offset);
        } else if (info.has_event_graph != 0U) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "EventGraph fields are absent before their gate",
                                                "UFunction.EventGraph", "absent"));
        }
        if (duplicate_archive) {
            if (info.has_duplicate_fields == 0U) {
                return std::unexpected(
                    encode_error(ErrorCategory::invalid_argument,
                                 "Duplication archive requires UFunction duplicate fields",
                                 "UFunction.DuplicateFields", "present"));
            }
            writer.write_i32(info.num_parms);
            writer.write_i32(info.parms_size);
            writer.write_i32(info.return_value_offset);
            return write_ref(writer, package, info.first_property_to_init,
                             "UFunction FirstPropertyToInit");
        }
        if (info.has_duplicate_fields != 0U) {
            return std::unexpected(
                encode_error(ErrorCategory::malformed_property,
                             "Duplicate fields require duplication archive context",
                             "UFunction.DuplicateFields", "absent"));
        }
        return {};
    }
    case UASSET_NATIVE_OBJECT_UNKNOWN:
    default:
        break;
    }
    return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                        "Unknown native object kind", "NativeObject.Kind",
                                        "documented-kind"));
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_native_object_payload(const Package& package, const NativeObjectSnapshot& snapshot,
                             std::span<const std::uint8_t> script_stream, bool duplicate_archive) {
    const uasset_native_object_kind kind = static_cast<uasset_native_object_kind>(snapshot.info.kind);
    if (kind == UASSET_NATIVE_OBJECT_UNKNOWN || kind > UASSET_NATIVE_OBJECT_FIELD) {
        return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                            "Unknown native object kind", "NativeObject.Kind",
                                            "documented-kind"));
    }
    if (snapshot.exact_uclass && kind != UASSET_NATIVE_OBJECT_CLASS) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Exact UClass flag requires class kind",
                                            "NativeObject.Kind", "class"));
    }
    std::span<const std::uint8_t> script = script_stream;
    if (script.empty() && !snapshot.script_stream.empty()) {
        script = snapshot.script_stream;
    }
    const Status script_status = validate_script_stream(package, snapshot, script);
    if (!script_status) {
        return std::unexpected(script_status.error());
    }
    BinaryWriter writer(package.byte_swapped);
    if (!snapshot.exact_uclass) {
        writer.write_bytes(script);
    }
    const Status marker_status = write_lazy_marker(writer, snapshot);
    if (!marker_status) {
        return std::unexpected(marker_status.error());
    }
    if (kind != UASSET_NATIVE_OBJECT_FIELD) {
        const Status base_status = write_uobject_struct_base(writer, package, snapshot);
        if (!base_status) {
            return std::unexpected(base_status.error());
        }
    }
    const Status kind_status = write_kind_fields(writer, package, snapshot, duplicate_archive);
    if (!kind_status) {
        return std::unexpected(kind_status.error());
    }
    writer.write_bytes(snapshot.trailing_bytes);
    return writer.take_bytes();
}

} // namespace libuasset

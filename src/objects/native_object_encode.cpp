// SPDX-License-Identifier: MPL-2.0

#include "objects/native_object.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "objects/native_object_wire.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "schema/schema_list.h"
#include "schema/schema_list_legacy.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-object-encode";

/** Builds a bounded native-object encode error. */
Error encode_error(ErrorCategory category, const std::string& message, const char* path,
                   const char* limit) {
    Error error = make_error(category, message, GSection);
    error.path = path;
    error.limit = limit;
    return error;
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
        snapshot.exact_uclass && snapshot.info.kind == NativeObjectKind::class_type;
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

/** Hooks used by shared save-direction native layout codecs. */
struct EncodeWireHooks {
    /** Logical section recorded on errors. */
    static constexpr const char* section = GSection;
    /** Package supplying names, versions and bounds. */
    const Package& package;
    /** Snapshot being encoded. */
    const NativeObjectSnapshot& snapshot;

    /** Rejects a zero lazy GUID annotation before writing its bytes. */
    Status lazy_guid_zero_save(std::uint64_t /*offset*/) const {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Lazy GUID annotation must be nonzero",
                                            "NativeObject.LazyGuid", "nonzero"));
    }

    /** Propagates a failed lazy marker bool32 write. */
    Status marker_bool_failed(const Status& status, std::uint64_t /*offset*/) const {
        return status;
    }

    /** Rejects a zero lazy GUID annotation after writing the marker bool32. */
    Status before_marker_guid(const native_wire::LazyMarkerWire& marker,
                              std::uint64_t offset) const {
        if (marker.guid.is_zero()) {
            return lazy_guid_zero_save(offset);
        }
        return {};
    }

    /** Propagates a failed lazy GUID write. */
    Status marker_guid_failed(const Status& status, std::uint64_t /*offset*/) const {
        return status;
    }

    /** No save-side post-GUID validation is required. */
    Status after_marker_guid(const native_wire::LazyMarkerWire& /*marker*/,
                             std::uint64_t /*offset*/) const {
        return {};
    }

    /** Builds the pre-UE5 UStruct layout rejection. */
    Status pre_ue5_struct_base_error() const {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "Pre-UE5 UStruct native layout requires an unspecified gate",
                         "NativeObject.Version", "ue5"));
    }

    /** Validates child count agreement and bounds before writing it. */
    Status validate_children_save(const NativeObjectInfo& info,
                                  const std::vector<std::int32_t>& children,
                                  std::uint64_t /*offset*/) const {
        if (children.size() != info.child_count) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Children count disagrees with child references",
                                                "UStruct.Children", "count-match"));
        }
        return check_count(package, children.size(), "UStruct Children");
    }

    /** Validates, encodes and writes the embedded schema list. */
    Status serialize_schema(SaveArchive& archive, const NativeObjectInfo& info) const {
        if (native_wire::legacy_schema_layout(archive)) {
            // Pre-FProperties packages carry reflected properties in child
            // UProperty exports; the UStruct payload has no schema-list bytes.
            return {};
        }
        if (!info.has_schema_list || snapshot.schema.nodes.empty()) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "UStruct schema list is required", "UStruct.Schema",
                                                "present"));
        }
        ValueResult<std::vector<std::uint8_t>> schema_bytes =
            encode_schema_list(package, snapshot.schema.nodes, true);
        if (!schema_bytes) {
            return std::unexpected(schema_bytes.error());
        }
        const std::span<const std::uint8_t> bytes(schema_bytes->data(), schema_bytes->size());
        return archive.bytes(bytes);
    }

    /** Validates script presence, size agreement and int32 bounds before writing. */
    Status prepare_script_section(SaveArchive& /*archive*/, native_wire::ScriptSectionWire& wire,
                                  std::uint64_t /*offset*/) const {
        const NativeObjectInfo& info = snapshot.info;
        if (!info.has_script_bytecode || wire.save_bytes.size() != info.serialized_script_size) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Script bytecode bytes disagree with serialized size",
                             "UStruct.Script", "serialized-size=bytecode-size"));
        }
        const Status buffer_status = check_int32(info.script_bytecode_size, "ScriptBytecodeSize");
        if (!buffer_status) {
            return buffer_status;
        }
        const Status stored_status =
            check_int32(info.serialized_script_size, "SerializedScriptSize");
        if (!stored_status) {
            return stored_status;
        }
        wire.bytecode_size = static_cast<std::int32_t>(info.script_bytecode_size);
        wire.serialized_size = static_cast<std::int32_t>(info.serialized_script_size);
        return {};
    }

    /** Requires FunctionFlags before writing it. */
    Status prepare_function_flags(const NativeObjectInfo& info, std::uint64_t /*offset*/) const {
        if (!info.has_function_flags) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FunctionFlags is required",
                                                "UFunction.FunctionFlags", "present"));
        }
        return {};
    }

    /** Requires RepOffset when FUNC_Net is set. */
    Status prepare_rep_offset(const NativeObjectInfo& info, std::uint64_t /*offset*/) const {
        if (!info.has_rep_offset) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FUNC_Net requires RepOffset",
                                                "UFunction.RepOffset", "present"));
        }
        return {};
    }

    /** Rejects RepOffset when FUNC_Net is clear. */
    Status reject_unexpected_rep_offset(const NativeObjectInfo& info,
                                        std::uint64_t /*offset*/) const {
        if (info.has_rep_offset) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "RepOffset is present without FUNC_Net",
                                                "UFunction.RepOffset", "absent"));
        }
        return {};
    }

    /** Requires EventGraph fields when their version gate is active. */
    Status prepare_event_graph(const NativeObjectInfo& info, std::uint64_t /*offset*/) const {
        if (!info.has_event_graph) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "EventGraph fields are required at this version",
                                                "UFunction.EventGraph", "present"));
        }
        return {};
    }

    /** Rejects EventGraph fields before their version gate. */
    Status reject_unexpected_event_graph(const NativeObjectInfo& info,
                                         std::uint64_t /*offset*/) const {
        if (info.has_event_graph) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "EventGraph fields are absent before their gate",
                                                "UFunction.EventGraph", "absent"));
        }
        return {};
    }

    /** Requires duplication-only UFunction fields for duplicate archives. */
    Status prepare_duplicate_fields(const NativeObjectInfo& info, std::uint64_t /*offset*/) const {
        if (!info.has_duplicate_fields) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Duplication archive requires UFunction duplicate fields",
                             "UFunction.DuplicateFields", "present"));
        }
        return {};
    }

    /** Rejects duplication-only UFunction fields outside duplicate archives. */
    Status reject_unexpected_duplicate_fields(const NativeObjectInfo& info,
                                              std::uint64_t /*offset*/) const {
        if (info.has_duplicate_fields) {
            return std::unexpected(
                encode_error(ErrorCategory::malformed_property,
                             "Duplicate fields require duplication archive context",
                             "UFunction.DuplicateFields", "absent"));
        }
        return {};
    }

    /** Validates FuncMap count agreement and bounds. */
    Status validate_func_map_save(const NativeObjectInfo& info,
                                  const std::vector<NativeObjectFuncMapEntry>& func_map,
                                  std::uint64_t /*offset*/) const {
        if (func_map.size() != info.func_map_count) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FuncMap count disagrees with entries",
                                                "UClass.FuncMap", "count-match"));
        }
        return check_count(package, func_map.size(), "UClass FuncMap");
    }

    /** Validates interface count agreement and bounds. */
    Status validate_interfaces_save(const NativeObjectInfo& info,
                                    const std::vector<NativeObjectInterfaceEntry>& interfaces,
                                    std::uint64_t /*offset*/) const {
        if (interfaces.size() != info.interface_count) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Interfaces count disagrees with entries",
                                                "UClass.Interfaces", "count-match"));
        }
        return check_count(package, interfaces.size(), "UClass Interfaces");
    }

    /** Rejects interface entries before the interfaces version gate. */
    Status reject_interfaces_before_gate(const NativeObjectInfo& info,
                                         const std::vector<NativeObjectInterfaceEntry>& interfaces,
                                         std::uint64_t /*offset*/) const {
        if (!interfaces.empty() || info.interface_count != 0U) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                                "Interfaces are not serialized before the gate",
                                                "UClass.Interfaces", "empty-before-gate"));
        }
        return {};
    }

    /** Requires ClassGeneratedBy presence before writing it. */
    Status require_class_generated_by(const NativeObjectInfo& info,
                                      std::uint64_t /*offset*/) const {
        if (!info.has_class_generated_by) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "ClassGeneratedBy presence is required",
                                                "UClass.ClassGeneratedBy", "present"));
        }
        return {};
    }

    /** Requires bDeprecatedForceScriptOrder presence before writing it. */
    Status require_deprecated_force_script_order(const NativeObjectInfo& info,
                                                 std::uint64_t /*offset*/) const {
        if (!info.has_deprecated_force_script_order) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "bDeprecatedForceScriptOrder presence is required",
                                                "UClass.DeprecatedForceScriptOrder", "present"));
        }
        return {};
    }

    /** Requires bCooked presence at or after its version gate. */
    Status require_is_cooked(const NativeObjectInfo& info, std::uint64_t /*offset*/) const {
        if (!info.has_is_cooked) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "bCooked presence is required at this version",
                                                "UClass.bCooked", "present"));
        }
        return {};
    }

    /** Rejects bCooked before its version gate. */
    Status reject_is_cooked_before_gate(const NativeObjectInfo& info,
                                        std::uint64_t /*offset*/) const {
        if (info.has_is_cooked) {
            return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                                "bCooked is absent before its version gate",
                                                "UClass.bCooked", "absent"));
        }
        return {};
    }

    /** Requires ClassDefaultObject presence before writing it. */
    Status require_class_default_object(const NativeObjectInfo& info,
                                        std::uint64_t /*offset*/) const {
        if (!info.has_class_default_object) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "ClassDefaultObject reference is required",
                                                "UClass.ClassDefaultObject", "present"));
        }
        return {};
    }
};

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_native_object_payload(const Package& package, const NativeObjectSnapshot& snapshot,
                             std::span<const std::uint8_t> script_stream, bool duplicate_archive) {
    const NativeObjectKind kind = snapshot.info.kind;
    if (kind == NativeObjectKind::unknown || kind > NativeObjectKind::property) {
        return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                            "Unknown native object kind", "NativeObject.Kind",
                                            "documented-kind"));
    }
    if (snapshot.exact_uclass && kind != NativeObjectKind::class_type) {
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
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    native_wire::ReferenceResolverContext resolver_context{&package, true};
    const ArchiveReferenceResolver resolver{&resolver_context,
                                            &native_wire::validate_name_reference,
                                            &native_wire::validate_package_index_reference};
    SerializationContext context(versions, package.limits);
    context.set_references(&resolver);
    BinaryWriter writer(package.byte_swapped);
    SaveArchive archive(writer, context);
    EncodeWireHooks hooks{package, snapshot};
    if (!snapshot.exact_uclass) {
        const Status script_write = archive.bytes(script);
        if (!script_write) {
            return std::unexpected(script_write.error());
        }
    }
    native_wire::LazyMarkerWire marker{};
    marker.present = snapshot.info.has_lazy_guid;
    marker.guid = Guid{snapshot.info.lazy_guid_words[0], snapshot.info.lazy_guid_words[1],
                       snapshot.info.lazy_guid_words[2], snapshot.info.lazy_guid_words[3]};
    const Status marker_status = native_wire::serialize_lazy_marker(archive, marker, hooks);
    if (!marker_status) {
        return std::unexpected(marker_status.error());
    }
    if (kind == NativeObjectKind::struct_type || kind == NativeObjectKind::class_type ||
        kind == NativeObjectKind::function) {
        const Status base_status = native_wire::serialize_uobject_struct_base(
            archive, snapshot.info, snapshot.children, snapshot.bytecode, hooks);
        if (!base_status) {
            return std::unexpected(base_status.error());
        }
    }
    Status kind_status;
    switch (kind) {
    case NativeObjectKind::field:
        break;
    case NativeObjectKind::property: {
        if (!legacy_property_schema_gate(package)) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                                "Legacy UProperty encoding requires "
                                                "FCoreObjectVersion below FProperties",
                                                "UProperty.Version", "FProperties"));
        }
        if (snapshot.schema.nodes.size() < 2U ||
            snapshot.schema.nodes[0].info.kind != GSchemaKindRoot ||
            snapshot.schema.nodes[1].info.kind != GSchemaKindField) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Legacy UProperty snapshot lacks a field node",
                                                "UProperty.Schema", "root+field"));
        }
        const SchemaNodeRecord& field = snapshot.schema.nodes[1];
        const LegacyPropertyClassSpec* spec =
            legacy_property_class_by_name(field.legacy_class_name);
        if (spec == nullptr) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                                "Unknown legacy UProperty class", "UProperty.Class",
                                                "declared-legacy-class"));
        }
        LegacyPropertyBaseInfo base{};
        base.has_next = snapshot.info.has_legacy_field_next;
        base.next = snapshot.info.legacy_field_next;
        const Status body_status = encode_legacy_property_body(package, writer, field, base, *spec);
        if (!body_status) {
            return std::unexpected(body_status.error());
        }
        break;
    }
    case NativeObjectKind::struct_type: {
        if (!snapshot.info.has_struct_flags) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "UScriptStruct StructFlags is required",
                                                "UScriptStruct.StructFlags", "present"));
        }
        std::uint32_t struct_flags = snapshot.info.struct_flags;
        kind_status = native_wire::serialize_u32_field(
            archive, struct_flags, "UScriptStruct StructFlags is truncated", hooks);
        if (!kind_status) {
            return std::unexpected(kind_status.error());
        }
        break;
    }
    case NativeObjectKind::class_type: {
        NameRef dummy_name = snapshot.uclass_dummy_name;
        kind_status = native_wire::serialize_class_fields(archive, snapshot.info, snapshot.func_map,
                                                          snapshot.interfaces, dummy_name, hooks);
        if (!kind_status) {
            return std::unexpected(kind_status.error());
        }
        break;
    }
    case NativeObjectKind::function:
        kind_status = native_wire::serialize_function_fields(archive, snapshot.info,
                                                             duplicate_archive, hooks);
        if (!kind_status) {
            return std::unexpected(kind_status.error());
        }
        break;
    case NativeObjectKind::unknown:
    default:
        return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                            "Unknown native object kind", "NativeObject.Kind",
                                            "documented-kind"));
    }
    const Status trailing_status = archive.bytes(snapshot.trailing_bytes);
    if (!trailing_status) {
        return std::unexpected(trailing_status.error());
    }
    return writer.take_bytes();
}

} // namespace libuasset

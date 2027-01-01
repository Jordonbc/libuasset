// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "schema/schema_list.h"

namespace libuasset {

struct SchemaRegistry;

/** Private kind of one decoded native UStruct-family object. */
enum class NativeObjectKind : std::uint32_t {
    /** Unsupported or unclassified native object. */
    unknown = 0U,
    /** UScriptStruct export. */
    struct_type = 1U,
    /** UClass export. */
    class_type = 2U,
    /** UFunction export. */
    function = 3U,
    /** UField export. */
    field = 4U,
    /** Legacy pre-FProperties UProperty export. */
    property = 5U
};

/** Private UClass FuncMap entry. */
struct NativeObjectFuncMapEntry {
    /** FName key reference in the source package name table. */
    NameRef name{};
    /** UFunction package index. */
    std::int32_t function_ref = 0;
};

/** Private UClass interface record. */
struct NativeObjectInterfaceEntry {
    /** UClass object package index. */
    std::int32_t interface_class_ref = 0;
    /** Pointer offset value (serialized metadata). */
    std::int32_t pointer_offset = 0;
    /** True when bImplementedByK2 was true. */
    bool implemented_by_k2 = false;
};

/** C-neutral decoded native object summary fields. */
struct NativeObjectInfo {
    /** Decoded native object kind. */
    NativeObjectKind kind = NativeObjectKind::unknown;
    /** Offset in the export payload where native fields begin (after lazy marker). */
    std::uint64_t native_tail_offset = 0U;
    /** Offset in the export payload after all fields decoded by this snapshot. */
    std::uint64_t trailing_offset = 0U;
    /** Number of uninterpreted trailing bytes in the export payload. */
    std::uint64_t trailing_size = 0U;
    /** Lazy-object GUID words in native byte order; zero unless has_lazy_guid is set. */
    std::array<std::uint32_t, 4> lazy_guid_words{};
    /** SuperStruct package index. */
    std::int32_t super_struct = 0;
    /** Number of UField Children references. */
    std::uint32_t child_count = 0U;
    /** Number of top-level properties in the schema property list (0 if absent). */
    std::uint32_t property_count = 0U;
    /** UScriptStruct StructFlags value when has_struct_flags is set. */
    std::uint32_t struct_flags = 0U;
    /** ScriptBytecodeSize serialized value. */
    std::uint32_t script_bytecode_size = 0U;
    /** SerializedScriptSize / stored bytecode byte count. */
    std::uint32_t serialized_script_size = 0U;
    /** UFunction FunctionFlags value when has_function_flags is set. */
    std::uint32_t function_flags = 0U;
    /** UClass FuncMap entry count. */
    std::uint32_t func_map_count = 0U;
    /** UClass ClassFlags value. */
    std::uint32_t class_flags = 0U;
    /** UClass ClassWithin package index. */
    std::int32_t class_within = 0;
    /** UClass ClassConfigName FName reference. */
    NameRef class_config_name{};
    /** UClass Interfaces entry count. */
    std::uint32_t interface_count = 0U;
    /** UClass ClassGeneratedBy package index when present. */
    std::int32_t class_generated_by = 0;
    /** UClass CDO package index when present. */
    std::int32_t class_default_object = 0;
    /** UFunction RepOffset when FUNC_Net is set. */
    std::int16_t rep_offset = 0;
    /** UFunction EventGraphFunction package index when present. */
    std::int32_t event_graph_function = 0;
    /** UFunction EventGraphCallOffset when present. */
    std::int32_t event_graph_call_offset = 0;
    /** UFunction NumParms when has_duplicate_fields is set. */
    std::int32_t num_parms = 0;
    /** UFunction ParmsSize when has_duplicate_fields is set. */
    std::int32_t parms_size = 0;
    /** UFunction ReturnValueOffset when has_duplicate_fields is set. */
    std::int32_t return_value_offset = 0;
    /** UFunction FirstPropertyToInit package index when has_duplicate_fields is set. */
    std::int32_t first_property_to_init = 0;
    /** True when the schema property list was decoded. */
    bool has_schema_list = false;
    /** True when the lazy-object GUID marker carried a nonzero FGuid. */
    bool has_lazy_guid = false;
    /** True when StructFlags was present (UScriptStruct). */
    bool has_struct_flags = false;
    /** True when a script bytecode section was present. */
    bool has_script_bytecode = false;
    /** True when UFunction fields were present. */
    bool has_function_flags = false;
    /** True when RepOffset was serialized. */
    bool has_rep_offset = false;
    /** True when EventGraphFunction/CallOffset were serialized. */
    bool has_event_graph = false;
    /** True when UFunction duplication-only fields were decoded. */
    bool has_duplicate_fields = false;
    /** True when ClassGeneratedBy was serialized. */
    bool has_class_generated_by = false;
    /** True when bDeprecatedForceScriptOrder was serialized. */
    bool has_deprecated_force_script_order = false;
    /** True when bDeprecatedForceScriptOrder was true. */
    bool deprecated_force_script_order = false;
    /** True when bCooked was serialized. */
    bool has_is_cooked = false;
    /** True when bCooked was true. */
    bool is_cooked = false;
    /** True when CDO package index was serialized. */
    bool has_class_default_object = false;
    /** True when CDO body bytes follow the CDO reference. */
    bool has_cdo_body = false;
    /** True when legacy pre-FProperties schema was synthesized from child exports. */
    bool legacy_property_schema = false;
    /** True when legacy UField::Next was serialized on this UStruct-family object. */
    bool has_legacy_field_next = false;
    /** Legacy UField::Next package index. */
    std::int32_t legacy_field_next = 0;
    /** True when legacy UStruct Children was a single UField head reference. */
    bool has_legacy_children_head = false;
    /** Legacy UStruct Children head package index (may be zero). */
    std::int32_t legacy_children_head = 0;
};

/** Owned decoded native object snapshot backing the public C ABI. */
struct NativeObjectSnapshot {
    /** Private summary fields. */
    NativeObjectInfo info{};
    /** Decoded schema property list nodes when has_schema_list is set. */
    ParsedSchemaList schema;
    /** Child UField package indices. */
    std::vector<std::int32_t> children;
    /** UClass FuncMap entries. */
    std::vector<NativeObjectFuncMapEntry> func_map;
    /** UClass interface records. */
    std::vector<NativeObjectInterfaceEntry> interfaces;
    /** Owned script bytecode bytes. */
    std::vector<std::uint8_t> bytecode;
    /** Owned opaque trailing bytes after decoded native fields. */
    std::vector<std::uint8_t> trailing_bytes;
    /** Exact source script-property stream bytes for non-exact-UClass exports. */
    std::vector<std::uint8_t> script_stream;
    /** UClass dummy FName following bDeprecatedForceScriptOrder. */
    NameRef uclass_dummy_name{};
    /** True when this class export is an exact UClass::StaticClass object. */
    bool exact_uclass = false;
};

/** Structured failure reason for private native object decoding. */
enum class NativeDecodeFailure : std::uint32_t {
    /** Decode succeeded. */
    none = 0,
    /** Caller supplied an invalid argument or export index. */
    invalid_argument,
    /** Package or framing version is unsupported. */
    unsupported_version,
    /** Export class path has no verified native layout decoder. */
    unsupported_class,
    /** Export is a class default object body, not the UStruct-family frame. */
    cdo,
    /** Authoritative UE5 script offsets are absent or required but unavailable. */
    missing_script_offsets,
    /** Legacy pre-FProperties schema layout is not supported. */
    legacy_layout,
    /** Payload framing or native fields are malformed. */
    malformed,
    /** Internal inconsistency or propagation failure. */
    internal
};

/**
 * Decodes one UField/UStruct/UClass/UFunction export native payload.
 *
 * @param package Loaded package supplying tables, versions and payload bytes.
 * @param export_index Export table index.
 * @param registry Optional external field registry for schema list decoding.
 * @param duplicate_archive True when decoding a duplication archive.
 * @return Parsed snapshot or unsupported/malformed error.
 */
ValueResult<NativeObjectSnapshot> decode_native_object(const Package& package,
                                                       std::uint32_t export_index,
                                                       const SchemaRegistry* registry = nullptr,
                                                       bool duplicate_archive = false);

/**
 * Decodes one native object export and reports a structured failure reason.
 *
 * @param package Loaded package supplying tables, versions and payload bytes.
 * @param export_index Export table index.
 * @param out_failure Receives the structured decode failure reason.
 * @param registry Optional external field registry for schema list decoding.
 * @param duplicate_archive True when decoding a duplication archive.
 * @return Parsed snapshot or unsupported/malformed error.
 */
ValueResult<NativeObjectSnapshot> decode_native_object_classified(
    const Package& package, std::uint32_t export_index, NativeDecodeFailure& out_failure,
    const SchemaRegistry* registry = nullptr, bool duplicate_archive = false);

/**
 * Encodes one supported UField/UStruct/UClass/UFunction native export payload.
 *
 * The script stream is caller-supplied (or the snapshot's decoded stream when
 * empty); it is validated for non-exact-UClass objects. Schema lists use the
 * snapshot's decoded schema wire model. Native fields, lazy GUID marker,
 * bytecode and opaque trailing bytes are emitted in documented order with
 * package byte order and validated references/counts.
 *
 * @param package Package supplying names, versions and bounds.
 * @param snapshot Decoded native object snapshot.
 * @param script_stream Script-property stream bytes (empty uses snapshot bytes).
 * @param duplicate_archive True when emitting UFunction duplication-only fields.
 * @return Complete export payload bytes or an Error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_native_object_payload(const Package& package, const NativeObjectSnapshot& snapshot,
                             std::span<const std::uint8_t> script_stream,
                             bool duplicate_archive = false);

} // namespace libuasset

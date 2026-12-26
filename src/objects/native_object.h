#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "schema/schema_list.h"
#include <libuasset/advanced/objects/native_object.h>

namespace libuasset {

struct SchemaRegistry;

/** Owned decoded native object snapshot backing the public C ABI. */
struct NativeObjectSnapshot {
    /** Public summary fields. */
    uasset_native_object_info info{};
    /** Decoded schema property list nodes when has_schema_list is set. */
    ParsedSchemaList schema;
    /** Child UField package indices. */
    std::vector<std::int32_t> children;
    /** UClass FuncMap entries. */
    std::vector<uasset_native_object_func_map_entry> func_map;
    /** UClass interface records. */
    std::vector<uasset_native_object_interface_entry> interfaces;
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

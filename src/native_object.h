#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "error.h"
#include "libuasset/libuasset_native_object.h"
#include "package.h"
#include "schema_list.h"

namespace libuasset {

struct SchemaRegistry;

/** Owned decoded native object snapshot backing the public C ABI. */
struct NativeObjectSnapshot {
    /** Public summary fields. */
    lu_native_object_info info{};
    /** Decoded schema property list nodes when has_schema_list is set. */
    ParsedSchemaList schema;
    /** Child UField package indices. */
    std::vector<std::int32_t> children;
    /** UClass FuncMap entries. */
    std::vector<lu_native_object_func_map_entry> func_map;
    /** UClass interface records. */
    std::vector<lu_native_object_interface_entry> interfaces;
    /** Owned script bytecode bytes. */
    std::vector<std::uint8_t> bytecode;
    /** Owned opaque trailing bytes after decoded native fields. */
    std::vector<std::uint8_t> trailing_bytes;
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

} // namespace libuasset

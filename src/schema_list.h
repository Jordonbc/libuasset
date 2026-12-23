#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "error.h"
#include "libuasset/libuasset_schema.h"
#include "libuasset/libuasset_schema_registry.h"
#include "package.h"

namespace libuasset {

struct SchemaRegistry;

/**
 * One decoded schema node and its optional metadata FString value.
 */
struct SchemaNodeRecord {
    /** Public node descriptor copied by the C ABI. */
    lu_schema_node_info info{};
    /** UTF-8/ANSI metadata value text; empty for non-metadata nodes. */
    std::string metadata_value;
    /** Decoded extras for a registered external field type, in wire order. */
    std::vector<lu_schema_extra_info> external_extras;
};

/**
 * Result of decoding one schema property list.
 */
struct ParsedSchemaList {
    /** Depth-first node array starting at the synthetic root. */
    std::vector<SchemaNodeRecord> nodes;
    /** Number of bytes consumed from the start of the input. */
    std::size_t consumed = 0;
};

/**
 * Decodes a UStruct/UClass schema property list with the package wire order.
 *
 * @param package Package supplying byte order, names and table sizes.
 * @param data Serialized schema list bytes.
 * @param editor_metadata True when the editor metadata block is present.
 * @param registry Optional caller-supplied external field descriptors.
 * @return Parsed schema nodes or an Error.
 */
ValueResult<ParsedSchemaList> decode_schema_list(const Package& package,
                                                 std::span<const std::uint8_t> data,
                                                 bool editor_metadata,
                                                 const SchemaRegistry* registry = nullptr);

/** Returns true when a field type name is a built-in core descriptor type. */
bool is_builtin_schema_property_type(std::string_view name) noexcept;

} // namespace libuasset

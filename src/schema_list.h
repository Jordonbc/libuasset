#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "error.h"
#include "package.h"
#include "libuasset/libuasset_schema.h"

namespace libuasset {

/**
 * One decoded schema node and its optional metadata FString value.
 */
struct SchemaNodeRecord {
    /** Public node descriptor copied by the C ABI. */
    lu_schema_node_info info{};
    /** UTF-8/ANSI metadata value text; empty for non-metadata nodes. */
    std::string metadata_value;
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
 * @return Parsed schema nodes or an Error.
 */
ValueResult<ParsedSchemaList> decode_schema_list(const Package& package,
                                                 std::span<const std::uint8_t> data,
                                                 bool editor_metadata);

} // namespace libuasset

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>

namespace libuasset {

struct SchemaRegistry;

/**
 * One decoded schema node and its optional metadata FString value.
 */
struct SchemaNodeRecord {
    /** Public node descriptor copied by the C ABI. */
    uasset_schema_node_info info{};
    /** UTF-8/ANSI metadata value text; empty for non-metadata nodes. */
    std::string metadata_value;
    /** Exact stored FString form when metadata was decoded from wire bytes. */
    FString metadata_wire;
    /** Nonzero when metadata_wire retains the original encoded form. */
    bool has_metadata_wire = false;
    /** Nonzero when the field was decoded as a registered external type. */
    bool external_field = false;
    /** Decoded extras for a registered external field type, in wire order. */
    std::vector<uasset_schema_extra_info> external_extras;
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

/**
 * Encodes a validated schema node snapshot back to the package schema-list
 * wire format using the package byte order and name/import/export bounds.
 *
 * The snapshot must represent one complete schema list. Metadata FString
 * values preserve their decoded wire encoding when available; external
 * field extras are re-encoded from their captured descriptors. Unknown
 * property kinds, inconsistent child roles, cycles and out-of-range
 * references are rejected without producing partial output.
 *
 * @param package Package supplying byte order, names and table bounds.
 * @param nodes Depth-first schema node records starting at the root.
 * @param editor_metadata Must be true to emit the editor metadata block.
 * @return Encoded bytes or an Error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_schema_list(const Package& package, const std::vector<SchemaNodeRecord>& nodes,
                   bool editor_metadata);

} // namespace libuasset

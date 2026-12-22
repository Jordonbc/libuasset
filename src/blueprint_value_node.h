#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "error.h"
#include "libuasset/libuasset_values.h"
#include "package.h"
#include "property_values.h"

namespace libuasset::blueprint_value {

/** Copies a text pool span into an owned std::string. */
std::string text_from_span(const DecodedPropertyValue& document, const ValueTextSpan& span);

/** Returns a borrowed node pointer or nullptr when the index is out of range. */
const DecodedValueNode* node_at(const DecodedPropertyValue& document, std::uint32_t index);

/** Returns direct child node indices in wire order. */
std::vector<std::uint32_t> child_nodes(const DecodedPropertyValue& document,
                                       std::uint32_t parent_index);

/** Finds the first direct child with the given decoded property name. */
std::optional<std::uint32_t> find_child_named(const DecodedPropertyValue& document,
                                              std::uint32_t parent_index, std::string_view name);

/** Decodes an FString/compact string/name/enum node into UTF-8 text. */
ValueResult<std::string> node_to_string(const DecodedPropertyValue& document,
                                        std::uint32_t node_index);

/** Returns the stored FName reference of a name/enum node. */
ValueResult<NameRef> node_to_name(const DecodedPropertyValue& document, std::uint32_t node_index);

/** Reads a boolean node value. */
ValueResult<bool> node_to_bool(const DecodedPropertyValue& document, std::uint32_t node_index);

/** Reads an integer node value, rejecting unsigned values that do not fit. */
ValueResult<std::int64_t> node_to_i64(const DecodedPropertyValue& document,
                                      std::uint32_t node_index);

/** Reads an unsigned integer node value. */
ValueResult<std::uint64_t> node_to_u64(const DecodedPropertyValue& document,
                                       std::uint32_t node_index);

/** Reads one byte from a UInt8 node. */
ValueResult<std::uint8_t> node_to_u8(const DecodedPropertyValue& document,
                                     std::uint32_t node_index);

/** Reads a package reference index from a reference node. */
ValueResult<std::int32_t> node_to_package_index(const DecodedPropertyValue& document,
                                                std::uint32_t node_index);

/** Reads a 16-byte native FGuid struct value from the exact node wire bytes. */
ValueResult<Guid> node_to_guid(const DecodedPropertyValue& document, std::uint32_t node_index);

/**
 * Materializes semantic display text from a decoded FText node.
 *
 * None-with-invariant-string and Base SourceString histories are materialized.
 * Other histories return unsupported_operation because their rendered display
 * text depends on formatting/table data outside the stored bytes.
 */
ValueResult<std::string> materialize_text_node(const DecodedPropertyValue& document,
                                               std::uint32_t text_node_index);

/** Decodes and materializes one standalone FText record from exact wire bytes. */
ValueResult<std::string> materialize_ftext_bytes(const Package& package,
                                                 std::span<const std::uint8_t> bytes,
                                                 bool swapped);

/** Decodes one standalone FText record into a full decoded value document. */
ValueResult<DecodedPropertyValue> decode_ftext_document(const Package& package,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool swapped);

} // namespace libuasset::blueprint_value

#pragma once

#include <span>
#include <string>
#include <string_view>

#include "libuasset/libuasset_values.h"
#include "package.h"
#include "property_values.h"

namespace libuasset::c_api_detail {
class StrictTaggedStructProof;
}
namespace libuasset::value_detail {

/** True when the error means the value is bounded but unsupported. */
bool is_unsupported_error(const Error& error) noexcept;

/** Converts a structural framing error into a malformed property error. */
Error normalize_value_error(Error error);

/** Shared recursive decoding state and bounded node/text storage. */
struct DecodeState {
    /** Source package used for names, versions and object resolution. */
    const Package& package;
    /** Stored version view from package. */
    VersionView versions;
    /** Bounded parsing limits. */
    const ParseLimits& limits;
    /** True when package words are byte-swapped. */
    bool byte_swapped;
    /** Accumulated snapshot output. */
    DecodedPropertyValue doc;
    /** Non-fatal decoding diagnostics. */
    Diagnostics diagnostics;
    /** Aggregate string payload bytes materialized. */
    std::size_t string_bytes = 0;
    /** Optional private write provenance; normal public decoding leaves it null. */
    c_api_detail::StrictTaggedStructProof* strict_struct_proof = nullptr;

    /**
     * Creates decoding state for one bounded value region.
     *
     * @param source Package supplying names and versions.
     * @param parse_limits Limits applied to nested strings/structures.
     */
    DecodeState(const Package& source, const ParseLimits& parse_limits);

    /**
     * Appends owned text to the document text pool.
     *
     * @param text Text bytes to copy.
     * @return Span or unsupported_operation when the text budget is reached.
     */
    ValueResult<ValueTextSpan> add_text(std::string_view text);

    /**
     * Appends owned text and records it as a node field.
     *
     * @return Empty Status or a budget error.
     */
    Status set_text(ValueTextSpan& slot, std::string_view text);

    /**
     * Creates a detached node; caller attaches it after successful decoding.
     *
     * @param parent Parent node index or LU_VALUE_NO_INDEX.
     * @param kind Public lu_value_kind value.
     * @param role Public lu_value_role value.
     * @param flags Public lu_value_node_flag bit mask.
     * @return New node index or budget error.
     */
    ValueResult<std::uint32_t> create_node(std::uint32_t parent, std::uint32_t kind,
                                           std::uint32_t role, std::uint32_t flags);

    /**
     * Links a completed child node into a parent's child list.
     *
     * @param parent Parent node index.
     * @param child Detached child node index.
     */
    void attach_child(std::uint32_t parent, std::uint32_t child);

    /**
     * Releases nodes and text appended after a mark.
     *
     * @param node_mark Saved node count.
     * @param text_mark Saved text pool byte count.
     */
    void rollback(std::size_t node_mark, std::size_t text_mark) noexcept;

    /**
     * Stores a node's rendered type descriptor text.
     */
    Status set_type_text(std::uint32_t node_index, std::string_view text);

    /**
     * Applies stored tag metadata (name, type, array index, GUID, flags).
     */
    Status apply_tag_metadata(std::uint32_t node_index, const TaggedPropertyTag& tag,
                              const PropertyTypeSpec& type, bool is_root);

    /**
     * Records a node's serialized value window.
     */
    void finish_value(std::uint32_t node_index, std::uint64_t offset, std::uint64_t size) noexcept;

    /**
     * Creates a malformed_property error at a source offset.
     */
    Error malformed(const char* message, std::uint64_t offset) const;

    /**
     * Creates an unsupported_operation error at a source offset.
     */
    Error unsupported(const char* message, std::uint64_t offset) const;
};

/** Builds the unified value type descriptor for a parsed property tag. */
ValueResult<PropertyTypeSpec> build_property_type_spec(const Package& package,
                                                       const TaggedPropertyTag& tag);

/** Renders a type descriptor as its parenthesized type expression. */
std::string render_property_type(const PropertyTypeSpec& type);

/** Decodes one bare value of a type descriptor from the current reader position. */
ValueResult<std::uint32_t> decode_typed_value(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset,
                                              const PropertyTypeSpec& type,
                                              std::uint32_t parent, std::uint32_t role,
                                              std::size_t depth, bool bare,
                                              const TaggedPropertyTag* source_tag);

/**
 * Decodes one tagged property field (or the root property) into a tree node.
 *
 * The field value window is an absolute range inside state.doc.value_bytes.
 * Unsupported bounded values are replaced by one UNKNOWN node preserving the
 * exact window; malformed known values propagate their error.
 */
ValueResult<std::uint32_t> decode_tagged_field(DecodeState& state, const TaggedPropertyTag& tag,
                                               const PropertyTypeSpec& type,
                                               std::uint64_t field_offset,
                                               std::uint64_t field_size, std::uint32_t parent,
                                               std::uint32_t role, bool is_root,
                                               std::size_t depth);

/** Decodes an FText value directly from the reader; defined in the text unit. */
ValueResult<std::uint32_t> decode_text_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role,
                                             std::size_t depth);

/** Decodes StructProperty bytes; defined in the struct unit. */
ValueResult<std::uint32_t> decode_struct_value(DecodeState& state, BinaryReader& reader,
                                               std::uint64_t base_offset,
                                               const PropertyTypeSpec& type,
                                               std::uint32_t parent, std::uint32_t role,
                                               std::size_t depth, bool bare,
                                               const TaggedPropertyTag* source_tag);

/** Decodes Array/Set/Map/Optional; defined in the container unit. */
ValueResult<std::uint32_t> decode_container_value(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset,
                                                  const PropertyTypeSpec& type,
                                                  std::uint32_t parent, std::uint32_t role,
                                                  std::size_t depth,
                                                  const TaggedPropertyTag* source_tag);

/** The ordinary canonical decoder with a private same-extent provenance observer. */
ValueResult<DecodedPropertyValue> decode_tagged_property_value_with_proof(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, c_api_detail::StrictTaggedStructProof& observer);

} // namespace libuasset::value_detail

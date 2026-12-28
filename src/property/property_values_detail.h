// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "package/package.h"
#include "property/property_values.h"
#include "schema/enum_schema.h"

namespace libuasset::property_detail {
class StrictTaggedStructProof;
}
namespace libuasset::value_detail {

/** Diagnostic limit token for decoded value node-budget failures. */
inline constexpr const char* GValueNodeLimitName = "max_value_nodes";
/** Independent physical recursion ceiling for decoded-value semantic validation. */
inline constexpr std::size_t GValueValidationPhysicalDepth = 256U;
/** Independent physical node-visit budget for one semantic validation traversal. */
inline constexpr std::size_t GValueValidationPhysicalNodes = 1U << 17;

/** Diagnostic section for property type descriptor validation and adaptation errors. */
inline constexpr const char* GDescriptorSection = "property-type-descriptor";
/** Maximum nesting depth accepted for one property type descriptor. */
inline constexpr std::size_t GMaxDescriptorDepth = 32U;
/** Maximum node count accepted for one property type descriptor tree. */
inline constexpr std::size_t GMaxDescriptorNodes = 4096U;
/** Maximum byte length accepted for one descriptor type name. */
inline constexpr std::size_t GMaxTypeNameBytes = 256U;
/** Maximum child count accepted for one property type descriptor node. */
inline constexpr std::uint32_t GMaxDescriptorChildren = 8U;

/**
 * Builds an invalid_argument error for a property type descriptor failure.
 *
 * @param message Diagnostic message to attach.
 * @return Error with the shared descriptor section.
 */
Error descriptor_error(const char* message);

/**
 * Scans a bounded descriptor type name without reading past its limit.
 *
 * @param text NUL-terminated type name, or null.
 * @param out Receives the name view when valid.
 * @return True when text is non-empty and NUL-terminated within the byte limit.
 */
bool bounded_descriptor_type_name(const char* text, std::string_view& out) noexcept;

/** Builds a tagged decoded-value node-budget unsupported-operation error. */
inline Error value_node_limit_error(const char* message, std::string section) {
    Error error = make_error(ErrorCategory::unsupported_operation, message, std::move(section));
    error.limit = GValueNodeLimitName;
    return error;
}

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
    /** Bounded parsing limits copied for the lifetime of this decode state. */
    ParseLimits limits;
    /** True when package words are byte-swapped. */
    bool byte_swapped;
    /** Accumulated snapshot output. */
    DecodedPropertyValue doc;
    /** Non-fatal decoding diagnostics. */
    Diagnostics diagnostics;
    /** Aggregate string payload bytes materialized. */
    std::size_t string_bytes = 0;
    /** Optional private write provenance; normal public decoding leaves it null. */
    property_detail::StrictTaggedStructProof* strict_struct_proof = nullptr;
    /** Optional caller enum schema resolver propagated to nested values. */
    EnumSchemaResolver enum_resolver;
    /** True when enum resolution failed with a schema error that must propagate. */
    bool enum_resolution_failed = false;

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
     * @param parent Parent node index or GValueNoIndex.
     * @param kind Private GValueKind value.
     * @param role Private GValueRole value.
     * @param flags Private GValueFlag bit mask.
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

/** One C-neutral caller-supplied property type descriptor node. */
struct ValueTypeDescriptor {
    /** Non-empty UTF-8 property type name. */
    std::string_view type_name;
    /** True when the type came from a legacy type tree. */
    bool legacy = false;
    /** Child descriptors in serialized type-tree order. */
    std::vector<ValueTypeDescriptor> children;
};

/**
 * Parses a C-neutral caller-supplied type descriptor into an internal type tree.
 *
 * Bounds depth, node count, child count and type-name length; invalid
 * descriptors return invalid_argument.
 */
ValueResult<PropertyTypeSpec>
parse_value_type_descriptor(const ValueTypeDescriptor& descriptor,
                            const ParseLimits& limits = ParseLimits{});

/** Extracts the struct name from a StructProperty type descriptor. */
bool struct_type_name(const PropertyTypeSpec& type, std::string& out);

/**
 * Records a StructProperty type descriptor's legacy GUID and modern GUID
 * child metadata on an existing decoded struct node.
 */
Status apply_struct_type_identity(DecodeState& state, std::uint32_t node_index,
                                  const PropertyTypeSpec& type);

/** Builds the unified value type descriptor for a parsed property tag. */
ValueResult<PropertyTypeSpec> build_property_type_spec(const Package& package,
                                                       const TaggedPropertyTag& tag);

/** Renders a type descriptor as its parenthesized type expression. */
std::string render_property_type(const PropertyTypeSpec& type);

/** Normalizes a structural error into a property-value diagnostic. */
Error value_error(Error error);

/** Builds a schema-unresolved property-value error. */
Error unresolved_error(const char* message, std::uint64_t offset);

/** Reads and validates one bare FName reference from the reader. */
ValueResult<NameRef> read_name_ref_checked(DecodeState& state, BinaryReader& reader);

/** Resolves and stores the spelling of a validated FName reference. */
Status assign_name_text(DecodeState& state, ValueTextSpan& slot, const NameRef& reference);

/** Reads a validated package index and stores its canonical path text. */
Status decode_package_reference(DecodeState& state, std::int32_t index, std::uint64_t offset,
                                DecodedValueNode& node, std::string& path_out);

/** Decodes a NameProperty value (eight-byte FName reference). */
ValueResult<std::uint32_t> decode_name_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset, std::uint32_t parent,
                                             std::uint32_t role);

/** Decodes one standard FString value. */
ValueResult<std::uint32_t> decode_fstring_value(DecodeState& state, BinaryReader& reader,
                                                std::uint64_t base_offset, std::uint32_t parent,
                                                std::uint32_t role);

/** Decodes a compact UTF-8 or ANSI string value. */
ValueResult<std::uint32_t> decode_compact_string_value(DecodeState& state, BinaryReader& reader,
                                                       std::uint64_t base_offset,
                                                       std::uint32_t node_kind,
                                                       std::uint32_t parent, std::uint32_t role);

/** Decodes a SoftObjectProperty / SoftClassProperty path storage value. */
ValueResult<std::uint32_t> decode_soft_path_value(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset,
                                                  std::uint32_t node_kind, std::uint32_t parent,
                                                  std::uint32_t role);

/** Decodes DelegateProperty or multicast delegate values. */
ValueResult<std::uint32_t> decode_delegate_value(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& type, std::uint32_t parent,
                                                 std::uint32_t role, std::size_t depth);

/** Decodes FieldPathProperty value bytes. */
ValueResult<std::uint32_t> decode_field_path_value(DecodeState& state, BinaryReader& reader,
                                                   std::uint64_t base_offset, std::uint32_t parent,
                                                   std::uint32_t role);

/** Decodes one plain or enum-backed ByteProperty value; defined in enum unit. */
ValueResult<std::uint32_t> decode_byte_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role);

/** Decodes one EnumProperty FName value; defined in enum unit. */
ValueResult<std::uint32_t> decode_enum_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role);

/** Validates an enum type-path type child; rejects empty and None names. */
Status validate_enum_type_path(const PropertyTypeSpec& path, std::uint64_t offset);

/** Returns true when type is an integral leaf property accepted beneath EnumProperty. */
bool is_enum_underlying_type(const PropertyTypeSpec& type) noexcept;

/** Declared integer storage width and signedness for a modern byte/enum descriptor. */
struct EnumUnderlyingStorage {
    /** Underlying storage width in bytes. */
    std::uint32_t width = 2U;
    /** True when the declared underlying type is unsigned. */
    bool is_unsigned = false;
};

/**
 * Extracts the declared underlying numeric storage for an enum or enum-backed
 * byte descriptor. Legacy EnumProperty tags do not carry an underlying type,
 * so they return an empty optional and resolve storage from the caller schema.
 */
ValueResult<std::optional<EnumUnderlyingStorage>>
enum_underlying_storage(const PropertyTypeSpec& type);

/** Decodes one bare value of a type descriptor from the current reader position. */
ValueResult<std::uint32_t> decode_typed_value(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset,
                                              const PropertyTypeSpec& type, std::uint32_t parent,
                                              std::uint32_t role, std::size_t depth, bool bare,
                                              const TaggedPropertyTag* source_tag);

/**
 * Emits non-fatal semantic diagnostics for duplicate map keys, duplicate set
 * elements and duplicate tagged-struct field identities in a decoded tree.
 * Arrays legitimately allow duplicate elements and are not flagged.
 */
void validate_decoded_value(DecodeState& state, std::uint32_t root_index);

/**
 * Decodes one tagged property field (or the root property) into a tree node.
 *
 * The field value window is an absolute range inside state.doc.value_bytes.
 * Unsupported bounded values are replaced by one UNKNOWN node preserving the
 * exact window; malformed known values propagate their error.
 */
ValueResult<std::uint32_t> decode_tagged_field(DecodeState& state, const TaggedPropertyTag& tag,
                                               const PropertyTypeSpec& type,
                                               std::uint64_t field_offset, std::uint64_t field_size,
                                               std::uint32_t parent, std::uint32_t role,
                                               bool is_root, std::size_t depth);

/** Decodes an FText value directly from the reader; defined in the text unit. */
ValueResult<std::uint32_t> decode_text_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type, std::uint32_t parent,
                                             std::uint32_t role, std::size_t depth);

/** Decodes StructProperty bytes; defined in the struct unit. */
ValueResult<std::uint32_t> decode_struct_value(DecodeState& state, BinaryReader& reader,
                                               std::uint64_t base_offset,
                                               const PropertyTypeSpec& type, std::uint32_t parent,
                                               std::uint32_t role, std::size_t depth, bool bare,
                                               const TaggedPropertyTag* source_tag);

/** Decodes OptionalProperty; defined in the optional unit. */
ValueResult<std::uint32_t> decode_optional_value(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& type, std::uint32_t parent,
                                                 std::uint32_t role, std::size_t depth);

/** Decodes Array/Set/Map/Optional; defined in the container unit. */
ValueResult<std::uint32_t>
decode_container_value(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                       const PropertyTypeSpec& type, std::uint32_t parent, std::uint32_t role,
                       std::size_t depth, const TaggedPropertyTag* source_tag);

/**
 * Converts an already decoded value tree from its stored type to a destination
 * type descriptor using documented load-time conversions.
 *
 * Conversion updates node kinds/values and appends owned text; exact wire bytes
 * are never changed. Lossy or normalized conversions append warning
 * diagnostics. Nodes whose stored type differs from the destination type are
 * marked with GValueFlagConverted. Unsupported conversions return
 * schema_unresolved/unsupported_operation without modifying the output snapshot
 * contract handled by the caller.
 */
Status convert_decoded_value(const Package& package, DecodedPropertyValue& document,
                             const PropertyTypeSpec& stored_type,
                             const PropertyTypeSpec& destination_type,
                             const EnumSchemaResolver& enum_resolver, Diagnostics& diagnostics);

/** The ordinary canonical decoder with a private same-extent provenance observer. */
ValueResult<DecodedPropertyValue> decode_tagged_property_value_with_proof(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, property_detail::StrictTaggedStructProof& observer);

} // namespace libuasset::value_detail

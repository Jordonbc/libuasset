// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "format/binary_io.h"
#include "schema/schema_list.h"

namespace libuasset {

/** Trailing field extras shape for one legacy pre-FProperties UProperty class. */
enum class LegacyPropertyExtras : std::uint8_t {
    /** No extras beyond the UProperty base. */
    none = 0U,
    /** One object reference (Enum/PropertyClass/InterfaceClass/Struct/Inner). */
    primary_ref,
    /** ContainsEnum: Enum reference then nested UnderlyingProp reference. */
    enum_ref_nested,
    /** BoolProperty BoolSize and NativeBool bytes. */
    bool_two_bytes,
    /** ClassProperty/SoftClassProperty PropertyClass then MetaClass references. */
    class_refs,
    /** MapProperty KeyProp then ValueProp references. */
    map_key_value,
};

/** One declared legacy UProperty subclass descriptor. */
struct LegacyPropertyClassSpec {
    /** Object class name without the package path (for example UIntProperty). */
    std::string_view class_name;
    /** Canonical property type name used for the synthesized schema node. */
    std::string_view descriptor_name;
    /** Best matching modern schema property kind, or GSchemaPropertyUnknown. */
    SchemaPropertyKind property_kind;
    /** Extras wire shape after the UProperty base. */
    LegacyPropertyExtras extras;
    /** True for UEnumProperty, gated on FCoreObjectVersion::EnumProperties. */
    bool enum_property;
};

/** Legacy UProperty base fields shared by every declared subclass. */
struct LegacyPropertyBaseInfo {
    /** True when UField::Next was serialized (FFrameworkObjectVersion < 29). */
    bool has_next = false;
    /** UField::Next package index when has_next is true. */
    std::int32_t next = 0;
    /** Static array dimension count. */
    std::int32_t array_dim = 1;
    /** PropertyFlags raw value. */
    std::uint64_t property_flags = 0U;
    /** RepNotifyFunc name reference. */
    NameRef rep_notify_func{};
    /** True when BlueprintReplicationCondition byte was present on load. */
    bool has_blueprint_condition = false;
    /** BlueprintReplicationCondition byte value. */
    std::uint8_t blueprint_replication_condition = 0U;
};

/** One referenced legacy UProperty export with its schema child role. */
struct LegacyPropertyChildRef {
    /** Schema node role (inner/key/value/underlying). */
    std::uint32_t role = 0U;
    /** Raw package index referencing the child UProperty export. */
    std::int32_t package_index = 0;
};

/**
 * Looks up one declared legacy UProperty class by its exact class name.
 *
 * @param class_name Object class name (for example "UIntProperty").
 * @return Descriptor or nullptr for undeclared/removed legacy classes.
 */
const LegacyPropertyClassSpec* legacy_property_class_by_name(std::string_view class_name) noexcept;

/**
 * Returns true when the package predates FCoreObjectVersion::FProperties.
 */
bool legacy_property_schema_gate(const Package& package) noexcept;

/**
 * Returns true when UField::Next and single-reference Children framing apply.
 */
bool legacy_u_field_next_gate(const Package& package) noexcept;

/**
 * Returns true when FReleaseObjectVersion reaches PropertiesSerializeRepCondition.
 */
bool legacy_property_rep_condition_gate(const Package& package) noexcept;

/**
 * Decodes one legacy UProperty native body after the UObject base/marker.
 *
 * Reads the shared UField/UProperty base, validates gates and type extras, and
 * returns the synthesized field node plus raw child property references. The
 * caller owns recursion into referenced UProperty exports. The returned node's
 * type_name references an existing name-table entry when the descriptor name is
 * present; legacy class identity is retained separately on the node record.
 *
 * @param package Loaded package supplying versions, names and bounds.
 * @param reader Package byte-order reader positioned at the UProperty body.
 * @param spec Declared legacy property class descriptor.
 * @param base Receives decoded shared base fields.
 * @param field Receives synthesized schema field node metadata.
 * @param children Receives non-null referenced child property refs in schema order.
 * @return Empty Status or a malformed/gate Error.
 */
Status decode_legacy_property_body(const Package& package, BinaryReader& reader,
                                   const LegacyPropertyClassSpec& spec,
                                   LegacyPropertyBaseInfo& base, SchemaNodeRecord& field,
                                   std::vector<LegacyPropertyChildRef>& children);

/**
 * Encodes one legacy UProperty native body from a synthesized schema field node.
 *
 * The package versions select whether UField::Next is emitted. On save the
 * BlueprintReplicationCondition byte is always emitted per specification;
 * loaded packages that predate the gate preserve their decoded byte when it is
 * present. Nested child references are taken from the node's primary/secondary
 * object reference fields as selected by the legacy extras shape.
 *
 * @param package Loaded package supplying versions, names and bounds.
 * @param writer Package byte-order writer receiving the body bytes.
 * @param field Synthesized schema field node.
 * @param base Shared legacy UProperty base fields.
 * @param spec Declared legacy property class descriptor.
 * @return Empty Status or an invalid/malformed Error.
 */
Status encode_legacy_property_body(const Package& package, BinaryWriter& writer,
                                   const SchemaNodeRecord& field,
                                   const LegacyPropertyBaseInfo& base,
                                   const LegacyPropertyClassSpec& spec);

/**
 * Finds an existing name-table entry with the exact UTF-8 text.
 *
 * @param package Package supplying the name table.
 * @param text Exact name text.
 * @return Name reference with number zero, or a zero reference when absent.
 */
NameRef find_legacy_schema_name(const Package& package, std::string_view text) noexcept;

} // namespace libuasset

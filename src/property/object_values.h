// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace libuasset {

/** One top-level reflected property in an authoritative object stream. */
struct ObjectPropertyEntry {
    /** Zero-based non-terminating tag ordinal in the parsed stream. */
    std::uint32_t ordinal = 0;
    /** Resolved semantic property name, including any FName number suffix. */
    std::string name_text;
    /** Resolved root property type name. */
    std::string root_type_text;
    /** Effective static array index; zero when ArrayIndex was not serialized. */
    std::int32_t array_index = 0;
    /** True when the authoritative tag formally carried an ArrayIndex field. */
    bool has_array_index = false;
};

/** Owned snapshot of one export's authoritative object property frame. */
struct ObjectPropertySnapshot {
    /**
     * Authoritative frame and retained parsed root stream. Authoritative wire
     * metadata remains in frame.parsed.properties; frame.parsed.raw retains the
     * exact framed stream bytes used for value decoding.
     */
    ObjectPropertyFrameRead frame;
    /** Non-terminating properties in deterministic wire order. */
    std::vector<ObjectPropertyEntry> entries;
    /** Originating package object identity captured when the snapshot was read. */
    const Package* package_identity = nullptr;
    /** Digest of package metadata that controls wire/name interpretation. */
    std::uint64_t interpretation_digest = 0U;
    /** Optional caller mutation-context identity captured at snapshot read. */
    std::uint64_t mutation_context_digest = 0U;
};

/** Deterministic named lookup outcome, distinguishing absence from ambiguity. */
enum class ObjectPropertyLookupState : std::uint8_t { absent = 0, found = 1, ambiguous = 2 };

/** Result of one deterministic named lookup. */
struct ObjectPropertyLookupResult {
    /** Lookup outcome. */
    ObjectPropertyLookupState state = ObjectPropertyLookupState::absent;
    /** First matching ordinal in wire order when any entry matched. */
    std::uint32_t ordinal = 0;
    /** Number of entries matching the requested name and optional array index. */
    std::uint32_t match_count = 0;
};

/** Private semantic category of one decoded value node independent of public ABI enums. */
enum class DecodedValueCategory : std::uint8_t {
    none = 0,
    boolean,
    integer,
    unsigned_integer,
    floating_point,
    string,
    name,
    enum_value,
    text,
    reference,
    delegate,
    field_path,
    structure,
    array,
    set,
    map,
    map_entry,
    optional,
    byte_array,
    unknown,
};

/** Private decoded node classification and exact scalar payload for C ABI adapters. */
struct DecodedValueClassification {
    /** Semantic category used by public value adapters. */
    DecodedValueCategory category = DecodedValueCategory::unknown;
    /** True when the node exposes resolved name text (name, enum or delegate kinds). */
    bool has_name_text = false;
    /** True for a true boolean node; false for false or non-boolean nodes. */
    bool boolean = false;
    /** Widened signed value for signed integer nodes; zero otherwise. */
    std::int64_t signed_integer = 0;
    /** Widened unsigned value for unsigned integer nodes; zero otherwise. */
    std::uint64_t unsigned_integer = 0;
    /** Floating-point value for float or double nodes; zero otherwise. */
    double floating_point = 0.0;
};

/**
 * Classifies one decoded node using private value kind constants without
 * exposing public advanced value vocabulary to simple adapters.
 */
DecodedValueClassification classify_decoded_value(const DecodedValueNode& node) noexcept;

/**
 * Builds the private object property snapshot from one authoritative
 * read_export_property_frame call.
 *
 * The snapshot retains the exact framed stream bytes; authoritative wire
 * metadata remains in frame.parsed.properties. Names are resolved through the
 * package name table and effective static array indices normalize an omitted
 * ArrayIndex to zero. No property value is decoded here.
 *
 * Precondition: package must not be mutated between snapshot construction and
 * lookup or value decoding. The retained stream bytes and cached semantic names
 * remain valid, but decode_tagged_property_value* still reads package names,
 * versions, custom versions and object tables for type and reference
 * interpretation; any such mutation invalidates this snapshot.
 */
ValueResult<ObjectPropertySnapshot>
read_object_property_snapshot(const Package& package, std::uint32_t export_index,
                              std::uint64_t mutation_context_digest = 0U);

/**
 * Finds properties by exact resolved semantic name and optional static array
 * index in deterministic wire order.
 *
 * With no index, every entry with the name matches; multiple matches yield
 * ambiguous. With an index, entries must also have that effective array index.
 * Returns absent with a zero match count when nothing matches.
 */
ObjectPropertyLookupResult
find_object_property_by_name(const ObjectPropertySnapshot& snapshot, std::string_view resolved_name,
                             std::optional<std::int32_t> static_array_index = std::nullopt);

/**
 * Decodes one selected property value from the snapshot's retained parsed-stream
 * bytes using the existing property-value decoder without reparsing the tagged
 * stream or reading the live export payload. Precondition: package context was
 * not mutated after snapshot construction.
 */
ValueResult<DecodedPropertyValue>
decode_object_property_value(const Package& package, const ObjectPropertySnapshot& snapshot,
                             std::uint32_t ordinal, const ParseLimits& limits);

/**
 * Decodes one selected property value from the snapshot's retained parsed-stream
 * bytes with an optional caller enum schema resolver, without reparsing the
 * tagged stream or reading the live export payload. Precondition: package
 * context was not mutated after snapshot construction.
 */
ValueResult<DecodedPropertyValue> decode_object_property_value_with_resolver(
    const Package& package, const ObjectPropertySnapshot& snapshot, std::uint32_t ordinal,
    const ParseLimits& limits, const EnumSchemaResolver& resolver);

} // namespace libuasset

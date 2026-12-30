// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/object_values.h"
#include "property/tagged_stream_writer.h"
#include "schema/enum_schema.h"
#include "schema/immutable_struct_schema.h"

namespace libuasset {

/** One semantic path step inside a property value tree. */
struct PropertyPathSegment {
    /** Semantic location kind of one path step. */
    enum class Kind : std::uint8_t {
        /** Tagged property or tagged struct field name with optional static array index. */
        field = 0U,
        /** Array element or map entry position. */
        container_element = 1U,
        /** Map entry key of the addressed entry. */
        map_key = 2U,
        /** Map entry value of the addressed entry. */
        map_value = 3U,
        /** Present value of an Optional property. */
        optional_value = 4U,
    };

    /** Location kind of this step. */
    Kind kind = Kind::field;
    /** Resolved property or field name for a field step. */
    std::string name;
    /** Static array index of a tagged field; defaults to zero when omitted. */
    std::int32_t array_index = 0;
    /** Container position for element, map key, map value or option value steps. */
    std::uint32_t index = 0;
    /** Resolved FName number for the field; zero for an unsuffixed name. */
    std::int32_t name_number = 0;
    /** Exact property GUID selector when a field name/index pair is ambiguous. */
    std::optional<Guid> property_guid;
};

/** Path from the root property entry through nested structs and containers. */
using PropertyPath = std::vector<PropertyPathSegment>;

/** Semantic value kinds accepted by mutation values. */
enum class PropertyMutationValueKind : std::uint8_t {
    boolean = 0,
    signed_integer,
    unsigned_integer,
    floating_point,
    /** Standard FString (StrProperty). */
    string,
    /** UTF-8 compact string (Utf8StrProperty). */
    utf8_string,
    /** ANSI compact string (AnsiStrProperty). */
    ansi_string,
    /** Existing FName resolved by text (plain byte FName/NameProperty). */
    name,
    /** Enum entry FName resolved by text (enum-backed ByteProperty/EnumProperty). */
    enum_name,
    /** Object/Class/Interface/Weak/Lazy reference resolved by canonical path or null. */
    reference,
    /** SoftObject/SoftClass path resolved through the package table or inline path. */
    soft_reference,
    /** TextProperty value encoded as Base history with a single source string. */
    text,
    /** TextProperty value encoded as None history with a source string. */
    text_none,
    /** TextProperty value encoded as a StringTableEntry history. */
    text_string_table,
    /** Payload-free delegate bound through the package path and function name text. */
    delegate_function,
    /** Unbound delegate value. */
    delegate_unbound,
    /** FieldPathProperty value; path segments separated by '.'. */
    field_path,
    /** Exact validated bare value bytes (structs, containers or leaves). */
    raw_bytes,
};

/** Semantic replacement/insertion value independent of a specific value node index. */
struct PropertyMutationValue {
    PropertyMutationValueKind kind = PropertyMutationValueKind::boolean;
    bool boolean = false;
    std::int64_t signed_integer = 0;
    std::uint64_t unsigned_integer = 0;
    float float_bits = 0.0F;
    double floating_point = 0.0;
    /** UTF-8 text or canonical reference path. */
    std::string text;
    /** String-table id and key text companions for text_string_table values. */
    std::string text_table_name;
    std::string text_table_key;
    /** True when a reference value requests the null package index. */
    bool reference_is_null = false;
    /**
     * Optional explicit FieldPath owner package index for retargeting.
     * Zero with field_path_has_owner requests a null owner; absent preserves
     * the previously stored owner when only path segments change.
     */
    std::int32_t field_path_owner = 0;
    /** True when field_path_owner must replace the previously stored owner. */
    bool field_path_has_owner = false;
    /** Exact validated bare value bytes for raw_bytes values. */
    std::vector<std::uint8_t> bytes;
    /** Standard map insertion pair: key and value are independently built. */
    std::shared_ptr<PropertyMutationValue> map_key;
    std::shared_ptr<PropertyMutationValue> map_value;
};

/** Mutation operation applied to the addressed path. */
enum class PropertyEditOperation : std::uint8_t {
    /** Replace an existing leaf/struct/container value. */
    replace = 0,
    /** Insert a new tagged field or container element at the addressed location. */
    insert = 1,
    /** Remove an existing tagged field or container element. */
    remove = 2,
    /** Transition an Optional property to present with the supplied value. */
    optional_set = 3,
    /** Transition an Optional property to absent. */
    optional_unset = 4,
};

/** One semantic mutation request addressed by a property path. */
struct PropertyMutation {
    /** Root property-field path, then nested struct fields, container locations and values. */
    PropertyPath path;
    /** Mutation operation applied at the end of the path. */
    PropertyEditOperation operation = PropertyEditOperation::replace;
    /** Replacement/inserted semantic value when the operation needs one. */
    PropertyMutationValue value;
    /** Tag descriptor used when inserting a new tagged property or struct field. */
    std::optional<PropertyTagDescriptor> field_descriptor;
    /** Optional caller enum schema resolver used to prove enum entry membership. */
    EnumSchemaResolver enum_resolver;
    /** Optional caller immutable struct field schema for schema-backed struct edits. */
    std::shared_ptr<const std::vector<immutable_struct::FieldSchema>> immutable_fields;
    /** Exact struct identity the immutable schema applies to; empty means refuse. */
    std::string immutable_struct_name;
};

/**
 * Edits one parsed tagged property stream with a semantic path and value.
 *
 * The input bytes are a complete tagged stream (including its None terminator).
 * Unaddressed entries copy verbatim. Nested tagged struct fields, container
 * paths and fixed-shape native struct fields are resolved semantically by
 * resolved field name and static array index; duplicates fail as ambiguous.
 * Structural container edits on override-record values are refused.
 *
 * @param package Package supplying names, versions, byte order and tables.
 * @param stream Complete tagged stream bytes.
 * @param path Semantic property path.
 * @param mutation Mutation operation and semantic value.
 * @return Rebuilt complete stream bytes or an error.
 */
ValueResult<std::vector<std::uint8_t>>
edit_tagged_stream_with_path(const Package& package, std::span<const std::uint8_t> stream,
                             const PropertyPath& path, const PropertyMutation& mutation);

/**
 * Applies one semantic path-addressed mutation to a snapshot-bound object
 * property stream and atomically publishes it on the live package.
 *
 * The package stream is re-read and compared against the retained snapshot;
 * stale snapshots, ambiguous targets, unsupported/opaque layouts and failed
 * writer preflight leave the package unchanged. Same-size edits keep the
 * script bounds; variable-length edits require the export to be a proved
 * offset-independent ordinary UObject and update the authoritative script end.
 *
 * @param package Live package to mutate.
 * @param snapshot Retained object property snapshot from this package.
 * @param mutation Semantic path, operation and value.
 * @return Empty Status or an error leaving the package unchanged.
 */
Status mutate_object_property(Package& package, const ObjectPropertySnapshot& snapshot,
                              const PropertyMutation& mutation);

} // namespace libuasset

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "core/error.h"
#include "package/package.h"

namespace libuasset::blueprint_variable {

/** One decoded FBPVariableDescription metadata entry. */
struct MetadataEntry {
    /** Stored key FName reference. */
    NameRef key_ref{};
    /** Resolved key text. */
    std::string key_text;
    /** Decoded string value. */
    std::string value;
};

/** Decoded FBPVariableDescription fields. */
struct DecodedVariable {
    /** Exact nested tagged stream bytes. */
    std::vector<std::uint8_t> raw;
    /** VarName FName reference. */
    NameRef var_name_ref{};
    /** Resolved VarName text. */
    std::string var_name_text;
    /** VarGuid value. */
    Guid var_guid{};
    /** Decoded VarType pin record. */
    DecodedBlueprintPinType var_type;
    /** FriendlyName text. */
    std::string friendly_name;
    /** Materialized Category display text. */
    std::string category_text;
    /** PropertyFlags bits. */
    std::uint64_t property_flags = 0U;
    /** RepNotifyFunc reference. */
    NameRef rep_notify_ref{};
    /** Resolved RepNotifyFunc text. */
    std::string rep_notify_text;
    /** Numeric ReplicationCondition byte. */
    std::uint8_t replication_condition = 0U;
    /** ReplicationCondition enum/name reference. */
    NameRef replication_condition_ref{};
    /** Resolved ReplicationCondition enum text. */
    std::string replication_condition_text;
    /** DefaultValue text. */
    std::string default_value;
    /** Metadata entries in wire order. */
    std::vector<MetadataEntry> metadata;
    /** Number of unmatched/unknown nested tags. */
    std::uint32_t unknown_property_count = 0U;
    /** Presence flags. */
    bool has_var_name = false;
    bool has_var_guid = false;
    bool has_var_type = false;
    bool has_friendly_name = false;
    bool has_category = false;
    bool has_category_text = false;
    bool has_property_flags = false;
    bool has_rep_notify = false;
    bool has_replication_condition = false;
    bool has_replication_condition_name = false;
    bool has_default_value = false;
};

/**
 * Decodes one FBPVariableDescription from its nested tagged struct stream.
 *
 * @param package Package supplying names and versions.
 * @param data Struct value bytes.
 * @param format Blueprint format snapshot (byte order and pin-type gates).
 * @param out_consumed Receives exact consumed struct bytes.
 * @return Decoded variable or malformed_property/unsupported_operation Error.
 */
ValueResult<DecodedVariable> decode_variable(const Package& package,
                                             std::span<const std::uint8_t> data,
                                             const BlueprintFormat& format,
                                             std::size_t& out_consumed);

} // namespace libuasset::blueprint_variable

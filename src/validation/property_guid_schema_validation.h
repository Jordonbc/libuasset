// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

struct DecodedPropertyValue;

/** Normalizes a Blueprint property name for schema map comparisons. */
std::string fold_property_field_name(std::string_view text);

/** Returns canonical little-endian serialized bytes of an FGuid. */
std::array<std::uint8_t, 16U> serialized_guid_bytes(const Guid& guid) noexcept;

/** Observed PropertyGuid tag awaiting schema-scoped conflict analysis. */
struct PropertyGuidObservation {
    /** Authoritative owning generated-class export index, when known. */
    std::optional<std::size_t> owner_class;
    /** Canonical serialized bytes of the observed GUID. */
    std::array<std::uint8_t, 16U> guid_key{};
    /** Folded stored property name text. */
    std::string field_key;
    /** Stored property name text. */
    std::string name_text;
    /** Export-local property path. */
    std::string path;
    /** Wire offset of the observing tag. */
    std::uint64_t offset = 0U;
};

/** Authoritative PropertyGuids schema evidence for one owning class export. */
struct PropertySchemaEvidence {
    /** Folded schema property name to schema GUID bytes. */
    std::map<std::string, std::array<std::uint8_t, 16U>> name_to_guid;
    /** Schema GUID bytes to folded canonical schema property name. */
    std::map<std::array<std::uint8_t, 16U>, std::string> guid_to_name;
};

/**
 * Resolves the owning local generated-class export index for one export.
 *
 * Generated-class exports own themselves; other exports resolve a positive
 * local class_index to a local generated-class export after verifying that
 * export's object class through blueprint object classification.
 *
 * @param package Package whose export table is inspected.
 * @param export_index Export index being classified.
 * @return Owning generated-class export index, or empty when none applies.
 */
std::optional<std::size_t> generated_class_schema_owner(const Package& package,
                                                        std::size_t export_index);

/**
 * Decodes authoritative PropertyGuids map entries for one owning class.
 *
 * Validates the map itself for conflicting name->GUID or GUID->name mappings
 * through the shared validation policy without silently collapsing conflicts.
 *
 * @param package Package receiving diagnostics or strict errors.
 * @param mode Validation policy.
 * @param tag_path Export-local path of the PropertyGuids map tag.
 * @param tag_offset Wire offset of the PropertyGuids map tag.
 * @param decoded Decoded MapProperty value of the PropertyGuids tag.
 * @param out_schema Receives first-seen name/GUID mappings.
 * @return Empty Status, or strict rejection Error.
 */
Status collect_property_schema_map(Package& package, ValidationMode mode,
                                   const std::string& tag_path, std::uint64_t tag_offset,
                                   const DecodedPropertyValue& decoded,
                                   PropertySchemaEvidence& out_schema);

/**
 * Validates GUID observations against their owning class schemas only.
 *
 * Observations without an owner or schema entry are not treated as proven
 * collisions. Renamed tags resolve through the owning class map, while
 * conflicting same-schema identities or schema GUID mismatches are reported.
 *
 * @param package Package receiving diagnostics or strict errors.
 * @param mode Validation policy.
 * @param schemas Authoritative schema maps keyed by owning class export index.
 * @param observations Observed PropertyGuid tags with owning class keys.
 * @return Empty Status, or strict rejection Error.
 */
Status
validate_property_guid_observations(Package& package, ValidationMode mode,
                                    const std::map<std::size_t, PropertySchemaEvidence>& schemas,
                                    const std::vector<PropertyGuidObservation>& observations);

} // namespace libuasset

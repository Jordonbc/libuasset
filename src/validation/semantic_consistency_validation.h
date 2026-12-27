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

/**
 * Appends semantic warnings for parsed editor metadata and asset-registry
 * cross-consistency.
 *
 * This read-side validation covers stale present/empty offsets, count
 * mismatches, duplicate metadata/registry/searchable/thumbnail entries,
 * unresolved metadata object paths (for example editor data left behind after
 * object removal), and registry dependency bitset count consistency. It never
 * rewrites package bytes and never promotes these stale-editor warnings to
 * structural rejection. Existing diagnostics in the package are not modified.
 *
 * @param package Parsed package to inspect.
 * @param diagnostics Destination receiving warning diagnostics; appended in
 *        deterministic package order.
 */
void validate_editor_metadata_consistency(const Package& package, Diagnostics& diagnostics);

/**
 * Reports whether a diagnostic section belongs to semantic/schema validation.
 *
 * Semantic sections are those whose warnings are eligible for strict
 * escalation or suppression under the validation policy: property value and
 * conversion diagnostics, object graph annotations, editor metadata and
 * registry cross-consistency, and soft dependency findings. Structural and
 * compatibility sections are excluded so their policy stays unchanged.
 *
 * @param section Logical diagnostic section name.
 * @return True when the section is semantic/schema scope.
 */
bool is_semantic_validation_section(std::string_view section) noexcept;

/**
 * Converts a semantic warning diagnostic into its strict-mode error form.
 *
 * Preserves the original message, section, offset, path and limit, sets
 * severity to error and guarantees no_output. Missing category, path and limit
 * values are filled with deterministic strict-validation defaults based on the
 * section.
 *
 * @param diagnostic Semantic warning diagnostic to escalate.
 * @return Escalated error-severity diagnostic with no_output set.
 */
Diagnostic escalate_semantic_diagnostic(const Diagnostic& diagnostic);

/**
 * Builds a structured Error from a semantic warning diagnostic for load-time
 * strict rejection.
 *
 * @param diagnostic Semantic warning diagnostic to convert.
 * @return Error carrying the escalated diagnostic fields and no_output=true.
 */
Error error_from_semantic_diagnostic(const Diagnostic& diagnostic);

/**
 * Reports whether a diagnostic is a warning in semantic/schema scope.
 *
 * @param diagnostic Diagnostic to classify.
 * @return True when severity is warning and section is semantic/schema scope.
 */
bool is_semantic_warning(const Diagnostic& diagnostic) noexcept;

/**
 * Applies the shared semantic validation policy to one diagnostic.
 *
 * Strict mode escalates semantic warnings to error diagnostics; suppress mode
 * drops semantic warnings; structural/compatibility diagnostics and all
 * non-warning diagnostics pass through unchanged.
 *
 * @param diagnostic Source diagnostic.
 * @param mode Validation policy to apply.
 * @return Policy-adjusted diagnostic, or empty when suppressed.
 */
std::optional<Diagnostic> apply_semantic_validation_policy(const Diagnostic& diagnostic,
                                                           ValidationMode mode);

/**
 * Retains one semantic warning finding according to the validation policy.
 *
 * Strict mode returns a structured no_output Error. Lenient mode publishes the
 * warning in package.diagnostics. Suppress mode retains the warning in
 * package.suppressed_diagnostics so later lenient or strict reports can still
 * observe it while public package diagnostic accessors stay filtered.
 *
 * @param package Package receiving the finding.
 * @param mode Validation policy to apply.
 * @param diagnostic Semantic warning diagnostic to retain.
 * @return Empty Status in lenient/suppress modes, or strict rejection Error.
 */
Status retain_semantic_warning(Package& package, ValidationMode mode, Diagnostic diagnostic);

/**
 * Moves published semantic warning diagnostics into package.suppressed_diagnostics.
 *
 * Called after opening in suppress mode to hide semantic warnings from public
 * package diagnostic accessors while preserving them for later validation
 * reports.
 *
 * @param package Package whose semantic warnings are hidden from publication.
 */
void suppress_published_semantic_warnings(Package& package);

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

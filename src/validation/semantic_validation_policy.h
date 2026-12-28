// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <optional>
#include <string_view>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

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

} // namespace libuasset

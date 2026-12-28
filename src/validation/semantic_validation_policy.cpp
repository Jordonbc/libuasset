// SPDX-License-Identifier: MPL-2.0

#include "validation/semantic_validation_policy.h"

#include <string>
#include <utility>
#include <vector>

namespace libuasset {

bool is_semantic_validation_section(std::string_view section) noexcept {
    return section == "property-values" || section == "property-convert" ||
           section == "object-graph" || section == "package-metadata" ||
           section == "asset-registry" || section == "gatherable-text" ||
           section == "searchable-names" || section == "thumbnails" ||
           section == "semantic-consistency" || section == "soft-dependencies";
}

Diagnostic escalate_semantic_diagnostic(const Diagnostic& diagnostic) {
    Diagnostic escalated = diagnostic;
    escalated.severity = Severity::error;
    escalated.no_output = true;
    if (escalated.category == ErrorCategory::none) {
        if (escalated.section == "property-values" || escalated.section == "property-convert") {
            escalated.category = ErrorCategory::malformed_property;
        } else if (escalated.section == "soft-dependencies") {
            escalated.category = ErrorCategory::schema_unresolved;
        } else {
            escalated.category = ErrorCategory::malformed_structure;
        }
    }
    if (escalated.limit.empty()) {
        escalated.limit = "strict-semantic";
    }
    if (escalated.path.empty()) {
        escalated.path = escalated.section;
    }
    return escalated;
}

Error error_from_semantic_diagnostic(const Diagnostic& diagnostic) {
    const Diagnostic escalated = escalate_semantic_diagnostic(diagnostic);
    Error error;
    error.category = escalated.category;
    error.message = escalated.message;
    error.section = escalated.section;
    error.offset = escalated.offset;
    error.has_offset = escalated.has_offset;
    error.path = escalated.path;
    error.limit = escalated.limit;
    error.no_output = true;
    return error;
}

bool is_semantic_warning(const Diagnostic& diagnostic) noexcept {
    return diagnostic.severity == Severity::warning &&
           is_semantic_validation_section(diagnostic.section);
}

std::optional<Diagnostic> apply_semantic_validation_policy(const Diagnostic& diagnostic,
                                                           ValidationMode mode) {
    if (!is_semantic_warning(diagnostic)) {
        return diagnostic;
    }
    if (mode == ValidationMode::suppress_warnings) {
        return std::nullopt;
    }
    if (mode == ValidationMode::strict) {
        return escalate_semantic_diagnostic(diagnostic);
    }
    return diagnostic;
}

Status retain_semantic_warning(Package& package, ValidationMode mode, Diagnostic diagnostic) {
    if (mode == ValidationMode::strict) {
        return std::unexpected(error_from_semantic_diagnostic(diagnostic));
    }
    Diagnostics& destination = mode == ValidationMode::suppress_warnings
                                   ? package.suppressed_diagnostics
                                   : package.diagnostics;
    destination.items().push_back(std::move(diagnostic));
    return {};
}

void suppress_published_semantic_warnings(Package& package) {
    std::vector<Diagnostic> published;
    std::vector<Diagnostic>& source = package.diagnostics.items();
    published.reserve(source.size());
    for (Diagnostic& diagnostic : source) {
        if (is_semantic_warning(diagnostic)) {
            package.suppressed_diagnostics.items().push_back(std::move(diagnostic));
        } else {
            published.push_back(std::move(diagnostic));
        }
    }
    source = std::move(published);
}

} // namespace libuasset

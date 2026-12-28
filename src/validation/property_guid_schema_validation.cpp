// SPDX-License-Identifier: MPL-2.0

#include "validation/property_guid_schema_validation.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "blueprint/blueprint_object_constants.h"
#include "blueprint/blueprint_reflected.h"
#include "core/ascii_case.h"
#include "package/package.h"
#include "validation/semantic_validation_policy.h"

namespace libuasset {

namespace {

/** Records one property GUID semantic anomaly through the shared policy. */
Status record_guid_anomaly(Package& package, ValidationMode mode, std::string message,
                           std::uint64_t offset, std::string path, std::string limit) {
    Diagnostic diagnostic;
    diagnostic.severity = Severity::warning;
    diagnostic.category = ErrorCategory::malformed_property;
    diagnostic.message = std::move(message);
    diagnostic.section = "property-values";
    diagnostic.has_offset = true;
    diagnostic.offset = offset;
    diagnostic.path = std::move(path);
    diagnostic.limit = std::move(limit);
    return retain_semantic_warning(package, mode, std::move(diagnostic));
}

/** Reports whether an export's own class is a generated-class object kind. */
bool is_generated_class_export(const Package& package, std::size_t export_index) {
    if (export_index >= package.exports.size()) {
        return false;
    }
    const std::uint32_t kind = blueprint_reflected::classify_object_path(
        package, package.exports[export_index].class_index);
    return blueprint_reflected::object_kind::is_generated_class_kind(kind);
}

/** Resolved GUID-to-schema-field observation used for conflict detection. */
struct ResolvedGuidObservation {
    /** Folded canonical schema field identity, stored name and first path. */
    std::string field_key;
    std::string name_text;
    std::string path;
};

} // namespace

std::string fold_property_field_name(std::string_view text) {
    return ascii_lower_copy(text);
}

std::array<std::uint8_t, 16U> serialized_guid_bytes(const Guid& guid) noexcept {
    std::array<std::uint8_t, 16U> out{};
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (byte * 8U)) & 0xFFU);
        }
    }
    return out;
}

std::optional<std::size_t> generated_class_schema_owner(const Package& package,
                                                        std::size_t export_index) {
    if (is_generated_class_export(package, export_index)) {
        return export_index;
    }
    if (export_index >= package.exports.size()) {
        return std::nullopt;
    }
    const ExportEntry& entry = package.exports[export_index];
    if (entry.class_index <= 0) {
        return std::nullopt;
    }
    const std::size_t owner = static_cast<std::size_t>(entry.class_index - 1);
    if (owner < package.exports.size() && is_generated_class_export(package, owner)) {
        return owner;
    }
    return std::nullopt;
}

Status collect_property_schema_map(Package& package, ValidationMode mode,
                                   const std::string& tag_path, std::uint64_t tag_offset,
                                   const DecodedPropertyValue& decoded,
                                   PropertySchemaEvidence& out_schema) {
    std::vector<blueprint_reflected::GuidMapEntry> entries;
    if (!blueprint_reflected::extract_guid_map(decoded, entries)) {
        return {};
    }
    for (const blueprint_reflected::GuidMapEntry& entry : entries) {
        const std::string field_key = fold_property_field_name(entry.name_text);
        if (field_key.empty()) {
            continue;
        }
        const std::array<std::uint8_t, 16U> guid_key = serialized_guid_bytes(entry.guid);
        const std::map<std::string, std::array<std::uint8_t, 16U>>::const_iterator name_match =
            out_schema.name_to_guid.find(field_key);
        if (name_match != out_schema.name_to_guid.end() && !(name_match->second == guid_key)) {
            const Status status =
                record_guid_anomaly(package, mode,
                                    "Authoritative PropertyGuids map maps property '" +
                                        entry.name_text + "' to conflicting GUIDs",
                                    tag_offset, tag_path, "schema-name-guid-conflict");
            if (!status) {
                return status;
            }
        } else if (name_match == out_schema.name_to_guid.end()) {
            out_schema.name_to_guid.emplace(field_key, guid_key);
        }
        const std::map<std::array<std::uint8_t, 16U>, std::string>::const_iterator guid_match =
            out_schema.guid_to_name.find(guid_key);
        if (guid_match != out_schema.guid_to_name.end() && guid_match->second != field_key) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Authoritative PropertyGuids map maps one GUID to conflicting property names '" +
                    guid_match->second + "' and '" + field_key + "'",
                tag_offset, tag_path, "schema-guid-name-conflict");
            if (!status) {
                return status;
            }
        } else if (guid_match == out_schema.guid_to_name.end()) {
            out_schema.guid_to_name.emplace(guid_key, field_key);
        }
    }
    return {};
}

Status
validate_property_guid_observations(Package& package, ValidationMode mode,
                                    const std::map<std::size_t, PropertySchemaEvidence>& schemas,
                                    const std::vector<PropertyGuidObservation>& observations) {
    std::map<std::size_t, std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>>
        resolved_by_owner;
    for (const PropertyGuidObservation& observation : observations) {
        if (!observation.owner_class.has_value()) {
            continue;
        }
        const std::map<std::size_t, PropertySchemaEvidence>::const_iterator schema_iter =
            schemas.find(*observation.owner_class);
        if (schema_iter == schemas.end()) {
            continue;
        }
        const PropertySchemaEvidence& schema = schema_iter->second;
        bool has_identity = false;
        bool schema_guid_mismatch = false;
        std::string identity;
        // A matching schema GUID takes precedence over a renamed stored name so
        // a historical tag remains bound even when the old name was later reused.
        const std::map<std::array<std::uint8_t, 16U>, std::string>::const_iterator guid_match =
            schema.guid_to_name.find(observation.guid_key);
        if (guid_match != schema.guid_to_name.end()) {
            has_identity = true;
            identity = guid_match->second;
        } else {
            const std::map<std::string, std::array<std::uint8_t, 16U>>::const_iterator name_match =
                schema.name_to_guid.find(observation.field_key);
            if (name_match != schema.name_to_guid.end()) {
                has_identity = true;
                identity = observation.field_key;
                schema_guid_mismatch = !(name_match->second == observation.guid_key);
            }
        }
        if (!has_identity) {
            continue;
        }
        std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>& resolved =
            resolved_by_owner[*observation.owner_class];
        const std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>::const_iterator
            existing = resolved.find(observation.guid_key);
        if (existing == resolved.end()) {
            resolved.emplace(
                observation.guid_key,
                ResolvedGuidObservation{identity, observation.name_text, observation.path});
        } else if (existing->second.field_key != identity) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Duplicate property GUID preserved for property '" + observation.name_text +
                    "' with conflicting schema field identity (also used for property '" +
                    existing->second.name_text + "' at " + existing->second.path + ")",
                observation.offset, observation.path, "unique-property-guid");
            if (!status) {
                return status;
            }
        }
        if (schema_guid_mismatch) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Property GUID preserved for property '" + observation.name_text +
                    "' conflicts with the authoritative PropertyGuids schema mapping",
                observation.offset, observation.path, "schema-property-guid");
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

} // namespace libuasset

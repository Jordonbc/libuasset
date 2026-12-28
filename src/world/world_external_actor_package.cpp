// SPDX-License-Identifier: MPL-2.0

#include "world/world_external_actor_package.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package_sections.h"
#include "package/package_tables.h"
#include "world/class_ancestry.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_registry.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_validation_scan.h"

namespace libuasset {
namespace {

constexpr const char* GActorRootSegment = "__ExternalActors__";
constexpr const char* GObjectRootSegment = "__ExternalObjects__";

/** One classified package-local registry match record. */
struct RegistryMatchRecord {
    bool malformed = false;
    RegistryMetadataPairingReason pairing_reason = RegistryMetadataPairingReason::none;
    bool has_class_text = false;
    std::string class_text;
    std::string metadata_text;
};

/** Applies structured pairing blockers from one malformed tag classification. */
void add_pairing_blockers(ExternalActorDescriptorBlocker& blockers,
                          RegistryMetadataPairingReason reason) {
    switch (reason) {
    case RegistryMetadataPairingReason::duplicate_class_missing_metadata:
    case RegistryMetadataPairingReason::duplicate_metadata_missing_class:
        blockers |= ExternalActorDescriptorBlocker::duplicate_tags;
        blockers |= ExternalActorDescriptorBlocker::unpaired_tags;
        break;
    case RegistryMetadataPairingReason::duplicate_both:
    case RegistryMetadataPairingReason::duplicate_class:
    case RegistryMetadataPairingReason::duplicate_metadata:
        blockers |= ExternalActorDescriptorBlocker::duplicate_tags;
        break;
    case RegistryMetadataPairingReason::class_missing_metadata:
    case RegistryMetadataPairingReason::metadata_missing_class:
        blockers |= ExternalActorDescriptorBlocker::unpaired_tags;
        break;
    case RegistryMetadataPairingReason::none:
        break;
    }
}

/** Tags a fatal error with this domain's section when none is present. */
Error section_error(Error error) {
    if (error.section.empty()) {
        error.section = GWorldExternalActorSection;
    }
    return error;
}

/** Builds one fatal malformed-structure error for this domain. */
Error malformed_error(std::string message) {
    return make_error(ErrorCategory::malformed_structure, std::move(message),
                      GWorldExternalActorSection);
}

/** Classifies one package path into OFPA kind/scheme and path resolution state. */
void classify_package_path(const Package& package, ExternalActorPackageInspection& result,
                           bool& out_path_unresolved) {
    out_path_unresolved = false;
    result.package_name = local_package_path(package);
    if (result.package_name.empty()) {
        out_path_unresolved = true;
        return;
    }
    const ValueResult<OfpaPackagePathClassification> classified =
        classify_ofpa_package_path(result.package_name);
    if (classified) {
        result.path_kind = classified->kind;
        result.path_scheme = classified->scheme;
        result.has_path_scheme = classified->has_scheme;
        return;
    }
    const std::string_view path(result.package_name);
    const bool has_external_root = path.find(GActorRootSegment) != std::string_view::npos ||
                                   path.find(GObjectRootSegment) != std::string_view::npos;
    if (has_external_root) {
        out_path_unresolved = true;
    }
}

/** Scans every export through the ancestry engine for Actor compatibility. */
Status scan_exports(const Package& package, const void* local_handle,
                    const uasset_external_schema_context* context,
                    ExternalActorPackageInspection& result) {
    const std::vector<ExportEntry>& entries = package.exports.entries();
    if (entries.size() > static_cast<std::size_t>(UINT32_MAX)) {
        return std::unexpected(malformed_error("Export table count exceeds output bounds"));
    }
    result.export_count = static_cast<std::uint32_t>(entries.size());
    std::uint32_t single_actor_index = GWorldNoExport;
    for (std::uint32_t export_index = 0U; export_index < result.export_count; ++export_index) {
        const ClassAncestryResult resolved = resolve_export_instance_class_ancestry(
            package, local_handle, export_index, GWorldActorClassPath, context);
        if (resolved.error.category != ErrorCategory::none) {
            return std::unexpected(section_error(resolved.error));
        }
        switch (resolved.state) {
        case ClassAncestryState::confirmed_compatible:
            ++result.proved_actor_count;
            single_actor_index = export_index;
            break;
        case ClassAncestryState::confirmed_incompatible:
            ++result.proved_non_actor_count;
            break;
        case ClassAncestryState::unresolved:
        case ClassAncestryState::unsupported: {
            ExternalActorCandidate candidate;
            candidate.export_index = export_index;
            candidate.ancestry_state = resolved.state;
            candidate.ancestry_reason = resolved.reason;
            result.unresolved_candidates.push_back(candidate);
            ++result.unresolved_candidate_count;
            if (resolved.state == ClassAncestryState::unsupported) {
                ++result.unsupported_candidate_count;
            }
            break;
        }
        }
    }
    if (result.proved_actor_count == 1U && single_actor_index != GWorldNoExport) {
        result.unique_actor_export_index = single_actor_index;
    }
    return {};
}

/** Derives package classification from path kind and export ancestry counts. */
void classify_package_state(bool path_unresolved, ExternalActorPackageInspection& result) {
    if (path_unresolved) {
        result.package_state = ExternalActorPackageState::unresolved;
        return;
    }
    if (result.path_kind == OfpaPackageKind::none) {
        result.package_state = ExternalActorPackageState::not_external_package;
        return;
    }
    if (result.path_kind == OfpaPackageKind::external_objects) {
        if (result.proved_actor_count != 0U) {
            result.package_state = ExternalActorPackageState::contradictory;
        } else if (result.unresolved_candidate_count != 0U) {
            result.package_state = ExternalActorPackageState::unresolved;
        } else {
            result.package_state = ExternalActorPackageState::external_object_package;
        }
        return;
    }
    if (result.proved_actor_count > 1U) {
        result.package_state = ExternalActorPackageState::contradictory;
        return;
    }
    if (result.proved_actor_count == 1U) {
        result.package_state = ExternalActorPackageState::external_actor_package;
        return;
    }
    if (result.unresolved_candidate_count != 0U || result.export_count == 0U) {
        result.package_state = ExternalActorPackageState::unresolved;
        return;
    }
    result.package_state = ExternalActorPackageState::contradictory;
}

/** Resolves canonical identity text for the unique proved Actor export. */
Status resolve_actor_identity(const Package& package, const void* local_handle,
                              const uasset_external_schema_context* context,
                              ExternalActorPackageInspection& result) {
    if (result.unique_actor_export_index == GWorldNoExport) {
        return {};
    }
    const ExportEntry& entry = package.exports.entries()[result.unique_actor_export_index];
    const ValueResult<std::string> object_path =
        resolve_export_object_path(package, result.unique_actor_export_index);
    if (!object_path) {
        return std::unexpected(section_error(object_path.error()));
    }
    const ValueResult<std::string> object_name = resolve_name_ref(package, entry.object_name);
    if (!object_name) {
        return std::unexpected(section_error(object_name.error()));
    }
    const ObjectReferenceResolution class_reference = resolve_object_reference(
        package, local_handle, entry.class_index, context, result.package_name);
    if (class_reference.status == ObjectReferenceStatus::malformed) {
        return std::unexpected(section_error(class_reference.error));
    }
    if (class_reference.status == ObjectReferenceStatus::null_reference) {
        return std::unexpected(malformed_error("Unique Actor export has a null class reference"));
    }
    result.actor_object_path = *object_path;
    result.actor_object_name = *object_name;
    result.ancestry_class_path = class_reference.object_path;
    result.has_actor_identity = true;
    return {};
}

/** Inspects registry tag pairing and metadata without aborting on per-entry errors. */
Status analyze_registry_metadata(const Package& package,
                                 const WorldPartitionVersions* explicit_versions,
                                 ExternalActorPackageInspection& result) {
    std::vector<RegistryMatchRecord> matches;
    for (const RegistryObjectEntry& object : package.asset_registry.objects) {
        const RegistryMetadataClassification classification =
            classify_registry_metadata_tags(object.tags);
        if (classification.state == RegistryMetadataState::no_match) {
            continue;
        }
        RegistryMatchRecord record;
        if (classification.has_class_tag && classification.has_single_class_tag) {
            record.has_class_text = true;
            record.class_text = classification.class_text;
        }
        if (classification.state == RegistryMetadataState::malformed) {
            record.malformed = true;
            record.pairing_reason = classification.pairing_reason;
        } else if (classification.state == RegistryMetadataState::valid) {
            record.metadata_text = classification.metadata_text;
        }
        matches.push_back(std::move(record));
    }
    if (matches.empty()) {
        result.descriptor_state = ExternalActorDescriptorState::absent;
        result.descriptor_blockers |= ExternalActorDescriptorBlocker::missing_tags;
        return {};
    }
    if (matches.size() > 1U) {
        result.descriptor_state = ExternalActorDescriptorState::malformed;
        result.descriptor_blockers |= ExternalActorDescriptorBlocker::duplicate_tags;
        for (const RegistryMatchRecord& match : matches) {
            if (match.malformed) {
                add_pairing_blockers(result.descriptor_blockers, match.pairing_reason);
            }
        }
        return {};
    }
    const RegistryMatchRecord& match = matches[0U];
    if (match.has_class_text) {
        result.has_metadata_class_text = true;
        result.metadata_class_text = match.class_text;
    }
    if (match.malformed) {
        result.descriptor_state = ExternalActorDescriptorState::malformed;
        add_pairing_blockers(result.descriptor_blockers, match.pairing_reason);
        return {};
    }
    const ValueResult<ActorMetaDataParsed> parsed =
        parse_actor_metadata_base64(match.metadata_text);
    if (!parsed) {
        result.descriptor_state = ExternalActorDescriptorState::malformed;
        result.descriptor_blockers |= ExternalActorDescriptorBlocker::malformed_metadata;
        return {};
    }
    std::string opaque_reason;
    const Status versions_status =
        validate_actor_metadata_versions(parsed->versions, opaque_reason);
    if (!versions_status) {
        if (versions_status.error().category == ErrorCategory::unsupported_version) {
            result.descriptor_state = ExternalActorDescriptorState::unavailable;
            result.descriptor_blockers |= ExternalActorDescriptorBlocker::unsupported_gates;
        } else {
            result.descriptor_state = ExternalActorDescriptorState::malformed;
            result.descriptor_blockers |= ExternalActorDescriptorBlocker::malformed_metadata;
        }
        return {};
    }
    WorldPartitionVersions effective;
    if (explicit_versions != nullptr) {
        const Status gate_status = validate_world_partition_gate_versions(*explicit_versions, true);
        if (!gate_status) {
            return std::unexpected(section_error(gate_status.error()));
        }
        effective = *explicit_versions;
    } else {
        if (!resolve_actor_metadata_wp_versions(parsed->versions, effective)) {
            result.descriptor_state = ExternalActorDescriptorState::malformed;
            result.descriptor_blockers |= ExternalActorDescriptorBlocker::malformed_metadata;
            return {};
        }
        if (!has_descriptor_gate_streams(effective)) {
            result.descriptor_state = ExternalActorDescriptorState::unavailable;
            result.descriptor_blockers |= ExternalActorDescriptorBlocker::missing_gates;
            return {};
        }
        const Status gate_status = validate_world_partition_gate_versions(effective, true);
        if (!gate_status) {
            result.descriptor_state = ExternalActorDescriptorState::unavailable;
            result.descriptor_blockers |= ExternalActorDescriptorBlocker::unsupported_gates;
            return {};
        }
    }
    result.descriptor_payload = parsed->descriptor;
    result.descriptor_versions = effective;
    result.descriptor_decode_pending = true;
    return {};
}

} // namespace

ValueResult<ExternalActorPackageInspection>
inspect_external_actor_package(const Package& package, const void* local_handle,
                               const WorldPartitionVersions* explicit_versions,
                               const uasset_external_schema_context* context) {
    ExternalActorPackageInspection result;
    bool path_unresolved = false;
    classify_package_path(package, result, path_unresolved);
    const Status scan_status = scan_exports(package, local_handle, context, result);
    if (!scan_status) {
        return std::unexpected(scan_status.error());
    }
    classify_package_state(path_unresolved, result);
    const Status identity_status = resolve_actor_identity(package, local_handle, context, result);
    if (!identity_status) {
        return std::unexpected(identity_status.error());
    }
    const Status metadata_status = analyze_registry_metadata(package, explicit_versions, result);
    if (!metadata_status) {
        return std::unexpected(metadata_status.error());
    }
    return result;
}

} // namespace libuasset

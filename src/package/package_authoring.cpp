// SPDX-License-Identifier: MPL-2.0

#include "package/package_authoring.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/package_format_constants.h"
#include "objects/object_payload_proof.h"
#include "package/package_authoring_references.h"
#include "package/package_export_metadata.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_script_span.h"
#include "package/package_util.h"
#include "package/package_validation.h"
#include "property/object_flags_private.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "property/tagged_reconstruction_proof.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "package-authoring";

/** Builds an invalid-argument error for an authoring API misuse. */
Error authoring_argument(std::string message) {
    return make_error(ErrorCategory::invalid_argument, std::move(message), GSection);
}

/** Builds a preservation error for an unsafe structural change. */
Error authoring_preservation(std::string message) {
    return make_error(ErrorCategory::preservation, std::move(message), GSection);
}

/** Builds an unsupported-operation error for an authoring-safe refusal. */
Error authoring_unsupported(std::string message) {
    return make_error(ErrorCategory::unsupported_operation, std::move(message), GSection);
}

/** ASCII lower-case copy used for object path uniqueness checks. */
std::string ascii_lower(std::string_view value) {
    std::string folded(value);
    for (char& character : folded) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return folded;
}

/** Validates one name reference exists in the staged name table. */
Status validate_name_reference(const Package& package, const NameRef& reference, const char* what) {
    if (reference.index < 0 || static_cast<std::size_t>(reference.index) >= package.names.size()) {
        return std::unexpected(
            authoring_argument(std::string(what) + " is outside the name table"));
    }
    return {};
}

/** Validates one package index belongs to the candidate tables. */
Status validate_index_field(const Package& package, std::int32_t raw, const char* what) {
    if (!classify_package_index(raw, static_cast<std::int32_t>(package.exports.size()),
                                static_cast<std::int32_t>(package.imports.size()))
             .valid) {
        return std::unexpected(
            authoring_argument(std::string(what) + " is outside the package tables"));
    }
    return {};
}

/** Validates all NameRefs carried by an import entry. */
Status validate_import_fields(const Package& package, const ImportEntry& entry) {
    Status status = validate_name_reference(package, entry.class_package, "Import ClassPackage");
    if (!status) {
        return status;
    }
    status = validate_name_reference(package, entry.class_name, "Import ClassName");
    if (!status) {
        return status;
    }
    status = validate_name_reference(package, entry.object_name, "Import ObjectName");
    if (!status) {
        return status;
    }
    if (entry.has_package_name) {
        status = validate_name_reference(package, entry.package_name, "Import PackageName");
        if (!status) {
            return status;
        }
    }
    return validate_index_field(package, entry.outer_index, "Import OuterIndex");
}

/** Validates script offsets against a payload size and package version gate. */
Status validate_export_script_span(const Package& package, const ExportEntry& entry,
                                   std::size_t payload_size) {
    const bool stores_offsets =
        package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    if (!stores_offsets && (entry.script_serialization_start_offset != 0 ||
                            entry.script_serialization_end_offset != 0)) {
        return std::unexpected(authoring_argument(
            "Export script offsets must be zero for a package without script offset fields"));
    }
    if (const char* problem =
            export_script_span_error(stores_offsets, entry.script_serialization_start_offset,
                                     entry.script_serialization_end_offset, payload_size)) {
        return std::unexpected(authoring_argument(std::string("Export script span: ") + problem));
    }
    return {};
}

/** Validates one export entry's scalar/index/name fields. */
Status validate_export_fields(const Package& package, const ExportEntry& entry, bool is_new,
                              std::size_t payload_size) {
    Status status = validate_name_reference(package, entry.object_name, "Export ObjectName");
    if (!status) {
        return status;
    }
    for (const std::pair<std::int32_t, const char*>& field :
         std::array<std::pair<std::int32_t, const char*>, 4>{
             {{entry.class_index, "Export ClassIndex"},
              {entry.super_index, "Export SuperIndex"},
              {entry.template_index, "Export TemplateIndex"},
              {entry.outer_index, "Export OuterIndex"}}}) {
        status = validate_index_field(package, field.first, field.second);
        if (!status) {
            return status;
        }
    }
    if (is_new && entry.template_index != 0) {
        return std::unexpected(
            authoring_argument("TemplateIndex must be 0 for newly authored uncooked exports"));
    }
    if (entry.template_index != 0 &&
        !ExportEntryLayout::from(package.summary.versions).has_template_index) {
        return std::unexpected(
            authoring_argument("TemplateIndex is not serialized by the package version"));
    }
    const Status flags = validate_authorable_object_flags(entry.object_flags);
    if (!flags) {
        return flags;
    }
    return validate_export_script_span(package, entry, payload_size);
}

/** Finds duplicate export leaf names under the same outer. */
Status validate_unique_export_objects(const Package& package) {
    std::map<std::pair<std::int32_t, std::string>, std::size_t> seen;
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        if (entry.super_index == static_cast<std::int32_t>(index) + 1) {
            return std::unexpected(
                authoring_argument("An export cannot reference itself as SuperIndex"));
        }
        if (entry.template_index == static_cast<std::int32_t>(index) + 1) {
            return std::unexpected(
                authoring_argument("An export cannot reference itself as TemplateIndex"));
        }
        const ValueResult<std::string> name = package.names.resolve_utf8(entry.object_name);
        if (!name) {
            return std::unexpected(authoring_argument("Export ObjectName cannot be resolved"));
        }
        const std::pair<std::int32_t, std::string> key =
            std::make_pair(entry.outer_index, ascii_lower(*name));
        if (seen.find(key) != seen.end()) {
            return std::unexpected(authoring_argument("Duplicate export object name '" + *name +
                                                      "' under the same outer index"));
        }
        seen.emplace(key, index);
    }
    // Also reject canonical object-path duplicates reachable through distinct
    // import chains (including imports nested under local exports).
    std::map<std::string, bool> export_paths;
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ValueResult<std::string> path =
            resolve_object_path(package, static_cast<std::int32_t>(index) + 1, {});
        if (!path) {
            return std::unexpected(authoring_argument("Export canonical path is invalid"));
        }
        const std::string folded = ascii_lower(*path);
        if (!export_paths.emplace(folded, true).second) {
            return std::unexpected(
                authoring_argument("Duplicate canonical export object path '" + *path + "'"));
        }
    }
    for (std::size_t index = 0; index < package.imports.size(); ++index) {
        const ValueResult<std::string> path =
            resolve_object_path(package, -static_cast<std::int32_t>(index) - 1, {});
        if (!path) {
            return std::unexpected(authoring_argument("Import canonical path is invalid"));
        }
        if (export_paths.find(ascii_lower(*path)) != export_paths.end()) {
            return std::unexpected(authoring_argument(
                "An import resolves to the same canonical object path as a local export"));
        }
    }
    return {};
}

/** Populates initial provenance rows for the candidate package. */
void initialize_export_provenance(Package& package, bool loaded_source) {
    PackageReconstructionProof proof;
    proof.present = true;
    proof.export_rows.resize(package.exports.size());
    const std::size_t original_count = package.original_export_offsets.size();
    for (std::size_t index = 0; index < proof.export_rows.size(); ++index) {
        ExportRowProvenance& row = proof.export_rows[index];
        if (loaded_source && index < original_count &&
            index < package.original_export_sizes.size()) {
            row.origin = ExportRowOrigin::original;
            row.original_index = static_cast<std::uint32_t>(index);
        } else {
            row.origin = ExportRowOrigin::appended;
            row.original_index = 0U;
        }
    }
    package.reconstruction = std::move(proof);
}

/** Ensures reconstruction rows match exports and preserves loaded mappings. */
void ensure_provenance_shape(Package& package) {
    if (!package.reconstruction.present) {
        initialize_export_provenance(package, package.loaded_from_source);
        return;
    }
    if (package.reconstruction.export_rows.size() < package.exports.size()) {
        const std::size_t old_size = package.reconstruction.export_rows.size();
        package.reconstruction.export_rows.resize(package.exports.size());
        for (std::size_t index = old_size; index < package.exports.size(); ++index) {
            package.reconstruction.export_rows[index].origin = ExportRowOrigin::appended;
            package.reconstruction.export_rows[index].original_index = 0U;
        }
    } else if (package.reconstruction.export_rows.size() > package.exports.size()) {
        package.reconstruction.export_rows.resize(package.exports.size());
    }
}

/**
 * Proves a semantic payload is offset-independent before a loaded edit.
 *
 * Exact CoreUObject.Object payloads use the stock proof; other class frames
 * are accepted only with a complete reconstructable script and exact marker
 * framing, never opaque native prefixes/tails.
 */
Status validate_authoring_payload(const Package& package, const ExportEntry& entry,
                                  std::span<const std::uint8_t> payload) {
    const Status proof = prove_authoring_grounded_payload(package, entry, payload);
    if (!proof) {
        return std::unexpected(authoring_preservation(
            "Payload is not an exact supported ordinary object frame: " + proof.error().message));
    }
    return {};
}

/** Appends/reuses a name without touching live state. */
Status add_name_to(Package& package, std::string_view utf8, std::uint32_t& out_index) {
    if (!package.programmatic && !package.loaded_from_source) {
        return std::unexpected(
            authoring_unsupported("Name table append requires a loaded or programmatic package"));
    }
    ValueResult<FString> parsed = FString::from_utf8(utf8);
    if (!parsed) {
        return std::unexpected(
            authoring_argument("Name is not valid UTF-8: " + parsed.error().message));
    }
    const std::string utf8_text = parsed->to_utf8();
    for (std::size_t index = 0; index < package.names.size(); ++index) {
        const NameEntry& entry = package.names[index];
        if (entry.name.to_utf8() == utf8_text && entry.name.is_wide() == parsed->is_wide()) {
            out_index = static_cast<std::uint32_t>(index);
            raise_loaded_name_boundary(package, out_index);
            return {};
        }
    }
    if (package.names.size() >=
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(authoring_argument("Name table is full"));
    }
    NameEntry entry;
    entry.name = std::move(*parsed);
    const std::uint32_t index = static_cast<std::uint32_t>(package.names.size());
    package.names.push_back(std::move(entry));
    package.summary.name_count = static_cast<std::int32_t>(package.names.size());
    raise_loaded_name_boundary(package, index);
    package.modified = true;
    out_index = index;
    return {};
}

/** Builds a compaction map for a removed set, optionally redirecting to one target. */
std::vector<std::int32_t> build_compaction_map(std::size_t old_count,
                                               const std::set<std::size_t>& removed,
                                               std::optional<std::size_t> replacement) {
    std::vector<std::int32_t> new_index(old_count, -1);
    std::int32_t next = 0;
    for (std::size_t index = 0; index < old_count; ++index) {
        if (removed.find(index) == removed.end()) {
            new_index[index] = next++;
        }
    }
    std::vector<std::int32_t> mapped(old_count, -1);
    for (std::size_t index = 0; index < old_count; ++index) {
        if (removed.find(index) == removed.end()) {
            mapped[index] = new_index[index];
        } else if (replacement.has_value() && *replacement < old_count &&
                   removed.find(*replacement) == removed.end()) {
            mapped[index] = new_index[*replacement];
        }
    }
    return mapped;
}

/** Rebuilds payload overrides after a row-inventory change. */
std::vector<std::optional<std::vector<std::uint8_t>>>
copy_old_payload_overrides(const Package& before, const std::vector<std::int64_t>& old_indices) {
    std::vector<std::optional<std::vector<std::uint8_t>>> overrides(old_indices.size());
    for (std::size_t index = 0; index < old_indices.size(); ++index) {
        if (old_indices[index] < 0) {
            continue;
        }
        const std::size_t old_index = static_cast<std::size_t>(old_indices[index]);
        if (old_index >= before.exports.size()) {
            continue;
        }
        std::span<const std::uint8_t> payload;
        if (before.get_export_payload(static_cast<std::uint32_t>(old_index), payload)) {
            overrides[index].emplace(payload.begin(), payload.end());
        }
    }
    return overrides;
}

/** Rebuilds provenance rows after selecting surviving old rows. */
std::vector<ExportRowProvenance>
select_provenance_rows(const Package& before, const std::vector<std::int64_t>& old_indices) {
    std::vector<ExportRowProvenance> rows(old_indices.size());
    for (std::size_t index = 0; index < old_indices.size(); ++index) {
        if (old_indices[index] < 0) {
            rows[index].origin = ExportRowOrigin::appended;
            continue;
        }
        const std::size_t old_index = static_cast<std::size_t>(old_indices[index]);
        if (old_index < before.reconstruction.export_rows.size()) {
            rows[index] = before.reconstruction.export_rows[old_index];
        } else {
            rows[index].origin = ExportRowOrigin::appended;
        }
    }
    return rows;
}

/** Reads a complete ordinary payload lazy GUID marker, rejecting unsupported tails. */
Status read_payload_lazy_guid(const Package& package, const ExportEntry& entry,
                              std::span<const std::uint8_t> payload,
                              std::optional<Guid>& out_guid) {
    out_guid.reset();
    if ((entry.object_flags & object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U) {
        return {};
    }
    if (!entry.has_script_offsets || entry.script_serialization_end_offset < 0 ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        return std::unexpected(authoring_preservation("Payload lazy marker framing is invalid"));
    }
    const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
    Guid guid;
    bool has_guid = false;
    const ValueResult<std::uint64_t> marker =
        read_lazy_guid_annotation(payload, package.byte_swapped, end, guid, has_guid);
    if (!marker || *marker != payload.size()) {
        return std::unexpected(authoring_preservation("Payload lazy marker framing is not exact"));
    }
    if (has_guid) {
        out_guid = guid;
    }
    return {};
}

/** Rejects reuse of an existing lazy GUID annotation. */
Status ensure_lazy_guid_unique(const Package& package, std::uint32_t skip_index,
                               const std::optional<Guid>& guid) {
    if (!guid.has_value()) {
        return {};
    }
    for (std::uint32_t index = 0; index < package.exports.size(); ++index) {
        if (index == skip_index) {
            continue;
        }
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(index, payload)) {
            continue;
        }
        std::optional<Guid> other;
        if (read_payload_lazy_guid(package, package.exports[index], payload, other) && other &&
            *other == *guid) {
            return std::unexpected(authoring_preservation(
                "Lazy-object GUID annotation must be unique across package exports"));
        }
    }
    return {};
}

/** Validates that a NameRef is safe to use for a new/updated object path. */
Status check_export_path_unique(const Package& package, std::size_t skip_index,
                                const ExportEntry& candidate_entry) {
    const ValueResult<std::string> candidate_name =
        package.names.resolve_utf8(candidate_entry.object_name);
    if (!candidate_name) {
        return std::unexpected(authoring_argument("Export ObjectName cannot be resolved"));
    }
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        if (index == skip_index) {
            continue;
        }
        const ExportEntry& entry = package.exports[index];
        if (entry.outer_index != candidate_entry.outer_index) {
            continue;
        }
        const ValueResult<std::string> name = package.names.resolve_utf8(entry.object_name);
        if (name && package_ascii_name_equal(*name, *candidate_name)) {
            return std::unexpected(authoring_argument("Duplicate export object name '" +
                                                      *candidate_name +
                                                      "' under the same outer index"));
        }
    }
    return {};
}

/** Derives a unique export object name under an outer. */
ValueResult<std::string> derive_unique_name(const Package& package, std::int32_t outer_index,
                                            const std::string& base) {
    for (std::uint32_t suffix = 1; suffix < 100000U; ++suffix) {
        const std::string candidate = base + "_" + std::to_string(suffix);
        bool collision = false;
        for (const ExportEntry& entry : package.exports) {
            if (entry.outer_index != outer_index) {
                continue;
            }
            const ValueResult<std::string> name = package.names.resolve_utf8(entry.object_name);
            if (name && package_ascii_name_equal(*name, candidate)) {
                collision = true;
                break;
            }
        }
        if (!collision) {
            return candidate;
        }
    }
    return std::unexpected(authoring_argument("Cannot derive a unique export object name"));
}

/** Normalizes one asset path for case-insensitive registry identity comparison. */
std::string normalize_registry_path(std::string_view path) {
    std::string result = ascii_lower(path);
    for (char& character : result) {
        if (character == '.') {
            character = '/';
        }
    }
    return result;
}

/** Returns the base identity before any colon subpath, normalized for comparison. */
std::string registry_path_identity(std::string_view path) {
    const std::size_t colon = path.find(':');
    return normalize_registry_path(colon == std::string_view::npos ? path : path.substr(0U, colon));
}

/** True when the registry has an object record matching the export's canonical path. */
bool registry_record_matches_export(const Package& package, std::uint32_t export_index) {
    if (package.asset_registry.objects.empty()) {
        return false;
    }
    const ValueResult<std::string> path =
        resolve_object_path(package, static_cast<std::int32_t>(export_index) + 1, {});
    if (!path || path->empty()) {
        return false;
    }
    const std::string identity = registry_path_identity(*path);
    if (identity.empty()) {
        return false;
    }
    for (const RegistryObjectEntry& object : package.asset_registry.objects) {
        if (registry_path_identity(object.object_path.to_utf8()) == identity) {
            return true;
        }
    }
    return false;
}

/** Fails closed when duplication would copy asset identity without regenerating the registry. */
Status reject_asset_status_duplication(const Package& package, std::uint32_t source_index) {
    if (package.exports[source_index].is_asset) {
        return std::unexpected(authoring_preservation(
            "Duplicating an asset export would leave path-keyed registry records stale and "
            "requires regenerating the asset registry"));
    }
    if (registry_record_matches_export(package, source_index)) {
        return std::unexpected(authoring_preservation(
            "Duplicating an export referenced by the asset registry would leave registry "
            "records stale and requires regenerating the asset registry"));
    }
    return {};
}

/** Collects descendant export indices transitively under the source export. */
std::vector<std::uint32_t> collect_descendant_exports(const Package& package,
                                                      std::uint32_t source_index) {
    std::set<std::uint32_t> found;
    std::vector<std::uint32_t> queue{source_index};
    while (!queue.empty()) {
        const std::uint32_t parent = queue.back();
        queue.pop_back();
        const std::int32_t raw_parent = static_cast<std::int32_t>(parent) + 1;
        for (std::size_t index = 0; index < package.exports.size(); ++index) {
            if (package.exports[index].outer_index != raw_parent) {
                continue;
            }
            const std::uint32_t child = static_cast<std::uint32_t>(index);
            if (child != source_index && found.insert(child).second) {
                queue.push_back(child);
            }
        }
    }
    return std::vector<std::uint32_t>(found.begin(), found.end());
}

std::set<const Package*> GActiveTransactionTargets;
std::mutex GActiveTransactionMutex;

/** Deep-copies recursively shared localization metadata objects. */
LocMetadataValue clone_loc_metadata_value(const LocMetadataValue& value);
LocMetadataObject clone_loc_metadata_object(const LocMetadataObject& object);

LocMetadataObject clone_loc_metadata_object(const LocMetadataObject& object) {
    LocMetadataObject copy;
    copy.entries.reserve(object.entries.size());
    for (const LocMetadataObject::Entry& entry : object.entries) {
        LocMetadataObject::Entry cloned;
        cloned.key = entry.key;
        cloned.type = entry.type;
        cloned.bool_value = entry.bool_value;
        cloned.string_value = entry.string_value;
        cloned.array_values.reserve(entry.array_values.size());
        for (const LocMetadataValue& child : entry.array_values) {
            cloned.array_values.push_back(clone_loc_metadata_value(child));
        }
        if (entry.object_value) {
            cloned.object_value =
                std::make_shared<LocMetadataObject>(clone_loc_metadata_object(*entry.object_value));
        }
        copy.entries.push_back(std::move(cloned));
    }
    return copy;
}

LocMetadataValue clone_loc_metadata_value(const LocMetadataValue& value) {
    LocMetadataValue copy;
    copy.type = value.type;
    copy.bool_value = value.bool_value;
    copy.string_value = value.string_value;
    copy.array_values.reserve(value.array_values.size());
    for (const LocMetadataValue& child : value.array_values) {
        copy.array_values.push_back(clone_loc_metadata_value(child));
    }
    if (value.object_value) {
        copy.object_value =
            std::make_shared<LocMetadataObject>(clone_loc_metadata_object(*value.object_value));
    }
    return copy;
}

/** Creates an isolated deep-enough Package copy for transaction staging. */
Package clone_package_for_transaction(const Package& source) {
    Package copy = source;
    for (GatherableTextData& entry : copy.gatherable_text.entries) {
        entry.source_metadata = clone_loc_metadata_object(entry.source_metadata);
        for (TextSourceSiteContext& context : entry.contexts) {
            context.info_metadata = clone_loc_metadata_object(context.info_metadata);
            context.key_metadata = clone_loc_metadata_object(context.key_metadata);
        }
    }
    return copy;
}

} // namespace

Status validate_authorable_object_flags(std::uint32_t flags) {
    if ((flags & ~kAuthorableObjectFlagsMask) != 0U) {
        return std::unexpected(authoring_unsupported(
            "Object flags contain bits outside the specification-supported persisted mask"));
    }
    return {};
}

PackageTransaction::PackageTransaction(Package& target) : target_(target) {
    {
        std::lock_guard<std::mutex> lock(GActiveTransactionMutex);
        if (GActiveTransactionTargets.find(&target) != GActiveTransactionTargets.end()) {
            open_ = false;
            return;
        }
        GActiveTransactionTargets.insert(&target);
        registered_ = true;
    }
    try {
        original_ = clone_package_for_transaction(target);
        candidate_ = clone_package_for_transaction(target);
        if (!(candidate_.reconstruction.present &&
              candidate_.reconstruction.export_rows.size() == candidate_.exports.size())) {
            initialize_export_provenance(candidate_, candidate_.loaded_from_source);
        }
    } catch (...) {
        close_transaction();
        throw;
    }
}

PackageTransaction::~PackageTransaction() {
    close_transaction();
}

Status PackageTransaction::check_open() const {
    if (!open_) {
        return std::unexpected(authoring_unsupported(
            "PackageTransaction is closed or overlaps another transaction on the same package"));
    }
    return {};
}

void PackageTransaction::close_transaction() noexcept {
    open_ = false;
    if (registered_) {
        std::lock_guard<std::mutex> lock(GActiveTransactionMutex);
        GActiveTransactionTargets.erase(&target_);
        registered_ = false;
    }
}

Status PackageTransaction::add_name(std::string_view utf8, std::uint32_t& out_index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    Package next = candidate_;
    const std::size_t before_count = next.names.size();
    const Status status = add_name_to(next, utf8, out_index);
    if (!status) {
        return status;
    }
    if (next.names.size() != before_count) {
        next.reconstruction.rebuilt_sections_mask |= reconstruction_section::names;
        next.reconstruction.structural_changes = true;
    }
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::rename_name(std::uint32_t index, std::string_view utf8) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (!candidate_.asset_registry.objects.empty()) {
        return std::unexpected(authoring_preservation(
            "Renaming names requires regenerating path-keyed asset registry objects"));
    }
    if (!candidate_.exports.empty()) {
        return std::unexpected(authoring_preservation(
            "Renaming a name with live export payloads can reinterpret tag/schema names; "
            "refusing without full payload revalidation"));
    }
    if (index == 0U) {
        return std::unexpected(authoring_argument("Cannot rename the sentinel None name"));
    }
    if (index >= candidate_.names.size()) {
        return std::unexpected(authoring_argument("Name index is out of range"));
    }
    ValueResult<FString> parsed = FString::from_utf8(utf8);
    if (!parsed) {
        return std::unexpected(
            authoring_argument("Name is not valid UTF-8: " + parsed.error().message));
    }
    const std::string text = parsed->to_utf8();
    for (std::size_t other = 0; other < candidate_.names.size(); ++other) {
        if (other == index) {
            continue;
        }
        if (candidate_.names[other].name.to_utf8() == text &&
            candidate_.names[other].name.is_wide() == parsed->is_wide()) {
            return std::unexpected(
                authoring_argument("Renaming would create a duplicate name entry"));
        }
    }
    candidate_.names[index].name = std::move(*parsed);
    candidate_.names[index].has_hashes = false;
    candidate_.names[index].non_case_preserving_hash = 0U;
    candidate_.names[index].case_preserving_hash = 0U;
    candidate_.reconstruction.rebuilt_sections_mask |= reconstruction_section::names;
    candidate_.reconstruction.structural_changes = true;
    candidate_.modified = true;
    return {};
}

Status PackageTransaction::remove_name(std::uint32_t index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index == 0U) {
        return std::unexpected(authoring_argument("Cannot remove the sentinel None name"));
    }
    if (index >= candidate_.names.size()) {
        return std::unexpected(authoring_argument("Name index is out of range"));
    }
    const Package before = candidate_;
    PackageReferenceMaps maps = make_identity_reference_maps(before);
    maps.names = build_compaction_map(before.names.size(), {index}, std::nullopt);
    if (std::any_of(maps.names.begin(), maps.names.end(),
                    [](std::int32_t value) { return value < 0; })) {
        maps.has_removals = true;
    }
    Package next = before;
    std::vector<NameEntry> entries;
    entries.reserve(before.names.size() - 1U);
    for (std::uint32_t name = 0; name < before.names.size(); ++name) {
        if (name != index) {
            entries.push_back(before.names[name]);
        }
    }
    NameTable table;
    for (NameEntry& entry : entries) {
        table.push_back(std::move(entry));
    }
    next.names = std::move(table);
    next.summary.name_count = static_cast<std::int32_t>(next.names.size());
    std::vector<std::int64_t> old_indices(before.exports.size());
    for (std::size_t row = 0; row < old_indices.size(); ++row) {
        old_indices[row] = static_cast<std::int64_t>(row);
    }
    const Status remapped = remap_package_references_with_rows(before, next, maps, old_indices);
    if (!remapped) {
        return remapped;
    }
    // Name-table indices in export payloads may have changed only if typed
    // coverage allowed it; refresh dependency rows for decoded changes.
    next.summary.names_referenced_from_export_data_count =
        std::min<std::int32_t>(next.summary.names_referenced_from_export_data_count,
                               static_cast<std::int32_t>(next.names.size()));
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::names | reconstruction_section::soft_paths |
        reconstruction_section::metadata | reconstruction_section::imports |
        reconstruction_section::exports | reconstruction_section::depends |
        reconstruction_section::soft_refs | reconstruction_section::searchable |
        reconstruction_section::import_type_hierarchies | reconstruction_section::registry;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::add_import(const ImportEntry& entry, std::uint32_t& out_index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    Package next = candidate_;
    Status status = validate_import_fields(next, entry);
    if (!status) {
        return status;
    }
    if (next.imports.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(authoring_argument("Import table is full"));
    }
    if (next.loaded_from_source && !next.programmatic) {
        if (next.summary.versions.legacy_file_version != -9 ||
            next.summary.versions.ue4 != ue4_version::kCorrectLicenseeFlag ||
            next.summary.versions.ue5 != ue5_version::kImportTypeHierarchies || next.has_trailer ||
            next.offset_table.present) {
            return std::unexpected(authoring_preservation(
                "Import table append requires a stock canonical layout without trailer or "
                "offset table"));
        }
    }
    const std::uint32_t index = static_cast<std::uint32_t>(next.imports.size());
    next.imports.push_back(entry);
    next.summary.import_count = static_cast<std::int32_t>(next.imports.size());
    // Extend the registry bitset exactly like the existing append behavior.
    BitArray& bits = next.asset_registry.dependency.import_used_in_game;
    if (next.asset_registry.dependency.present &&
        bits.num_bits == static_cast<std::int32_t>(index)) {
        const std::uint32_t word = index / kBitArrayWordBits;
        if (bits.words.size() <= word) {
            bits.words.resize(static_cast<std::size_t>(word) + 1U, 0U);
        }
        bits.words[word] |= 1U << (index & kBitArrayWordMask);
        bits.num_bits = next.summary.import_count;
    }
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::imports | reconstruction_section::registry;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    out_index = index;
    return {};
}

Status PackageTransaction::add_or_reuse_import(const ImportEntry& entry, std::uint32_t& out_index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    const Status fields = validate_import_fields(candidate_, entry);
    if (!fields) {
        return fields;
    }
    for (std::size_t index = 0; index < candidate_.imports.size(); ++index) {
        if (candidate_.imports[index] == entry) {
            out_index = static_cast<std::uint32_t>(index);
            return {};
        }
    }
    return add_import(entry, out_index);
}

Status PackageTransaction::modify_import(std::uint32_t index, const ImportEntry& replacement) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.imports.size()) {
        return std::unexpected(authoring_argument("Import index is out of range"));
    }
    Package next = candidate_;
    const Status fields = validate_import_fields(next, replacement);
    if (!fields) {
        return fields;
    }
    next.imports[index] = replacement;
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |= reconstruction_section::imports;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::remove_import(std::uint32_t index, const RemoveImportOptions& options) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.imports.size()) {
        return std::unexpected(authoring_argument("Import index is out of range"));
    }
    if (!candidate_.thumbnails.entries.empty() || !candidate_.asset_registry.objects.empty()) {
        return std::unexpected(authoring_preservation(
            "Removing an import requires regenerating path-keyed registry/thumbnail records"));
    }
    if (options.replacement_import_index.has_value() &&
        *options.replacement_import_index >= candidate_.imports.size()) {
        return std::unexpected(authoring_argument("Replacement import index is out of range"));
    }
    if (options.replacement_import_index.has_value() &&
        *options.replacement_import_index == index) {
        return std::unexpected(authoring_argument("An import cannot replace itself"));
    }
    const Package before = candidate_;
    PackageReferenceMaps maps = make_identity_reference_maps(before);
    maps.imports =
        build_compaction_map(before.imports.size(), {index},
                             options.replacement_import_index.has_value()
                                 ? std::optional<std::size_t>(*options.replacement_import_index)
                                 : std::nullopt);
    maps.has_removals = true;
    Package next = before;
    ImportTable imports;
    std::set<std::size_t> survivors;
    for (std::size_t i = 0; i < before.imports.size(); ++i) {
        if (i == index) {
            continue;
        }
        survivors.insert(i);
        imports.push_back(before.imports[i]);
    }
    next.imports = std::move(imports);
    next.summary.import_count = static_cast<std::int32_t>(next.imports.size());
    std::vector<std::int64_t> old_indices(before.exports.size());
    for (std::size_t row = 0; row < old_indices.size(); ++row) {
        old_indices[row] = static_cast<std::int64_t>(row);
    }
    const Status remapped = remap_package_references_with_rows(before, next, maps, old_indices);
    if (!remapped) {
        return remapped;
    }
    ensure_provenance_shape(next);
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::imports | reconstruction_section::exports |
        reconstruction_section::depends | reconstruction_section::soft_refs |
        reconstruction_section::metadata | reconstruction_section::searchable |
        reconstruction_section::import_type_hierarchies | reconstruction_section::registry;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::add_export(const ExportEntry& entry,
                                      std::span<const std::uint8_t> payload,
                                      std::uint32_t& out_index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (!candidate_.programmatic && !candidate_.loaded_from_source) {
        return std::unexpected(
            authoring_unsupported("Adding exports requires a loaded or programmatic package"));
    }
    Package next = candidate_;
    ensure_provenance_shape(next);
    const std::uint32_t index = static_cast<std::uint32_t>(next.exports.size());
    ExportEntry stored = entry;
    const bool stores_offsets =
        next.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    stored.has_script_offsets = stores_offsets;
    stored.serial_size = static_cast<std::int64_t>(payload.size());
    stored.serial_offset = 0;
    Status fields = validate_export_fields(next, stored, true, payload.size());
    if (!fields) {
        return fields;
    }
    const Status payload_proof = validate_authoring_payload(next, stored, payload);
    if (!payload_proof) {
        return payload_proof;
    }
    std::optional<Guid> lazy_guid;
    Status marker = read_payload_lazy_guid(next, stored, payload, lazy_guid);
    if (!marker) {
        return marker;
    }
    marker =
        ensure_lazy_guid_unique(next, static_cast<std::uint32_t>(next.exports.size()), lazy_guid);
    if (!marker) {
        return marker;
    }
    const Status unique = check_export_path_unique(next, next.exports.size(), stored);
    if (!unique) {
        return unique;
    }
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(authoring_argument("Export payload is too large"));
    }
    if (next.exports.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(authoring_argument("Export table is full"));
    }
    if (next.loaded_from_source && !next.programmatic) {
        if (next.summary.versions.legacy_file_version != -9 ||
            next.summary.versions.ue4 != ue4_version::kCorrectLicenseeFlag ||
            next.summary.versions.ue5 != ue5_version::kImportTypeHierarchies || next.has_trailer ||
            next.offset_table.present) {
            return std::unexpected(authoring_preservation(
                "Generic loaded export authoring requires the stock canonical layout"));
        }
    }
    std::vector<std::uint8_t> copy(payload.begin(), payload.end());
    next.exports.push_back(stored);
    if (next.export_payload_overrides.size() < next.exports.size()) {
        next.export_payload_overrides.resize(next.exports.size());
    }
    next.export_payload_overrides[index].emplace(std::move(copy));
    if (next.depends_map.present &&
        next.depends_map.export_dependencies.size() < next.exports.size()) {
        next.depends_map.export_dependencies.resize(next.exports.size());
    }
    if (next.depends_map.present) {
        const Status refreshed = refresh_export_dependency_row(next, index);
        if (!refreshed) {
            return refreshed;
        }
    }
    ExportRowProvenance row;
    row.origin = ExportRowOrigin::appended;
    next.reconstruction.export_rows.push_back(row);
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::exports | reconstruction_section::depends;
    next.summary.export_count = static_cast<std::int32_t>(next.exports.size());
    next.modified = true;
    raise_loaded_name_boundary_to_end(next);
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    out_index = index;
    return {};
}

Status PackageTransaction::duplicate_export_with_descendants(
    std::uint32_t source_index, const std::vector<std::uint32_t>& descendants,
    std::uint32_t& out_index, const DuplicateExportOptions& options) {
    const std::size_t chain_size = descendants.size() + 1U;
    if (candidate_.exports.size() >
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - chain_size) {
        return std::unexpected(authoring_argument("Export table is full"));
    }
    const bool root_reparented =
        options.outer_index.has_value() &&
        *options.outer_index != candidate_.exports[source_index].outer_index;
    if (root_reparented &&
        (!candidate_.asset_registry.objects.empty() || !candidate_.thumbnails.entries.empty())) {
        return std::unexpected(authoring_preservation(
            "Reparenting a duplicated export requires regenerating path-keyed registry/thumbnail "
            "records"));
    }
    // Stable topological order: each parent is emitted before its children.
    std::vector<std::uint32_t> chain;
    chain.reserve(chain_size);
    chain.push_back(source_index);
    std::set<std::uint32_t> emitted{source_index};
    bool progress = true;
    while (progress && chain.size() < chain_size) {
        progress = false;
        for (std::uint32_t candidate : descendants) {
            if (emitted.find(candidate) != emitted.end()) {
                continue;
            }
            const std::int32_t outer = candidate_.exports[candidate].outer_index;
            if (outer > 0 && emitted.find(static_cast<std::uint32_t>(outer - 1)) != emitted.end()) {
                chain.push_back(candidate);
                emitted.insert(candidate);
                progress = true;
            }
        }
    }
    if (chain.size() != chain_size) {
        return std::unexpected(
            authoring_preservation("Descendant export chain cannot be ordered parent-first"));
    }
    // Apply the asset/registry guard to every export in the duplicated chain:
    // cloning any asset or registry-referenced node would leave path-keyed
    // registry records stale.
    for (const std::uint32_t node : chain) {
        const Status asset_guard = reject_asset_status_duplication(candidate_, node);
        if (!asset_guard) {
            return asset_guard;
        }
    }
    const std::size_t names_before = candidate_.names.size();
    Package next = candidate_;
    ensure_provenance_shape(next);
    std::map<std::uint32_t, std::uint32_t> clone_of;
    const std::uint32_t base_index = static_cast<std::uint32_t>(next.exports.size());
    for (std::size_t position = 0; position < chain.size(); ++position) {
        clone_of.emplace(chain[position], base_index + static_cast<std::uint32_t>(position));
    }
    PackageReferenceMaps remap = make_identity_reference_maps(candidate_);
    if (options.remap_source_references) {
        for (const std::pair<const std::uint32_t, std::uint32_t>& entry : clone_of) {
            remap.exports[entry.first] = static_cast<std::int32_t>(entry.second);
        }
    }
    for (std::size_t position = 0; position < chain.size(); ++position) {
        const std::uint32_t source = chain[position];
        const std::uint32_t new_index = base_index + static_cast<std::uint32_t>(position);
        std::span<const std::uint8_t> source_payload;
        if (!next.get_export_payload(source, source_payload)) {
            return std::unexpected(authoring_preservation("Source export payload is unavailable"));
        }
        std::optional<Guid> lazy_guid;
        const Status lazy_read =
            read_payload_lazy_guid(next, next.exports[source], source_payload, lazy_guid);
        if (!lazy_read) {
            return lazy_read;
        }
        if (lazy_guid.has_value()) {
            return std::unexpected(authoring_preservation(
                "Duplicating an export with a lazy-object GUID annotation would violate GUID "
                "uniqueness"));
        }
        ExportEntry copy = next.exports[source];
        if (position == 0U && options.outer_index.has_value()) {
            copy.outer_index = *options.outer_index;
        }
        if (position > 0U) {
            const std::int32_t new_outer =
                static_cast<std::int32_t>(
                    clone_of.at(static_cast<std::uint32_t>(next.exports[source].outer_index - 1))) +
                1;
            copy.outer_index = new_outer;
        }
        if (position == 0U && options.object_name.has_value()) {
            std::uint32_t name_index = 0U;
            const Status named = add_name_to(next, *options.object_name, name_index);
            if (!named) {
                return named;
            }
            copy.object_name.index = static_cast<std::int32_t>(name_index);
            copy.object_name.number = 0;
        } else {
            const ValueResult<std::string> source_name =
                next.names.resolve_utf8(next.exports[source].object_name);
            if (!source_name) {
                return std::unexpected(authoring_argument("Source export name is invalid"));
            }
            const ValueResult<std::string> derived =
                derive_unique_name(next, copy.outer_index, *source_name);
            if (!derived) {
                return std::unexpected(derived.error());
            }
            std::uint32_t name_index = 0U;
            const Status named = add_name_to(next, *derived, name_index);
            if (!named) {
                return named;
            }
            copy.object_name.index = static_cast<std::int32_t>(name_index);
            copy.object_name.number = 0;
        }
        if (options.remap_source_references) {
            for (std::int32_t* field :
                 {&copy.class_index, &copy.super_index, &copy.template_index}) {
                if (*field <= 0) {
                    continue;
                }
                const std::uint32_t target = static_cast<std::uint32_t>(*field - 1);
                const std::map<std::uint32_t, std::uint32_t>::const_iterator mapped =
                    clone_of.find(target);
                if (mapped != clone_of.end()) {
                    *field = static_cast<std::int32_t>(mapped->second) + 1;
                }
            }
        }
        copy.serial_offset = 0;
        copy.serial_size = static_cast<std::int64_t>(source_payload.size());
        // Field/name-path validation is deferred until every clone row exists:
        // header refs may validly target a later clone row in the chain.
        std::vector<std::uint8_t> payload(source_payload.begin(), source_payload.end());
        next.exports.push_back(copy);
        if (next.export_payload_overrides.size() < next.exports.size()) {
            next.export_payload_overrides.resize(next.exports.size());
        }
        next.export_payload_overrides[new_index].emplace(std::move(payload));
        if (next.depends_map.present) {
            if (next.depends_map.export_dependencies.size() < next.exports.size()) {
                next.depends_map.export_dependencies.resize(next.exports.size());
            }
            if (source < candidate_.depends_map.export_dependencies.size()) {
                std::vector<std::int32_t> row = candidate_.depends_map.export_dependencies[source];
                if (options.remap_source_references) {
                    for (std::int32_t& dependency : row) {
                        if (dependency <= 0) {
                            continue;
                        }
                        const std::map<std::uint32_t, std::uint32_t>::const_iterator mapped =
                            clone_of.find(static_cast<std::uint32_t>(dependency - 1));
                        if (mapped != clone_of.end()) {
                            dependency = static_cast<std::int32_t>(mapped->second) + 1;
                        }
                    }
                }
                next.depends_map.export_dependencies[new_index] = std::move(row);
            }
        }
        ExportRowProvenance row;
        row.origin = next.reconstruction.export_rows[source].origin == ExportRowOrigin::appended
                         ? ExportRowOrigin::appended
                         : ExportRowOrigin::duplicated;
        if (row.origin == ExportRowOrigin::duplicated) {
            row.original_index = next.reconstruction.export_rows[source].original_index;
        }
        next.reconstruction.export_rows.push_back(row);
        if (options.remap_source_references) {
            const Package context = candidate_;
            std::uint64_t new_script_end = 0U;
            std::vector<std::uint8_t> rewritten;
            const Status rewritten_status =
                rewrite_export_payload_references(context, next, context.exports[source],
                                                  source_payload, remap, new_script_end, rewritten);
            if (!rewritten_status) {
                return rewritten_status;
            }
            next.export_payload_overrides[new_index] = std::move(rewritten);
            next.exports[new_index].serial_size =
                static_cast<std::int64_t>(next.export_payload_overrides[new_index]->size());
            if (next.exports[new_index].has_script_offsets) {
                next.exports[new_index].script_serialization_end_offset =
                    static_cast<std::int64_t>(new_script_end);
            }
        }
    }
    // Validate every cloned row once the complete clone set exists so
    // forward/sibling header references resolve against the final table.
    for (std::size_t position = 0; position < chain.size(); ++position) {
        const std::uint32_t new_index = base_index + static_cast<std::uint32_t>(position);
        std::span<const std::uint8_t> cloned_payload;
        if (!next.get_export_payload(new_index, cloned_payload)) {
            return std::unexpected(authoring_preservation("Cloned export payload is unavailable"));
        }
        const Status fields =
            validate_export_fields(next, next.exports[new_index], false, cloned_payload.size());
        if (!fields) {
            return fields;
        }
        const Status payload_proof =
            validate_authoring_payload(next, next.exports[new_index], cloned_payload);
        if (!payload_proof) {
            return payload_proof;
        }
        const Status unique = check_export_path_unique(next, new_index, next.exports[new_index]);
        if (!unique) {
            return unique;
        }
    }
    // Reject any cloned payload that duplicates an existing lazy GUID annotation.
    for (std::size_t position = 0; position < chain.size(); ++position) {
        const std::uint32_t new_index = base_index + static_cast<std::uint32_t>(position);
        std::span<const std::uint8_t> cloned;
        if (!next.get_export_payload(new_index, cloned)) {
            continue;
        }
        std::optional<Guid> cloned_guid;
        const Status read =
            read_payload_lazy_guid(next, next.exports[new_index], cloned, cloned_guid);
        if (!read) {
            return read;
        }
        const Status unique = ensure_lazy_guid_unique(next, new_index, cloned_guid);
        if (!unique) {
            return unique;
        }
    }
    next.summary.export_count = static_cast<std::int32_t>(next.exports.size());
    next.modified = true;
    raise_loaded_name_boundary_to_end(next);
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::exports | reconstruction_section::depends |
        reconstruction_section::searchable | reconstruction_section::import_type_hierarchies |
        reconstruction_section::registry;
    if (next.names.size() != names_before) {
        next.reconstruction.rebuilt_sections_mask |= reconstruction_section::names;
    }
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    out_index = base_index;
    return {};
}

Status PackageTransaction::duplicate_export(std::uint32_t source_index, std::uint32_t& out_index,
                                            const DuplicateExportOptions& options) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (source_index >= candidate_.exports.size()) {
        return std::unexpected(authoring_argument("Export index is out of range"));
    }
    const std::vector<std::uint32_t> descendants =
        collect_descendant_exports(candidate_, source_index);
    if (!descendants.empty() && !options.include_descendants) {
        return std::unexpected(authoring_preservation(
            "The export has descendant exports; pass include_descendants or map them explicitly"));
    }
    if (!descendants.empty()) {
        return duplicate_export_with_descendants(source_index, descendants, out_index, options);
    }
    if (candidate_.exports.size() >=
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(authoring_argument("Export table is full"));
    }
    Package next = candidate_;
    const std::size_t names_before = next.names.size();
    ensure_provenance_shape(next);
    std::span<const std::uint8_t> source_payload;
    if (!next.get_export_payload(source_index, source_payload)) {
        return std::unexpected(authoring_preservation("Source export payload is unavailable"));
    }
    if (options.outer_index.has_value() &&
        *options.outer_index != next.exports[source_index].outer_index &&
        (!next.asset_registry.objects.empty() || !next.thumbnails.entries.empty())) {
        return std::unexpected(authoring_preservation(
            "Reparenting a duplicated export requires regenerating path-keyed registry/thumbnail "
            "records"));
    }
    const Status asset_guard = reject_asset_status_duplication(next, source_index);
    if (!asset_guard) {
        return asset_guard;
    }
    std::optional<Guid> source_lazy_guid;
    const Status lazy_read =
        read_payload_lazy_guid(next, next.exports[source_index], source_payload, source_lazy_guid);
    if (!lazy_read) {
        return lazy_read;
    }
    if (source_lazy_guid.has_value()) {
        return std::unexpected(authoring_preservation(
            "Duplicating an export with a lazy-object GUID annotation would violate GUID "
            "uniqueness"));
    }
    ExportEntry copy = next.exports[source_index];
    if (options.outer_index.has_value()) {
        copy.outer_index = *options.outer_index;
    }
    if (options.object_name.has_value()) {
        std::uint32_t name_index = 0;
        const Status named = add_name_to(next, *options.object_name, name_index);
        if (!named) {
            return named;
        }
        copy.object_name.index = static_cast<std::int32_t>(name_index);
        copy.object_name.number = 0;
    } else {
        const ValueResult<std::string> source_name =
            next.names.resolve_utf8(next.exports[source_index].object_name);
        if (!source_name) {
            return std::unexpected(authoring_argument("Source export name is invalid"));
        }
        const ValueResult<std::string> derived =
            derive_unique_name(next, copy.outer_index, *source_name);
        if (!derived) {
            return std::unexpected(derived.error());
        }
        std::uint32_t name_index = 0;
        const Status named = add_name_to(next, *derived, name_index);
        if (!named) {
            return named;
        }
        copy.object_name.index = static_cast<std::int32_t>(name_index);
        copy.object_name.number = 0;
    }
    const std::uint32_t new_index = static_cast<std::uint32_t>(next.exports.size());
    if (options.remap_source_references) {
        // Self/archetype/outer fields stored in the duplicated row are remapped
        // to the duplicate; payload remap is done below by rewriting the copied
        // bytes through the same typed writer with a local source->new map.
        for (std::int32_t* field :
             {&copy.class_index, &copy.super_index, &copy.template_index, &copy.outer_index}) {
            if (*field == static_cast<std::int32_t>(source_index) + 1) {
                *field = static_cast<std::int32_t>(new_index) + 1;
            }
        }
    }
    copy.serial_offset = 0;
    copy.serial_size = static_cast<std::int64_t>(source_payload.size());
    Status fields = validate_export_fields(next, copy, false, source_payload.size());
    if (!fields) {
        return fields;
    }
    const Status payload_proof = validate_authoring_payload(next, copy, source_payload);
    if (!payload_proof) {
        return payload_proof;
    }
    const Status unique = check_export_path_unique(next, next.exports.size(), copy);
    if (!unique) {
        return unique;
    }
    std::vector<std::uint8_t> payload(source_payload.begin(), source_payload.end());
    next.exports.push_back(copy);
    if (next.export_payload_overrides.size() < next.exports.size()) {
        next.export_payload_overrides.resize(next.exports.size());
    }
    next.export_payload_overrides[new_index].emplace(std::move(payload));
    if (next.depends_map.present) {
        if (next.depends_map.export_dependencies.size() < next.exports.size()) {
            next.depends_map.export_dependencies.resize(next.exports.size());
        }
        if (source_index < candidate_.depends_map.export_dependencies.size()) {
            next.depends_map.export_dependencies[new_index] =
                candidate_.depends_map.export_dependencies[source_index];
        }
    }
    ExportRowProvenance row;
    row.origin = next.reconstruction.export_rows[source_index].origin == ExportRowOrigin::appended
                     ? ExportRowOrigin::appended
                     : ExportRowOrigin::duplicated;
    if (row.origin == ExportRowOrigin::duplicated) {
        row.original_index = next.reconstruction.export_rows[source_index].original_index;
    }
    next.reconstruction.export_rows.push_back(row);
    if (options.remap_source_references) {
        const Package context = candidate_;
        PackageReferenceMaps maps = make_identity_reference_maps(context);
        maps.exports[source_index] = static_cast<std::int32_t>(new_index);
        std::uint64_t new_script_end = 0U;
        std::vector<std::uint8_t> rewritten;
        const Status rewritten_status =
            rewrite_export_payload_references(context, next, context.exports[source_index],
                                              source_payload, maps, new_script_end, rewritten);
        if (!rewritten_status) {
            return rewritten_status;
        }
        next.export_payload_overrides[new_index] = std::move(rewritten);
        next.exports[new_index].serial_size =
            static_cast<std::int64_t>(next.export_payload_overrides[new_index]->size());
        if (next.exports[new_index].has_script_offsets) {
            next.exports[new_index].script_serialization_end_offset =
                static_cast<std::int64_t>(new_script_end);
        }
        if (next.depends_map.present && new_index < next.depends_map.export_dependencies.size()) {
            for (std::int32_t& dependency : next.depends_map.export_dependencies[new_index]) {
                if (dependency == static_cast<std::int32_t>(source_index) + 1) {
                    dependency = static_cast<std::int32_t>(new_index) + 1;
                }
            }
        }
    }
    next.summary.export_count = static_cast<std::int32_t>(next.exports.size());
    next.modified = true;
    raise_loaded_name_boundary_to_end(next);
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::exports | reconstruction_section::depends |
        reconstruction_section::searchable | reconstruction_section::import_type_hierarchies |
        reconstruction_section::registry;
    if (next.names.size() != names_before) {
        next.reconstruction.rebuilt_sections_mask |= reconstruction_section::names;
    }
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    out_index = new_index;
    return {};
}

Status PackageTransaction::modify_export(std::uint32_t index, const ExportEntryPatch& patch) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.exports.size()) {
        return std::unexpected(authoring_argument("Export index is out of range"));
    }
    Package next = candidate_;
    ensure_provenance_shape(next);
    ExportEntry& entry = next.exports[index];
    const bool identity_change =
        (patch.object_name.has_value() && *patch.object_name != entry.object_name) ||
        (patch.outer_index.has_value() && *patch.outer_index != entry.outer_index);
    if (identity_change &&
        (!next.asset_registry.objects.empty() || !next.thumbnails.entries.empty())) {
        return std::unexpected(authoring_preservation(
            "Renaming/reparenting an export requires regenerating path-keyed registry/thumbnail "
            "records"));
    }
    std::span<const std::uint8_t> payload;
    if (!next.get_export_payload(index, payload)) {
        return std::unexpected(authoring_preservation("Export payload is unavailable"));
    }
    std::uint64_t payload_size = payload.size();
    if (patch.class_index.has_value()) {
        entry.class_index = *patch.class_index;
    }
    if (patch.super_index.has_value()) {
        entry.super_index = *patch.super_index;
    }
    if (patch.template_index.has_value()) {
        if (*patch.template_index != entry.template_index && *patch.template_index != 0) {
            return std::unexpected(
                authoring_argument("Cannot author a nonzero TemplateIndex on an uncooked export"));
        }
        entry.template_index = *patch.template_index;
    }
    if (patch.outer_index.has_value()) {
        entry.outer_index = *patch.outer_index;
    }
    if (patch.object_name.has_value()) {
        entry.object_name = *patch.object_name;
    }
    const bool class_or_name_change =
        (patch.class_index.has_value() &&
         *patch.class_index != candidate_.exports[index].class_index) ||
        (patch.super_index.has_value() &&
         *patch.super_index != candidate_.exports[index].super_index) ||
        (patch.object_name.has_value() &&
         *patch.object_name != candidate_.exports[index].object_name);
    if (patch.object_flags.has_value()) {
        entry.object_flags = *patch.object_flags;
    }
    if (patch.forced_export.has_value()) {
        entry.forced_export = *patch.forced_export;
    }
    if (patch.not_for_client.has_value()) {
        entry.not_for_client = *patch.not_for_client;
    }
    if (patch.not_for_server.has_value()) {
        entry.not_for_server = *patch.not_for_server;
    }
    if (patch.is_inherited_instance.has_value()) {
        entry.is_inherited_instance = *patch.is_inherited_instance;
    }
    if (patch.package_flags.has_value()) {
        entry.package_flags = *patch.package_flags;
    }
    if (patch.not_always_loaded_for_editor_game.has_value()) {
        entry.not_always_loaded_for_editor_game = *patch.not_always_loaded_for_editor_game;
    }
    if (patch.is_asset.has_value()) {
        entry.is_asset = *patch.is_asset;
    }
    if (patch.generate_public_hash.has_value()) {
        entry.generate_public_hash = *patch.generate_public_hash;
    }
    if (patch.script_start.has_value()) {
        entry.script_serialization_start_offset = *patch.script_start;
    }
    if (patch.script_end.has_value()) {
        entry.script_serialization_end_offset = *patch.script_end;
    }
    const Status fields = validate_export_fields(next, entry, false, payload_size);
    if (!fields) {
        return fields;
    }
    const Status unique = check_export_path_unique(next, index, entry);
    if (!unique) {
        return unique;
    }
    if (class_or_name_change) {
        const Status grounded = prove_authoring_grounded_payload(next, entry, payload);
        if (!grounded) {
            return std::unexpected(
                authoring_preservation("Class/name change makes the existing payload ungrounded: " +
                                       grounded.error().message));
        }
        next.reconstruction.structural_changes = true;
    }
    if (next.reconstruction.export_rows[index].origin == ExportRowOrigin::original) {
        next.reconstruction.export_rows[index].origin = ExportRowOrigin::modified;
    }
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |= reconstruction_section::exports;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::set_export_payload(std::uint32_t index,
                                              std::span<const std::uint8_t> payload,
                                              std::int64_t script_start, std::int64_t script_end) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.exports.size()) {
        return std::unexpected(authoring_argument("Export index is out of range"));
    }
    Package next = candidate_;
    ensure_provenance_shape(next);
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(authoring_argument("Export payload is too large"));
    }
    ExportEntry& entry = next.exports[index];
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    entry.serial_size = static_cast<std::int64_t>(payload.size());
    const Status fields = validate_export_fields(next, entry, false, payload.size());
    if (!fields) {
        return fields;
    }
    const Status payload_proof = validate_authoring_payload(next, entry, payload);
    if (!payload_proof) {
        return payload_proof;
    }
    std::optional<Guid> lazy_guid;
    Status lazy_read = read_payload_lazy_guid(next, entry, payload, lazy_guid);
    if (!lazy_read) {
        return lazy_read;
    }
    lazy_read = ensure_lazy_guid_unique(next, index, lazy_guid);
    if (!lazy_read) {
        return lazy_read;
    }
    if (next.export_payload_overrides.size() < next.exports.size()) {
        next.export_payload_overrides.resize(next.exports.size());
    }
    next.export_payload_overrides[index].emplace(payload.begin(), payload.end());
    if (next.reconstruction.export_rows[index].origin == ExportRowOrigin::original) {
        next.reconstruction.export_rows[index].origin = ExportRowOrigin::modified;
    }
    if (next.depends_map.present && next.depends_map.export_dependencies.size() > index) {
        const Status refreshed = refresh_export_dependency_row(next, index);
        if (!refreshed) {
            return refreshed;
        }
    }
    next.modified = true;
    raise_loaded_name_boundary_to_end(next);
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::exports | reconstruction_section::depends;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::remove_export(std::uint32_t index, const RemoveExportOptions& options) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.exports.size()) {
        return std::unexpected(authoring_argument("Export index is out of range"));
    }
    if (options.replacement_export_index.has_value() &&
        *options.replacement_export_index >= candidate_.exports.size()) {
        return std::unexpected(authoring_argument("Replacement export index is out of range"));
    }
    if (options.replacement_export_index.has_value() &&
        *options.replacement_export_index == index) {
        return std::unexpected(authoring_argument("An export cannot replace itself"));
    }
    if (!candidate_.asset_registry.objects.empty() || !candidate_.thumbnails.entries.empty()) {
        return std::unexpected(authoring_preservation(
            "Removing an export requires updating path-keyed registry/thumbnail records"));
    }
    std::set<std::size_t> removed{index};
    const std::vector<std::uint32_t> descendants = collect_descendant_exports(candidate_, index);
    if (!descendants.empty()) {
        if (options.remove_descendants) {
            for (std::uint32_t child : descendants) {
                removed.insert(child);
            }
        } else if (!options.replacement_export_index.has_value()) {
            return std::unexpected(authoring_preservation(
                "The export has descendant exports; pass remove_descendants or map explicitly"));
        }
    }
    if (options.remove_descendants && options.replacement_export_index.has_value()) {
        return std::unexpected(authoring_argument(
            "Cannot both remove descendants and redirect references to one replacement"));
    }
    if (options.replacement_export_index.has_value() &&
        removed.find(*options.replacement_export_index) != removed.end()) {
        return std::unexpected(authoring_argument("Replacement target is also removed"));
    }
    const Package before = candidate_;
    PackageReferenceMaps maps = make_identity_reference_maps(before);
    maps.exports =
        build_compaction_map(before.exports.size(), removed,
                             options.replacement_export_index.has_value()
                                 ? std::optional<std::size_t>(*options.replacement_export_index)
                                 : std::nullopt);
    maps.has_removals = true;
    Package next = before;
    ExportTable exports;
    std::vector<std::int64_t> old_indices;
    old_indices.reserve(before.exports.size() - removed.size());
    for (std::size_t old = 0; old < before.exports.size(); ++old) {
        if (removed.find(old) != removed.end()) {
            continue;
        }
        exports.push_back(before.exports[old]);
        old_indices.push_back(static_cast<std::int64_t>(old));
    }
    next.exports = std::move(exports);
    next.export_payload_overrides = copy_old_payload_overrides(before, old_indices);
    if (before.depends_map.present) {
        std::vector<std::vector<std::int32_t>> rows;
        rows.reserve(old_indices.size());
        for (std::int64_t old : old_indices) {
            const std::size_t old_index = static_cast<std::size_t>(old);
            if (old_index < before.depends_map.export_dependencies.size()) {
                rows.push_back(before.depends_map.export_dependencies[old_index]);
            } else {
                rows.push_back({});
            }
        }
        next.depends_map.export_dependencies = std::move(rows);
    }
    next.summary.export_count = static_cast<std::int32_t>(next.exports.size());
    // Remap payloads and header references; removed payloads are dropped.
    const Status remapped = remap_package_references_with_rows(before, next, maps, old_indices);
    if (!remapped) {
        return remapped;
    }
    // Remap also walks depends rows; row count was already selected. Every
    // surviving row changed table identity/offset placement, so mark it modified.
    next.reconstruction.export_rows = select_provenance_rows(before, old_indices);
    for (ExportRowProvenance& row : next.reconstruction.export_rows) {
        if (row.origin == ExportRowOrigin::original) {
            row.origin = ExportRowOrigin::modified;
        }
    }
    next.reconstruction.present = true;
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::exports | reconstruction_section::depends |
        reconstruction_section::searchable | reconstruction_section::import_type_hierarchies |
        reconstruction_section::registry | reconstruction_section::metadata;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::add_soft_object_path(const SoftObjectPath& path,
                                                std::uint32_t& out_index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (!candidate_.summary.versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        return std::unexpected(authoring_unsupported(
            "Soft object path table is not serialized by this package version"));
    }
    const Package& check = candidate_;
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        if (!check.summary.versions.ue5_at_least(
                ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
            return std::unexpected(authoring_argument(
                "Modern direct soft paths require the asset-path-name-removal version gate"));
        }
        Status named = validate_name_reference(check, path.package_name, "Soft path PackageName");
        if (!named) {
            return named;
        }
        named = validate_name_reference(check, path.asset_name, "Soft path AssetName");
        if (!named) {
            return named;
        }
    } else if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        if (check.summary.versions.ue5_at_least(
                ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
            !check.summary.versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
            return std::unexpected(authoring_argument(
                "Legacy FName+FString soft paths require the legacy soft-path version gate"));
        }
        const Status named =
            validate_name_reference(check, path.legacy_asset_path, "Soft path AssetPath");
        if (!named) {
            return named;
        }
    } else if (check.summary.versions.ue5_at_least(
                   ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
               check.summary.versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
        return std::unexpected(authoring_argument(
            "Legacy FString-only soft paths require the pre-514 legacy version gate"));
    }
    Package before = candidate_;
    const bool had_table = !before.soft_object_paths.entries.empty();
    Package next = before;
    const std::uint32_t index = static_cast<std::uint32_t>(next.soft_object_paths.entries.size());
    next.soft_object_paths.entries.push_back(path);
    next.summary.soft_object_paths_count =
        static_cast<std::int32_t>(next.soft_object_paths.entries.size());
    PackageReferenceMaps maps = make_identity_reference_maps(before);
    maps.soft_paths.push_back(static_cast<std::int32_t>(index));
    if (!had_table) {
        // Inline -> indexed transition requires full typed payload coverage.
        maps.soft_paths.assign(before.soft_object_paths.entries.size(), -1);
        std::vector<std::int64_t> old_indices(before.exports.size());
        for (std::size_t row = 0; row < old_indices.size(); ++row) {
            old_indices[row] = static_cast<std::int64_t>(row);
        }
        const Status remapped = remap_package_references_with_rows(before, next, maps, old_indices);
        if (!remapped) {
            return remapped;
        }
        // The transition remaps soft values in place.
    }
    // Append the package part to the soft package reference list when missing.
    if (next.soft_package_references.present &&
        !next.names.is_none(path.variant == SoftObjectPath::Variant::modern_direct
                                ? path.package_name
                                : NameRef{})) {
        const NameRef package_ref =
            path.variant == SoftObjectPath::Variant::modern_direct          ? path.package_name
            : path.variant == SoftObjectPath::Variant::legacy_fname_fstring ? path.legacy_asset_path
                                                                            : NameRef{};
        if (!next.names.is_none(package_ref)) {
            bool present = false;
            for (const NameRef& existing : next.soft_package_references.references) {
                if (existing == package_ref) {
                    present = true;
                    break;
                }
            }
            if (!present &&
                next.soft_package_references.references.size() <
                    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                const std::uint32_t new_index =
                    static_cast<std::uint32_t>(next.soft_package_references.references.size());
                next.soft_package_references.references.push_back(package_ref);
                next.summary.soft_package_references_count =
                    static_cast<std::int32_t>(next.soft_package_references.references.size());
                BitArray& bits = next.asset_registry.dependency.soft_package_used_in_game;
                if (next.asset_registry.dependency.present &&
                    bits.num_bits == static_cast<std::int32_t>(new_index)) {
                    const std::uint32_t word = new_index / kBitArrayWordBits;
                    if (bits.words.size() <= word) {
                        bits.words.resize(static_cast<std::size_t>(word) + 1U, 0U);
                    }
                    bits.words[word] |= 1U << (new_index & kBitArrayWordMask);
                    bits.num_bits = next.summary.soft_package_references_count;
                }
            }
        }
    }
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::soft_paths | reconstruction_section::metadata |
        reconstruction_section::exports | reconstruction_section::soft_refs |
        reconstruction_section::registry;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    out_index = index;
    return {};
}

Status PackageTransaction::remove_soft_object_path(std::uint32_t index) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if (index >= candidate_.soft_object_paths.entries.size()) {
        return std::unexpected(authoring_argument("Soft object path index is out of range"));
    }
    Package before = candidate_;
    PackageReferenceMaps maps = make_identity_reference_maps(before);
    const std::size_t remaining = before.soft_object_paths.entries.size() - 1U;
    maps.soft_paths =
        build_compaction_map(before.soft_object_paths.entries.size(), {index}, std::nullopt);
    maps.has_removals = true;
    Package next = before;
    std::vector<SoftObjectPath> paths;
    paths.reserve(remaining);
    for (std::size_t i = 0; i < before.soft_object_paths.entries.size(); ++i) {
        if (i != index) {
            paths.push_back(before.soft_object_paths.entries[i]);
        }
    }
    next.soft_object_paths.entries = std::move(paths);
    next.summary.soft_object_paths_count =
        static_cast<std::int32_t>(next.soft_object_paths.entries.size());
    std::vector<std::int64_t> old_indices(before.exports.size());
    for (std::size_t row = 0; row < old_indices.size(); ++row) {
        old_indices[row] = static_cast<std::int64_t>(row);
    }
    const Status remapped = remap_package_references_with_rows(before, next, maps, old_indices);
    if (!remapped) {
        return remapped;
    }
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |=
        reconstruction_section::soft_paths | reconstruction_section::metadata |
        reconstruction_section::exports | reconstruction_section::soft_refs |
        reconstruction_section::registry;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::refresh_dependencies() {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    Package next = candidate_;
    // Remap uses the current package's tables; rebuild all rows.
    const Status status = refresh_all_dependency_rows(next);
    if (!status) {
        return status;
    }
    next.modified = true;
    next.reconstruction.rebuilt_sections_mask |= reconstruction_section::depends;
    next.reconstruction.structural_changes = true;
    candidate_ = std::move(next);
    return {};
}

Status PackageTransaction::set_package_flags(std::uint32_t flags) {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    if ((flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_unversioned,
                       "Cannot set PKG_UnversionedProperties on a supported package"));
    }
    const std::uint32_t forbidden =
        flags & (package_flags::kCooked | package_flags::kFilterEditorOnly |
                 package_flags::kLoadUncooked | package_flags::kCookGenerated);
    if (forbidden != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_cooked,
                       "Cannot set cooked/filtered package flags on a supported package"));
    }
    candidate_.summary.package_flags = flags;
    candidate_.modified = true;
    return {};
}

Status PackageTransaction::validate() {
    const Status open = check_open();
    if (!open) {
        return open;
    }
    Package package = clone_package_for_transaction(candidate_);
    package.summary.name_count = static_cast<std::int32_t>(package.names.size());
    package.summary.import_count = static_cast<std::int32_t>(package.imports.size());
    package.summary.export_count = static_cast<std::int32_t>(package.exports.size());
    package.summary.soft_object_paths_count =
        static_cast<std::int32_t>(package.soft_object_paths.entries.size());
    package.summary.soft_package_references_count =
        static_cast<std::int32_t>(package.soft_package_references.references.size());
    package.summary.import_type_hierarchies_count =
        static_cast<std::int32_t>(package.import_type_hierarchies.entries.size());
    package.summary.gatherable_text_data_count =
        static_cast<std::int32_t>(package.gatherable_text.entries.size());
    package.summary.preload_dependency_count =
        package.preload_dependencies.empty()
            ? -1
            : static_cast<std::int32_t>(package.preload_dependencies.size());
    if (package.summary.name_count != static_cast<std::int32_t>(package.names.size()) ||
        package.summary.import_count != static_cast<std::int32_t>(package.imports.size()) ||
        package.summary.export_count != static_cast<std::int32_t>(package.exports.size())) {
        return std::unexpected(authoring_argument("Table counts disagree with summary counts"));
    }
    if (package.reconstruction.present &&
        package.reconstruction.export_rows.size() != package.exports.size()) {
        return std::unexpected(authoring_argument("Export provenance row count is invalid"));
    }
    if (package.loaded_from_source && !package.programmatic &&
        package.original_export_offsets.size() != package.original_export_sizes.size()) {
        return std::unexpected(authoring_preservation("Original export geometry is invalid"));
    }
    if (package.depends_map.present &&
        package.depends_map.export_dependencies.size() != package.exports.size()) {
        return std::unexpected(
            authoring_argument("DependsMap row count does not match ExportCount"));
    }
    for (std::size_t index = 0; index < package.imports.size(); ++index) {
        const Status fields = validate_import_fields(package, package.imports[index]);
        if (!fields) {
            return fields;
        }
    }
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            payload = {};
        }
        const Status fields = validate_export_fields(package, entry, false, payload.size());
        if (!fields) {
            return fields;
        }
        const Status grounded = prove_authoring_grounded_payload(package, entry, payload);
        if (!grounded) {
            return std::unexpected(
                authoring_preservation("Export payload is not a grounded supported object frame: " +
                                       grounded.error().message));
        }
    }
    const Status unique = validate_unique_export_objects(package);
    if (!unique) {
        return unique;
    }
    // Prove every local lazy-object reference targets an export carrying a
    // valid nonzero unique lazy GUID annotation.
    {
        const ValueResult<PackageReferenceCoverage> coverage =
            scan_package_reference_coverage(package);
        if (!coverage) {
            return std::unexpected(coverage.error());
        }
        for (std::uint32_t target : coverage->lazy_reference_targets) {
            if (target >= package.exports.size()) {
                return std::unexpected(
                    authoring_argument("Lazy object reference target is out of range"));
            }
            std::span<const std::uint8_t> target_payload;
            if (!package.get_export_payload(target, target_payload)) {
                return std::unexpected(
                    authoring_preservation("Lazy object reference target payload is unavailable"));
            }
            std::optional<Guid> target_guid;
            const Status guid_status = read_payload_lazy_guid(package, package.exports[target],
                                                              target_payload, target_guid);
            if (!guid_status) {
                return guid_status;
            }
            if (!target_guid.has_value()) {
                return std::unexpected(authoring_preservation(
                    "A lazy object reference target lacks a valid lazy GUID annotation"));
            }
        }
    }
    Package graph_view = package;
    const Status graph = validate_object_graph(graph_view);
    if (!graph) {
        return graph;
    }
    const Status preload = validate_preload_dependencies(graph_view);
    if (!preload) {
        return preload;
    }
    // Validate preload package indices.
    for (const std::int32_t raw : package.preload_dependencies) {
        const Status index = validate_index_field(package, raw, "Preload dependency");
        if (!index) {
            return index;
        }
    }
    // Validate soft package references / registry bits.
    for (const NameRef& reference : package.soft_package_references.references) {
        const Status named = validate_name_reference(package, reference, "Soft package reference");
        if (!named) {
            return named;
        }
    }
    for (const SearchableNameEntry& entry : package.searchable_names.entries) {
        const Status index =
            validate_index_field(package, entry.package_index, "Searchable names package index");
        if (!index) {
            return index;
        }
        for (const NameRef& name : entry.names) {
            const Status named = validate_name_reference(package, name, "Searchable name");
            if (!named) {
                return named;
            }
        }
    }
    for (const ImportTypeHierarchyEntry& entry : package.import_type_hierarchies.entries) {
        const Status index =
            validate_index_field(package, entry.package_index, "Import type hierarchy index");
        if (!index) {
            return index;
        }
        for (const TypeResource& resource : entry.super_types) {
            for (const NameRef* reference : {&resource.type_name, &resource.package_name,
                                             &resource.class_name, &resource.class_package_name}) {
                const Status named = validate_name_reference(package, *reference, "Type resource");
                if (!named) {
                    return named;
                }
            }
        }
    }
    for (const MetadataObjectEntry& entry : package.metadata.object_entries) {
        if (entry.soft_object_path_index >= 0 &&
            static_cast<std::size_t>(entry.soft_object_path_index) >=
                package.soft_object_paths.entries.size()) {
            return std::unexpected(authoring_argument("Metadata soft path index is out of range"));
        }
        for (const MetadataTag& tag : entry.tags) {
            const Status named = validate_name_reference(package, tag.key, "Metadata tag key");
            if (!named) {
                return named;
            }
        }
    }
    for (const MetadataRootEntry& entry : package.metadata.root_entries) {
        const Status named = validate_name_reference(package, entry.key, "Metadata root key");
        if (!named) {
            return named;
        }
    }
    for (const SoftObjectPath& path : package.soft_object_paths.entries) {
        if (path.variant == SoftObjectPath::Variant::modern_direct) {
            Status named = validate_name_reference(package, path.package_name, "Soft path package");
            if (!named) {
                return named;
            }
            named = validate_name_reference(package, path.asset_name, "Soft path asset");
            if (!named) {
                return named;
            }
        } else if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
            const Status named =
                validate_name_reference(package, path.legacy_asset_path, "Soft path asset");
            if (!named) {
                return named;
            }
        }
    }
    for (const ExtraPackageDependency& extra :
         package.asset_registry.dependency.extra_package_dependencies) {
        const Status named = validate_name_reference(package, extra.name, "Registry dependency");
        if (!named) {
            return named;
        }
    }
    return {};
}

ValueResult<WriteResult> PackageTransaction::commit(const WriteOptions& options) {
    const Status open = check_open();
    if (!open) {
        return std::unexpected(open.error());
    }
    const Status valid = validate();
    if (!valid) {
        return std::unexpected(valid.error());
    }
    Package staged;
    try {
        staged = clone_package_for_transaction(candidate_);
    } catch (...) {
        return std::unexpected(make_error(
            ErrorCategory::internal_error,
            "Staging allocation failed before commit; live package unchanged", GSection));
    }
    staged.modified = true;
    staged.summary.name_count = static_cast<std::int32_t>(staged.names.size());
    staged.summary.import_count = static_cast<std::int32_t>(staged.imports.size());
    staged.summary.export_count = static_cast<std::int32_t>(staged.exports.size());
    staged.summary.soft_object_paths_count =
        static_cast<std::int32_t>(staged.soft_object_paths.entries.size());
    staged.summary.soft_package_references_count =
        static_cast<std::int32_t>(staged.soft_package_references.references.size());
    staged.summary.import_type_hierarchies_count =
        static_cast<std::int32_t>(staged.import_type_hierarchies.entries.size());
    staged.summary.gatherable_text_data_count =
        static_cast<std::int32_t>(staged.gatherable_text.entries.size());
    staged.summary.preload_dependency_count =
        staged.preload_dependencies.empty()
            ? -1
            : static_cast<std::int32_t>(staged.preload_dependencies.size());
    ValueResult<WriteResult> written;
    try {
        written = serialize_package(staged, options);
    } catch (...) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error,
                       "Writer preflight threw an exception; live package unchanged", GSection));
    }
    if (!written) {
        return written;
    }
    // Publish only after writer preflight/serialization succeeded and retire all
    // reconstruction authority. A fresh parsed baseline allows repeated
    // transactions and stationary preflight to work on published state.
    staged.reconstruction = PackageReconstructionProof{};
    if (staged.loaded_from_source) {
        OpenOptions reopen_options;
        reopen_options.source_name = "<package-transaction>";
        // Preserve the caller's parse/validation policy so a strict package
        // keeps strict reparse semantics on publish.
        reopen_options.limits = original_.limits;
        reopen_options.validation_mode = original_.validation_mode;
        ValueResult<Package> baseline = load_package_from_memory(written->bytes, reopen_options);
        if (!baseline) {
            return std::unexpected(authoring_preservation(
                "Published package bytes could not establish a fresh baseline"));
        }
        target_ = std::move(*baseline);
    } else {
        target_ = std::move(staged);
    }
    close_transaction();
    return written;
}

void PackageTransaction::rollback() noexcept {
    if (!open_) {
        return;
    }
    try {
        Package restored = clone_package_for_transaction(original_);
        candidate_ = std::move(restored);
    } catch (...) {
        // Leave candidate unmodified if restore allocation fails; live package
        // was never touched.
    }
    close_transaction();
}

Status refresh_package_dependencies(Package& package) {
    PackageTransaction transaction(package);
    const Status refreshed = transaction.refresh_dependencies();
    if (!refreshed) {
        return refreshed;
    }
    const libuasset::ValueResult<WriteResult> committed = transaction.commit();
    if (!committed) {
        return std::unexpected(committed.error());
    }
    return {};
}

} // namespace libuasset

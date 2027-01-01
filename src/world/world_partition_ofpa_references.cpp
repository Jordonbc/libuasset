// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_ofpa_references.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "core/error.h"
#include "package/package_soft_path.h"
#include "schema/schema_match_struct_map.h"
#include "world/world_partition_naming.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_validation_scan.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "ofpa-validation";
constexpr const char* GClassificationSection = "ofpa";
constexpr const char* GNoneName = "None";
constexpr const char* GActorRoot = "__ExternalActors__";
constexpr const char* GObjectRoot = "__ExternalObjects__";
constexpr const char* GContentBundle = "ContentBundle";
constexpr const char* GEdl = "EDL";

/** True when a path is empty or the literal None FName text. */
bool is_empty_or_none(const std::string& path) noexcept {
    return path.empty() || path == GNoneName;
}

/** Finds a path segment bounded by slashes. */
std::size_t find_segment(std::string_view path, std::string_view segment) noexcept {
    std::size_t position = 0U;
    while (true) {
        const std::size_t found = path.find(segment, position);
        if (found == std::string_view::npos) {
            return std::string_view::npos;
        }
        const bool left = found == 0U || path[found - 1U] == '/';
        const std::size_t after = found + segment.size();
        const bool right = after == path.size() || path[after] == '/';
        if (left && right) {
            return found;
        }
        position = found + 1U;
    }
}

} // namespace

ValueResult<OfpaPackagePathClassification>
classify_ofpa_package_path(std::string_view package_path) {
    const std::size_t actors_pos = find_segment(package_path, GActorRoot);
    const std::size_t objects_pos = find_segment(package_path, GObjectRoot);
    if (actors_pos == std::string_view::npos && objects_pos == std::string_view::npos) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Path is not an OFPA external package",
                                          GClassificationSection));
    }
    const bool external_objects =
        objects_pos != std::string_view::npos &&
        (actors_pos == std::string_view::npos || objects_pos < actors_pos);
    const std::size_t root_pos = external_objects ? objects_pos : actors_pos;
    const std::size_t root_len = external_objects ? std::string_view(GObjectRoot).size()
                                                  : std::string_view(GActorRoot).size();
    const std::size_t slash = package_path.find_last_of('/');
    if (slash == std::string_view::npos || slash + 1U >= package_path.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "OFPA package path has no base filename",
                                          GClassificationSection));
    }
    const std::string_view base = package_path.substr(slash + 1U);
    std::uint32_t scheme = 0U;
    bool has_scheme = false;
    const ValueResult<std::uint32_t> inferred = ofpa_infer_scheme(base);
    if (!inferred) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "OFPA base filename length is neither 21 nor 22",
                                          GClassificationSection));
    }
    scheme = *inferred;
    has_scheme = true;
    OfpaPackagePathClassification result;
    const std::size_t after_root = root_pos + root_len;
    const std::string_view content_bundle(GContentBundle);
    const std::string_view edl(GEdl);
    OfpaPackageKind kind =
        external_objects ? OfpaPackageKind::external_objects : OfpaPackageKind::external_actors;
    if (!external_objects && after_root < package_path.size() && package_path[after_root] == '/') {
        const std::size_t next = after_root + 1U;
        const bool is_bundle = package_path.substr(next, content_bundle.size()) == content_bundle &&
                               next + content_bundle.size() < package_path.size() &&
                               package_path[next + content_bundle.size()] == '/';
        const bool is_edl = package_path.substr(next, edl.size()) == edl &&
                            next + edl.size() < package_path.size() &&
                            package_path[next + edl.size()] == '/';
        if (is_bundle) {
            kind = OfpaPackageKind::content_bundle;
            const std::size_t guid_begin = next + content_bundle.size() + 1U;
            const std::size_t guid_end = package_path.find('/', guid_begin);
            if (guid_end == std::string_view::npos || guid_end == guid_begin ||
                guid_end + 1U >= package_path.size()) {
                result.malformed_prefix_guid = true;
            } else {
                result.has_content_bundle_guid = true;
                result.content_bundle_guid = package_path.substr(guid_begin, guid_end - guid_begin);
            }
        } else if (is_edl) {
            kind = OfpaPackageKind::edl;
            const std::size_t guid_begin = next + edl.size() + 1U;
            const std::size_t guid_end = package_path.find('/', guid_begin);
            if (guid_end == std::string_view::npos || guid_end == guid_begin ||
                guid_end + 1U >= package_path.size()) {
                result.malformed_prefix_guid = true;
            } else {
                result.has_edl_guid = true;
                result.edl_guid = package_path.substr(guid_begin, guid_end - guid_begin);
            }
        }
    }
    result.kind = kind;
    result.scheme = scheme;
    result.has_scheme = has_scheme;
    result.is_external_objects = external_objects;
    result.prefix = package_path.substr(0U, slash);
    result.base_filename = base;
    return result;
}

namespace {

/** Appends the scheme-specific key split. */
void append_key_split(std::string& out, const std::string& key, std::uint32_t scheme) {
    if (scheme == static_cast<std::uint32_t>(OfpaPackagingScheme::original)) {
        out.append(key.substr(0U, 2U));
        out.push_back('/');
        out.append(key.substr(2U, 2U));
        out.push_back('/');
        out.append(key.substr(4U));
    } else {
        out.append(key.substr(0U, 1U));
        out.push_back('/');
        out.append(key.substr(1U, 2U));
        out.push_back('/');
        out.append(key.substr(3U));
    }
}

/** Reconstructs a canonical actor path from a scheme split package path. */
ValueResult<std::string> reconstruct_actor_path(const OfpaPackagePathClassification& classified) {
    const std::string_view prefix = classified.prefix;
    const char* root_literal = classified.is_external_objects ? GObjectRoot : GActorRoot;
    const std::string_view root(root_literal);
    const std::size_t root_pos = find_segment(prefix, root);
    if (root_pos == std::string_view::npos || root_pos + root.size() >= prefix.size() ||
        prefix[root_pos + root.size()] != '/') {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "External package prefix has no root segment", GSection));
    }
    const std::string_view mount = prefix.substr(0U, root_pos);
    const std::string_view after_root = prefix.substr(root_pos + root.size() + 1U);
    std::string_view relative = after_root;
    if (classified.kind == OfpaPackageKind::content_bundle) {
        if (!classified.has_content_bundle_guid) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Content-bundle path has no GUID segment", GSection));
        }
        relative = after_root.substr(std::string_view(GContentBundle).size() + 1U +
                                     classified.content_bundle_guid.size() + 1U);
    } else if (classified.kind == OfpaPackageKind::edl) {
        if (!classified.has_edl_guid) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "EDL path has no GUID segment", GSection));
        }
        relative =
            after_root.substr(std::string_view(GEdl).size() + 1U + classified.edl_guid.size() + 1U);
    }
    if (relative.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "External package relative path is empty", GSection));
    }
    std::string actor_path;
    if (classified.kind == OfpaPackageKind::content_bundle) {
        // Content-bundle actor paths are package-relative (`/<relative>/<share>.<actor>`).
        actor_path.push_back('/');
        actor_path.append(relative);
        actor_path.push_back('.');
    } else {
        actor_path.append(mount);
        actor_path.append(root);
        actor_path.push_back('/');
        actor_path.append(after_root);
        actor_path.push_back('.');
    }
    actor_path.append(classified.base_filename);
    return actor_path;
}

} // namespace

ValueResult<OfpaPackagePathClassification>
validate_ofpa_external_package_path(std::string_view package_path,
                                    std::string_view expected_actor_path) {
    const ValueResult<OfpaPackagePathClassification> classified =
        classify_ofpa_package_path(package_path);
    if (!classified) {
        return classified;
    }
    if (classified->malformed_prefix_guid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Content-bundle/EDL path GUID segment is missing",
                                          GSection));
    }
    const std::uint32_t scheme = classified->scheme;
    if (classified->is_external_objects &&
        scheme != static_cast<std::uint32_t>(OfpaPackagingScheme::reduced)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "External object packages must use the Reduced scheme",
                                          GSection));
    }
    std::string actor_path(expected_actor_path);
    if (actor_path.empty()) {
        const ValueResult<std::string> reconstructed = reconstruct_actor_path(*classified);
        if (!reconstructed) {
            return std::unexpected(reconstructed.error());
        }
        actor_path = *reconstructed;
    }
    const ValueResult<std::string> key = ofpa_actor_key_base36(actor_path);
    if (!key) {
        return std::unexpected(key.error());
    }
    std::string expected;
    expected.push_back('/');
    append_key_split(expected, *key, scheme);
    if (package_path.size() < expected.size() ||
        package_path.substr(package_path.size() - expected.size()) != expected) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "External package key does not match the actor path",
                                          GSection));
    }
    return classified;
}

OfpaExternalReferenceCollector::OfpaExternalReferenceCollector(const Package& package)
    : package_(package) {}

Status OfpaExternalReferenceCollector::record_reference(const std::string& path,
                                                        OfpaReferenceSourceKind source_kind,
                                                        std::uint32_t source_index) {
    if (is_empty_or_none(path)) {
        return {};
    }
    const ValueResult<OfpaPackagePathClassification> classified = classify_ofpa_package_path(path);
    if (!classified) {
        if (classified.error().category == ErrorCategory::invalid_argument) {
            // Ordinary non-OFPA package paths are outside collection scope.
            return {};
        }
        return std::unexpected(classified.error());
    }
    if (classified->malformed_prefix_guid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Content-bundle/EDL path GUID segment is missing",
                                          GClassificationSection));
    }
    if (classified->kind != OfpaPackageKind::external_actors &&
        classified->kind != OfpaPackageKind::content_bundle &&
        classified->kind != OfpaPackageKind::edl) {
        // External object packages are intentionally outside actor reference scope.
        return {};
    }
    ++total_reference_count_;
    const std::string folded_path = schema_match_detail::fold_ascii(path);
    const std::map<std::string, std::size_t>::iterator found = by_path_.find(folded_path);
    if (found != by_path_.end()) {
        ++references_[found->second].reference_count;
        return {};
    }
    OfpaExternalPackageReference entry;
    entry.path = path;
    entry.source_kind = source_kind;
    entry.source_index = source_index;
    entry.reference_count = 1U;
    const std::size_t new_index = references_.size();
    references_.push_back(std::move(entry));
    by_path_.emplace(folded_path, new_index);
    return {};
}

Status OfpaExternalReferenceCollector::record_name_reference(const NameRef& name,
                                                             OfpaReferenceSourceKind source_kind,
                                                             std::uint32_t source_index) {
    const ValueResult<std::string> resolved = resolve_name_ref(package_, name);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    return record_reference(*resolved, source_kind, source_index);
}

Status OfpaExternalReferenceCollector::record_package_name_reference(
    const NameRef& name, OfpaReferenceSourceKind source_kind, std::uint32_t source_index) {
    const ValueResult<std::string> resolved = resolve_name_ref(package_, name);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    return record_reference(package_component_from_path(*resolved), source_kind, source_index);
}

Status OfpaExternalReferenceCollector::soft_object_path_package(std::uint32_t index,
                                                                std::string& out_package) const {
    out_package.clear();
    if (index >= package_.soft_object_paths.entries.size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Soft object path index is out of range", GSection));
    }
    const SoftObjectPath& path = package_.soft_object_paths.entries[index];
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        if (package_.names.is_none(path.package_name)) {
            return {};
        }
        const ValueResult<std::string> resolved = resolve_name_ref(package_, path.package_name);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        out_package = package_component_from_path(*resolved);
        return {};
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        if (package_.names.is_none(path.legacy_asset_path)) {
            return {};
        }
        const ValueResult<std::string> resolved =
            resolve_name_ref(package_, path.legacy_asset_path);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        out_package = package_component_from_path(*resolved);
        return {};
    }
    out_package = package_component_from_path(path.legacy_full_path.to_utf8());
    return {};
}

Status
OfpaExternalReferenceCollector::resolve_import_containing_package(std::uint32_t import_index,
                                                                  std::string& out_package) const {
    out_package.clear();
    const std::size_t import_count = package_.imports.size();
    if (import_index >= import_count) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import index is outside import table bounds", GSection));
    }
    const std::size_t export_count = package_.exports.size();
    std::set<std::int64_t> visited;
    std::int64_t current = -static_cast<std::int64_t>(import_index) - 1;
    while (current < 0) {
        const std::size_t index = static_cast<std::size_t>(-current - 1);
        if (index >= import_count) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain is out of range", GSection));
        }
        if (!visited.insert(current).second) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain cycles", GSection));
        }
        const ImportEntry& entry = package_.imports[index];
        if (entry.has_package_name && !package_.names.is_none(entry.package_name)) {
            const ValueResult<std::string> name = resolve_name_ref(package_, entry.package_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = *name;
            return {};
        }
        if (entry.outer_index == 0) {
            const ValueResult<std::string> name = resolve_name_ref(package_, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = *name;
            return {};
        }
        current = entry.outer_index;
    }
    if (current > 0 && static_cast<std::uint64_t>(current) > export_count) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import outer chain export link is out of range",
                                          GSection));
    }
    // An import nested under a local export has no external package dependency.
    return {};
}

Status OfpaExternalReferenceCollector::collect_import_references() {
    const std::uint32_t count = static_cast<std::uint32_t>(package_.imports.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        const Status resolved = resolve_import_containing_package(index, package_path);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        const Status recorded =
            record_reference(package_path, OfpaReferenceSourceKind::import_table, index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    return {};
}

Status OfpaExternalReferenceCollector::collect_soft_package_references() {
    const std::uint32_t count =
        static_cast<std::uint32_t>(package_.soft_package_references.references.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        const Status recorded =
            record_name_reference(package_.soft_package_references.references[index],
                                  OfpaReferenceSourceKind::soft_package_reference, index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    return {};
}

Status OfpaExternalReferenceCollector::collect_soft_object_path_references() {
    const std::uint32_t count =
        static_cast<std::uint32_t>(package_.soft_object_paths.entries.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        const Status extracted = soft_object_path_package(index, package_path);
        if (!extracted) {
            return std::unexpected(extracted.error());
        }
        const Status recorded =
            record_reference(package_path, OfpaReferenceSourceKind::soft_object_path, index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    return {};
}

Status
OfpaExternalReferenceCollector::collect_descriptor_references(const WpActorDescriptorInfo& info,
                                                              std::uint32_t source_index) {
    if (info.has_actor_package) {
        const Status recorded = record_name_reference(
            info.actor_package, OfpaReferenceSourceKind::actor_descriptor, source_index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    if (info.has_actor_path) {
        Status recorded;
        if (info.actor_path_is_soft_path) {
            if (info.actor_path_soft.has_package_name) {
                recorded =
                    record_name_reference(info.actor_path_soft.package_name,
                                          OfpaReferenceSourceKind::actor_descriptor, source_index);
            }
        } else {
            recorded = record_package_name_reference(
                info.actor_path_name, OfpaReferenceSourceKind::actor_descriptor, source_index);
        }
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    if (info.has_hlod_layer) {
        Status recorded;
        if (info.hlod_layer_is_soft_path) {
            if (info.hlod_layer_soft.has_package_name) {
                recorded =
                    record_name_reference(info.hlod_layer_soft.package_name,
                                          OfpaReferenceSourceKind::actor_descriptor, source_index);
            }
        } else {
            recorded = record_package_name_reference(
                info.hlod_layer_name, OfpaReferenceSourceKind::actor_descriptor, source_index);
        }
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    if (info.has_external_data_layer_asset && info.external_data_layer_asset.has_package_name) {
        const Status recorded =
            record_name_reference(info.external_data_layer_asset.package_name,
                                  OfpaReferenceSourceKind::actor_descriptor, source_index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    return {};
}

Status OfpaExternalReferenceCollector::collect_actor_descriptor_references(
    const WorldPartitionVersions* versions) {
    ActorDescriptorScan scan;
    const Status scanned = scan_package_actor_descriptors(package_, versions, false, scan);
    if (!scanned) {
        return std::unexpected(scanned.error());
    }
    for (const ActorDescriptorRecord& record : scan.decoded) {
        const Status recorded = collect_descriptor_references(record.info, record.object_index);
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
    }
    return {};
}

} // namespace libuasset

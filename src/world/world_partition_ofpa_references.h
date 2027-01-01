// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_versions.h"

namespace libuasset {

/** Package classification of one candidate OFPA external package path. */
enum class OfpaPackageKind : std::uint32_t {
    none = 0U,
    external_actors = 1U,
    external_objects = 2U,
    content_bundle = 3U,
    edl = 4U
};

/** Package-local origin of one discovered OFPA external package reference. */
enum class OfpaReferenceSourceKind : std::uint32_t {
    import_table = 1U,
    soft_package_reference = 2U,
    soft_object_path = 3U,
    actor_descriptor = 4U
};

/** One deduplicated external actor package reference with its first occurrence. */
struct OfpaExternalPackageReference {
    std::string path;
    OfpaReferenceSourceKind source_kind = OfpaReferenceSourceKind::import_table;
    std::uint32_t source_index = 0U;
    std::uint32_t reference_count = 1U;
};

/** Full classification of one OFPA package path into kind, scheme and components. */
struct OfpaPackagePathClassification {
    /** Classified OFPA package kind. */
    OfpaPackageKind kind = OfpaPackageKind::none;
    /** Inferred packaging scheme value matching the public ABI enum. */
    std::uint32_t scheme = 0U;
    /** True when the base filename length implied a packaging scheme. */
    bool has_scheme = false;
    /** Path slice before the final slash, borrowing from the input path. */
    std::string_view prefix;
    /** Base filename slice after the final slash, borrowing from the input path. */
    std::string_view base_filename;
    /** True when the path is an external-data-layer (EDL) actor path. */
    bool has_edl_guid = false;
    /** EDL GUID text slice after `EDL/`, borrowing from the input path. */
    std::string_view edl_guid;
    /** True when the path is a content-bundle actor path. */
    bool has_content_bundle_guid = false;
    /** Content-bundle GUID text slice after `ContentBundle/`, borrowing from the input path. */
    std::string_view content_bundle_guid;
    /** True when the path is an external object package path. */
    bool is_external_objects = false;
    /** True when the content-bundle/EDL prefix carried an empty or malformed GUID segment. */
    bool malformed_prefix_guid = false;
};

/**
 * Classifies one OFPA package path into kind, scheme and path components.
 *
 * Paths without an external actors/objects root fail with invalid_argument.
 * Paths with no base filename or an unrecognized base filename length fail
 * with malformed_structure, matching the public OFPA package path contract.
 * Returned component views borrow from package_path.
 *
 * @param package_path Candidate package path text.
 * @return Classification on success, or a structured error.
 */
ValueResult<OfpaPackagePathClassification>
classify_ofpa_package_path(std::string_view package_path);

/**
 * Validates an external package path against a canonical actor path (spec 20.1 §1.2/§1.3).
 *
 * Original/Reduced split suffixes are compared against the derived key, with
 * external object packages required to use Reduced. ContentBundle/EDL paths
 * must carry a non-empty prefix GUID and match the actor key. When
 * expected_actor_path is empty the canonical actor path is reconstructed from
 * the package path (ContentBundle: `/<prefix>/<relative>/<share>.<actor>`;
 * EDL and plain actor paths: `/<mount>/<relative>/<share>.<actor>`), so a
 * mismatched package path is rejected.
 *
 * @param package_path Candidate external package path.
 * @param expected_actor_path Canonical actor path, or empty to derive one.
 * @return Classification (with kind) on success, or a structured error.
 */
/**
 * Validates an external package path against a canonical actor path (spec 20.1 §1.2/§1.3).
 *
 * The scheme split suffix is compared against the key derived from
 * expected_actor_path (or, when empty, from the actor path reconstructed
 * from the package path modulo ContentBundle/EDL/plugin prefixes). External
 * object packages must use the Reduced scheme; ContentBundle/EDL paths must
 * carry a non-empty prefix GUID.
 *
 * @param package_path Candidate external package path.
 * @param expected_actor_path Canonical actor path, or empty to derive one.
 * @return Classification on success (matches = true), or malformed_structure error.
 */
ValueResult<OfpaPackagePathClassification>
validate_ofpa_external_package_path(std::string_view package_path,
                                    std::string_view expected_actor_path);

/**
 * Collects deduplicated OFPA external actor package references from package-local sources.
 *
 * Deduplication uses ASCII case-insensitive object-path equality; the first
 * occurrence supplies path and source metadata, and duplicate occurrences
 * increment reference_count. Malformed OFPA external package paths fail with
 * malformed_structure; ordinary non-OFPA paths and external object packages
 * are outside collection scope and ignored.
 */
class OfpaExternalReferenceCollector {
  public:
    /**
     * Prepares collection for one package.
     *
     * @param package Package whose tables and descriptors are scanned.
     */
    explicit OfpaExternalReferenceCollector(const Package& package);

    /**
     * Collects classified references from import table entries.
     */
    Status collect_import_references();

    /**
     * Collects classified references from soft package reference entries.
     */
    Status collect_soft_package_references();

    /**
     * Collects classified references from soft object path table entries.
     */
    Status collect_soft_object_path_references();

    /**
     * Collects classified references from actor descriptor fields.
     *
     * @param versions Optional explicit World Partition gates; null resolves per descriptor.
     */
    Status collect_actor_descriptor_references(const WorldPartitionVersions* versions);

    /**
     * Collects classified references from one decoded actor descriptor field snapshot.
     *
     * @param info Decoded descriptor fields to inspect.
     * @param source_index Package-local registry object index of the descriptor.
     */
    Status collect_descriptor_references(const WpActorDescriptorInfo& info,
                                         std::uint32_t source_index);

    /** Total classified reference occurrences, including duplicates. */
    std::uint32_t total_reference_count() const noexcept {
        return total_reference_count_;
    }

    /** Deduplicated references in first-seen order. */
    const std::vector<OfpaExternalPackageReference>& references() const noexcept {
        return references_;
    }

  private:
    /** Records one classified reference occurrence when it is an actor package. */
    Status record_reference(const std::string& path, OfpaReferenceSourceKind source_kind,
                            std::uint32_t source_index);
    /** Resolves one stored FName reference and records its candidate path. */
    Status record_name_reference(const NameRef& name, OfpaReferenceSourceKind source_kind,
                                 std::uint32_t source_index);
    /** Resolves one stored FName to its package component and records it. */
    Status record_package_name_reference(const NameRef& name, OfpaReferenceSourceKind source_kind,
                                         std::uint32_t source_index);
    /** Extracts the package component from one package-local soft object path entry. */
    Status soft_object_path_package(std::uint32_t index, std::string& out_package) const;
    /** Resolves the containing package name for one import package index. */
    Status resolve_import_containing_package(std::uint32_t import_index,
                                             std::string& out_package) const;

    const Package& package_;
    std::vector<OfpaExternalPackageReference> references_;
    std::map<std::string, std::size_t> by_path_;
    std::uint32_t total_reference_count_ = 0U;
};

} // namespace libuasset

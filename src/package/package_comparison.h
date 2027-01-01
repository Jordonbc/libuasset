// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/property_values.h"

namespace libuasset {

/** Comparison profiles from Specifications/25-Semantic-Comparison.md section 4. */
enum class ComparisonProfile : std::uint8_t {
    content = 0,
    full_editor = 1,
    compatibility = 2,
    byte = 3,
};

/** One grouped byte difference range with its section attribution. */
struct ByteDifferenceRange {
    /** Start byte offset. */
    std::uint64_t offset = 0U;
    /** End byte offset (exclusive). */
    std::uint64_t end = 0U;
    /** Logical section containing the range. */
    std::string section;
};

/** One structured difference between two canonicalized packages. */
struct ComparisonDifference {
    /** Taxonomy category from specification 25 section 3. */
    std::string category;
    /** Logical section where the difference was found. */
    std::string section;
    /** Canonical object/package path when known. */
    std::string object_path;
    /** Property path including container context when known. */
    std::string property_path;
    /** Left decoded value or opaque descriptor. */
    std::string left;
    /** Right decoded value or opaque descriptor. */
    std::string right;
    /** Human-readable explanation. */
    std::string message;
    /** True when the difference does not change semantics. */
    bool representational = false;
    /** True when one or both sides could not be decoded. */
    bool opaque = false;
    /** Byte offset in the left package when meaningful. */
    std::optional<std::uint64_t> offset;
};

/** One marker for a region that could not be decoded for semantic comparison. */
struct ComparisonOpaqueMarker {
    /** Region category. */
    std::string category;
    /** Canonical object path when known. */
    std::string object_path;
    /** True when the raw bytes/identity matched on both sides. */
    bool equal = true;
    /** Short descriptor of the opaque bytes. */
    std::string descriptor;
};

/** Complete comparison report for one package pair. */
struct ComparisonResult {
    /** Selected comparison profile. */
    ComparisonProfile profile = ComparisonProfile::content;
    /** True when both source buffers are byte-for-byte identical. */
    bool byte_identical = false;
    /** True when semantic comparison found no semantic differences. */
    bool semantic_equal = false;
    /** First differing byte offset when byte buffers differ. */
    std::optional<std::uint64_t> first_differing_offset;
    /** Grouped differing byte ranges by section. */
    std::vector<ByteDifferenceRange> byte_ranges;
    /** Structured differences in deterministic order. */
    std::vector<ComparisonDifference> differences;
    /** Observed representation-only normalization reasons. */
    std::vector<std::string> normalization_reasons;
    /** Opaque/unknown region markers. */
    std::vector<ComparisonOpaqueMarker> opaque_markers;
};

/**
 * Compares two packages under one explicit profile.
 *
 * Byte verdict compares original source buffers when both are available;
 * otherwise both packages are serialized in memory to obtain bytes. Semantic
 * verdict resolves names, indices and object paths through each package's own
 * tables before comparing, and compares tagged property values through the
 * shared decoded-value representation. Unresolvable values are reported as
 * opaque rather than asserted semantically equal. The input packages are not
 * modified and no external packages are loaded.
 *
 * @param left First package.
 * @param right Second package.
 * @param profile Explicit comparison profile.
 * @return Comparison report or a structured Error when inputs cannot be
 *         serialized or decoded safely.
 */
ValueResult<ComparisonResult> compare_packages(const Package& left, const Package& right,
                                               ComparisonProfile profile);

/** One canonical property slot extracted from an export payload. */
struct CanonicalPropertySlot {
    /** Resolved property name including numeric suffix. */
    std::string name;
    /** Effective static array index. */
    std::int32_t array_index = 0;
    /** Canonical type-tree/legacy type descriptor. */
    std::string type;
    /** Property GUID text when present. */
    std::string property_guid;
    /** Tag flags relevant to meaning (BoolTrue/SkippedSerialize etc.). */
    std::uint8_t flags = 0U;
    /** Canonical decoded value key, or empty for opaque values. */
    std::string value;
    /** True when value decoding fell back to opaque bytes. */
    bool opaque = false;
    /** Opaque value byte descriptor. */
    std::string opaque_descriptor;
    /** Raw tagged segment including header/value/terminator layout info. */
    std::string summary;

    bool operator==(const CanonicalPropertySlot&) const = default;
};

/** Canonical representation of one export used by comparison and merge. */
struct CanonicalExport {
    /** Canonical object path. */
    std::string object_path;
    /** Folded case-insensitive object path key. */
    std::string key;
    /** Canonical class/super/template path. */
    std::string class_path;
    std::string super_path;
    std::string template_path;
    /** Persisted object flags. */
    std::uint32_t object_flags = 0U;
    /** Persisted export-only package flags. */
    std::uint32_t package_flags = 0U;
    /** True when bForcedExport / bNotForClient / bNotForServer / bIsAsset flags differ. */
    std::uint32_t export_flags = 0U;
    /** Canonical dependency targets. */
    std::set<std::string> dependencies;
    /** Property slots keyed by name + array index. */
    std::map<std::string, CanonicalPropertySlot> properties;
    /** Root class-control mask byte from the tagged script stream. */
    std::uint8_t root_control_mask = 0U;
    /** True when the export's script stream could be parsed as tagged properties. */
    bool tagged_stream = false;
    /** Native payload prefix bytes preceding the tagged script start. */
    std::vector<std::uint8_t> native_prefix;
    /** Raw payload bytes when the script stream is not tagged. */
    std::vector<std::uint8_t> raw_payload;
    /** Bytes following the script range (lazy GUID marker and unknown tail). */
    std::vector<std::uint8_t> payload_tail;
    /** Canonical lazy GUID text when present. */
    std::string lazy_guid;

    bool operator==(const CanonicalExport&) const = default;
};

/** Canonical package-level model derived from one Package. */
struct CanonicalPackage {
    /** Stored global versions and custom-version entries. */
    PackageFileVersion versions;
    std::map<std::string, std::int32_t> custom_versions;
    /** Persistent package flags (transient bits masked). */
    std::uint32_t package_flags = 0U;
    /** Empty engine version metadata when absent. */
    EngineVersion saved_by_engine_version;
    EngineVersion compatible_with_engine_version;
    /** Name-table entry set. */
    std::set<std::string> names;
    /** Name-table entries in serialized index order. */
    std::vector<std::string> name_order;
    /** Import object path -> canonical import descriptor. */
    std::map<std::string, std::string> imports;
    /** Import descriptors in serialized index order. */
    std::vector<std::string> import_order;
    /** Folded export path -> canonical export. */
    std::map<std::string, CanonicalExport> exports;
    /** Folded export path -> actual export table index. */
    std::map<std::string, std::size_t> export_indices;
    /** Export keys in serialized export table index order. */
    std::vector<std::string> export_order;
    /** Export path -> sorted dependency path set. */
    std::map<std::string, std::set<std::string>> depends_map;
    /** Sorted soft object path strings. */
    std::set<std::string> soft_object_paths;
    /** Soft object path strings in serialized list order. */
    std::vector<std::string> soft_object_path_order;
    /** Sorted soft package reference strings. */
    std::set<std::string> soft_package_references;
    /** Non-opaque bulk/tail bytes (raw digest representation). */
    std::string bulk_region_descriptor;
    /** Trailer payload descriptors. */
    std::set<std::string> trailer_descriptors;
    /** Editor-only section descriptors for full-editor profile. */
    std::map<std::string, std::string> editor_descriptors;
    /** True when trailer/bulk regions include opaque bytes. */
    bool opaque_tail = false;
};

/**
 * Builds a canonical, index-free model of one package.
 *
 * @param package Source package.
 * @param out Receives the canonical model.
 * @return Empty Status or a structured Error for malformed/out-of-range tables.
 */
Status build_canonical_package(const Package& package, CanonicalPackage& out);

/**
 * Produces a deterministic canonical key for one decoded property value.
 *
 * Resolves names and object paths through text pools, preserves IEEE numeric
 * bit patterns, sorts unordered map/set children, and marks undecodable nodes
 * as opaque. Used by both comparison and merge to classify changed values.
 *
 * @param package Package owning the decoded snapshot (resolves FName identity).
 * @param decoded Decoded property value snapshot.
 * @return Canonical key string.
 */
std::string canonicalize_decoded_value(const Package& package, const DecodedPropertyValue& decoded);

/** Returns the case-folded ASCII key for canonical object/name identity. */
std::string canonical_identity_key(std::string_view text);

/** Returns a short hex digest for an arbitrary byte span. */
std::string canonical_byte_descriptor(std::span<const std::uint8_t> bytes);

} // namespace libuasset

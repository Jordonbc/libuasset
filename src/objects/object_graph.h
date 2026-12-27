// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "objects/object_payload.h"
#include "package/package.h"

namespace libuasset {

/** Reference edge kind stored by the private graph model. */
enum class ObjectGraphRefKind : std::uint32_t {
    /** Unknown or unclassified reference node. */
    unknown = 0,
    /** ObjectProperty or generic object reference. */
    object = 1,
    /** ClassProperty/SoftClassProperty class reference. */
    class_reference = 2,
    /** InterfaceProperty reference. */
    interface = 3,
    /** WeakObjectProperty reference. */
    weak_object = 4,
    /** LazyObjectProperty reference. */
    lazy_object = 5,
    /** Delegate bound-object reference. */
    delegate = 6,
    /** FieldPathProperty serialized owner reference. */
    field_path_owner = 7,
    /** SoftObjectProperty soft path reference. */
    soft_object = 8,
    /** SoftClassProperty soft path reference. */
    soft_class = 9
};

/** Native UStruct-family field stored by the private graph model. */
enum class ObjectGraphNativeField : std::uint32_t {
    /** Edge comes from a tagged property value, not a native field. */
    none = 0,
    /** UStruct SuperStruct reference. */
    super_struct = 1,
    /** UStruct Children array entry. */
    child = 2,
    /** UClass FuncMap function reference. */
    func_map_function = 3,
    /** UClass ClassWithin reference. */
    class_within = 4,
    /** UClass Interfaces entry class reference. */
    interface_class = 5,
    /** UClass ClassGeneratedBy reference. */
    class_generated_by = 6,
    /** UClass ClassDefaultObject reference. */
    class_default_object = 7,
    /** UFunction EventGraphFunction reference. */
    event_graph_function = 8,
    /** Schema property-list node primary object reference. */
    schema_object = 9,
    /** Schema property-list node secondary object reference. */
    schema_secondary_object = 10,
    /** UFunction FirstPropertyToInit duplication-archive reference. */
    first_property_to_init = 11
};

/** Reference resolution state stored by the private graph model. */
enum class ObjectGraphResolution : std::uint32_t {
    /** Zero (null) reference. */
    null_reference = 0,
    /** Positive reference resolving to a local export table entry. */
    local_export = 1,
    /** Import reference whose outer chain resolves into a local export. */
    local_import = 2,
    /** Import reference whose target package is external to this package. */
    external_import = 3,
    /** Out-of-range index or invalid/cyclic outer chain. */
    invalid = 4,
    /** Soft object/class path reference; never interpreted as a package index. */
    soft_path = 5
};

/** Lazy-object GUID annotation validation state stored by the private model. */
enum class ObjectGraphLazyGuidState : std::uint32_t {
    /** Payload framing could not be decoded; no annotation is available. */
    unavailable = 0,
    /** Framing decoded; no GUID annotation is present on this object. */
    absent = 1,
    /** Framing decoded and a nonzero lazy-object GUID was validated. */
    present = 2
};

/** One import or export node inside an ObjectGraphSnapshot. */
struct ObjectGraphNodeRecord {
    /** Nonzero for an export node, zero for an import node. */
    bool is_export = false;
    /** Zero-based table index within the export or import table. */
    std::uint32_t table_index = 0U;
    /** Signed package index: positive exports, negative imports, 0 null. */
    std::int32_t package_index = 0;
    /** Export ClassIndex (zero for imports). */
    std::int32_t class_ref = 0;
    /** Export SuperIndex (zero for imports). */
    std::int32_t super_ref = 0;
    /** Export TemplateIndex (zero for imports). */
    std::int32_t template_ref = 0;
    /** Export OuterIndex or import OuterIndex. */
    std::int32_t outer_ref = 0;
    /** Raw stored object flags for exports; zero for imports. */
    std::uint32_t object_flags = 0U;
    /** Payload byte size for exports; zero for imports. */
    std::uint64_t payload_size = 0U;
    /** Object name reference in the source name table. */
    NameRef object_name{};
    /** Import class package name reference; zero for exports. */
    NameRef import_class_package{};
    /** Import class name reference; zero for exports. */
    NameRef import_class_name{};
    /** Nonzero when this export is owned by a nonzero outer (subobject). */
    bool is_subobject = false;
    /** Nonzero when walking this node's outer chain hits a cycle or bad ref. */
    bool outer_chain_cycle = false;
    /** Nonzero when the export carries the documented CDO object flag. */
    bool is_class_default_object = false;
    /** Nonzero when the export's script property references were scanned. */
    bool script_scanned = false;
    /** Nonzero when a validated lazy-object GUID marker is present. */
    bool has_lazy_guid_marker = false;
    /** Nonzero when the lazy-object marker carries a nonzero FGuid. */
    bool has_lazy_guid = false;
    /** Lazy GUID words in native byte order; zero unless has_lazy_guid. */
    std::uint32_t lazy_guid_words[4] = {};
    /** Export-payload offset of the validated lazy marker, zero when unavailable or absent. */
    std::uint64_t lazy_guid_marker_offset = 0U;
    /** Validated lazy marker byte length (0, 4 or 20), zero when unavailable. */
    std::uint64_t lazy_guid_marker_size = 0U;
    /** Lazy annotation validation state. */
    ObjectGraphLazyGuidState lazy_guid_state = ObjectGraphLazyGuidState::unavailable;
    /** Resolution state of stored class_ref. */
    ObjectGraphResolution class_ref_resolution = ObjectGraphResolution::null_reference;
    /** Resolution state of stored super_ref. */
    ObjectGraphResolution super_ref_resolution = ObjectGraphResolution::null_reference;
    /** Resolution state of stored template_ref. */
    ObjectGraphResolution template_ref_resolution = ObjectGraphResolution::null_reference;
    /** Resolution state of stored outer_ref. */
    ObjectGraphResolution outer_ref_resolution = ObjectGraphResolution::null_reference;
    /** Nonzero when the precomputed object path resolved successfully. */
    bool object_path_resolved = false;
    /** Exact validated lazy-object GUID marker bytes in stored byte order. */
    std::vector<std::uint8_t> lazy_guid_annotation;
};

/** One serialized reference edge inside an ObjectGraphSnapshot. */
struct ObjectGraphEdgeRecord {
    /** Source export table index. */
    std::uint32_t source_export_index = 0U;
    /** Zero-based property tag ordinal, or UINT32_MAX for a native-field edge. */
    std::uint32_t property_ordinal = 0U;
    /** Node index within the decoded property value tree; zero for native-field edges. */
    std::uint32_t value_node_index = 0U;
    /** Native field kind; none for property-value edges. */
    ObjectGraphNativeField native_field = ObjectGraphNativeField::none;
    /** Entry index within the native collection, else zero. */
    std::uint32_t native_entry_index = 0U;
    /** Reference edge kind. */
    ObjectGraphRefKind kind = ObjectGraphRefKind::unknown;
    /** Target resolution state. */
    ObjectGraphResolution target_resolution = ObjectGraphResolution::null_reference;
    /** Stored signed package index; zero for an explicit null reference. */
    std::int32_t target_package_index = 0;
    /** Top-level property name reference; zero for native-field edges. */
    NameRef property_name{};
    /** Property GUID bytes when has_property_guid is nonzero. */
    std::uint8_t property_guid[16] = {};
    /** Nonzero when the target is within bounds for hard refs or a valid soft path. */
    bool target_is_valid = false;
    /** Nonzero when the source tag carried a PropertyGuid. */
    bool has_property_guid = false;
    /** Stored soft path table index, or -1 for non-soft/inline references. */
    std::int32_t soft_path_table_index = -1;
    /** Inline modern soft path package name when has_soft_path_names. */
    NameRef soft_package_name{};
    /** Inline modern soft path asset name when has_soft_path_names. */
    NameRef soft_asset_name{};
    /** Nonzero when the soft path carried inline package/asset names. */
    bool has_soft_path_names = false;
    /** Nonzero when soft_path_table_index is meaningful. */
    bool has_soft_path_table_index = false;
    /** Decoded target reference text, including legacy soft path text. */
    std::string reference_path;
};

/** Owned graph snapshot backing the public C ABI. */
struct ObjectGraphSnapshot {
    /** Export nodes in export index order. */
    std::vector<ObjectGraphNodeRecord> exports;
    /** Import nodes in import index order. */
    std::vector<ObjectGraphNodeRecord> imports;
    /** Serialized reference edges in source export order. */
    std::vector<ObjectGraphEdgeRecord> edges;
    /** Per-export [start, count) range into edges. */
    std::vector<std::pair<std::uint32_t, std::uint32_t>> export_edge_ranges;
    /** Explicit class export -> local CDO export index, or UINT32_MAX when absent. */
    std::vector<std::uint32_t> explicit_cdo_by_export;
    /** Best-effort precomputed object path per export/import node. */
    std::vector<std::string> export_paths;
    /** Best-effort precomputed object path per import node. */
    std::vector<std::string> import_paths;
    /** Cached object payload framing info per export when framing was decodable. */
    std::vector<ObjectPayloadInfo> export_payload_infos;
    /** Nonzero when export_payload_infos entry is valid. */
    std::vector<std::uint8_t> export_payload_info_present;
};

/**
 * Builds the object graph snapshot for a package.
 *
 * @param package Package supplying tables, payloads and versions.
 * @param duplicate_archive True when native object payloads use duplication form.
 * @return Snapshot or an Error.
 */
ValueResult<ObjectGraphSnapshot> build_object_graph(const Package& package,
                                                    bool duplicate_archive = false);

/**
 * Locates a graph node by signed package index.
 *
 * @param snapshot Graph supplying export and import nodes.
 * @param package_index Signed package index; zero addresses null.
 * @return Node record or null when the index addresses no node.
 */
const ObjectGraphNodeRecord* find_object_graph_node(const ObjectGraphSnapshot& snapshot,
                                                    std::int32_t package_index) noexcept;

/**
 * Walks the circular-safe outer chain starting at package_index itself.
 *
 * @param snapshot Graph supplying nodes and outer references.
 * @param package_index Signed package index of the starting node.
 * @return Package indices from package_index to the last nonzero link, or an
 * Error when the index is unknown, the chain cycles or it hits an unknown node.
 */
ValueResult<std::vector<std::int32_t>> resolve_outer_chain(const ObjectGraphSnapshot& snapshot,
                                                           std::int32_t package_index);

/**
 * Counts exports whose stored outer_ref equals outer_package_index.
 *
 * @param snapshot Graph supplying export nodes.
 * @param outer_package_index Signed package index of the outer node.
 * @return Number of matching exports.
 */
std::uint32_t count_child_exports(const ObjectGraphSnapshot& snapshot,
                                  std::int32_t outer_package_index) noexcept;

/**
 * Finds the ordinal-th export index owned by outer_package_index.
 *
 * @param snapshot Graph supplying export nodes.
 * @param outer_package_index Signed package index of the outer node.
 * @param ordinal Zero-based match ordinal in export table order.
 * @return Export table index, or invalid_argument Error when out of range.
 */
ValueResult<std::uint32_t> find_child_export(const ObjectGraphSnapshot& snapshot,
                                             std::int32_t outer_package_index,
                                             std::uint32_t ordinal);

/**
 * Finds the first local class default object export for a class reference.
 *
 * @param snapshot Graph supplying nodes and explicit CDO links.
 * @param class_package_index Signed package index of the class.
 * @return Export table index, or UINT32_MAX when no local CDO matches.
 */
std::uint32_t find_class_default_object(const ObjectGraphSnapshot& snapshot,
                                        std::int32_t class_package_index) noexcept;

/**
 * Reads the stored class reference of an export without applying CDO flags.
 *
 * @param snapshot Graph supplying export nodes.
 * @param cdo_export_index Export table index of the default object.
 * @return Class package index, or an invalid_argument Error when the export
 * index is out of range.
 */
ValueResult<std::int32_t> default_object_class(const ObjectGraphSnapshot& snapshot,
                                               std::uint32_t cdo_export_index);

/**
 * Reads the precomputed canonical object path of a package index.
 *
 * @param snapshot Graph supplying precomputed paths and node flags.
 * @param package_index Signed package index of the target node.
 * @return Object path text (empty for zero), or an Error when the index is
 * unknown, its outer chain is cyclic or its path was not resolved.
 */
ValueResult<std::string> object_path_for(const ObjectGraphSnapshot& snapshot,
                                         std::int32_t package_index);

} // namespace libuasset

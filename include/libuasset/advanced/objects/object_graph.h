#ifndef LIBUASSET_ADVANCED_OBJECTS_OBJECT_GRAPH_H
#define LIBUASSET_ADVANCED_OBJECTS_OBJECT_GRAPH_H

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned, immutable object-reference and ownership graph snapshot of a package.
 *
 * The graph contains one node per import and export plus outer/class/CDO
 * relationships and serialized reference-valued tagged properties found in
 * supported script streams. Script streams come from authoritative UE5 >= 1010
 * script offsets and, for older offsetless packages, only from the proven
 * exact CoreUObject.Object whole-payload tagged stream validated by payload
 * framing. References are stored as signed package indices; null (0), import
 * and export indices are preserved rather than resolved away. Cycles in outer
 * chains are detected without recursion.
 */
typedef struct lu_object_graph lu_object_graph;

/** Kind of object reference edge extracted from a serialized property value or native object field.
 */
typedef enum lu_object_graph_ref_kind {
    /** Unknown or unclassified reference node. */
    LU_OBJECT_GRAPH_REF_UNKNOWN = 0,
    /** ObjectProperty or generic object reference. */
    LU_OBJECT_GRAPH_REF_OBJECT = 1,
    /** ClassProperty/SoftClassProperty class reference. */
    LU_OBJECT_GRAPH_REF_CLASS = 2,
    /** InterfaceProperty reference. */
    LU_OBJECT_GRAPH_REF_INTERFACE = 3,
    /** WeakObjectProperty reference. */
    LU_OBJECT_GRAPH_REF_WEAK_OBJECT = 4,
    /** LazyObjectProperty reference. */
    LU_OBJECT_GRAPH_REF_LAZY_OBJECT = 5,
    /** Delegate bound-object reference. */
    LU_OBJECT_GRAPH_REF_DELEGATE = 6,
    /** FieldPathProperty serialized owner reference. */
    LU_OBJECT_GRAPH_REF_FIELD_PATH_OWNER = 7,
    /** SoftObjectProperty soft path reference. */
    LU_OBJECT_GRAPH_REF_SOFT_OBJECT = 8,
    /** SoftClassProperty soft path reference. */
    LU_OBJECT_GRAPH_REF_SOFT_CLASS = 9
} lu_object_graph_ref_kind;

/** Native UStruct-family field carrying one package-index reference. */
typedef enum lu_object_graph_native_field {
    /** Edge comes from a tagged property value, not a native field. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_NONE = 0,
    /** UStruct SuperStruct reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT = 1,
    /** UStruct Children array entry. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_CHILD = 2,
    /** UClass FuncMap function reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_FUNC_MAP_FUNCTION = 3,
    /** UClass ClassWithin reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_CLASS_WITHIN = 4,
    /** UClass Interfaces entry class reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_INTERFACE_CLASS = 5,
    /** UClass ClassGeneratedBy reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_CLASS_GENERATED_BY = 6,
    /** UClass ClassDefaultObject reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_CLASS_DEFAULT_OBJECT = 7,
    /** UFunction EventGraphFunction reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_EVENT_GRAPH_FUNCTION = 8,
    /** Schema property-list node primary object reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_OBJECT = 9,
    /** Schema property-list node secondary object reference. */
    LU_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_SECONDARY_OBJECT = 10,
    /**
     * UFunction FirstPropertyToInit reference decoded from duplication-archive
     * payloads when the caller requests duplicate-archive scanning.
     */
    LU_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT = 11
} lu_object_graph_native_field;

/**
 * Caller-supplied archive context for object-graph native field scanning.
 *
 * Ordinary package payloads omit duplication-only UFunction fields. Setting
 * duplicate_archive when the package payloads were serialized under
 * PPF_Duplicate decodes those documented fields and emits reference edges for
 * their native references (FirstPropertyToInit). Legacy offsetless native
 * layouts remain unsupported independently of this option, except the proven
 * exact UClass marker frame already decoded by native object inspection.
 */
typedef struct lu_object_graph_build_options {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Nonzero when scanning a duplication archive context. */
    uint8_t duplicate_archive;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
} lu_object_graph_build_options;

/**
 * Resolution state of a stored reference against this package's tables.
 *
 * Import resolution walks the outer chain without loading external packages:
 * a chain ending at a local export is locally resolved, while a chain ending
 * at a top-level package import or explicit non-None package name is external
 * and cannot be resolved from this package alone. Invalid/out-of-range indices
 * and cyclic or malformed outer chains report INVALID while the raw stored
 * value remains unchanged on the node or edge record.
 */
typedef enum lu_object_graph_reference_resolution {
    /** Zero (null) reference. */
    LU_OBJECT_GRAPH_RESOLUTION_NULL = 0,
    /** Positive reference resolving to a local export table entry. */
    LU_OBJECT_GRAPH_RESOLUTION_LOCAL_EXPORT = 1,
    /** Import reference whose outer chain resolves into a local export. */
    LU_OBJECT_GRAPH_RESOLUTION_LOCAL_IMPORT = 2,
    /** Import reference whose target package is external to this package. */
    LU_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT = 3,
    /** Out-of-range index or invalid/cyclic outer chain. */
    LU_OBJECT_GRAPH_RESOLUTION_INVALID = 4,
    /** Soft object/class path reference; never interpreted as a package index. */
    LU_OBJECT_GRAPH_RESOLUTION_SOFT_PATH = 5
} lu_object_graph_reference_resolution;

/**
 * Validation state of an export's lazy-object GUID annotation.
 *
 * UNAVAILABLE covers payload framing that could not be decoded or unsupported
 * package/class framing; it is distinct from a validated marker absent case.
 */
typedef enum lu_object_graph_lazy_guid_state {
    /** Payload framing could not be decoded; no annotation is exposed. */
    LU_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE = 0,
    /** Framing decoded; no GUID annotation is present on this object. */
    LU_OBJECT_GRAPH_LAZY_GUID_ABSENT = 1,
    /** Framing decoded and a nonzero lazy-object GUID was validated. */
    LU_OBJECT_GRAPH_LAZY_GUID_PRESENT = 2
} lu_object_graph_lazy_guid_state;

/** One import or export node in the object graph. */
typedef struct lu_object_graph_node_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero for an export node, zero for an import node. */
    uint32_t is_export;
    /** Zero-based table index within the export or import table. */
    uint32_t table_index;
    /** Signed package index: positive exports, negative imports, 0 null. */
    int32_t package_index;
    /** Export ClassIndex (zero for imports). */
    int32_t class_ref;
    /** Export SuperIndex (zero for imports). */
    int32_t super_ref;
    /** Export TemplateIndex (zero for imports). */
    int32_t template_ref;
    /** Export OuterIndex or import OuterIndex. */
    int32_t outer_ref;
    /** Raw stored object flags for exports; zero for imports. */
    uint32_t object_flags;
    /** Reserved, zero. */
    uint32_t reserved0;
    /** Payload byte size for exports; zero for imports. */
    uint64_t payload_size;
    /** Object name reference in the source name table. */
    lu_name_ref object_name;
    /** Import class package name reference; zero for exports. */
    lu_name_ref import_class_package;
    /** Import class name reference; zero for exports. */
    lu_name_ref import_class_name;
    /** Nonzero when outer_ref is nonzero. */
    uint8_t has_outer;
    /** Nonzero when this export is owned by a nonzero outer (subobject). */
    uint8_t is_subobject;
    /** Nonzero when walking this node's outer chain hits a cycle or bad ref. */
    uint8_t outer_chain_cycle;
    /** Nonzero when the export carries the documented CDO object flag. */
    uint8_t is_class_default_object;
    /** Nonzero when the export's script property references were scanned. */
    uint8_t script_scanned;
    /** Reserved, zero. */
    uint8_t reserved[3];
    /** Nonzero when a validated lazy-object GUID marker is present. */
    uint8_t has_lazy_guid_marker;
    /** Nonzero when the lazy-object marker carries a nonzero FGuid. */
    uint8_t has_lazy_guid;
    /** Reserved, zero. */
    uint8_t reserved2[2];
    /** Lazy GUID words in native byte order; zero unless has_lazy_guid. */
    uint32_t lazy_guid_words[4];
    /** Export-payload offset of the validated lazy marker, zero when unavailable or absent. */
    uint64_t lazy_guid_marker_offset;
    /** Validated lazy marker byte length (0, 4 or 20), zero when unavailable. */
    uint64_t lazy_guid_marker_size;
    /** Lazy annotation validation state (lu_object_graph_lazy_guid_state). */
    uint32_t lazy_guid_state;
    /** Resolution state of stored class_ref (lu_object_graph_reference_resolution). */
    uint32_t class_ref_resolution;
    /** Resolution state of stored super_ref (lu_object_graph_reference_resolution). */
    uint32_t super_ref_resolution;
    /** Resolution state of stored template_ref (lu_object_graph_reference_resolution). */
    uint32_t template_ref_resolution;
    /** Resolution state of stored outer_ref (lu_object_graph_reference_resolution). */
    uint32_t outer_ref_resolution;
    /** Nonzero when the precomputed object path resolved successfully. */
    uint8_t object_path_resolved;
    /** Reserved, zero. */
    uint8_t reserved3[7];
} lu_object_graph_node_info;

/** One serialized reference edge from an export property value or native object field. */
typedef struct lu_object_graph_edge_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source export table index. */
    uint32_t source_export_index;
    /** Zero-based property tag ordinal within the decoded script stream, or UINT32_MAX
     * for a native-field edge. */
    uint32_t property_ordinal;
    /** Node index within the decoded property value tree; zero for native-field edges. */
    uint32_t value_node_index;
    /** Native field kind (lu_object_graph_native_field); zero for property-value edges. */
    uint32_t native_field;
    /** Entry index within the native child/FuncMap/interface/schema collection, else zero. */
    uint32_t native_entry_index;
    /** lu_object_graph_ref_kind. */
    uint32_t kind;
    /** Target resolution state (lu_object_graph_reference_resolution). */
    uint32_t target_resolution;
    /** Stored signed package index; zero for an explicit null reference. */
    int32_t target_package_index;
    /** Top-level property name reference; zero for native-field edges. */
    lu_name_ref property_name;
    /** Property GUID bytes when has_property_guid is nonzero. */
    uint8_t property_guid[16];
    /** Nonzero when target_package_index is within table bounds for hard
     * references, or when the decoded soft path target is structurally valid
     * for soft references. */
    uint8_t target_is_valid;
    /** Nonzero when the source tag carried a PropertyGuid. */
    uint8_t has_property_guid;
    /** Reserved, zero. */
    uint8_t reserved[2];
    /** Stored soft path table index, or -1 for non-soft/inline references. */
    int32_t soft_path_table_index;
    /** Inline modern soft path package name FName when has_soft_path_names. */
    lu_name_ref soft_package_name;
    /** Inline modern soft path asset name FName when has_soft_path_names. */
    lu_name_ref soft_asset_name;
    /** Nonzero when the soft path carried inline package/asset names. */
    uint8_t has_soft_path_names;
    /** Nonzero when soft_path_table_index is meaningful. */
    uint8_t has_soft_path_table_index;
    /** Reserved, zero. */
    uint8_t reserved_soft[2];
} lu_object_graph_edge_info;

/**
 * Builds an immutable object graph snapshot from a package's tables and
 * supported script property streams.
 *
 * Malformed table references or cycles do not fail construction; they are
 * reported on the corresponding node flags and by query functions. Unsupported
 * or malformed script framing, including arbitrary legacy offsetless native
 * layouts, simply leaves script_scanned zero for that export. On failure
 * *out_graph is unchanged. Release success with lu_object_graph_release.
 */
LU_API lu_status lu_package_build_object_graph(const lu_package* package,
                                               lu_object_graph** out_graph, lu_error* error);

/**
 * Builds an immutable object graph snapshot with caller-supplied archive
 * context.
 *
 * options may be NULL (same behavior as lu_package_build_object_graph). With
 * duplicate_archive set, UFunction payloads are decoded in duplication-archive
 * form so the documented duplicate-only FirstPropertyToInit reference is
 * exposed as a native-field graph edge; ordinary payload bytes are unchanged.
 * Invalid options return LU_ERROR_INVALID_ARGUMENT and leave *out_graph
 * unchanged. Legacy offsetless native layouts remain unsupported apart from
 * the proven exact CoreUObject.Object script stream and exact UClass frame.
 * Release success with lu_object_graph_release.
 */
LU_API lu_status lu_package_build_object_graph_with_options(
    const lu_package* package, const lu_object_graph_build_options* options,
    lu_object_graph** out_graph, lu_error* error);

/** Returns the number of export nodes; zero for NULL. */
LU_API uint32_t lu_object_graph_export_count(const lu_object_graph* graph);

/** Returns the number of import nodes; zero for NULL. */
LU_API uint32_t lu_object_graph_import_count(const lu_object_graph* graph);

/** Copies one export node record. out is unchanged on error. */
LU_API lu_status lu_object_graph_get_export_node(const lu_object_graph* graph,
                                                 uint32_t export_index,
                                                 lu_object_graph_node_info* out, lu_error* error);

/**
 * Copies cached object payload framing boundaries for one export.
 *
 * Object graph construction records the object-payload framing snapshot for
 * each export whose supported framing decodes successfully. When framing was
 * unavailable, out_found is zero and out_info is zeroed with struct_size set.
 * Boundary offsets are relative to the export payload; borrowed raw bytes are
 * available through the object-payload API for the same package/export.
 * Outputs are unchanged on error; error may be NULL.
 */
LU_API lu_status lu_object_graph_get_export_payload_boundaries(const lu_object_graph* graph,
                                                               uint32_t export_index,
                                                               lu_object_payload_info* out_info,
                                                               uint8_t* out_found, lu_error* error);

/** Copies one import node record. out is unchanged on error. */
LU_API lu_status lu_object_graph_get_import_node(const lu_object_graph* graph,
                                                 uint32_t import_index,
                                                 lu_object_graph_node_info* out, lu_error* error);

/**
 * Writes the circular-safe outer chain starting at package_index itself.
 *
 * out_links receives package_index followed by successive outer indices until
 * a terminal zero is reached. If out_links is NULL, out_count receives the
 * required length without writing. If capacity is smaller than the chain
 * length, LU_ERROR_INVALID_ARGUMENT is returned and out_count is set to the
 * required length. Cycles or invalid chain references return
 * LU_ERROR_MALFORMED_STRUCTURE.
 */
LU_API lu_status lu_object_graph_get_outer_chain(const lu_object_graph* graph,
                                                 int32_t package_index, int32_t* out_links,
                                                 uint32_t capacity, uint32_t* out_count,
                                                 lu_error* error);

/** Returns the number of exports whose stored outer_ref equals outer_package_index. */
LU_API lu_status lu_object_graph_child_export_count(const lu_object_graph* graph,
                                                    int32_t outer_package_index,
                                                    uint32_t* out_count, lu_error* error);

/** Copies the ordinal-th export index owned by outer_package_index. */
LU_API lu_status lu_object_graph_get_child_export(const lu_object_graph* graph,
                                                  int32_t outer_package_index, uint32_t ordinal,
                                                  uint32_t* out_export_index, lu_error* error);

/**
 * Finds the first local class default object export for a class reference.
 *
 * Uses an explicit UClass ClassDefaultObject reference when decoded and falls
 * back to exports carrying the class-default-object flag with matching class.
 */
LU_API lu_status lu_object_graph_find_class_default_object(const lu_object_graph* graph,
                                                           int32_t class_package_index,
                                                           uint32_t* out_export_index,
                                                           uint8_t* out_found, lu_error* error);

/** Returns the class reference of an export flagged as a class default object. */
LU_API lu_status lu_object_graph_get_default_object_class(const lu_object_graph* graph,
                                                          uint32_t cdo_export_index,
                                                          int32_t* out_class_package_index,
                                                          uint8_t* out_found, lu_error* error);

/** Resolves the canonical object path of any node reference (circular-safe). */
LU_API lu_status lu_object_graph_get_object_path(const lu_object_graph* graph,
                                                 int32_t package_index, lu_string* out,
                                                 lu_error* error);

/** Returns the total number of serialized reference edges; zero for NULL. */
LU_API uint32_t lu_object_graph_edge_count(const lu_object_graph* graph);

/** Copies one edge record by global edge ordinal. */
LU_API lu_status lu_object_graph_get_edge(const lu_object_graph* graph, uint32_t edge_index,
                                          lu_object_graph_edge_info* out, lu_error* error);

/** Returns the number of serialized reference edges for one source export. */
LU_API uint32_t lu_object_graph_export_edge_count(const lu_object_graph* graph,
                                                  uint32_t export_index);

/** Copies one source-export edge by per-export ordinal. */
LU_API lu_status lu_object_graph_get_export_edge(const lu_object_graph* graph,
                                                 uint32_t export_index, uint32_t ordinal,
                                                 lu_object_graph_edge_info* out, lu_error* error);

/** Copies the decoded reference path text for one edge by global ordinal.
 *
 * Hard references expose the canonical target object path; soft references
 * expose the rendered soft path (including legacy inline forms). The string is
 * owned by the library and released with lu_string_release. Out remains
 * unchanged on error. error may be NULL. */
LU_API lu_status lu_object_graph_get_edge_reference_path(const lu_object_graph* graph,
                                                         uint32_t edge_index, lu_string* out,
                                                         lu_error* error);

/** Copies the decoded reference path text for one source-export edge. */
LU_API lu_status lu_object_graph_get_export_edge_reference_path(const lu_object_graph* graph,
                                                                uint32_t export_index,
                                                                uint32_t ordinal, lu_string* out,
                                                                lu_error* error);

/**
 * Borrows the exact validated lazy-object GUID marker bytes for one export.
 *
 * The returned span is the serialized marker (4 bytes for an absent GUID or
 * 20 bytes when a nonzero GUID is present) copied from the export payload, in
 * the package's stored byte order. When framing is unavailable or the export
 * has no lazy marker (including class default objects), *out_data receives
 * NULL and *out_size receives 0. The pointer remains valid until the graph is
 * released and must not be freed. Outputs are unchanged on error. error may be
 * NULL.
 */
LU_API lu_status lu_object_graph_get_export_lazy_guid_annotation(const lu_object_graph* graph,
                                                                 uint32_t export_index,
                                                                 const uint8_t** out_data,
                                                                 size_t* out_size, lu_error* error);

/** Releases an object graph snapshot. NULL is accepted. */
LU_API void lu_object_graph_release(lu_object_graph* graph);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_OBJECTS_OBJECT_GRAPH_H */

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VALIDATION_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VALIDATION_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Read-side graph/Blueprint identity and reference validation issue kinds. */
typedef enum uasset_blueprint_validation_issue {
    /** A pin's stored OwningNode does not identify its containing node export. */
    UASSET_BP_VALIDATION_PIN_OWNING_NODE_MISMATCH = 1,
    /** A decoded pin or non-null pin reference carries an all-zero GUID. */
    UASSET_BP_VALIDATION_PIN_GUID_ZERO = 2,
    /** A pin reference's OwningNode does not resolve to a decoded UEdGraphNode. */
    UASSET_BP_VALIDATION_PIN_REF_MISSING_NODE = 3,
    /** A pin reference's owning node exists but has no pin with that GUID. */
    UASSET_BP_VALIDATION_PIN_REF_MISSING_PIN = 4,
    /** Duplicate NodeGuid across decoded UEdGraphNode exports. */
    UASSET_BP_VALIDATION_DUPLICATE_NODE_GUID = 5,
    /** Duplicate PinId within one decoded UEdGraphNode. */
    UASSET_BP_VALIDATION_DUPLICATE_PIN_ID = 6,
    /** Duplicate VarGuid across decoded Blueprint variables. */
    UASSET_BP_VALIDATION_DUPLICATE_VAR_GUID = 7,
    /** All-zero decoded Blueprint variable VarGuid. */
    UASSET_BP_VALIDATION_VAR_GUID_ZERO = 8,
    /** Duplicate PropertyGuids map GUID value. */
    UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_GUID = 9,
    /** Duplicate PropertyGuids map property name. */
    UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_NAME = 10,
    /** A reflected tag PropertyGuid was absent from the authoritative map. */
    UASSET_BP_VALIDATION_UNKNOWN_PROPERTY_GUID = 11,
    /** A reflected tag PropertyGuid redirects to a different mapped name. */
    UASSET_BP_VALIDATION_PROPERTY_GUID_REDIRECT = 12,
    /** A tag name matches a PropertyGuids map name but carries a different GUID. */
    UASSET_BP_VALIDATION_PROPERTY_NAME_GUID_MISMATCH = 13,
    /** A variable VarGuid was not present in the authoritative PropertyGuids map. */
    UASSET_BP_VALIDATION_VAR_GUID_UNMAPPED = 14,
    /** A variable VarGuid disagrees with its PropertyGuids name/guid alignment. */
    UASSET_BP_VALIDATION_VAR_GUID_MISMATCH = 15,
    /** A UEdGraph Nodes entry is null/out-of-range/non-export. */
    UASSET_BP_VALIDATION_GRAPH_NODE_REF_INVALID = 16,
    /** A UEdGraph Nodes entry resolves to an export that is not a node. */
    UASSET_BP_VALIDATION_GRAPH_NODE_REF_NOT_NODE = 17,
    /** A UEdGraph SubGraphs entry does not resolve to a decoded UEdGraph. */
    UASSET_BP_VALIDATION_GRAPH_SUBGRAPH_REF_INVALID = 18,
    /** A decoded node export did not expose a decodable native Pins array. */
    UASSET_BP_VALIDATION_NODE_PINS_UNAVAILABLE = 19
} uasset_blueprint_validation_issue;

/** One read-side validation diagnostic. */
typedef struct uasset_blueprint_validation_diagnostic {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_validation_issue value. */
    uint32_t kind;
    /** uasset_severity value (informational/warning/error). */
    uint32_t severity;
    /** Primary export table index (or UINT32_MAX when package-level). */
    uint32_t export_index;
    /** Related target export index or UINT32_MAX when not applicable. */
    uint32_t related_export_index;
    /** Stored OwningNode package reference when relevant. */
    int32_t owning_node_ref;
    /** Related numeric reference/ordinal when relevant. */
    int32_t related_ref;
    /** Primary offending GUID bytes (little-endian words per FGuid word). */
    uint8_t guid[16];
    /** Related GUID bytes when relevant. */
    uint8_t related_guid[16];
} uasset_blueprint_validation_diagnostic;

/** Summary counters of a read-side validation pass. */
typedef struct uasset_blueprint_validation_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded Blueprint-family exports. */
    uint32_t blueprint_count;
    /** Number of decoded UEdGraph exports. */
    uint32_t graph_count;
    /** Number of decoded UEdGraphNode exports. */
    uint32_t node_count;
    /** Number of decoded non-null pins across nodes. */
    uint32_t pin_count;
    /** Number of checked non-null pin reference records. */
    uint32_t pin_reference_count;
    /** Number of decoded Blueprint variables. */
    uint32_t variable_count;
    /** Total diagnostic count. */
    uint32_t diagnostic_count;
    /** Error-severity diagnostics. */
    uint32_t error_count;
    /** Warning-severity diagnostics. */
    uint32_t warning_count;
    /** Informational diagnostics. */
    uint32_t info_count;
} uasset_blueprint_validation_summary;

/** Opaque validation report. */
typedef struct uasset_blueprint_graph_validation uasset_blueprint_graph_validation;

/**
 * Validates Blueprint, graph, node, pin and property-GUID identities/links
 * across all supported exports of one package.
 *
 * Scans export ClassIndex object paths; unsupported ordinary objects are
 * skipped. Supported Blueprint-family objects, UEdGraph and UEdGraphNode
 * exports are decoded with the caller-supplied format/gate context; malformed
 * recognized objects fail without partial output. Diagnostics are collected
 * for duplicate NodeGuid/PinId/VarGuid/PropertyGuid/name values, pin owning
 * node or GUID mismatches, unresolved pin references, graph node/subgraph
 * references, and variable VarGuid/PropertyGuids alignment. Ordering and bytes
 * are never modified. On success release the report with
 * uasset_blueprint_graph_validation_release.
 */
UASSET_API uasset_status uasset_blueprint_validate_package_graphs(uasset_package* package,
                                                      const uasset_blueprint_format* format,
                                                      const uasset_blueprint_object_context* context,
                                                      uasset_blueprint_graph_validation** out,
                                                      uasset_error* error);

/** Copies validation summary counters. */
UASSET_API uasset_status
uasset_blueprint_graph_validation_get_summary(const uasset_blueprint_graph_validation* validation,
                                          uasset_blueprint_validation_summary* out, uasset_error* error);

/** Number of diagnostics in the report. */
UASSET_API uint32_t
uasset_blueprint_graph_validation_diagnostic_count(const uasset_blueprint_graph_validation* validation);

/** Copies one diagnostic by zero-based index. */
UASSET_API uasset_status uasset_blueprint_graph_validation_get_diagnostic(
    const uasset_blueprint_graph_validation* validation, uint32_t index,
    uasset_blueprint_validation_diagnostic* out, uasset_error* error);

/** Releases a validation report. NULL is accepted. */
UASSET_API void uasset_blueprint_graph_validation_release(uasset_blueprint_graph_validation* validation);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VALIDATION_H */

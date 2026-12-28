// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_CLASS_ANCESTRY_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_CLASS_ANCESTRY_H

#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Authoritative outcome of resolving a class ancestry against a requested base class path.
 *
 * CONFIRMED_COMPATIBLE means the starting class node itself or one of its
 * resolved super class nodes has a canonical object path equal to the
 * requested base class path under ASCII case folding. CONFIRMED_INCOMPATIBLE
 * means the chain reached a class root with a null super relation without
 * matching. UNRESOLVED means the chain reached an unresolved condition such as
 * an unregistered import package, missing or ambiguous external export, cycle,
 * depth limit, contradiction or non-class node. UNSUPPORTED means a class node
 * payload layout could not be safely interpreted.
 */
typedef enum uasset_class_ancestry_state {
    /** The ancestry chain matched the requested base class path. */
    UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE = 1,
    /** The ancestry chain terminated at a non-matching class chain root. */
    UASSET_CLASS_ANCESTRY_CONFIRMED_INCOMPATIBLE = 2,
    /** The ancestry chain could not be proved or disproved from available data. */
    UASSET_CLASS_ANCESTRY_UNRESOLVED = 3,
    /** A class node uses an unsupported layout that cannot be safely interpreted. */
    UASSET_CLASS_ANCESTRY_UNSUPPORTED = 4
} uasset_class_ancestry_state;

/** Structured reason paired with one uasset_class_ancestry_state. */
typedef enum uasset_class_ancestry_reason {
    /** No reason recorded. */
    UASSET_CLASS_ANCESTRY_REASON_NONE = 0,
    /** The requested base class path matched a node in the ancestry chain. */
    UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH = 1,
    /** The chain reached a class whose super relation is null. */
    UASSET_CLASS_ANCESTRY_REASON_CHAIN_ROOT = 2,
    /** The imported owning package is absent from the supplied context. */
    UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED = 3,
    /** The imported object path matches no export in its registered package. */
    UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_MISSING = 4,
    /** The imported object path matches several exports in its registered package. */
    UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_AMBIGUOUS = 5,
    /**
     * Reserved for malformed import outer chains; malformed chains are reported
     * as structured malformed error statuses rather than through this reason.
     */
    UASSET_CLASS_ANCESTRY_REASON_IMPORT_CHAIN_MALFORMED = 6,
    /** The class super chain contains a cycle. */
    UASSET_CLASS_ANCESTRY_REASON_CYCLE = 7,
    /** The class super chain exceeds the configured inheritance depth budget. */
    UASSET_CLASS_ANCESTRY_REASON_DEPTH_LIMIT = 8,
    /** Export table SuperIndex and payload SuperStruct disagree. */
    UASSET_CLASS_ANCESTRY_REASON_SUPER_RELATION_CONTRADICTION = 9,
    /** The target or chain node is not an exact UScriptStruct-family class object. */
    UASSET_CLASS_ANCESTRY_REASON_NOT_A_CLASS = 10,
    /** A stored package index or outer chain is malformed. */
    UASSET_CLASS_ANCESTRY_REASON_MALFORMED_REFERENCE = 11,
    /** A native class payload is malformed. */
    UASSET_CLASS_ANCESTRY_REASON_MALFORMED_PAYLOAD = 12,
    /** The class node uses an unsupported native layout. */
    UASSET_CLASS_ANCESTRY_REASON_UNSUPPORTED_LAYOUT = 13,
    /** Another unresolved or unsupported condition applies. */
    UASSET_CLASS_ANCESTRY_REASON_OTHER = 14
} uasset_class_ancestry_reason;

/**
 * Provenance and terminal identity of one class ancestry resolution.
 *
 * struct_size is set by the library on success. Callers may pass zero or a
 * size of at least sizeof(uasset_class_ancestry_info); a nonzero smaller size
 * is rejected with UASSET_ERROR_INVALID_ARGUMENT and the structure unchanged.
 *
 * terminal_export_index is UINT32_MAX when the terminal node is not an export.
 * terminal_package_id is the immutable context package identity (zero for the
 * local package, nonzero for registered external packages) of the package
 * containing the terminal node, or UINT64_MAX when none is available.
 * terminal_package borrows the package handle that owns terminal_export_index
 * or the import entry for a terminal import; it remains owned by the caller and
 * is valid only while that package remains alive. The library never retains or
 * releases it. terminal_is_import is nonzero when the terminal node identifies
 * an import entry rather than an export, in which case terminal_export_index is
 * UINT32_MAX.
 *
 * matched_via_import_path is nonzero when the base match was established by an
 * import path without requiring an external export identity. used_table_super
 * is nonzero when an export table SuperIndex contributed to the resolved super
 * relation. used_payload_super is nonzero when a decoded native payload
 * SuperStruct contributed to or validated a super relation. payload_verified is
 * nonzero only when at least one native payload super relation was inspected
 * and every inspected local payload relation was semantically verified without
 * falling back to the export table SuperIndex or encountering a contradiction.
 *
 * All outputs remain unchanged when the function returns an error status.
 */
typedef struct uasset_class_ancestry_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** uasset_class_ancestry_state value. */
    uint32_t state;
    /** uasset_class_ancestry_reason value. */
    uint32_t reason;
    /** Number of class super edges followed from the starting class node. */
    uint32_t depth;
    /** Terminal export index, or UINT32_MAX when the terminal node is an import. */
    uint32_t terminal_export_index;
    /** Reserved; zero. */
    uint32_t reserved;
    /** Context package identity of the terminal package, or UINT64_MAX when none. */
    uint64_t terminal_package_id;
    /** Borrowed package handle owning the terminal node, or NULL when none. */
    const uasset_package* terminal_package;
    /** Nonzero when the base match was established through an import path. */
    uint8_t matched_via_import_path;
    /** Nonzero when an export table SuperIndex contributed to a super relation. */
    uint8_t used_table_super;
    /** Nonzero when a native payload SuperStruct contributed to a super relation. */
    uint8_t used_payload_super;
    /** Nonzero when all inspected payload super relations verified without contradiction. */
    uint8_t payload_verified;
    /** Nonzero when the terminal node identifies an import entry. */
    uint8_t terminal_is_import;
    /** Reserved padding; zero. */
    uint8_t reserved_bytes[3];
} uasset_class_ancestry_info;

/**
 * Resolves the authoritative class ancestry of one raw class reference.
 *
 * The starting class_reference must identify a non-null local export or
 * import. A local export is accepted as a class node only when its own class
 * identity is an exact /Script/CoreUObject.Class, exact
 * /Script/CoreUObject.ScriptStruct, or exact
 * /Script/Engine.BlueprintGeneratedClass; object instances are not silently
 * treated as classes by this raw reference entry point. An imported class
 * reference is first compared by canonical object path to base_class_path; a
 * direct ASCII case-insensitive match proves compatibility without requiring
 * the owning package to be registered. A direct reference path match treats
 * the supplied class reference as class identity: no additional class-kind,
 * payload or context check is imposed on that matched reference. Otherwise
 * the import is resolved through context using the import outer chain,
 * PackageName overrides and exact registered package path equality.
 *
 * Local class exports use exact class identity checks only and never infer
 * class kind from object names, suffixes or outer containment. For each class
 * export the export table SuperIndex is authoritative for UStruct-derived
 * exports, and the native object payload SuperStruct is decoded when the
 * payload is available and supported. When both relations are available they
 * must agree semantically (both null or the same canonical target path);
 * disagreement yields UNRESOLVED with SUPER_RELATION_CONTRADICTION reason,
 * preserves table/payload provenance flags and leaves payload_verified zero.
 * When the payload is unavailable or its layout is unsupported, the table
 * SuperIndex is used with payload_verified zero. Malformed payloads or stored
 * references, including malformed stored import outer chains (cycles,
 * out-of-range indices or invalid chain path shapes), fail with a structured
 * error and never fall back silently. Both relations null confirm an
 * incompatible chain root.
 *
 * Imported nodes are resolved recursively in their registered borrowed package
 * and the chain continues there. Cycles across local and external package and
 * export identities yield UNRESOLVED with CYCLE reason. Depth uses the
 * context max_inheritance_depth when a context is supplied (otherwise 128),
 * counting class nodes including the starting node. No files are opened and
 * no directory scanning occurs; only packages already registered in context
 * are consulted. The context caches nothing for this operation, so
 * re-registering, removing, clearing or replacing packages is observed on the
 * next call.
 *
 * Semantic outcomes return UASSET_OK and populate *out. Invalid arguments,
 * invalid struct_size, malformed stored reference or payload data, and
 * out-of-range stored references return an error status and leave *out
 * unchanged. error may be NULL. context may be NULL for local-only and direct
 * import path resolution.
 *
 * @param package Non-NULL local package handle.
 * @param class_reference Raw non-null package index of the starting class node.
 * @param base_class_path Non-empty canonical package.object class path.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL output receiving the fixed ancestry info.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_resolve_class_ancestry(
    const uasset_package* package, int32_t class_reference, const char* base_class_path,
    uasset_external_schema_context* context, uasset_class_ancestry_info* out, uasset_error* error);

/**
 * Resolves the authoritative class ancestry of one export.
 *
 * If the export is itself an exact UScriptStruct-family class object
 * (/Script/CoreUObject.Class including class_index zero, exact
 * /Script/CoreUObject.ScriptStruct, or exact
 * /Script/Engine.BlueprintGeneratedClass), the subject is the export itself.
 * Otherwise the export is treated as an object instance and resolution starts
 * at its class_index. BlueprintGeneratedClass exports and chains are resolved
 * through their stored super relation without treating their metaclass as a
 * parent class. All other validation, provenance, context, error and output
 * rules match uasset_package_resolve_class_ancestry.
 *
 * @param package Non-NULL local package handle.
 * @param export_index Zero-based export table index in package.
 * @param base_class_path Non-empty canonical package.object class path.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL output receiving the fixed ancestry info.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_resolve_export_class_ancestry(
    const uasset_package* package, uint32_t export_index, const char* base_class_path,
    uasset_external_schema_context* context, uasset_class_ancestry_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_CLASS_ANCESTRY_H */

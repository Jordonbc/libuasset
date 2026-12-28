// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"
#include "package/package.h"

/** Opaque public external schema context used for optional package lookup. */
struct uasset_external_schema_context;

namespace libuasset {

/** Strict decoder section name shared by authoritative class ancestry errors. */
inline constexpr const char* GClassAncestrySection = "world-class-ancestry";

/** Default maximum inheritance chain depth when no context supplies a budget. */
inline constexpr std::size_t GDefaultClassAncestryDepth = 128U;

/** Terminal outcome of resolving one class ancestry against a base class path. */
enum class ClassAncestryState : std::uint32_t {
    /** The ancestry chain reached the requested base class path. */
    confirmed_compatible = 1U,
    /** The ancestry chain terminated at a class root other than the base path. */
    confirmed_incompatible = 2U,
    /** The chain could not be proved or disproved from available data. */
    unresolved = 3U,
    /** The target or chain node uses an unsupported class layout. */
    unsupported = 4U
};

/** Structured reason paired with one class ancestry state. */
enum class ClassAncestryReason : std::uint32_t {
    /** No reason recorded. */
    none = 0U,
    /** The requested base class path matched a node in the ancestry chain. */
    base_match = 1U,
    /** The chain reached a class whose super relation is null. */
    chain_root = 2U,
    /** The imported owning package is absent from the supplied context. */
    import_package_unregistered = 3U,
    /** The imported object path matches no export in its registered package. */
    import_export_missing = 4U,
    /** The imported object path matches several exports in its registered package. */
    import_export_ambiguous = 5U,
    /** The import outer chain is malformed or does not identify a package object. */
    import_chain_malformed = 6U,
    /** The class super chain contains a cycle. */
    cycle = 7U,
    /** The class super chain exceeds the configured inheritance depth budget. */
    depth_limit = 8U,
    /** Export table SuperIndex and payload SuperStruct disagree. */
    super_relation_contradiction = 9U,
    /** The target or chain node is not a UScriptStruct-family class object. */
    not_a_class = 10U,
    /** A stored package index or outer chain is malformed. */
    malformed_reference = 11U,
    /** A native class payload is malformed. */
    malformed_payload = 12U,
    /** The class node uses an unsupported native layout. */
    unsupported_layout = 13U,
    /** Other unresolved or unsupported condition. */
    other = 14U
};

/** Structured result of one authoritative class ancestry resolution. */
struct ClassAncestryResult {
    /** Terminal ancestry outcome. */
    ClassAncestryState state = ClassAncestryState::unresolved;
    /** Reason describing the terminal outcome. */
    ClassAncestryReason reason = ClassAncestryReason::none;
    /** Number of class super edges followed from the starting class node. */
    std::uint32_t depth = 0U;
    /** Export index of the terminal class node, or UINT32_MAX when none. */
    std::uint32_t terminal_export_index = UINT32_MAX;
    /** Immutable package identity of the terminal node, or UINT64_MAX when none. */
    std::uint64_t terminal_package_id = UINT64_MAX;
    /** Borrowed internal package owning the terminal node, or nullptr when none. */
    const Package* terminal_package = nullptr;
    /** Borrowed public package handle owning the terminal node, or nullptr. */
    const void* terminal_handle = nullptr;
    /** Nonzero when the base class matched an import path without export resolution. */
    bool matched_via_import_path = false;
    /** Nonzero when a super relation was taken from an export table SuperIndex. */
    bool used_table_super = false;
    /** Nonzero when a super relation was validated or taken from a native payload. */
    bool used_payload_super = false;
    /** Nonzero when every inspected local super relation was payload-verified. */
    bool payload_verified = false;
    /** Nonzero when the terminal node identifies an import entry. */
    bool terminal_is_import = false;
    /** Structured failure when resolution could not proceed on malformed data. */
    Error error;

    /** Defaults the diagnostic to no error so semantic outcomes remain success. */
    ClassAncestryResult() {
        error.category = ErrorCategory::none;
    }
};

/** Outcome category of resolving one raw object reference. */
enum class ObjectReferenceStatus : std::uint32_t {
    /** The reference was package index zero and identifies no object. */
    null_reference = 0U,
    /** A positive reference resolved to an export in the local package. */
    resolved_local_export = 1U,
    /** An imported reference resolved to an export in a registered package. */
    resolved_external_export = 2U,
    /** An imported reference names a package absent from the context. */
    unregistered_package = 3U,
    /** An imported reference names no export in its registered package. */
    export_missing = 4U,
    /** An imported reference names several exports in its registered package. */
    export_ambiguous = 5U,
    /** Stored reference data is malformed or the raw index is invalid. */
    malformed = 6U
};

/**
 * Resolved target and provenance of one raw object reference.
 *
 * The target package is local for resolved_local_export (package_id zero) and
 * registered external for resolved_external_export (package_id is the context
 * registration identity). For export_missing and export_ambiguous the package,
 * handle and package_id identify the registered package that was searched while
 * export_index remains UINT32_MAX; package_path and object_path retain the
 * canonical import-derived paths. For unregistered_package package is nullptr
 * and package_id is UINT64_MAX while package_path and object_path retain the
 * canonical import-derived paths. registered_package_path holds the caller's
 * registration spelling when a registered package was consulted and is empty
 * otherwise. For malformed results error carries a structured diagnostic and
 * no resolved target is reported.
 *
 * package and handle are borrowed from the caller-owned local package or from
 * a package registered in the context and remain valid only while that package
 * stays alive. This result never owns or releases them. Context lookup is
 * uncached, so registration changes are observed immediately.
 */
struct ObjectReferenceResolution {
    /** Resolution outcome category. */
    ObjectReferenceStatus status = ObjectReferenceStatus::malformed;
    /** Borrowed target package when resolved or searched, otherwise nullptr. */
    const Package* package = nullptr;
    /** Borrowed public handle for package, otherwise nullptr. */
    const void* handle = nullptr;
    /** Target package identity: zero local, registration id external, else UINT64_MAX. */
    std::uint64_t package_id = UINT64_MAX;
    /** Local/registered export index, or UINT32_MAX when no single export resolved. */
    std::uint32_t export_index = UINT32_MAX;
    /** Canonical package path segment for the target or imported reference. */
    std::string package_path;
    /** Canonical object path: resolved export path when resolved, else import-derived path. */
    std::string object_path;
    /** Caller-supplied registration path spelling when a registered package was consulted. */
    std::string registered_package_path;
    /** Structured diagnostic when status is malformed; no error otherwise. */
    Error error;

    /** Defaults the diagnostic to no error so semantic outcomes remain success. */
    ObjectReferenceResolution() {
        error.category = ErrorCategory::none;
    }
};

/**
 * Resolves one raw object reference to its canonical local or external target.
 *
 * Package index zero returns null_reference. Positive references resolve to a
 * local export path using the existing canonical object path rules. Negative
 * imports use the same import outer-chain walk, PackageName override handling
 * and outer-export exceptions as class ancestry, then resolve through the
 * optional borrowed external context by exact ASCII case-insensitive package
 * path equality. No files are opened and no directory scanning occurs.
 *
 * Malformed stored import outer chains (cycles, out-of-range indices or invalid
 * path shapes) and malformed local object paths return status malformed with a
 * structured Error. Missing, unregistered and ambiguous external targets remain
 * semantic outcomes with populated canonical paths and no Error. When
 * package_path_hint is empty the owning package summary name is used as the
 * package segment for paths that do not provide one; callers resolving inside
 * a registered package may pass that registration spelling.
 *
 * @param package Non-NULL owning package containing the raw reference.
 * @param local_handle Borrowed public handle for package, or nullptr when unknown.
 * @param reference Raw package index (positive export, negative import, zero null).
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param package_path_hint Optional owning package path spelling for path derivation.
 * @return Resolution outcome with borrowed target provenance or structured error.
 */
ObjectReferenceResolution resolve_object_reference(const Package& package, const void* local_handle,
                                                   std::int32_t reference,
                                                   const uasset_external_schema_context* context,
                                                   std::string_view package_path_hint = {});

/**
 * Resolves one raw class reference to its authoritative class ancestry.
 *
 * @param package Local package containing the raw class reference.
 * @param local_handle Borrowed public handle for package used as terminal provenance.
 * @param class_reference Raw class package index (positive export, negative import).
 * @param base_class_path Canonical base class object path to test.
 * @param context Optional registered external schema context; NULL is local-only.
 * @return Resolution outcome, or a structured error for invalid stored data.
 */
ClassAncestryResult resolve_class_ancestry(const Package& package, const void* local_handle,
                                           std::int32_t class_reference,
                                           std::string_view base_class_path,
                                           const uasset_external_schema_context* context);

/**
 * Resolves one export's class ancestry, using the export itself for class objects.
 *
 * @param package Local package containing the export.
 * @param local_handle Borrowed public handle for package used as terminal provenance.
 * @param export_index Export table index.
 * @param base_class_path Canonical base class object path to test.
 * @param context Optional registered external schema context; NULL is local-only.
 * @return Resolution outcome, or a structured error for invalid stored data.
 */
ClassAncestryResult resolve_export_class_ancestry(const Package& package, const void* local_handle,
                                                  std::uint32_t export_index,
                                                  std::string_view base_class_path,
                                                  const uasset_external_schema_context* context);

/**
 * Resolves the live-instance class ancestry of one export.
 *
 * Unlike resolve_export_class_ancestry, a class-node export is never treated
 * as an instance of its own superclass chain. Ordinary instance exports resolve
 * through their class_index. A class-node export resolves through its
 * metaclass instance class: its class_index when present, or, for exact
 * class_index-zero UClass exports, the exact /Script/CoreUObject.Class identity.
 * A class export whose super chain contains Actor, SceneComponent or Level is
 * therefore never proved compatible with those live-instance base paths.
 * Malformed class_index-zero payloads fail closed with a structured error and
 * unsupported layouts return the unsupported state.
 *
 * @param package Local package containing the export.
 * @param local_handle Borrowed public handle for package used as terminal provenance.
 * @param export_index Zero-based export table index in package.
 * @param base_class_path Canonical base class object path to test.
 * @param context Optional registered external schema context; NULL is local-only.
 * @return Resolution outcome, or a structured error for invalid stored data.
 */
ClassAncestryResult
resolve_export_instance_class_ancestry(const Package& package, const void* local_handle,
                                       std::uint32_t export_index, std::string_view base_class_path,
                                       const uasset_external_schema_context* context);

} // namespace libuasset

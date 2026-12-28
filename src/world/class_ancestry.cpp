// SPDX-License-Identifier: MPL-2.0

#include "world/class_ancestry.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "objects/native_object.h"
#include "package/package_object_class.h"
#include "package/package_paths_internal.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "schema/external_schema_context.h"
#include "world/world_semantic_constants.h"

namespace libuasset {
namespace {

constexpr const char* GSection = GClassAncestrySection;

/** Outcome of validating the payload of a class_index-zero UClass export. */
enum class ZeroClassPayloadStatus : std::uint32_t { valid, malformed, unsupported };

/** Structured validation result for a class_index-zero UClass payload. */
struct ZeroClassPayloadCheck {
    /** Validation outcome. */
    ZeroClassPayloadStatus status = ZeroClassPayloadStatus::valid;
    /** Structured diagnostic when status is malformed. */
    Error error;
};

/** One package node visited during ancestry traversal. */
struct AncestryNode {
    /** Borrowed internal package owning the node. */
    const Package* package = nullptr;
    /** Borrowed public package handle for terminal provenance. */
    const void* handle = nullptr;
    /** Immutable package identity (zero for the local package). */
    std::uint64_t package_id = GWorldNoPackageId;
    /** Package path spelling used for object path derivation and diagnostics. */
    std::string package_path;
    /** Export table index for export nodes. */
    std::uint32_t export_index = 0U;
    /** True when the node reached this export by resolving an import path. */
    bool reached_via_import = false;
};

/** Builds a section-tagged error preserving the supplied category. */
Error section_error(Error error) {
    error.section = GSection;
    return error;
}

/** Builds a malformed reference error in this section. */
Error reference_error(std::string message) {
    return make_error(ErrorCategory::malformed_structure, std::move(message), GSection);
}

/** Builds an error result whose public adapter fails closed with no output. */
ClassAncestryResult error_result(Error error) {
    ClassAncestryResult result;
    result.error = section_error(std::move(error));
    result.reason = ClassAncestryReason::none;
    return result;
}

/** Validates the requested canonical base class path shape. */
bool valid_base_class_path(std::string_view path) noexcept {
    const std::size_t dot = path.find('.');
    if (dot == std::string_view::npos || dot == 0U || dot + 1U >= path.size()) {
        return false;
    }
    return path.find(':', dot + 1U) == std::string_view::npos;
}

/** Converts a zero-based export index into its raw package index. */
bool export_raw_reference(std::uint32_t export_index, std::int32_t& out) noexcept {
    if (export_index >= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return false;
    }
    out = static_cast<std::int32_t>(export_index) + 1;
    return true;
}

/** Marks a result as terminating at an export node. */
void set_terminal_export(ClassAncestryResult& result, const AncestryNode& node,
                         std::uint32_t depth) {
    result.depth = depth;
    result.terminal_export_index = node.export_index;
    result.terminal_package_id = node.package_id;
    result.terminal_package = node.package;
    result.terminal_handle = node.handle;
    result.terminal_is_import = false;
}

/** Marks a result as terminating at an import node in node's package. */
void set_terminal_import(ClassAncestryResult& result, const AncestryNode& importer,
                         std::uint32_t depth) {
    result.depth = depth;
    result.terminal_export_index = GWorldNoExport;
    result.terminal_package_id = importer.package_id;
    result.terminal_package = importer.package;
    result.terminal_handle = importer.handle;
    result.terminal_is_import = true;
}

/**
 * Derives package and object paths for one reference using the shared package helper.
 *
 * Class ancestry resolves class-node import chains, so a chain that yields no
 * object component or no package segment is a structured malformed error.
 */
ValueResult<ObjectPathDerivation> derive_import_paths(const Package& package,
                                                      const std::string& owning_package_path,
                                                      std::int32_t reference) {
    ValueResult<ObjectPathDerivation> derived =
        derive_object_path(package, reference, owning_package_path);
    if (!derived) {
        return derived;
    }
    if (derived->components.empty()) {
        return std::unexpected(reference_error("Import chain does not identify a package object"));
    }
    if (derived->package_segment.empty()) {
        return std::unexpected(reference_error("Import chain does not resolve to a package path"));
    }
    return derived;
}

/** Resolves one derived import path through an optional external context. */
ObjectReferenceResolution resolve_import_reference(const ObjectPathDerivation& derived,
                                                   const uasset_external_schema_context* context) {
    ObjectReferenceResolution result;
    result.package_path = derived.package_segment;
    result.object_path = derived.object_path;
    if (context == nullptr) {
        result.status = ObjectReferenceStatus::unregistered_package;
        return result;
    }
    const RegisteredSchemaPackage* registered =
        external_schema_detail::find_registered_schema_package(*context, derived.package_segment);
    if (registered == nullptr || registered->package == nullptr) {
        result.status = ObjectReferenceStatus::unregistered_package;
        if (registered != nullptr) {
            result.registered_package_path = registered->path;
        }
        return result;
    }
    result.registered_package_path = registered->path;
    result.package = registered->package;
    result.handle = registered->handle;
    result.package_id = registered->id;
    std::size_t matches = 0U;
    std::uint32_t found_export = 0U;
    std::string found_path;
    for (std::uint32_t export_index = 0U;
         export_index < registered->package->exports.entries().size(); ++export_index) {
        std::int32_t raw = 0;
        if (!export_raw_reference(export_index, raw)) {
            result.status = ObjectReferenceStatus::malformed;
            result.error = reference_error("Export index exceeds package index range");
            return result;
        }
        const ValueResult<std::string> candidate =
            resolve_object_path(*registered->package, raw, registered->path);
        if (!candidate) {
            result.status = ObjectReferenceStatus::malformed;
            result.error = section_error(candidate.error());
            if (result.error.message.empty()) {
                result.error.message = "External export path derivation failed";
            }
            return result;
        }
        if (object_paths_equal(*candidate, derived.object_path)) {
            ++matches;
            found_export = export_index;
            found_path = *candidate;
        }
    }
    if (matches == 0U) {
        result.status = ObjectReferenceStatus::export_missing;
        return result;
    }
    if (matches > 1U) {
        result.status = ObjectReferenceStatus::export_ambiguous;
        return result;
    }
    result.status = ObjectReferenceStatus::resolved_external_export;
    result.export_index = found_export;
    result.object_path = std::move(found_path);
    return result;
}

/**
 * Validates a class_index-zero export payload as an exact UClass native payload.
 *
 * ClassIndex zero is valid only for an export that is exactly UClass, so the
 * payload must decode as a UClass native class layout. Struct or opaque
 * payloads fail closed rather than being accepted as class objects.
 */
ZeroClassPayloadCheck check_zero_class_payload(const Package& package, std::uint32_t export_index) {
    ZeroClassPayloadCheck check;
    NativeDecodeFailure failure = NativeDecodeFailure::none;
    const ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object_classified(package, export_index, failure, nullptr, false);
    if (decoded) {
        if (decoded->info.kind != NativeObjectKind::class_type) {
            check.status = ZeroClassPayloadStatus::unsupported;
        }
        return check;
    }
    if (failure == NativeDecodeFailure::malformed ||
        failure == NativeDecodeFailure::invalid_argument ||
        failure == NativeDecodeFailure::internal || failure == NativeDecodeFailure::cdo) {
        check.status = ZeroClassPayloadStatus::malformed;
        check.error = decoded.error();
        if (check.error.message.empty()) {
            check.error = make_error(ErrorCategory::malformed_structure,
                                     "ClassIndex-zero UClass payload is malformed", GSection);
        } else {
            check.error.section = GSection;
        }
        return check;
    }
    check.status = ZeroClassPayloadStatus::unsupported;
    return check;
}

/** Classification result for one local export acting as a class node. */
struct ClassNodeClassification {
    /** False on malformed stored class reference data. */
    bool valid = true;
    /** Structured malformed reference error when valid is false. */
    Error error;
    /** True when the export is an exact supported UStruct-family class object. */
    bool is_class_node = false;
};

/** Classifies one local export's own class identity using exact checks only. */
ClassNodeClassification classify_class_node(const Package& package, const ExportEntry& entry,
                                            const std::string& package_path) {
    ClassNodeClassification classification;
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(entry.class_index, export_count, import_count);
    if (!classified.valid) {
        classification.valid = false;
        classification.error = reference_error("Export class index is out of range");
        return classification;
    }
    if (entry.class_index == 0) {
        classification.is_class_node = true;
        return classification;
    }
    const ValueResult<std::string> class_path =
        resolve_object_path(package, entry.class_index, package_path);
    if (!class_path) {
        classification.valid = false;
        classification.error = class_path.error();
        return classification;
    }
    if (entry.class_index < 0) {
        classification.is_class_node =
            is_exact_core_uobject_class(package, entry.class_index, "Class") ||
            is_exact_core_uobject_class(package, entry.class_index, "ScriptStruct") ||
            is_exact_native_class(package, entry.class_index, GWorldEnginePackagePath,
                                  "BlueprintGeneratedClass");
    }
    return classification;
}

/** Resolves one import node into either a terminal outcome or an external node. */
void resolve_import_step(const AncestryNode& importer, std::int32_t reference,
                         std::string_view base_class_path,
                         const uasset_external_schema_context* context, std::uint32_t depth,
                         ClassAncestryResult& result, AncestryNode& out_node, bool& out_terminal) {
    out_terminal = true;
    const Package& package = *importer.package;
    const ValueResult<ObjectPathDerivation> derived =
        derive_import_paths(package, importer.package_path, reference);
    if (!derived) {
        result.error = section_error(derived.error());
        if (result.error.message.empty()) {
            result.error.message = "Import reference derivation failed";
        }
        return;
    }
    if (object_paths_equal(derived->object_path, base_class_path)) {
        result.state = ClassAncestryState::confirmed_compatible;
        result.reason = ClassAncestryReason::base_match;
        result.matched_via_import_path = true;
        set_terminal_import(result, importer, depth);
        return;
    }
    const ObjectReferenceResolution resolved = resolve_import_reference(*derived, context);
    if (resolved.error.category != ErrorCategory::none) {
        result.error = section_error(resolved.error);
        if (result.error.message.empty()) {
            result.error.message = "Import reference resolution failed";
        }
        return;
    }
    switch (resolved.status) {
    case ObjectReferenceStatus::resolved_external_export:
        out_node.package = resolved.package;
        out_node.handle = resolved.handle;
        out_node.package_id = resolved.package_id;
        out_node.package_path = resolved.registered_package_path.empty()
                                    ? resolved.package_path
                                    : resolved.registered_package_path;
        out_node.export_index = resolved.export_index;
        out_node.reached_via_import = true;
        out_terminal = false;
        result.error = Error{};
        result.error.category = ErrorCategory::none;
        return;
    case ObjectReferenceStatus::unregistered_package:
        result.state = ClassAncestryState::unresolved;
        result.reason = ClassAncestryReason::import_package_unregistered;
        set_terminal_import(result, importer, depth);
        return;
    case ObjectReferenceStatus::export_missing:
        result.state = ClassAncestryState::unresolved;
        result.reason = ClassAncestryReason::import_export_missing;
        set_terminal_import(result, importer, depth);
        return;
    case ObjectReferenceStatus::export_ambiguous:
        result.state = ClassAncestryState::unresolved;
        result.reason = ClassAncestryReason::import_export_ambiguous;
        set_terminal_import(result, importer, depth);
        return;
    case ObjectReferenceStatus::null_reference:
    case ObjectReferenceStatus::resolved_local_export:
    case ObjectReferenceStatus::malformed:
        result.error = reference_error("Import reference did not resolve to an import target");
        return;
    }
}

/** Walks an export class node and its super chain until a terminal outcome. */
ClassAncestryResult resolve_export_chain(AncestryNode start, std::string_view base_class_path,
                                         const uasset_external_schema_context* context,
                                         ClassAncestryResult result) {
    std::size_t max_depth = GDefaultClassAncestryDepth;
    if (context != nullptr) {
        const SchemaResolutionBudgets& budgets =
            external_schema_detail::context_schema_budgets(*context);
        if (budgets.max_inheritance_depth != 0U) {
            max_depth = budgets.max_inheritance_depth;
        }
    }
    std::set<std::pair<std::uint64_t, std::uint32_t>> active;
    AncestryNode current = std::move(start);
    std::uint32_t depth = 0U;
    bool any_payload_inspected = false;
    bool all_payload_verified = true;

    const auto finish = [&]() {
        result.payload_verified = any_payload_inspected && all_payload_verified;
        return result;
    };

    while (true) {
        const std::pair<std::uint64_t, std::uint32_t> key{current.package_id, current.export_index};
        if (!active.insert(key).second) {
            result.state = ClassAncestryState::unresolved;
            result.reason = ClassAncestryReason::cycle;
            set_terminal_export(result, current, depth);
            return finish();
        }
        const Package& package = *current.package;
        std::int32_t raw = 0;
        if (!export_raw_reference(current.export_index, raw)) {
            result.error = reference_error("Terminal export index exceeds package index range");
            return finish();
        }
        const ValueResult<std::string> object_path =
            resolve_object_path(package, raw, current.package_path);
        if (!object_path) {
            result.error = section_error(object_path.error());
            if (result.error.message.empty()) {
                result.error.message = "Class export object path derivation failed";
            }
            return finish();
        }
        if (object_path->empty()) {
            result.error = reference_error("Class export object path is empty");
            return finish();
        }
        const ExportEntry& entry = package.exports.entries()[current.export_index];
        const ClassNodeClassification classification =
            classify_class_node(package, entry, current.package_path);
        if (!classification.valid) {
            result.error = section_error(classification.error);
            return finish();
        }
        if (!classification.is_class_node) {
            result.state = ClassAncestryState::unresolved;
            result.reason = ClassAncestryReason::not_a_class;
            set_terminal_export(result, current, depth);
            return finish();
        }
        if (entry.class_index == 0) {
            const ZeroClassPayloadCheck zero_check =
                check_zero_class_payload(package, current.export_index);
            if (zero_check.status == ZeroClassPayloadStatus::malformed) {
                result.error = section_error(zero_check.error);
                return finish();
            }
            if (zero_check.status == ZeroClassPayloadStatus::unsupported) {
                result.state = ClassAncestryState::unsupported;
                result.reason = ClassAncestryReason::unsupported_layout;
                set_terminal_export(result, current, depth);
                return finish();
            }
        }
        if (object_paths_equal(*object_path, base_class_path)) {
            result.state = ClassAncestryState::confirmed_compatible;
            result.reason = ClassAncestryReason::base_match;
            result.matched_via_import_path = current.reached_via_import;
            set_terminal_export(result, current, depth);
            return finish();
        }

        const std::int32_t export_count =
            static_cast<std::int32_t>(package.exports.entries().size());
        const std::int32_t import_count =
            static_cast<std::int32_t>(package.imports.entries().size());
        const std::int32_t table_super = entry.super_index;
        if (table_super != 0) {
            const PackageIndexClassification super_classified =
                classify_package_index(table_super, export_count, import_count);
            if (!super_classified.valid) {
                result.error = reference_error("Export SuperIndex is out of range");
                return finish();
            }
        }

        bool payload_decoded = false;
        std::int32_t payload_super = 0;
        std::span<const std::uint8_t> payload;
        if (package.get_export_payload(current.export_index, payload)) {
            NativeDecodeFailure failure = NativeDecodeFailure::none;
            const ValueResult<NativeObjectSnapshot> decoded = decode_native_object_classified(
                package, current.export_index, failure, nullptr, false);
            if (!decoded) {
                if (failure == NativeDecodeFailure::malformed ||
                    failure == NativeDecodeFailure::invalid_argument ||
                    failure == NativeDecodeFailure::internal) {
                    result.error = section_error(decoded.error());
                    if (result.error.message.empty()) {
                        result.error.message = "Native class payload is malformed";
                    }
                    return finish();
                }
                any_payload_inspected = true;
                all_payload_verified = false;
            } else {
                any_payload_inspected = true;
                if (decoded->info.kind != NativeObjectKind::class_type &&
                    decoded->info.kind != NativeObjectKind::struct_type) {
                    result.state = ClassAncestryState::unsupported;
                    result.reason = ClassAncestryReason::unsupported_layout;
                    set_terminal_export(result, current, depth);
                    return finish();
                }
                payload_decoded = true;
                payload_super = decoded->info.super_struct;
            }
        } else {
            any_payload_inspected = true;
            all_payload_verified = false;
        }

        std::int32_t next_super = 0;
        if (payload_decoded) {
            const bool table_null = table_super == 0;
            const bool payload_null = payload_super == 0;
            result.used_table_super = true;
            result.used_payload_super = true;
            if (table_null && payload_null) {
                result.state = ClassAncestryState::confirmed_incompatible;
                result.reason = ClassAncestryReason::chain_root;
                set_terminal_export(result, current, depth);
                return finish();
            }
            if (table_null != payload_null) {
                all_payload_verified = false;
                result.state = ClassAncestryState::unresolved;
                result.reason = ClassAncestryReason::super_relation_contradiction;
                set_terminal_export(result, current, depth);
                return finish();
            }
            const ValueResult<std::string> table_path =
                resolve_object_path(package, table_super, current.package_path);
            if (!table_path) {
                result.error = section_error(table_path.error());
                if (result.error.message.empty()) {
                    result.error.message = "SuperIndex target path derivation failed";
                }
                return finish();
            }
            const ValueResult<std::string> payload_path =
                resolve_object_path(package, payload_super, current.package_path);
            if (!payload_path) {
                result.error = section_error(payload_path.error());
                if (result.error.message.empty()) {
                    result.error.message = "Payload SuperStruct target path derivation failed";
                }
                return finish();
            }
            if (!object_paths_equal(*table_path, *payload_path)) {
                all_payload_verified = false;
                result.state = ClassAncestryState::unresolved;
                result.reason = ClassAncestryReason::super_relation_contradiction;
                set_terminal_export(result, current, depth);
                return finish();
            }
            next_super = table_super;
        } else {
            result.used_table_super = true;
            if (table_super == 0) {
                result.state = ClassAncestryState::confirmed_incompatible;
                result.reason = ClassAncestryReason::chain_root;
                set_terminal_export(result, current, depth);
                return finish();
            }
            next_super = table_super;
        }

        if (next_super == 0) {
            result.state = ClassAncestryState::confirmed_incompatible;
            result.reason = ClassAncestryReason::chain_root;
            set_terminal_export(result, current, depth);
            return finish();
        }
        const PackageIndexClassification next_classified =
            classify_package_index(next_super, export_count, import_count);
        if (!next_classified.valid) {
            result.error = reference_error("Super reference is out of range");
            return finish();
        }
        const std::uint64_t next_depth_value = static_cast<std::uint64_t>(depth) + 1U;
        if (next_depth_value >= static_cast<std::uint64_t>(max_depth)) {
            result.state = ClassAncestryState::unresolved;
            result.reason = ClassAncestryReason::depth_limit;
            set_terminal_export(result, current, depth);
            return finish();
        }
        const std::uint32_t next_depth = static_cast<std::uint32_t>(next_depth_value);
        if (next_classified.kind == PackageIndexKind::local_export) {
            if (next_classified.resolved_index < 0) {
                result.error = reference_error("Super reference resolves to an invalid export");
                return finish();
            }
            AncestryNode next;
            next.package = current.package;
            next.handle = current.handle;
            next.package_id = current.package_id;
            next.package_path = current.package_path;
            next.export_index = static_cast<std::uint32_t>(next_classified.resolved_index);
            next.reached_via_import = false;
            depth = next_depth;
            current = std::move(next);
            continue;
        }
        if (next_classified.kind == PackageIndexKind::imported_reference) {
            AncestryNode next;
            bool terminal = false;
            resolve_import_step(current, next_super, base_class_path, context, next_depth, result,
                                next, terminal);
            if (result.error.category != ErrorCategory::none) {
                return finish();
            }
            if (terminal) {
                return finish();
            }
            next.reached_via_import = true;
            depth = next_depth;
            current = std::move(next);
            continue;
        }
        result.error = reference_error("Super reference does not identify an export or import");
        return finish();
    }
}

/** Entry point shared by raw class reference and export ancestry resolution. */
ClassAncestryResult resolve_reference(AncestryNode local_node, std::int32_t reference,
                                      std::string_view base_class_path,
                                      const uasset_external_schema_context* context) {
    if (!valid_base_class_path(base_class_path)) {
        return error_result(make_error(ErrorCategory::invalid_argument,
                                       "Base class path is not canonical", GSection));
    }
    const Package& package = *local_node.package;
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(reference, export_count, import_count);
    if (!classified.valid || classified.kind == PackageIndexKind::null_reference) {
        return error_result(make_error(ErrorCategory::invalid_argument,
                                       "Starting class reference is invalid", GSection));
    }
    if (classified.kind == PackageIndexKind::imported_reference) {
        AncestryNode local_import = local_node;
        ClassAncestryResult result;
        AncestryNode next;
        bool terminal = false;
        resolve_import_step(local_import, reference, base_class_path, context, 0U, result, next,
                            terminal);
        if (result.error.category != ErrorCategory::none || terminal) {
            return result;
        }
        next.reached_via_import = true;
        return resolve_export_chain(std::move(next), base_class_path, context, std::move(result));
    }
    if (classified.kind != PackageIndexKind::local_export || classified.resolved_index < 0) {
        return error_result(make_error(ErrorCategory::invalid_argument,
                                       "Starting class reference is invalid", GSection));
    }
    local_node.export_index = static_cast<std::uint32_t>(classified.resolved_index);
    return resolve_export_chain(std::move(local_node), base_class_path, context,
                                ClassAncestryResult{});
}

} // namespace

ObjectReferenceResolution resolve_object_reference(const Package& package, const void* local_handle,
                                                   std::int32_t reference,
                                                   const uasset_external_schema_context* context,
                                                   std::string_view package_path_hint) {
    ObjectReferenceResolution result;
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(reference, export_count, import_count);
    if (!classified.valid) {
        result.status = ObjectReferenceStatus::malformed;
        result.error = make_error(ErrorCategory::invalid_argument,
                                  "Reference package index is out of range", GSection);
        return result;
    }
    if (classified.kind == PackageIndexKind::null_reference) {
        result.status = ObjectReferenceStatus::null_reference;
        return result;
    }
    if (classified.kind == PackageIndexKind::local_export) {
        if (classified.resolved_index < 0) {
            result.status = ObjectReferenceStatus::malformed;
            result.error = reference_error("Local export reference is invalid");
            return result;
        }
        std::string package_path(package_path_hint);
        if (package_path.empty()) {
            package_path = local_package_path(package);
        }
        const ValueResult<std::string> object_path =
            resolve_object_path(package, reference, package_path);
        if (!object_path) {
            result.status = ObjectReferenceStatus::malformed;
            result.error = section_error(object_path.error());
            if (result.error.message.empty()) {
                result.error.message = "Local object path derivation failed";
            }
            return result;
        }
        if (object_path->empty()) {
            result.status = ObjectReferenceStatus::malformed;
            result.error = reference_error("Local object path is empty");
            return result;
        }
        result.status = ObjectReferenceStatus::resolved_local_export;
        result.package = &package;
        result.handle = local_handle;
        result.package_id = 0U;
        result.export_index = static_cast<std::uint32_t>(classified.resolved_index);
        result.package_path = std::move(package_path);
        result.object_path = *object_path;
        return result;
    }
    std::string owning_path(package_path_hint);
    if (owning_path.empty()) {
        owning_path = local_package_path(package);
    }
    const ValueResult<ObjectPathDerivation> derived =
        derive_import_paths(package, owning_path, reference);
    if (!derived) {
        result.status = ObjectReferenceStatus::malformed;
        result.error = section_error(derived.error());
        if (result.error.message.empty()) {
            result.error.message = "Import reference derivation failed";
        }
        return result;
    }
    return resolve_import_reference(*derived, context);
}

ClassAncestryResult resolve_class_ancestry(const Package& package, const void* local_handle,
                                           std::int32_t class_reference,
                                           std::string_view base_class_path,
                                           const uasset_external_schema_context* context) {
    AncestryNode local_node;
    local_node.package = &package;
    local_node.handle = local_handle;
    local_node.package_id = 0U;
    local_node.package_path = local_package_path(package);
    return resolve_reference(std::move(local_node), class_reference, base_class_path, context);
}

ClassAncestryResult resolve_export_class_ancestry(const Package& package, const void* local_handle,
                                                  std::uint32_t export_index,
                                                  std::string_view base_class_path,
                                                  const uasset_external_schema_context* context) {
    if (export_index >= package.exports.entries().size()) {
        return error_result(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    AncestryNode local_node;
    local_node.package = &package;
    local_node.handle = local_handle;
    local_node.package_id = 0U;
    local_node.package_path = local_package_path(package);
    local_node.export_index = export_index;
    const ExportEntry& entry = package.exports.entries()[export_index];
    const ClassNodeClassification classification =
        classify_class_node(package, entry, local_node.package_path);
    if (!classification.valid) {
        return error_result(classification.error);
    }
    if (classification.is_class_node) {
        return resolve_export_chain(std::move(local_node), base_class_path, context,
                                    ClassAncestryResult{});
    }
    if (entry.class_index == 0) {
        return error_result(make_error(ErrorCategory::malformed_structure,
                                       "Non-class export has null class index", GSection));
    }
    // Object instances start at their class_index using the shared reference path.
    return resolve_reference(std::move(local_node), entry.class_index, base_class_path, context);
}

ClassAncestryResult
resolve_export_instance_class_ancestry(const Package& package, const void* local_handle,
                                       std::uint32_t export_index, std::string_view base_class_path,
                                       const uasset_external_schema_context* context) {
    if (export_index >= package.exports.entries().size()) {
        return error_result(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    if (!valid_base_class_path(base_class_path)) {
        return error_result(make_error(ErrorCategory::invalid_argument,
                                       "Base class path is not canonical", GSection));
    }
    AncestryNode local_node;
    local_node.package = &package;
    local_node.handle = local_handle;
    local_node.package_id = 0U;
    local_node.package_path = local_package_path(package);
    local_node.export_index = export_index;
    const ExportEntry& entry = package.exports.entries()[export_index];
    const ClassNodeClassification classification =
        classify_class_node(package, entry, local_node.package_path);
    if (!classification.valid) {
        return error_result(classification.error);
    }
    if (classification.is_class_node) {
        if (entry.class_index == 0) {
            const ZeroClassPayloadCheck zero_check =
                check_zero_class_payload(package, export_index);
            if (zero_check.status == ZeroClassPayloadStatus::malformed) {
                return error_result(zero_check.error);
            }
            if (zero_check.status == ZeroClassPayloadStatus::unsupported) {
                ClassAncestryResult result;
                result.state = ClassAncestryState::unsupported;
                result.reason = ClassAncestryReason::unsupported_layout;
                set_terminal_export(result, local_node, 0U);
                return result;
            }
            // Exact class_index-zero UClass: conservatively compare only its
            // exact UClass identity and never traverse its super chain.
            ClassAncestryResult result;
            if (object_paths_equal(GWorldUClassPath, base_class_path)) {
                result.state = ClassAncestryState::confirmed_compatible;
                result.reason = ClassAncestryReason::base_match;
            } else {
                result.state = ClassAncestryState::confirmed_incompatible;
                result.reason = ClassAncestryReason::chain_root;
            }
            set_terminal_export(result, local_node, 0U);
            return result;
        }
        // A class-node export is an instance of its metaclass, not of its own
        // superclass chain.
        return resolve_reference(std::move(local_node), entry.class_index, base_class_path,
                                 context);
    }
    if (entry.class_index == 0) {
        return error_result(make_error(ErrorCategory::malformed_structure,
                                       "Non-class export has null class index", GSection));
    }
    return resolve_reference(std::move(local_node), entry.class_index, base_class_path, context);
}

} // namespace libuasset

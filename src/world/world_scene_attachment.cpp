// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_attachment.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "world/class_ancestry.h"
#include "world/world_scene_semantics.h"
#include "world/world_scene_transform.h"
#include "world/world_semantic_constants.h"

namespace libuasset {
namespace {

constexpr const char* GSection = GWorldSceneAttachmentSection;

Error section_error(Error error) {
    error.section = GSection;
    return error;
}

SceneReferenceKind internal_reference_kind(PackageIndexKind kind) noexcept {
    switch (kind) {
    case PackageIndexKind::null_reference:
        return SceneReferenceKind::null_reference;
    case PackageIndexKind::local_export:
        return SceneReferenceKind::export_reference;
    case PackageIndexKind::imported_reference:
        return SceneReferenceKind::import_reference;
    case PackageIndexKind::invalid:
        break;
    }
    return SceneReferenceKind::invalid;
}

} // namespace

bool all_channels_absolute(const SceneTransformNode& fields) noexcept {
    return fields.absolute_location_state == SceneFieldState::present &&
           fields.absolute_rotation_state == SceneFieldState::present &&
           fields.absolute_scale_state == SceneFieldState::present && fields.absolute_location &&
           fields.absolute_rotation && fields.absolute_scale;
}

Status prove_scene_component_with_context(const SceneAttachmentNodeContext& node,
                                          const uasset_external_schema_context* context,
                                          SceneClassProofOutcome& out) {
    if (node.package == nullptr || node.export_index >= node.package->exports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Scene component export is unavailable", GSection));
    }
    const ClassAncestryResult resolved = resolve_export_instance_class_ancestry(
        *node.package, node.handle, node.export_index, GWorldSceneComponentClassPath, context);
    if (resolved.error.category != ErrorCategory::none) {
        return std::unexpected(section_error(resolved.error));
    }
    switch (resolved.state) {
    case ClassAncestryState::confirmed_compatible:
        out = SceneClassProofOutcome::proved;
        return {};
    case ClassAncestryState::confirmed_incompatible:
        out = SceneClassProofOutcome::mismatch;
        return {};
    case ClassAncestryState::unresolved:
        out = SceneClassProofOutcome::unresolved;
        return {};
    case ClassAncestryState::unsupported:
        out = SceneClassProofOutcome::unsupported;
        return {};
    }
    out = SceneClassProofOutcome::unresolved;
    return {};
}

namespace {

Status resolve_scene_parent_target(const SceneAttachmentNodeContext& node,
                                   SceneFieldState parent_state, std::int32_t parent_ref,
                                   const uasset_external_schema_context* context,
                                   SceneParentEdge& out) {
    SceneParentEdge edge;
    edge.parent_tag_state = parent_state;
    edge.parent_ref = parent_state == SceneFieldState::present ? parent_ref : 0;
    edge.child = node;
    if (parent_state == SceneFieldState::absent) {
        edge.state = SceneAttachmentState::absent;
        edge.reason = SceneAttachmentReason::parent_absent;
        out = std::move(edge);
        return {};
    }
    if (parent_state == SceneFieldState::skipped) {
        edge.state = SceneAttachmentState::unresolved;
        edge.reason = SceneAttachmentReason::parent_tag_skipped;
        out = std::move(edge);
        return {};
    }
    if (node.package == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Parent reference owner package is unavailable",
                                          GSection));
    }
    const PackageIndexClassification classified = classify_reference(*node.package, parent_ref);
    edge.parent_ref_kind = internal_reference_kind(classified.kind);
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "AttachParent references outside the package tables",
                                          GSection));
    }
    if (classified.kind == PackageIndexKind::null_reference) {
        edge.state = SceneAttachmentState::explicit_null;
        edge.reason = SceneAttachmentReason::explicit_null_root;
        out = std::move(edge);
        return {};
    }
    const ObjectReferenceResolution resolved = resolve_object_reference(
        *node.package, node.handle, parent_ref, context, node.package_path);
    if (resolved.status == ObjectReferenceStatus::malformed) {
        return std::unexpected(section_error(resolved.error));
    }
    if (resolved.status == ObjectReferenceStatus::resolved_local_export) {
        edge.state = SceneAttachmentState::confirmed;
        edge.reason = SceneAttachmentReason::confirmed_scene_component;
        edge.parent_is_external = false;
        edge.parent.package = resolved.package;
        edge.parent.handle = resolved.handle;
        edge.parent.package_id = node.package_id;
        edge.parent.export_index = resolved.export_index;
        edge.parent.package_path = resolved.package_path;
        edge.parent.object_path = resolved.object_path;
        edge.parent_path = resolved.package_path;
        edge.parent_object_path = resolved.object_path;
        out = std::move(edge);
        return {};
    }
    edge.parent_is_external = true;
    edge.parent_path = resolved.registered_package_path.empty() ? resolved.package_path
                                                                : resolved.registered_package_path;
    edge.parent.object_path = resolved.object_path;
    edge.parent_object_path = resolved.object_path;
    switch (resolved.status) {
    case ObjectReferenceStatus::resolved_external_export:
        edge.state = SceneAttachmentState::confirmed;
        edge.reason = SceneAttachmentReason::confirmed_scene_component;
        edge.parent.package = resolved.package;
        edge.parent.handle = resolved.handle;
        edge.parent.package_id = resolved.package_id;
        edge.parent.export_index = resolved.export_index;
        edge.parent.package_path = edge.parent_path;
        break;
    case ObjectReferenceStatus::unregistered_package:
        edge.state = SceneAttachmentState::unresolved;
        edge.reason = SceneAttachmentReason::import_package_unregistered;
        edge.parent.package = nullptr;
        edge.parent.handle = nullptr;
        edge.parent.package_id = GWorldNoPackageId;
        edge.parent.export_index = GWorldNoExport;
        edge.parent.package_path = resolved.package_path;
        break;
    case ObjectReferenceStatus::export_missing:
        edge.state = SceneAttachmentState::unresolved;
        edge.reason = SceneAttachmentReason::import_export_missing;
        edge.parent.package = resolved.package;
        edge.parent.handle = resolved.handle;
        edge.parent.package_id = resolved.package_id;
        edge.parent.export_index = GWorldNoExport;
        edge.parent.package_path = edge.parent_path;
        break;
    case ObjectReferenceStatus::export_ambiguous:
        edge.state = SceneAttachmentState::unresolved;
        edge.reason = SceneAttachmentReason::import_export_ambiguous;
        edge.parent.package = resolved.package;
        edge.parent.handle = resolved.handle;
        edge.parent.package_id = resolved.package_id;
        edge.parent.export_index = GWorldNoExport;
        edge.parent.package_path = edge.parent_path;
        break;
    case ObjectReferenceStatus::null_reference:
    case ObjectReferenceStatus::resolved_local_export:
    case ObjectReferenceStatus::malformed:
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "AttachParent resolved to an unexpected reference kind",
                                          GSection));
    }
    out = std::move(edge);
    return {};
}

} // namespace

Status prove_start_scene_component(const SceneAttachmentNodeContext& start,
                                   const uasset_external_schema_context* context) {
    SceneClassProofOutcome proof = SceneClassProofOutcome::unresolved;
    const Status resolved = prove_scene_component_with_context(start, context, proof);
    if (!resolved) {
        return resolved;
    }
    if (proof == SceneClassProofOutcome::mismatch || proof == SceneClassProofOutcome::unsupported) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Start export is not a proved SceneComponent", GSection));
    }
    if (proof != SceneClassProofOutcome::proved) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Start export SceneComponent ancestry is unresolved",
                                          GSection));
    }
    return {};
}

Status traverse_scene_attachment_chain(const SceneAttachmentNodeContext& start,
                                       const uasset_external_schema_context* context,
                                       const SceneAttachmentTraversalOptions& options,
                                       std::vector<SceneAttachmentTraversalNode>& out) {
    std::vector<SceneAttachmentTraversalNode> nodes;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> visited;
    SceneAttachmentNodeContext current = start;
    visited.emplace_back(current.package_id, current.export_index);
    while (true) {
        SceneAttachmentTraversalNode item;
        item.identity = current;
        const Status read =
            read_scene_transform_node(*current.package, current.export_index, item.fields);
        if (!read) {
            return read;
        }
        const SceneTransformNode& fields = item.fields;
        SceneParentEdge& edge = item.edge;
        edge.parent_tag_state = fields.parent_state;
        edge.parent_ref = fields.parent_state == SceneFieldState::present ? fields.parent_ref : 0;
        edge.socket_state = fields.socket_state;
        edge.socket_name =
            fields.socket_state == SceneFieldState::present ? fields.socket_name : NameRef{};
        edge.socket_name_text = fields.socket_state == SceneFieldState::present
                                    ? fields.socket_name_text
                                    : std::string{};
        edge.socket_is_none =
            fields.socket_state == SceneFieldState::present && fields.socket_is_none;
        edge.child = current;
        if (fields.parent_state == SceneFieldState::present) {
            const PackageIndexClassification classified =
                classify_reference(*current.package, fields.parent_ref);
            edge.parent_ref_kind = internal_reference_kind(classified.kind);
            edge.parent_is_external = classified.kind == PackageIndexKind::imported_reference;
        }

        if (fields.parent_state != SceneFieldState::present) {
            edge.state = fields.parent_state == SceneFieldState::skipped
                             ? SceneAttachmentState::unresolved
                             : SceneAttachmentState::absent;
            edge.reason = fields.parent_state == SceneFieldState::skipped
                              ? SceneAttachmentReason::parent_tag_skipped
                              : SceneAttachmentReason::parent_absent;
            nodes.push_back(std::move(item));
            break;
        }
        if (fields.parent_ref == 0) {
            edge.state = SceneAttachmentState::explicit_null;
            edge.reason = SceneAttachmentReason::explicit_null_root;
            edge.parent_ref_kind = SceneReferenceKind::null_reference;
            nodes.push_back(std::move(item));
            break;
        }

        const Status resolved = resolve_scene_parent_target(current, fields.parent_state,
                                                            fields.parent_ref, context, edge);
        if (!resolved) {
            return resolved;
        }
        edge.socket_state = fields.socket_state;
        edge.socket_name =
            fields.socket_state == SceneFieldState::present ? fields.socket_name : NameRef{};
        edge.socket_name_text = fields.socket_state == SceneFieldState::present
                                    ? fields.socket_name_text
                                    : std::string{};
        edge.socket_is_none =
            fields.socket_state == SceneFieldState::present && fields.socket_is_none;
        const bool all_absolute = all_channels_absolute(item.fields);
        bool follow = false;
        if (options.boundary_frames != nullptr && !all_absolute &&
            edge.state == SceneAttachmentState::unresolved &&
            edge.reason == SceneAttachmentReason::import_package_unregistered) {
            const SceneTransformBoundaryFrame* matched = nullptr;
            for (const SceneTransformBoundaryFrame& frame : *options.boundary_frames) {
                if (object_paths_equal(frame.parent_object_path, edge.parent_object_path)) {
                    matched = &frame;
                    break;
                }
            }
            if (matched != nullptr) {
                edge.boundary_applied = true;
                edge.boundary = *matched;
                edge.state = SceneAttachmentState::confirmed;
                edge.reason = SceneAttachmentReason::confirmed_scene_component;
            }
        }
        const bool has_resolved_export =
            !edge.boundary_applied && edge.state == SceneAttachmentState::confirmed;
        if (has_resolved_export) {
            follow = options.follow_all_parent_edges || !all_absolute;
            if (follow && options.prove_parents_immediately) {
                SceneClassProofOutcome proof = SceneClassProofOutcome::unresolved;
                const Status proved =
                    prove_scene_component_with_context(edge.parent, context, proof);
                if (!proved) {
                    return proved;
                }
                if (proof == SceneClassProofOutcome::mismatch) {
                    edge.state = SceneAttachmentState::contradictory;
                    edge.reason = SceneAttachmentReason::ancestry_mismatch;
                    follow = false;
                } else if (proof == SceneClassProofOutcome::unresolved) {
                    edge.state = SceneAttachmentState::unresolved;
                    edge.reason = SceneAttachmentReason::ancestry_unresolved;
                    follow = false;
                } else if (proof == SceneClassProofOutcome::unsupported) {
                    edge.state = SceneAttachmentState::unresolved;
                    edge.reason = SceneAttachmentReason::ancestry_unsupported;
                    follow = false;
                } else if (edge.socket_state == SceneFieldState::skipped) {
                    edge.state = SceneAttachmentState::unresolved;
                    edge.reason = SceneAttachmentReason::socket_detail_unknown;
                    follow = false;
                } else {
                    edge.state = SceneAttachmentState::confirmed;
                    edge.reason = SceneAttachmentReason::confirmed_scene_component;
                }
            }
        }
        if (follow) {
            const std::pair<std::uint64_t, std::uint32_t> key{edge.parent.package_id,
                                                              edge.parent.export_index};
            bool seen = false;
            for (const std::pair<std::uint64_t, std::uint32_t>& prior : visited) {
                if (prior == key) {
                    seen = true;
                    break;
                }
            }
            if (seen) {
                edge.state = SceneAttachmentState::cycle;
                edge.reason = SceneAttachmentReason::cycle;
                follow = false;
            } else if (visited.size() >= GWorldMaxAttachmentChainDepth) {
                edge.state = SceneAttachmentState::limit;
                edge.reason = SceneAttachmentReason::limit;
                follow = false;
            }
        }
        if (follow) {
            const std::pair<std::uint64_t, std::uint32_t> key{edge.parent.package_id,
                                                              edge.parent.export_index};
            visited.push_back(key);
            current = edge.parent;
        }
        nodes.push_back(std::move(item));
        if (!follow) {
            break;
        }
    }
    out = std::move(nodes);
    return {};
}

Status query_scene_attachment_chain(const Package& package, const void* local_handle,
                                    std::uint32_t export_index,
                                    const uasset_external_schema_context* context,
                                    SceneAttachmentResult& out) {
    if (export_index >= package.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    SceneAttachmentNodeContext start;
    start.package = &package;
    start.handle = local_handle;
    start.package_id = 0U;
    start.export_index = export_index;
    start.package_path = local_package_path(package);

    const Status proven = prove_start_scene_component(start, context);
    if (!proven) {
        return proven;
    }

    SceneAttachmentTraversalOptions options;
    options.follow_all_parent_edges = true;
    options.prove_parents_immediately = true;
    options.boundary_frames = nullptr;
    std::vector<SceneAttachmentTraversalNode> nodes;
    const Status traversed = traverse_scene_attachment_chain(start, context, options, nodes);
    if (!traversed) {
        return traversed;
    }
    SceneAttachmentResult result;
    result.start = start;
    result.edges.reserve(nodes.size());
    for (SceneAttachmentTraversalNode& node : nodes) {
        result.edges.push_back(std::move(node.edge));
    }
    result.state = result.edges.back().state;
    result.reason = result.edges.back().reason;
    out = std::move(result);
    return {};
}

} // namespace libuasset

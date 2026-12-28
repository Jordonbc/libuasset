// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_semantics.h"

#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "package/package.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"
#include "property/typed_property_access.h"
#include "world/class_ancestry.h"
#include "world/world_partition_ofpa_references.h"
#include "world/world_partition_validation.h"
#include "world/world_scene_semantics_internal.h"
#include "world/world_semantic_constants.h"

namespace libuasset {
namespace {

using scene_semantics_detail::decode_object_ref_array;
using scene_semantics_detail::decode_object_ref_field;
using scene_semantics_detail::fail;
using scene_semantics_detail::find_strict_tag;

constexpr std::string_view GActorsField = "Actors";
constexpr std::string_view GRootComponentField = "RootComponent";

/** Checks that one local export's outer chain is structurally valid. */
Status validate_outer_chain(const Package& package, std::int32_t start_ref) {
    const ValueResult<std::string> path = resolve_object_path(package, start_ref, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    return {};
}

/** Maps an authoritative ancestry outcome onto the local class proof tristate. */
ClassProof proof_from_ancestry(const ClassAncestryResult& result) {
    switch (result.state) {
    case ClassAncestryState::confirmed_compatible:
        return ClassProof::proved;
    case ClassAncestryState::confirmed_incompatible:
        return ClassProof::mismatch;
    case ClassAncestryState::unresolved:
    case ClassAncestryState::unsupported:
        return ClassProof::unproved;
    }
    return ClassProof::unproved;
}

/** Counts stored custom-version entries matching one key. */
std::size_t count_custom_version_entries(const Package& package, const Guid& key) {
    std::size_t count = 0U;
    for (const CustomVersionEntry& entry : package.summary.custom_versions.entries()) {
        if (entry.key == key) {
            ++count;
        }
    }
    return count;
}

/** Classifies native ULevel actors evidence availability without decoding ranges. */
LevelActorNativeBlocker native_actor_blocker(const Package& package) {
    const std::size_t matches = count_custom_version_entries(package, kReleaseObjectVersionKey);
    if (matches == 0U) {
        return LevelActorNativeBlocker::release_gate_absent;
    }
    if (matches > 1U) {
        return LevelActorNativeBlocker::release_gate_conflict;
    }
    const CustomVersionContainer& versions = package.summary.custom_versions;
    const std::optional<std::int32_t> version = versions.version(kReleaseObjectVersionKey);
    if (!version.has_value()) {
        return LevelActorNativeBlocker::release_gate_invalid;
    }
    if (*version < 0) {
        return LevelActorNativeBlocker::release_gate_invalid;
    }
    if (*version < custom_version::kReleaseLevelTransArrayConvertedToTArray) {
        return LevelActorNativeBlocker::legacy_trans_array_unsupported;
    }
    return LevelActorNativeBlocker::verified_byte_range_required;
}

/** Combines two component base proof outcomes, propagating structured errors. */
ValueResult<ClassProof> export_component_base_proof(const Package& package,
                                                    std::uint32_t export_index,
                                                    const uasset_external_schema_context* context) {
    const ValueResult<ClassProof> actor_component = export_class_proof_with_context(
        package, export_index, GWorldActorComponentClassPath, context);
    const ValueResult<ClassProof> scene = export_class_proof_with_context(
        package, export_index, GWorldSceneComponentClassPath, context);
    if (!actor_component) {
        return actor_component;
    }
    if (!scene) {
        return scene;
    }
    if (*actor_component == ClassProof::proved || *scene == ClassProof::proved) {
        return ClassProof::proved;
    }
    if (*actor_component == ClassProof::mismatch && *scene == ClassProof::mismatch) {
        return ClassProof::mismatch;
    }
    return ClassProof::unproved;
}

/** Walks one validated outer chain to its nearest proved Actor or stopping result. */
ValueResult<ComponentOwnerDecode>
walk_component_outer_chain(const Package& package, std::uint32_t export_index,
                           const uasset_external_schema_context* context) {
    const std::int32_t start_ref = static_cast<std::int32_t>(export_index) + 1;
    const Status chain = validate_outer_chain(package, start_ref);
    if (!chain) {
        return std::unexpected(chain.error());
    }
    std::set<std::int32_t> visited;
    std::int32_t current = package.exports[export_index].outer_index;
    bool has_unproved_candidate = false;
    std::int32_t unproved_candidate_ref = 0;
    while (visited.size() < GWorldMaxOuterChainDepth) {
        const PackageIndexClassification classified = classify_reference(package, current);
        if (!classified.valid || !visited.insert(current).second) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Component outer chain is invalid or cyclic"));
        }
        if (classified.kind == PackageIndexKind::null_reference) {
            if (has_unproved_candidate) {
                ComponentOwnerDecode result;
                result.state = ComponentOwnerState::local_unproved;
                result.actor_ref = unproved_candidate_ref;
                return result;
            }
            return ComponentOwnerDecode{};
        }
        if (classified.kind == PackageIndexKind::imported_reference) {
            ComponentOwnerDecode result;
            result.state = ComponentOwnerState::unresolved_import;
            result.actor_ref = current;
            return result;
        }
        const std::uint32_t current_export = static_cast<std::uint32_t>(classified.resolved_index);
        const ValueResult<ClassProof> actor =
            export_class_proof_with_context(package, current_export, GWorldActorClassPath, context);
        if (!actor) {
            return std::unexpected(actor.error());
        }
        if (*actor == ClassProof::proved) {
            ComponentOwnerDecode result;
            result.state = ComponentOwnerState::local_actor;
            result.has_actor_export = true;
            result.actor_export_index = current_export;
            result.actor_ref = current;
            return result;
        }
        if (*actor == ClassProof::unproved && !has_unproved_candidate) {
            has_unproved_candidate = true;
            unproved_candidate_ref = current;
        }
        current = package.exports[current_export].outer_index;
    }
    return std::unexpected(
        fail(ErrorCategory::malformed_structure, "Component outer chain exceeds supported depth"));
}

} // namespace

ClassProof class_ref_proof(const Package& package, std::int32_t class_ref,
                           std::string_view base_path) {
    const ValueResult<ClassProof> proof =
        class_ref_proof_with_context(package, class_ref, base_path, nullptr);
    return proof ? *proof : ClassProof::unproved;
}

ClassProof export_class_proof(const Package& package, std::uint32_t export_index,
                              std::string_view base_path) {
    const ValueResult<ClassProof> proof =
        export_class_proof_with_context(package, export_index, base_path, nullptr);
    return proof ? *proof : ClassProof::unproved;
}

ValueResult<ClassProof>
class_ref_proof_with_context(const Package& package, std::int32_t class_ref,
                             std::string_view base_path,
                             const uasset_external_schema_context* context) {
    const ClassAncestryResult resolved =
        resolve_class_ancestry(package, nullptr, class_ref, base_path, context);
    if (resolved.error.category != ErrorCategory::none) {
        return std::unexpected(resolved.error);
    }
    return proof_from_ancestry(resolved);
}

ValueResult<ClassProof>
export_class_proof_with_context(const Package& package, std::uint32_t export_index,
                                std::string_view base_path,
                                const uasset_external_schema_context* context) {
    const ClassAncestryResult resolved =
        resolve_export_instance_class_ancestry(package, nullptr, export_index, base_path, context);
    if (resolved.error.category != ErrorCategory::none) {
        return std::unexpected(resolved.error);
    }
    return proof_from_ancestry(resolved);
}

PackageIndexClassification classify_reference(const Package& package, std::int32_t raw) {
    return classify_package_index_for(package, raw);
}

bool is_external_actor_package_path(std::string_view package_path) {
    const ValueResult<OfpaPackagePathClassification> classified =
        classify_ofpa_package_path(package_path);
    if (!classified) {
        return false;
    }
    return classified->kind == OfpaPackageKind::external_actors ||
           classified->kind == OfpaPackageKind::content_bundle ||
           classified->kind == OfpaPackageKind::edl;
}

ValueResult<ExportPropertyFrame> read_authoritative_property_frame(const Package& package,
                                                                   std::uint32_t export_index) {
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    PropertyStreamRange range{};
    range.offset = read->stream_offset;
    range.length = read->stream_length;
    range.export_index = export_index;
    range.class_stream = read->class_stream;
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    ExportPropertyFrame frame;
    frame.export_index = export_index;
    frame.stream_offset = read->stream_offset;
    frame.stream_length = read->stream_length;
    frame.payload = parsed->payload;
    frame.properties = parsed->stream.properties;
    return frame;
}

ValueResult<LevelActorListDecode> decode_level_reflected_actors(const Package& package,
                                                                std::uint32_t export_index) {
    return decode_level_reflected_actors_with_context(package, export_index, nullptr);
}

ValueResult<LevelActorListDecode>
decode_level_reflected_actors_with_context(const Package& package, std::uint32_t export_index,
                                           const uasset_external_schema_context* context) {
    const ValueResult<ClassProof> level =
        export_class_proof_with_context(package, export_index, GWorldLevelClassPath, context);
    if (!level) {
        return std::unexpected(level.error());
    }
    if (*level == ClassProof::unproved) {
        return std::unexpected(
            fail(ErrorCategory::schema_unresolved, "Level class ancestry is unresolved"));
    }
    if (*level != ClassProof::proved) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Export is not /Script/Engine.Level or a local subclass"));
    }
    const ValueResult<ExportPropertyFrame> frame_result =
        read_authoritative_property_frame(package, export_index);
    if (!frame_result) {
        return std::unexpected(frame_result.error());
    }
    bool found = false;
    const TaggedPropertyTag* tag = nullptr;
    std::span<const std::uint8_t> value_bytes;
    const Status located =
        find_strict_tag(*frame_result, package, GActorsField, found, tag, value_bytes);
    if (!located) {
        return std::unexpected(located.error());
    }
    LevelActorListDecode result;
    if (!found) {
        result.state = LevelActorListState::absent;
        return result;
    }
    if (tag->skipped_serialize) {
        result.state = LevelActorListState::skipped;
        return result;
    }
    const Status decoded = decode_object_ref_array(package, *tag, value_bytes, result.actor_refs);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    result.state = LevelActorListState::stored;
    return result;
}

ValueResult<LevelActorMembershipDecode>
query_level_actor_membership(const Package& package, std::uint32_t export_index,
                             const uasset_external_schema_context* context) {
    const ValueResult<LevelActorListDecode> reflected =
        decode_level_reflected_actors_with_context(package, export_index, context);
    if (!reflected) {
        return std::unexpected(reflected.error());
    }
    LevelActorMembershipDecode result;
    result.reflected = *reflected;
    result.reflected_provenance = LevelActorProvenance::reflected;
    result.native_state = LevelActorNativeState::unavailable;
    result.native_blocker = native_actor_blocker(package);
    return result;
}

ValueResult<ActorContainmentDecode> query_actor_containment(const Package& package,
                                                            std::uint32_t export_index) {
    return query_actor_containment_with_context(package, export_index, nullptr);
}

ValueResult<ActorContainmentDecode>
query_actor_containment_with_context(const Package& package, std::uint32_t export_index,
                                     const uasset_external_schema_context* context) {
    const ValueResult<ClassProof> actor =
        export_class_proof_with_context(package, export_index, GWorldActorClassPath, context);
    if (!actor) {
        return std::unexpected(actor.error());
    }
    if (*actor == ClassProof::unproved) {
        return std::unexpected(
            fail(ErrorCategory::schema_unresolved, "Actor class ancestry is unresolved"));
    }
    if (*actor != ClassProof::proved) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Export is not /Script/Engine.Actor or a local subclass"));
    }
    const std::int32_t actor_ref = static_cast<std::int32_t>(export_index) + 1;
    const Status chain = validate_outer_chain(package, actor_ref);
    if (!chain) {
        return std::unexpected(chain.error());
    }
    const std::int32_t outer_ref = package.exports[export_index].outer_index;
    ActorContainmentDecode result;
    result.outer_ref = outer_ref;
    const PackageIndexClassification outer = classify_reference(package, outer_ref);
    if (!outer.valid) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "Actor outer package index is out of range"));
    }
    if (outer.kind == PackageIndexKind::local_export) {
        result.outer_export_index = static_cast<std::uint32_t>(outer.resolved_index);
        const ValueResult<ClassProof> level = export_class_proof_with_context(
            package, result.outer_export_index, GWorldLevelClassPath, context);
        if (!level) {
            return std::unexpected(level.error());
        }
        if (*level == ClassProof::unproved) {
            return std::unexpected(
                fail(ErrorCategory::schema_unresolved, "Outer Level class ancestry is unresolved"));
        }
        if (*level == ClassProof::proved) {
            result.state = ActorContainmentState::local_level;
            result.has_local_level_outer = true;
            return result;
        }
        result.state = ActorContainmentState::other;
        return result;
    }
    if (outer.kind == PackageIndexKind::null_reference) {
        if (!package.summary.package_name.is_semantically_empty() &&
            is_external_actor_package_path(package.summary.package_name.to_utf8())) {
            result.state = ActorContainmentState::external_package;
            return result;
        }
        result.state = ActorContainmentState::other;
        return result;
    }
    result.state = ActorContainmentState::unknown;
    return result;
}

ValueResult<ComponentOwnerDecode> query_component_owner(const Package& package,
                                                        std::uint32_t export_index) {
    return query_component_owner_with_context(package, export_index, nullptr);
}

ValueResult<ComponentOwnerDecode>
query_component_owner_with_context(const Package& package, std::uint32_t export_index,
                                   const uasset_external_schema_context* context) {
    const ValueResult<ClassProof> component =
        export_component_base_proof(package, export_index, context);
    if (!component) {
        return std::unexpected(component.error());
    }
    if (*component == ClassProof::unproved) {
        return std::unexpected(
            fail(ErrorCategory::schema_unresolved, "Component class ancestry is unresolved"));
    }
    if (*component != ClassProof::proved) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Export is not /Script/Engine.ActorComponent or "
                                    "/Script/Engine.SceneComponent or a local subclass"));
    }
    return walk_component_outer_chain(package, export_index, context);
}

ValueResult<ActorRootDecode> resolve_actor_root_component(const Package& package,
                                                          std::uint32_t export_index) {
    return resolve_actor_root_component_with_context(package, export_index, nullptr);
}

ValueResult<ActorRootDecode>
resolve_actor_root_component_with_context(const Package& package, std::uint32_t export_index,
                                          const uasset_external_schema_context* context) {
    const ValueResult<ClassProof> actor =
        export_class_proof_with_context(package, export_index, GWorldActorClassPath, context);
    if (!actor) {
        return std::unexpected(actor.error());
    }
    if (*actor == ClassProof::unproved) {
        return std::unexpected(
            fail(ErrorCategory::schema_unresolved, "Actor class ancestry is unresolved"));
    }
    if (*actor != ClassProof::proved) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Export is not /Script/Engine.Actor or a local subclass"));
    }
    const ValueResult<ExportPropertyFrame> frame_result =
        read_authoritative_property_frame(package, export_index);
    if (!frame_result) {
        return std::unexpected(frame_result.error());
    }
    bool found = false;
    const TaggedPropertyTag* tag = nullptr;
    std::span<const std::uint8_t> value_bytes;
    const Status located =
        find_strict_tag(*frame_result, package, GRootComponentField, found, tag, value_bytes);
    if (!located) {
        return std::unexpected(located.error());
    }
    ActorRootDecode result;
    if (!found) {
        result.state = ActorRootState::absent;
        return result;
    }
    if (tag->skipped_serialize) {
        result.state = ActorRootState::skipped;
        return result;
    }
    std::int32_t root_ref = 0;
    const Status decoded = decode_object_ref_field(package, *tag, value_bytes, root_ref);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    result.root_ref = root_ref;
    const PackageIndexClassification classified = classify_reference(package, root_ref);
    if (classified.kind == PackageIndexKind::null_reference) {
        result.state = ActorRootState::null_reference;
        return result;
    }
    if (classified.kind == PackageIndexKind::imported_reference) {
        result.state = ActorRootState::import;
        return result;
    }
    const std::uint32_t root_export = static_cast<std::uint32_t>(classified.resolved_index);
    const ValueResult<ClassProof> scene = export_class_proof_with_context(
        package, root_export, GWorldSceneComponentClassPath, context);
    if (!scene) {
        return std::unexpected(scene.error());
    }
    if (*scene != ClassProof::proved) {
        result.state = ActorRootState::local_unproved;
        return result;
    }
    const ValueResult<ComponentOwnerDecode> owner =
        walk_component_outer_chain(package, root_export, context);
    if (!owner) {
        return std::unexpected(owner.error());
    }
    if (owner->state != ComponentOwnerState::local_actor || !owner->has_actor_export ||
        owner->actor_export_index != export_index) {
        result.state = ActorRootState::local_unproved;
        return result;
    }
    result.state = ActorRootState::confirmed;
    result.has_root_export = true;
    result.root_export_index = root_export;
    return result;
}

} // namespace libuasset

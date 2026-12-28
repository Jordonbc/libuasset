// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_semantics.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "property/typed_property_access.h"
#include "world/class_ancestry.h"
#include "world/level_property_access.h"
#include "world/world_partition_ofpa_references.h"
#include "world/world_partition_validation.h"
#include "world/world_semantic_constants.h"

namespace libuasset {
namespace {

constexpr const char* GSection = GWorldSceneSemanticsSection;
constexpr std::string_view GActorsField = "Actors";
constexpr std::string_view GRootComponentField = "RootComponent";
constexpr std::string_view GAttachParentField = "AttachParent";
constexpr std::string_view GAttachSocketNameField = "AttachSocketName";
constexpr std::string_view GRelativeLocationField = "RelativeLocation";
constexpr std::string_view GRelativeRotationField = "RelativeRotation";
constexpr std::string_view GRelativeScale3DField = "RelativeScale3D";
constexpr std::string_view GAbsoluteLocationField = "bAbsoluteLocation";
constexpr std::string_view GAbsoluteRotationField = "bAbsoluteRotation";
constexpr std::string_view GAbsoluteScaleField = "bAbsoluteScale";
constexpr std::string_view GAttachChildrenField = "AttachChildren";
constexpr std::string_view GArrayProperty = "ArrayProperty";
constexpr std::string_view GObjectProperty = "ObjectProperty";
constexpr std::string_view GBoolProperty = "BoolProperty";
constexpr std::string_view GNameProperty = "NameProperty";
constexpr std::string_view GStructProperty = "StructProperty";
constexpr std::string_view GNoneName = "None";

Error fail(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

bool allowed_tag_flags(const TaggedPropertyTag& tag) {
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize ||
        tag.has_overridable_information || tag.experimental_overridable_logic ||
        tag.has_external_objects || tag.experimental_external_objects) {
        return false;
    }
    return true;
}

/** Rejects strict tag flags and array indexing, returning the resolved name. */
ValueResult<std::string> strict_tag_name(const Package& package, const TaggedPropertyTag& tag) {
    if (tag.has_array_index || tag.array_index != 0) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Array-indexed tagged field is unsupported"));
    }
    if (!allowed_tag_flags(tag)) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Unsupported field tag flags or extensions"));
    }
    const ValueResult<std::string> name = resolve_name_ref(package, tag.name);
    if (!name) {
        return std::unexpected(name.error());
    }
    return name;
}

/** Validates a standard complete ArrayProperty<ObjectProperty> type tree. */
Status validate_object_array_type(const Package& package, const TaggedPropertyTag& tag) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GArrayProperty || type->children.size() != 1U ||
        type->children[0U].name != GObjectProperty || !type->children[0U].children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Expected standard ArrayProperty<ObjectProperty> type tree"));
    }
    // Modern complete type trees are nested under the single root node; the
    // legacy decoder exposes a flat root-and-child vector. Do not require
    // tag.type_tree.size() == 2 here.
    return {};
}

/** Validates an exact ObjectProperty type tree. */
Status validate_object_type(const Package& package, const TaggedPropertyTag& tag) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GObjectProperty || !type->children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Expected standard ObjectProperty type tree"));
    }
    return {};
}

/** Validates an exact BoolProperty or NameProperty type tree. */
Status validate_leaf_type(const Package& package, const TaggedPropertyTag& tag,
                          std::string_view expected) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != expected || !type->children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Field has an unexpected property type tree"));
    }
    return {};
}

/** Validates a StructProperty type tree for one stock CoreUObject struct family. */
Status validate_stock_struct_type(const Package& package, const TaggedPropertyTag& tag,
                                  std::span<const std::string_view> allowed_names,
                                  std::string& out_name) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GStructProperty || type->children.empty() || type->children.size() > 2U) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "StructProperty type tree is not standard"));
    }
    const PropertyTypeSpec& struct_node = type->children[0U];
    if (struct_node.name.empty() || std::find(allowed_names.begin(), allowed_names.end(),
                                              struct_node.name) == allowed_names.end()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "StructProperty has an unsupported struct identity"));
    }
    if (tag.modern) {
        if (struct_node.children.size() != 1U ||
            struct_node.children[0U].name != GWorldCoreUObjectPackagePath ||
            !struct_node.children[0U].children.empty()) {
            return std::unexpected(fail(ErrorCategory::schema_unresolved,
                                        "Modern StructProperty lacks CoreUObject stock owner"));
        }
    } else if (!tag.has_legacy_struct_name) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Legacy StructProperty lacks its struct name"));
    }
    out_name = struct_node.name;
    return {};
}

/** Decodes one exact top-level value region through the shared generic decoder. */
ValueResult<DecodedPropertyValue> decode_exact_value(const Package& package,
                                                     const TaggedPropertyTag& tag,
                                                     std::span<const std::uint8_t> value_bytes) {
    ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, value_bytes, package.limits);
    if (!decoded) {
        return decoded;
    }
    const DecodedValueNode& root = decoded->nodes.front();
    if (root.value_offset != 0U || root.value_size != value_bytes.size()) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Property value did not consume its exact serialized bytes"));
    }
    if ((root.flags & (GValueFlagSkipped | GValueFlagUnknownFlags | GValueFlagOverrideRecord)) !=
        0U) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Property value has unsupported decoding flags"));
    }
    return decoded;
}

/** Returns the root node or a malformed-property error. */
ValueResult<const DecodedValueNode*> value_root_node(const DecodedPropertyValue& value) {
    if (value.nodes.empty()) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Decoded value has no root node"));
    }
    return &value.nodes.front();
}

/** Reads one numeric child value as double, requiring a numeric leaf kind. */
ValueResult<double> numeric_child_double(const DecodedValueNode& child) {
    if (child.kind < GValueKindInt8 || child.kind > GValueKindDouble ||
        child.role != GValueRoleField ||
        (child.flags &
         (GValueFlagUnknownFlags | GValueFlagOverrideRecord | GValueFlagBinaryOrNative)) != 0U ||
        child.first_child != GValueNoIndex) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Struct axis is not a numeric scalar field"));
    }
    DecodedPropertyValue single;
    single.nodes.push_back(child);
    double number = 0.0;
    const Status status = value_number(single, number);
    if (!status) {
        return std::unexpected(status.error());
    }
    return number;
}

/** Decodes exact named numeric axes of a stock vector/rotator/quaternion struct. */
Status decode_struct_axes(const DecodedPropertyValue& value, const std::string& expected_struct,
                          std::span<const std::string_view> expected_axes, double out[4]) {
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(value);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindStruct || root.child_count != expected_axes.size()) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Struct value has an unexpected child axis count"));
    }
    if (!node_text(value, root.name_text).empty() &&
        !package_ascii_name_equal(node_text(value, root.name_text), expected_struct)) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Struct value name does not match its type identity"));
    }
    bool seen[4] = {false, false, false, false};
    return for_each_child(value, root, [&](std::uint32_t, const DecodedValueNode& child) -> Status {
        const std::string label = node_text(value, child.property_name_text);
        std::size_t axis = expected_axes.size();
        for (std::size_t index = 0U; index < expected_axes.size(); ++index) {
            if (label == expected_axes[index]) {
                axis = index;
                break;
            }
        }
        if (axis == expected_axes.size() || seen[axis]) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Struct value has an unexpected or duplicate axis"));
        }
        const ValueResult<double> number = numeric_child_double(child);
        if (!number) {
            return std::unexpected(number.error());
        }
        seen[axis] = true;
        out[axis] = *number;
        return {};
    });
}

/** Reads one strict top-level tag by exact resolved name. */
Status find_strict_tag(const ExportPropertyFrame& frame, const Package& package,
                       std::string_view wanted, bool& found, const TaggedPropertyTag*& tag,
                       std::span<const std::uint8_t>& value_bytes) {
    found = false;
    tag = nullptr;
    value_bytes = {};
    for (const TaggedPropertyTag& candidate : frame.properties) {
        if (candidate.terminator) {
            break;
        }
        const ValueResult<std::string> name = strict_tag_name(package, candidate);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (*name != wanted) {
            continue;
        }
        if (found) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate top-level tagged field identity"));
        }
        found = true;
        tag = &candidate;
        if (candidate.skipped_serialize) {
            continue;
        }
        if (candidate.root_type_name == GBoolProperty) {
            // Tagged BoolProperty stores its value in the tag itself and legally
            // has no value bytes; keep the empty value slice for the generic decoder.
            value_bytes = {};
            continue;
        }
        if (!candidate.has_value_bytes) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Tagged field has no serialized value bytes"));
        }
        const std::uint64_t offset = frame.stream_offset + candidate.value_offset;
        if (offset > frame.payload.size() ||
            candidate.value_size > frame.payload.size() - static_cast<std::size_t>(offset)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Tagged field value exceeds its export payload"));
        }
        value_bytes = frame.payload.subspan(static_cast<std::size_t>(offset),
                                            static_cast<std::size_t>(candidate.value_size));
    }
    return {};
}

/** Decodes an ArrayProperty<ObjectProperty> into validated raw package indices. */
Status decode_object_ref_array(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes,
                               std::vector<std::int32_t>& out) {
    const Status type = validate_object_array_type(package, tag);
    if (!type) {
        return type;
    }
    const ValueResult<DecodedPropertyValue> decoded = decode_exact_value(package, tag, value_bytes);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindArray || root.element_count != root.child_count) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Object reference array node is not a standard Array"));
    }
    out.clear();
    return for_each_child(
        *decoded, root, [&](std::uint32_t, const DecodedValueNode& child) -> Status {
            if (child.role != GValueRoleElement || child.kind != GValueKindObjectRef ||
                !child.has_package_index) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Array element is not an ObjectProperty reference"));
            }
            if (!classify_reference(package, child.package_index).valid) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Object reference package index is out of range"));
            }
            out.push_back(child.package_index);
            return {};
        });
}

/** Reads one strict top-level ObjectProperty value and classifies its reference. */
Status decode_object_ref_field(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes, std::int32_t& out_ref) {
    const Status type = validate_object_type(package, tag);
    if (!type) {
        return type;
    }
    const ValueResult<DecodedPropertyValue> decoded = decode_exact_value(package, tag, value_bytes);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindObjectRef || !root.has_package_index) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "ObjectProperty field did not decode an object reference"));
    }
    if (!classify_reference(package, root.package_index).valid) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Object reference package index is out of range"));
    }
    out_ref = root.package_index;
    return {};
}

/** Checks that one local export's outer chain is structurally valid. */
Status validate_outer_chain(const Package& package, std::int32_t start_ref) {
    const ValueResult<std::string> path = resolve_object_path(package, start_ref, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    return {};
}

} // namespace

namespace {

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
    return classify_package_index(raw, static_cast<std::int32_t>(package.exports.entries().size()),
                                  static_cast<std::int32_t>(package.imports.entries().size()));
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
    const std::int32_t outer_ref = package.exports.entries()[export_index].outer_index;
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

namespace {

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
    std::int32_t current = package.exports.entries()[export_index].outer_index;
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
        current = package.exports.entries()[current_export].outer_index;
    }
    return std::unexpected(
        fail(ErrorCategory::malformed_structure, "Component outer chain exceeds supported depth"));
}

} // namespace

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

ValueResult<SceneComponentFieldsDecode> decode_scene_component_fields(const Package& package,
                                                                      std::uint32_t export_index) {
    const ValueResult<ExportPropertyFrame> frame_result =
        read_authoritative_property_frame(package, export_index);
    if (!frame_result) {
        return std::unexpected(frame_result.error());
    }
    const ExportPropertyFrame& frame = *frame_result;
    SceneComponentFieldsDecode result;

    struct FieldSpec {
        std::string_view name;
        SceneFieldState SceneComponentFieldsDecode::* state;
    };
    static constexpr FieldSpec GFields[] = {
        {GAttachParentField, &SceneComponentFieldsDecode::attach_parent_state},
        {GAttachSocketNameField, &SceneComponentFieldsDecode::attach_socket_name_state},
        {GRelativeLocationField, &SceneComponentFieldsDecode::relative_location_state},
        {GRelativeRotationField, &SceneComponentFieldsDecode::relative_rotation_state},
        {GRelativeScale3DField, &SceneComponentFieldsDecode::relative_scale3d_state},
        {GAbsoluteLocationField, &SceneComponentFieldsDecode::absolute_location_state},
        {GAbsoluteRotationField, &SceneComponentFieldsDecode::absolute_rotation_state},
        {GAbsoluteScaleField, &SceneComponentFieldsDecode::absolute_scale_state},
        {GAttachChildrenField, &SceneComponentFieldsDecode::attach_children_state}};

    struct FieldRead {
        bool found = false;
        bool skipped = false;
        const TaggedPropertyTag* tag = nullptr;
        std::span<const std::uint8_t> value_bytes;
        SceneFieldState state = SceneFieldState::absent;
    };
    std::array<FieldRead, std::size(GFields)> reads{};
    for (std::size_t index = 0U; index < std::size(GFields); ++index) {
        FieldRead& read = reads[index];
        const Status located = find_strict_tag(frame, package, GFields[index].name, read.found,
                                               read.tag, read.value_bytes);
        if (!located) {
            return std::unexpected(located.error());
        }
        if (!read.found) {
            read.state = SceneFieldState::absent;
        } else if (read.tag->skipped_serialize) {
            read.state = SceneFieldState::skipped;
        } else {
            read.state = SceneFieldState::present;
        }
        result.*GFields[index].state = read.state;
    }
    constexpr std::size_t KAttachParent = 0U;
    constexpr std::size_t KAttachSocket = 1U;
    constexpr std::size_t KRelativeLocation = 2U;
    constexpr std::size_t KRelativeRotation = 3U;
    constexpr std::size_t KRelativeScale3D = 4U;
    constexpr std::size_t KAbsoluteLocation = 5U;
    constexpr std::size_t KAbsoluteRotation = 6U;
    constexpr std::size_t KAbsoluteScale = 7U;
    constexpr std::size_t KAttachChildren = 8U;

    if (reads[KAttachParent].state == SceneFieldState::present) {
        std::int32_t ref = 0;
        const Status decoded = decode_object_ref_field(package, *reads[KAttachParent].tag,
                                                       reads[KAttachParent].value_bytes, ref);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.attach_parent_ref = ref;
        result.has_attach_parent_ref = true;
    }
    if (reads[KAttachSocket].state == SceneFieldState::present) {
        const TaggedPropertyTag& tag = *reads[KAttachSocket].tag;
        const Status type = validate_leaf_type(package, tag, GNameProperty);
        if (!type) {
            return std::unexpected(type.error());
        }
        const ValueResult<DecodedPropertyValue> decoded =
            decode_exact_value(package, tag, reads[KAttachSocket].value_bytes);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
        if (!root_result) {
            return std::unexpected(root_result.error());
        }
        const DecodedValueNode& root = **root_result;
        if (root.kind != GValueKindName || !root.has_name_ref) {
            return std::unexpected(
                fail(ErrorCategory::malformed_property, "AttachSocketName is not a stored FName"));
        }
        const ValueResult<std::string> text = resolve_name_ref(package, root.name_ref);
        if (!text) {
            return std::unexpected(text.error());
        }
        result.attach_socket_name.index = root.name_ref.index;
        result.attach_socket_name.number = root.name_ref.number;
        result.is_socket_name_none =
            root.name_ref.number == 0 && package.names.is_none(root.name_ref) && *text == GNoneName;
    }
    static constexpr std::string_view GVectorNames[] = {"Vector",    "FVector",  "Vector3d",
                                                        "FVector3d", "Vector3f", "FVector3f"};
    static constexpr std::string_view GVectorAxes[] = {"X", "Y", "Z"};
    static constexpr std::string_view GRotatorNames[] = {"Rotator",    "FRotator",  "Rotator3d",
                                                         "FRotator3d", "Rotator3f", "FRotator3f"};
    static constexpr std::string_view GRotatorAxes[] = {"Pitch", "Yaw", "Roll"};
    static constexpr std::string_view GQuatNames[] = {"Quat",    "FQuat",  "Quat4d",
                                                      "FQuat4d", "Quat4f", "FQuat4f"};
    static constexpr std::string_view GQuatAxes[] = {"X", "Y", "Z", "W"};

    auto decode_vector = [&](const FieldRead& read, double out[3], bool& decoded_flag) -> Status {
        std::string struct_name;
        const Status type =
            validate_stock_struct_type(package, *read.tag, GVectorNames, struct_name);
        if (!type) {
            return type;
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, *read.tag, read.value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        double axes[4] = {};
        const Status status = decode_struct_axes(*value, struct_name, GVectorAxes, axes);
        if (!status) {
            return status;
        }
        out[0] = axes[0];
        out[1] = axes[1];
        out[2] = axes[2];
        decoded_flag = true;
        return {};
    };
    if (reads[KRelativeLocation].state == SceneFieldState::present) {
        const Status status = decode_vector(reads[KRelativeLocation], result.relative_location,
                                            result.relative_location_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KRelativeScale3D].state == SceneFieldState::present) {
        const Status status = decode_vector(reads[KRelativeScale3D], result.relative_scale3d,
                                            result.relative_scale3d_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KRelativeRotation].state == SceneFieldState::present) {
        const TaggedPropertyTag& tag = *reads[KRelativeRotation].tag;
        const ValueResult<PropertyTypeSpec> type_spec =
            value_detail::build_property_type_spec(package, tag);
        if (!type_spec) {
            return std::unexpected(type_spec.error());
        }
        if (type_spec->name != GStructProperty || type_spec->children.empty()) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "RelativeRotation is not a StructProperty"));
        }
        const std::string& candidate = type_spec->children.front().name;
        const bool rotator = std::find(std::begin(GRotatorNames), std::end(GRotatorNames),
                                       candidate) != std::end(GRotatorNames);
        std::string struct_name;
        const Status type =
            validate_stock_struct_type(package, tag,
                                       rotator ? std::span<const std::string_view>(GRotatorNames)
                                               : std::span<const std::string_view>(GQuatNames),
                                       struct_name);
        if (!type) {
            return std::unexpected(type.error());
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, tag, reads[KRelativeRotation].value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        const std::span<const std::string_view> axes =
            rotator ? std::span<const std::string_view>(GRotatorAxes)
                    : std::span<const std::string_view>(GQuatAxes);
        const Status status =
            decode_struct_axes(*value, struct_name, axes, result.relative_rotation);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.rotation_representation = rotator ? SceneRotationRepresentation::rotator
                                                 : SceneRotationRepresentation::quaternion;
        result.relative_rotation_decoded = true;
    }
    auto decode_bool = [&](const FieldRead& read, bool& out_value, bool& decoded_flag) -> Status {
        const Status type = validate_leaf_type(package, *read.tag, GBoolProperty);
        if (!type) {
            return type;
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, *read.tag, read.value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        const ValueResult<const DecodedValueNode*> root_result = value_root_node(*value);
        if (!root_result) {
            return std::unexpected(root_result.error());
        }
        if ((*root_result)->kind != GValueKindBool) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "BoolProperty field did not decode a boolean"));
        }
        out_value = (*root_result)->boolean != 0U;
        decoded_flag = true;
        return {};
    };
    if (reads[KAbsoluteLocation].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteLocation], result.absolute_location_value,
                                          result.absolute_location_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAbsoluteRotation].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteRotation], result.absolute_rotation_value,
                                          result.absolute_rotation_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAbsoluteScale].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteScale], result.absolute_scale_value,
                                          result.absolute_scale_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAttachChildren].state == SceneFieldState::present) {
        const Status status =
            decode_object_ref_array(package, *reads[KAttachChildren].tag,
                                    reads[KAttachChildren].value_bytes, result.attach_children);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.attach_children_decoded = true;
    }
    return result;
}

} // namespace libuasset

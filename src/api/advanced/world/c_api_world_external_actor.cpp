// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_class_ancestry.h>
#include <libuasset/advanced/world/world_external_actor.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/world/world_partition_validation_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "world/class_ancestry.h"
#include "world/world_external_actor_package.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_versions.h"
#include "world/world_semantic_constants.h"

struct uasset_external_actor_inspection {
    uasset_external_actor_inspection_info info{};
    std::vector<libuasset::ExternalActorCandidate> candidates;
    std::string package_name;
    std::string actor_object_path;
    std::string actor_object_name;
    std::string ancestry_class_path;
    std::string metadata_class_text;
    std::string descriptor_base_class;
    std::string descriptor_native_class;
    std::string actor_label;
    uasset_wp_actor_descriptor* descriptor = nullptr;
    uasset_actor_fields* actor_fields = nullptr;

    ~uasset_external_actor_inspection() {
        uasset_wp_actor_descriptor_release(descriptor);
        uasset_actor_fields_release(actor_fields);
    }
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::to_public_world_partition_versions;
using libuasset::c_api_detail::translate_world_partition_versions;

constexpr const char* GSection = libuasset::GWorldExternalActorSection;

/** Accepts zero or any size at least the current fixed struct size. */
bool accept_struct_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

/** Rejects two or more non-NULL string destinations that alias each other. */
bool output_destinations_alias(std::initializer_list<uasset_string*> outputs) noexcept {
    std::size_t index = 0U;
    for (uasset_string* candidate : outputs) {
        std::size_t prior = 0U;
        for (uasset_string* existing : outputs) {
            if (prior == index) {
                break;
            }
            if (candidate != nullptr && existing == candidate) {
                return true;
            }
            ++prior;
        }
        ++index;
    }
    return false;
}

/** Translates one private package state explicitly to the public ABI value. */
std::uint32_t to_public_package_state(libuasset::ExternalActorPackageState state) noexcept {
    switch (state) {
    case libuasset::ExternalActorPackageState::unresolved:
        return UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED;
    case libuasset::ExternalActorPackageState::external_actor_package:
        return UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE;
    case libuasset::ExternalActorPackageState::external_object_package:
        return UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_OBJECT_PACKAGE;
    case libuasset::ExternalActorPackageState::not_external_package:
        return UASSET_EXTERNAL_ACTOR_PACKAGE_NOT_EXTERNAL_PACKAGE;
    case libuasset::ExternalActorPackageState::contradictory:
        return UASSET_EXTERNAL_ACTOR_PACKAGE_CONTRADICTORY;
    }
    return UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED;
}

/** Translates one private descriptor state explicitly to the public ABI value. */
std::uint32_t to_public_descriptor_state(libuasset::ExternalActorDescriptorState state) noexcept {
    switch (state) {
    case libuasset::ExternalActorDescriptorState::absent:
        return UASSET_EXTERNAL_ACTOR_DESCRIPTOR_ABSENT;
    case libuasset::ExternalActorDescriptorState::unavailable:
        return UASSET_EXTERNAL_ACTOR_DESCRIPTOR_UNAVAILABLE;
    case libuasset::ExternalActorDescriptorState::malformed:
        return UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED;
    case libuasset::ExternalActorDescriptorState::decoded:
        return UASSET_EXTERNAL_ACTOR_DESCRIPTOR_DECODED;
    }
    return UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED;
}

/** Translates private descriptor blocker flags explicitly to the public bitmask. */
std::uint32_t
to_public_descriptor_blockers(libuasset::ExternalActorDescriptorBlocker blockers) noexcept {
    std::uint32_t result = UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_NONE;
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::missing_tags)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_TAGS;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::unpaired_tags)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNPAIRED_TAGS;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::duplicate_tags)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DUPLICATE_TAGS;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::malformed_metadata)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::missing_gates)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_GATES;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::unsupported_gates)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNSUPPORTED_GATES;
    }
    if (libuasset::has_descriptor_blocker(
            blockers, libuasset::ExternalActorDescriptorBlocker::decode_failure)) {
        result |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DESCRIPTOR_DECODE_FAILURE;
    }
    return result;
}

/** Translates one private ancestry state explicitly to the public ABI value. */
std::uint32_t to_public_ancestry_state(libuasset::ClassAncestryState state) noexcept {
    switch (state) {
    case libuasset::ClassAncestryState::confirmed_compatible:
        return UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE;
    case libuasset::ClassAncestryState::confirmed_incompatible:
        return UASSET_CLASS_ANCESTRY_CONFIRMED_INCOMPATIBLE;
    case libuasset::ClassAncestryState::unresolved:
        return UASSET_CLASS_ANCESTRY_UNRESOLVED;
    case libuasset::ClassAncestryState::unsupported:
        return UASSET_CLASS_ANCESTRY_UNSUPPORTED;
    }
    return UASSET_CLASS_ANCESTRY_UNRESOLVED;
}

/** Translates one private ancestry reason explicitly to the public ABI value. */
std::uint32_t to_public_ancestry_reason(libuasset::ClassAncestryReason reason) noexcept {
    switch (reason) {
    case libuasset::ClassAncestryReason::none:
        return UASSET_CLASS_ANCESTRY_REASON_NONE;
    case libuasset::ClassAncestryReason::base_match:
        return UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH;
    case libuasset::ClassAncestryReason::chain_root:
        return UASSET_CLASS_ANCESTRY_REASON_CHAIN_ROOT;
    case libuasset::ClassAncestryReason::import_package_unregistered:
        return UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED;
    case libuasset::ClassAncestryReason::import_export_missing:
        return UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_MISSING;
    case libuasset::ClassAncestryReason::import_export_ambiguous:
        return UASSET_CLASS_ANCESTRY_REASON_IMPORT_EXPORT_AMBIGUOUS;
    case libuasset::ClassAncestryReason::import_chain_malformed:
        return UASSET_CLASS_ANCESTRY_REASON_IMPORT_CHAIN_MALFORMED;
    case libuasset::ClassAncestryReason::cycle:
        return UASSET_CLASS_ANCESTRY_REASON_CYCLE;
    case libuasset::ClassAncestryReason::depth_limit:
        return UASSET_CLASS_ANCESTRY_REASON_DEPTH_LIMIT;
    case libuasset::ClassAncestryReason::super_relation_contradiction:
        return UASSET_CLASS_ANCESTRY_REASON_SUPER_RELATION_CONTRADICTION;
    case libuasset::ClassAncestryReason::not_a_class:
        return UASSET_CLASS_ANCESTRY_REASON_NOT_A_CLASS;
    case libuasset::ClassAncestryReason::malformed_reference:
        return UASSET_CLASS_ANCESTRY_REASON_MALFORMED_REFERENCE;
    case libuasset::ClassAncestryReason::malformed_payload:
        return UASSET_CLASS_ANCESTRY_REASON_MALFORMED_PAYLOAD;
    case libuasset::ClassAncestryReason::unsupported_layout:
        return UASSET_CLASS_ANCESTRY_REASON_UNSUPPORTED_LAYOUT;
    case libuasset::ClassAncestryReason::other:
        return UASSET_CLASS_ANCESTRY_REASON_OTHER;
    }
    return UASSET_CLASS_ANCESTRY_REASON_NONE;
}

/** Resolves one public FName reference into UTF-8 text. */
libuasset::Status resolve_public_name(const libuasset::Package& package, uasset_name_ref name,
                                      std::string& out) {
    const libuasset::ValueResult<std::string> resolved =
        libuasset::resolve_name_ref(package, libuasset::NameRef{name.index, name.number});
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    out = *resolved;
    return {};
}

/** Resolves one descriptor FName or FTopLevelAssetPath into canonical path text. */
libuasset::Status resolve_descriptor_asset_path(const libuasset::Package& package,
                                                const uasset_wp_asset_path_ref& ref,
                                                std::string& out) {
    std::string asset;
    const libuasset::Status asset_status = resolve_public_name(package, ref.asset_name, asset);
    if (!asset_status) {
        return asset_status;
    }
    if (asset.empty()) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                                     "Descriptor class asset path is empty",
                                                     GSection));
    }
    out.clear();
    if (ref.has_package_name == 0U) {
        out = asset;
        return {};
    }
    std::string package_text;
    const libuasset::Status package_status =
        resolve_public_name(package, ref.package_name, package_text);
    if (!package_status) {
        return package_status;
    }
    if (package_text.empty()) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                                     "Descriptor class package path is empty",
                                                     GSection));
    }
    out = package_text;
    out.push_back('.');
    out += asset;
    return {};
}

/** Computes structured agreement between reflected and descriptor GUID evidence. */
std::uint32_t guid_agreement(bool reflected_present, const std::uint32_t reflected_words[4],
                             bool descriptor_present,
                             const std::uint32_t descriptor_words[4]) noexcept {
    if (!reflected_present && !descriptor_present) {
        return UASSET_EXTERNAL_ACTOR_GUID_ABSENT;
    }
    if (reflected_present && !descriptor_present) {
        return UASSET_EXTERNAL_ACTOR_GUID_REFLECTED_ONLY;
    }
    if (!reflected_present && descriptor_present) {
        return UASSET_EXTERNAL_ACTOR_GUID_DESCRIPTOR_ONLY;
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        if (reflected_words[index] != descriptor_words[index]) {
            return UASSET_EXTERNAL_ACTOR_GUID_CONFLICT;
        }
    }
    return UASSET_EXTERNAL_ACTOR_GUID_BOTH_AGREE;
}

/** Reports whether two present same-role class values conflict. */
bool same_role_class_conflict(bool left_present, const std::string& left, bool right_present,
                              const std::string& right) noexcept {
    if (!left_present || !right_present) {
        return false;
    }
    return !libuasset::package_ascii_name_equal(left, right);
}

/** Returns true when authoritative instance ancestry proves incompatibility. */
bool authoritative_class_conflict(const libuasset::Package& package, const void* local_handle,
                                  std::uint32_t actor_export_index, bool target_present,
                                  const std::string& target_class_path,
                                  const uasset_external_schema_context* context) {
    if (!target_present || target_class_path.empty() || actor_export_index == UINT32_MAX) {
        return false;
    }
    const libuasset::ClassAncestryResult result = libuasset::resolve_export_instance_class_ancestry(
        package, local_handle, actor_export_index, target_class_path, context);
    if (result.error.category != libuasset::ErrorCategory::none) {
        return false;
    }
    return result.state == libuasset::ClassAncestryState::confirmed_incompatible;
}

/** Allocates one optional string output slot when requested. */
uasset_status stage_string(const std::string& source, uasset_string* output,
                           OwnedUassetString& slot, uasset_error* error) {
    if (output == nullptr) {
        return UASSET_OK;
    }
    return make_uasset_string(source, slot.out(), error);
}

/** Commits a staged slot only when the caller requested that output. */
void commit_string(uasset_string* output, OwnedUassetString& slot) noexcept {
    if (output != nullptr) {
        *output = slot.release();
    }
}

/** Translates and validates explicit caller descriptor gate versions. */
libuasset::Status translate_explicit_versions(const uasset_world_partition_versions& versions,
                                              libuasset::WorldPartitionVersions& out) {
    if (!accept_struct_size(versions.struct_size, sizeof(uasset_world_partition_versions))) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                     "Versions struct_size is too small",
                                                     GSection));
    }
    out = translate_world_partition_versions(versions);
    return libuasset::validate_world_partition_gate_versions(out, true);
}

/** Fills package-level fixed info and stored identity/model strings. */
void fill_inspection_info(const libuasset::ExternalActorPackageInspection& inspected,
                          uasset_external_actor_inspection& handle) {
    handle.info.struct_size = static_cast<std::uint32_t>(sizeof(handle.info));
    handle.info.package_state = to_public_package_state(inspected.package_state);
    handle.info.path_kind = static_cast<std::uint32_t>(inspected.path_kind);
    handle.info.path_scheme = inspected.path_scheme;
    handle.info.has_path_scheme = inspected.has_path_scheme ? 1U : 0U;
    handle.info.export_count = inspected.export_count;
    handle.info.proved_actor_count = inspected.proved_actor_count;
    handle.info.proved_non_actor_count = inspected.proved_non_actor_count;
    handle.info.unresolved_candidate_count = inspected.unresolved_candidate_count;
    handle.info.unsupported_candidate_count = inspected.unsupported_candidate_count;
    handle.info.unique_actor_export_index = inspected.unique_actor_export_index;
    handle.info.level_association = UASSET_EXTERNAL_ACTOR_LEVEL_ASSOCIATION_NOT_STORED;
    handle.info.descriptor_state = to_public_descriptor_state(inspected.descriptor_state);
    handle.info.descriptor_blockers = to_public_descriptor_blockers(inspected.descriptor_blockers);
    handle.info.has_actor_identity = inspected.has_actor_identity ? 1U : 0U;
    handle.info.has_ancestry_class_path = inspected.ancestry_class_path.empty() ? 0U : 1U;
    handle.info.has_metadata_class_text = inspected.has_metadata_class_text ? 1U : 0U;
    handle.package_name = inspected.package_name;
    handle.actor_object_path = inspected.actor_object_path;
    handle.actor_object_name = inspected.actor_object_name;
    handle.ancestry_class_path = inspected.ancestry_class_path;
    handle.metadata_class_text = inspected.metadata_class_text;
    handle.candidates = inspected.unresolved_candidates;
}

/** Decodes reflected actor fields and propagates malformed stored data errors. */
uasset_status apply_reflected_fields(const uasset_package* package,
                                     const libuasset::ExternalActorPackageInspection& inspected,
                                     uasset_external_actor_inspection& handle,
                                     uasset_actor_fields_info& out_fields_info,
                                     bool& out_has_fields_info, uasset_error* error) {
    out_has_fields_info = false;
    if (inspected.unique_actor_export_index == libuasset::GWorldNoExport) {
        return UASSET_OK;
    }
    uasset_actor_fields* fields = nullptr;
    const uasset_status fields_status = uasset_package_decode_actor_fields(
        package, inspected.unique_actor_export_index, &fields, error);
    if (fields_status != UASSET_OK) {
        uasset_actor_fields_release(fields);
        return fields_status;
    }
    if (fields == nullptr) {
        return tagged_error(error, UASSET_ERROR_INTERNAL,
                            "Actor field decoding returned no handle");
    }
    uasset_actor_fields_info decoded_fields{};
    const uasset_status info_status = uasset_actor_fields_get_info(fields, &decoded_fields, error);
    if (info_status != UASSET_OK) {
        uasset_actor_fields_release(fields);
        return info_status;
    }
    handle.actor_fields = fields;
    out_fields_info = decoded_fields;
    out_has_fields_info = true;
    handle.info.has_reflected_actor_fields = 1U;
    handle.info.has_reflected_actor_guid = decoded_fields.has_actor_guid;
    handle.info.has_reflected_content_bundle_guid = decoded_fields.has_content_bundle_guid;
    for (std::size_t index = 0U; index < 4U; ++index) {
        handle.info.reflected_actor_guid_words[index] = decoded_fields.actor_guid_words[index];
        handle.info.reflected_content_bundle_guid_words[index] =
            decoded_fields.content_bundle_guid_words[index];
    }
    return UASSET_OK;
}

/** Marks the decoded descriptor as malformed and releases the borrowed handle. */
void mark_descriptor_malformed(uasset_external_actor_inspection& handle) {
    uasset_wp_actor_descriptor_release(handle.descriptor);
    handle.descriptor = nullptr;
    handle.info.descriptor_state = UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED;
    handle.info.descriptor_blockers |= UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA;
    handle.info.has_descriptor_guid = 0U;
    handle.info.has_descriptor_content_bundle_guid = 0U;
    handle.info.descriptor_content_bundle_guid_derived = 0U;
    handle.info.has_descriptor_base_class = 0U;
    handle.info.has_descriptor_native_class = 0U;
    handle.info.has_actor_label = 0U;
    handle.descriptor_base_class.clear();
    handle.descriptor_native_class.clear();
    handle.actor_label.clear();
}

/** Applies decoded descriptor evidence, mapping field resolution failures to MALFORMED. */
void apply_descriptor_evidence(const uasset_package* package,
                               const libuasset::ExternalActorPackageInspection& inspected,
                               uasset_external_actor_inspection& handle,
                               uasset_wp_actor_descriptor_info& out_descriptor_info,
                               bool& out_has_descriptor_info) {
    out_has_descriptor_info = false;
    if (!inspected.descriptor_decode_pending) {
        return;
    }
    const uasset_world_partition_versions public_versions =
        to_public_world_partition_versions(inspected.descriptor_versions);
    const std::uint8_t* payload =
        inspected.descriptor_payload.empty() ? nullptr : inspected.descriptor_payload.data();
    uasset_wp_actor_descriptor* descriptor = nullptr;
    std::size_t consumed = 0U;
    const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
        package, payload, inspected.descriptor_payload.size(), &public_versions, &descriptor,
        &consumed, nullptr);
    if (status != UASSET_OK || descriptor == nullptr) {
        uasset_wp_actor_descriptor_release(descriptor);
        handle.info.descriptor_state = UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED;
        handle.info.descriptor_blockers |=
            UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DESCRIPTOR_DECODE_FAILURE;
        return;
    }
    uasset_wp_actor_descriptor_info descriptor_info{};
    if (uasset_wp_actor_descriptor_get_info(descriptor, &descriptor_info, nullptr) != UASSET_OK) {
        uasset_wp_actor_descriptor_release(descriptor);
        handle.info.descriptor_state = UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED;
        handle.info.descriptor_blockers |=
            UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DESCRIPTOR_DECODE_FAILURE;
        return;
    }
    handle.descriptor = descriptor;
    handle.info.descriptor_state = UASSET_EXTERNAL_ACTOR_DESCRIPTOR_DECODED;
    const libuasset::Package& internal_package = package->package;
    if (descriptor_info.has_base_class != 0U &&
        (!resolve_descriptor_asset_path(internal_package, descriptor_info.base_class,
                                        handle.descriptor_base_class)
              .has_value())) {
        mark_descriptor_malformed(handle);
        return;
    }
    if (descriptor_info.has_native_class != 0U &&
        (!resolve_descriptor_asset_path(internal_package, descriptor_info.native_class,
                                        handle.descriptor_native_class)
              .has_value())) {
        mark_descriptor_malformed(handle);
        return;
    }
    if (descriptor_info.has_actor_label != 0U &&
        (!resolve_public_name(internal_package, descriptor_info.actor_label, handle.actor_label)
              .has_value())) {
        mark_descriptor_malformed(handle);
        return;
    }
    handle.info.has_descriptor_base_class = descriptor_info.has_base_class;
    handle.info.has_descriptor_native_class = descriptor_info.has_native_class;
    handle.info.has_actor_label = descriptor_info.has_actor_label;
    handle.info.has_descriptor_guid = descriptor_info.has_guid;
    handle.info.has_descriptor_content_bundle_guid = descriptor_info.has_content_bundle_guid;
    handle.info.descriptor_content_bundle_guid_derived =
        descriptor_info.content_bundle_guid_derived;
    out_descriptor_info = descriptor_info;
    out_has_descriptor_info = true;
}

/** Applies role-aware class evidence conflict flags without raw cross-role comparison. */
void apply_class_evidence(const uasset_package* package,
                          const uasset_external_schema_context* context,
                          const libuasset::ExternalActorPackageInspection& inspected,
                          uasset_external_actor_inspection& handle, bool has_descriptor_info,
                          const uasset_wp_actor_descriptor_info& descriptor_info) {
    const std::uint32_t actor_export_index = inspected.unique_actor_export_index;
    const bool ancestry_present = handle.info.has_ancestry_class_path != 0U;
    const bool metadata_present = handle.info.has_metadata_class_text != 0U;
    const bool base_present = has_descriptor_info && descriptor_info.has_base_class != 0U &&
                              !handle.descriptor_base_class.empty();
    const bool native_present = has_descriptor_info && descriptor_info.has_native_class != 0U &&
                                !handle.descriptor_native_class.empty();
    const bool can_check_ancestry = ancestry_present && actor_export_index != UINT32_MAX;
    handle.info.ancestry_class_conflicts_metadata_class =
        can_check_ancestry &&
                authoritative_class_conflict(package->package, package, actor_export_index,
                                             metadata_present, handle.metadata_class_text, context)
            ? 1U
            : 0U;
    handle.info.ancestry_class_conflicts_descriptor_base_class =
        can_check_ancestry &&
                authoritative_class_conflict(package->package, package, actor_export_index,
                                             base_present, handle.descriptor_base_class, context)
            ? 1U
            : 0U;
    handle.info.ancestry_class_conflicts_descriptor_native_class =
        can_check_ancestry && authoritative_class_conflict(package->package, package,
                                                           actor_export_index, native_present,
                                                           handle.descriptor_native_class, context)
            ? 1U
            : 0U;
    handle.info.metadata_class_conflicts_descriptor_native_class =
        same_role_class_conflict(metadata_present, handle.metadata_class_text, native_present,
                                 handle.descriptor_native_class)
            ? 1U
            : 0U;
}

/** Applies GUID agreement evidence from reflected fields and descriptor facts. */
void apply_guid_evidence(uasset_external_actor_inspection& handle, bool has_fields_info,
                         const uasset_actor_fields_info& fields_info, bool has_descriptor_info,
                         const uasset_wp_actor_descriptor_info& descriptor_info) {
    std::uint32_t descriptor_guid_words[4] = {0U, 0U, 0U, 0U};
    std::uint32_t descriptor_content_words[4] = {0U, 0U, 0U, 0U};
    bool descriptor_guid_present = false;
    bool descriptor_content_present = false;
    if (has_descriptor_info) {
        descriptor_guid_present = descriptor_info.has_guid != 0U;
        descriptor_content_present = descriptor_info.has_content_bundle_guid != 0U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            descriptor_guid_words[index] = descriptor_info.guid_words[index];
            descriptor_content_words[index] = descriptor_info.content_bundle_guid_words[index];
        }
    }
    handle.info.actor_guid_agreement = guid_agreement(
        has_fields_info && fields_info.has_actor_guid != 0U, handle.info.reflected_actor_guid_words,
        descriptor_guid_present, descriptor_guid_words);
    handle.info.content_bundle_guid_agreement =
        guid_agreement(has_fields_info && fields_info.has_content_bundle_guid != 0U,
                       handle.info.reflected_content_bundle_guid_words, descriptor_content_present,
                       descriptor_content_words);
}

} // namespace

uasset_status uasset_package_inspect_external_actor_package(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_external_schema_context* context, uasset_external_actor_inspection** out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and inspection output are required", GSection);
            }
            libuasset::WorldPartitionVersions explicit_versions;
            const libuasset::WorldPartitionVersions* explicit_ptr = nullptr;
            if (versions != nullptr) {
                const libuasset::Status gate_status =
                    translate_explicit_versions(*versions, explicit_versions);
                if (!gate_status) {
                    return set_error(error, gate_status.error());
                }
                explicit_ptr = &explicit_versions;
            }
            libuasset::ValueResult<libuasset::ExternalActorPackageInspection> inspected =
                libuasset::inspect_external_actor_package(package->package, package, explicit_ptr,
                                                          context);
            if (!inspected) {
                return set_error(error, inspected.error());
            }
            std::unique_ptr<uasset_external_actor_inspection> handle =
                std::make_unique<uasset_external_actor_inspection>();
            fill_inspection_info(*inspected, *handle);

            uasset_actor_fields_info fields_info{};
            bool has_fields_info = false;
            const uasset_status fields_status = apply_reflected_fields(
                package, *inspected, *handle, fields_info, has_fields_info, error);
            if (fields_status != UASSET_OK) {
                return fields_status;
            }

            uasset_wp_actor_descriptor_info descriptor_info{};
            bool has_descriptor_info = false;
            apply_descriptor_evidence(package, *inspected, *handle, descriptor_info,
                                      has_descriptor_info);
            apply_class_evidence(package, context, *inspected, *handle, has_descriptor_info,
                                 descriptor_info);
            apply_guid_evidence(*handle, has_fields_info, fields_info, has_descriptor_info,
                                descriptor_info);

            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected external actor package inspection failure");
}

void uasset_external_actor_inspection_release(uasset_external_actor_inspection* inspection) {
    delete inspection;
}

uasset_status
uasset_external_actor_inspection_get_info(const uasset_external_actor_inspection* inspection,
                                          uasset_external_actor_inspection_info* out,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection and output are required", GSection);
            }
            if (!accept_struct_size(out->struct_size,
                                    sizeof(uasset_external_actor_inspection_info))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection info struct_size is too small", GSection);
            }
            *out = inspection->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected external actor inspection info read failure");
}

std::uint32_t uasset_external_actor_inspection_unresolved_candidate_count(
    const uasset_external_actor_inspection* inspection) {
    return inspection == nullptr ? 0U : static_cast<std::uint32_t>(inspection->candidates.size());
}

uasset_status uasset_external_actor_inspection_get_unresolved_candidate(
    const uasset_external_actor_inspection* inspection, std::uint32_t index,
    uasset_external_actor_candidate_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr || index >= inspection->candidates.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection, candidate index and output are required",
                                    GSection);
            }
            if (!accept_struct_size(out->struct_size,
                                    sizeof(uasset_external_actor_candidate_info))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Candidate info struct_size is too small", GSection);
            }
            const libuasset::ExternalActorCandidate& candidate = inspection->candidates[index];
            uasset_external_actor_candidate_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.export_index = candidate.export_index;
            result.ancestry_state = to_public_ancestry_state(candidate.ancestry_state);
            result.ancestry_reason = to_public_ancestry_reason(candidate.ancestry_reason);
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected external actor candidate read failure");
}

uasset_status uasset_external_actor_inspection_get_package_name(
    const uasset_external_actor_inspection* inspection, uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection and output are required", GSection);
            }
            return make_uasset_string(inspection->package_name, out, error);
        },
        GSection, "Unexpected external actor package name read failure");
}

uasset_status uasset_external_actor_inspection_get_actor_identity(
    const uasset_external_actor_inspection* inspection, uasset_string* out_object_path,
    uasset_string* out_object_name, uasset_string* out_class_path, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection handle is required", GSection);
            }
            if (out_object_path == nullptr && out_object_name == nullptr &&
                out_class_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "At least one actor identity output is required", GSection);
            }
            if (output_destinations_alias({out_object_path, out_object_name, out_class_path})) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Actor identity output destinations must be distinct",
                                    GSection);
            }
            OwnedUassetString path_slot;
            OwnedUassetString name_slot;
            OwnedUassetString class_slot;
            uasset_status status =
                stage_string(inspection->actor_object_path, out_object_path, path_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            status = stage_string(inspection->actor_object_name, out_object_name, name_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            status =
                stage_string(inspection->ancestry_class_path, out_class_path, class_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            commit_string(out_object_path, path_slot);
            commit_string(out_object_name, name_slot);
            commit_string(out_class_path, class_slot);
            return UASSET_OK;
        },
        GSection, "Unexpected external actor identity read failure");
}

uasset_status uasset_external_actor_inspection_get_class_evidence(
    const uasset_external_actor_inspection* inspection, uasset_string* out_metadata_class_text,
    uasset_string* out_descriptor_base_class, uasset_string* out_descriptor_native_class,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection handle is required", GSection);
            }
            if (out_metadata_class_text == nullptr && out_descriptor_base_class == nullptr &&
                out_descriptor_native_class == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "At least one class evidence output is required", GSection);
            }
            if (output_destinations_alias({out_metadata_class_text, out_descriptor_base_class,
                                           out_descriptor_native_class})) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class evidence output destinations must be distinct",
                                    GSection);
            }
            OwnedUassetString metadata_slot;
            OwnedUassetString base_slot;
            OwnedUassetString native_slot;
            uasset_status status = stage_string(inspection->metadata_class_text,
                                                out_metadata_class_text, metadata_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            status = stage_string(inspection->descriptor_base_class, out_descriptor_base_class,
                                  base_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            status = stage_string(inspection->descriptor_native_class, out_descriptor_native_class,
                                  native_slot, error);
            if (status != UASSET_OK) {
                return status;
            }
            commit_string(out_metadata_class_text, metadata_slot);
            commit_string(out_descriptor_base_class, base_slot);
            commit_string(out_descriptor_native_class, native_slot);
            return UASSET_OK;
        },
        GSection, "Unexpected external actor class evidence read failure");
}

uasset_status
uasset_external_actor_inspection_get_actor_label(const uasset_external_actor_inspection* inspection,
                                                 uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection and output are required", GSection);
            }
            return make_uasset_string(inspection->actor_label, out, error);
        },
        GSection, "Unexpected external actor label read failure");
}

uasset_status
uasset_external_actor_inspection_get_descriptor(const uasset_external_actor_inspection* inspection,
                                                const uasset_wp_actor_descriptor** out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection and output are required", GSection);
            }
            *out = inspection->descriptor;
            return UASSET_OK;
        },
        GSection, "Unexpected external actor descriptor read failure");
}

uasset_status uasset_external_actor_inspection_get_actor_fields(
    const uasset_external_actor_inspection* inspection, const uasset_actor_fields** out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection and output are required", GSection);
            }
            *out = inspection->actor_fields;
            return UASSET_OK;
        },
        GSection, "Unexpected external actor fields read failure");
}

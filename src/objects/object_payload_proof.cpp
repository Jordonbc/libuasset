// SPDX-License-Identifier: MPL-2.0

#include "objects/object_payload_proof.h"

#include <cstdint>
#include <span>

#include "package/package_object_class.h"
#include "property/object_flags_private.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "property/tagged_reconstruction_proof.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "payload-proof";

Error proof_refused(const char* message) {
    Error error = make_error(ErrorCategory::preservation, message, GSection);
    error.no_output = true;
    return error;
}

} // namespace

Status prove_authoring_grounded_payload(const Package& package, const ExportEntry& entry,
                                        std::span<const std::uint8_t> payload) {
    if (prove_offset_independent_uobject(package, entry, payload)) {
        return {};
    }
    // Only the exact CoreUObject.Object frame is supported for generic authoring.
    // Native UStruct/UClass/UFunction/Blueprint/asset native frames require
    // their dedicated structural proofs and are refused here.
    if (!is_exact_core_uobject_class(package, entry.class_index, "Object")) {
        return std::unexpected(
            proof_refused("Payload is not an exact supported CoreUObject.Object frame"));
    }
    if (!entry.has_script_offsets || entry.script_serialization_start_offset != 0 ||
        entry.script_serialization_end_offset < 0 ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        return std::unexpected(proof_refused("Payload script framing is incomplete"));
    }
    const bool is_cdo =
        (entry.object_flags & object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U;
    const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
    if (end == 0U || (is_cdo && payload.size() != end)) {
        return std::unexpected(proof_refused(
            "Payload has no complete proved script body or has unsupported CDO tail"));
    }
    const std::span<const std::uint8_t> script = payload.first(static_cast<std::size_t>(end));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed || parsed->consumed_size != script.size()) {
        return std::unexpected(
            proof_refused("Payload script is not an exact None-terminated tagged stream"));
    }
    const Status proved = prove_reconstructable_tagged_stream(package, *parsed, script);
    if (!proved) {
        return std::unexpected(
            proof_refused("Payload script values are not completely reconstructable"));
    }
    if (is_cdo) {
        return {};
    }
    Guid guid;
    bool has_guid = false;
    const ValueResult<std::uint64_t> marker =
        read_lazy_guid_annotation(payload, package.byte_swapped, end, guid, has_guid);
    if (!marker || *marker != payload.size()) {
        return std::unexpected(proof_refused("Payload lazy GUID marker framing is not exact"));
    }
    return {};
}

} // namespace libuasset

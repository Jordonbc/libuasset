// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged_edit.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>

#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_reconstruction_edit.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

/** Owned exact tag and old value; only the originating live handle can apply it. */
struct uasset_tagged_value_edit {
    PackageEditOwnerToken origin;
    std::uint32_t export_index = 0;
    std::uint32_t ordinal = 0;
    std::size_t tag_offset = 0;
    std::size_t tag_size = 0;
    std::vector<std::uint8_t> target_bytes;
};

namespace {

constexpr const char* GSection = "tagged-value-edit";

/** Error reporting stays inside one C ABI diagnostic section. */
uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

} // namespace

uasset_status libuasset::c_api_detail::resize_fstring_wire(uasset_package& package,
                                                           std::uint32_t export_index,
                                                           std::uint32_t ordinal,
                                                           std::span<const std::uint8_t> wire,
                                                           uasset_error* error) {
    const Status resized = resize_tagged_fstring(package.package, export_index, ordinal, wire);
    return resized ? UASSET_OK : set_error(error, resized.error());
}

uasset_status libuasset::c_api_detail::edit_tagged_stream_entry(
    uasset_package& package, std::uint32_t export_index, std::uint32_t ordinal,
    TaggedStreamEditOperation operation, const PropertyTagDescriptor* descriptor,
    std::span<const std::uint8_t> value, uasset_error* error) {
    TaggedStreamEditKind kind = TaggedStreamEditKind::replace;
    switch (operation) {
    case TaggedStreamEditOperation::replace:
        kind = TaggedStreamEditKind::replace;
        break;
    case TaggedStreamEditOperation::insert:
        kind = TaggedStreamEditKind::insert;
        break;
    case TaggedStreamEditOperation::remove:
        kind = TaggedStreamEditKind::remove;
        break;
    default:
        return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Unknown stream edit operation");
    }
    const Status edited =
        edit_tagged_stream(package.package, export_index, ordinal, kind, descriptor, value);
    return edited ? UASSET_OK : set_error(error, edited.error());
}

uasset_status uasset_package_prepare_tagged_value_edit(uasset_package* package,
                                                       std::uint32_t export_index,
                                                       std::uint32_t ordinal,
                                                       uasset_tagged_value_edit** out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package or edit output");
            }
            ValueResult<TaggedReconstructionFrame> frame =
                open_tagged_reconstruction_frame(package->package, export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            if (!is_tagged_value_ordinal(*frame, ordinal)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid tagged value ordinal");
            }
            const ValueResult<std::optional<TaggedStructShape>> supported =
                prove_tagged_edit_target(package->package, *frame, ordinal);
            if (!supported) {
                return set_error(error, supported.error());
            }
            const TaggedPropertyTag& tag = frame->stream.properties[ordinal];
            const std::span<const std::uint8_t> whole = frame->whole_tag(ordinal);
            std::unique_ptr<uasset_tagged_value_edit> edit =
                std::make_unique<uasset_tagged_value_edit>();
            edit->export_index = export_index;
            edit->ordinal = ordinal;
            edit->tag_offset = static_cast<std::size_t>(tag.tag_offset);
            edit->tag_size = static_cast<std::size_t>(tag.tag_size);
            edit->target_bytes.assign(whole.begin(), whole.end());
            edit->origin = capture_package_edit_owner(*package);
            *out = edit.release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_tagged_value_edit_get_original_value(const uasset_tagged_value_edit* edit,
                                                          const std::uint8_t** out_data,
                                                          std::size_t* out_size,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (edit == nullptr || out_data == nullptr || out_size == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing edit or value outputs");
            }
            const std::span<const std::uint8_t> wire =
                std::span(edit->target_bytes).subspan(edit->tag_size);
            *out_data = wire.data();
            *out_size = wire.size();
            return UASSET_OK;
        },
        GSection, "Unexpected tagged edit original value read failure");
}

uasset_status uasset_package_apply_tagged_value_edit(uasset_package* package,
                                                     const uasset_tagged_value_edit* edit,
                                                     const std::uint8_t* value,
                                                     std::size_t value_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || edit == nullptr || value == nullptr ||
                !matches_package_edit_owner(*package, edit->origin)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "A tagged edit belongs to its originating live package");
            }
            ValueResult<TaggedReconstructionFrame> frame =
                open_tagged_reconstruction_frame(package->package, edit->export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            if (!is_tagged_value_ordinal(*frame, edit->ordinal)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Tagged edit ordinal is stale");
            }
            Package& source = package->package;
            const ValueResult<std::optional<TaggedStructShape>> supported =
                prove_tagged_edit_target(source, *frame, edit->ordinal);
            if (!supported) {
                return set_error(error, supported.error());
            }
            const TaggedPropertyTag& tag = frame->stream.properties[edit->ordinal];
            if (tag.tag_offset != edit->tag_offset || tag.tag_size != edit->tag_size ||
                !std::ranges::equal(frame->whole_tag(edit->ordinal), edit->target_bytes)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Tagged edit no longer points to the exact original tag and value");
            }
            if (supported->has_value()) {
                const Status replaced = replace_stationary_tagged_struct(
                    source, edit->export_index, *frame, tag, **supported, {value, value_size});
                return replaced ? UASSET_OK : set_error(error, replaced.error());
            }
            const Status reconstructed = reconstruct_tagged_value(
                source, edit->export_index, edit->ordinal, *frame, {value, value_size});
            return reconstructed ? UASSET_OK : set_error(error, reconstructed.error());
        },
        GSection);
}

void uasset_tagged_value_edit_release(uasset_tagged_value_edit* edit) {
    delete edit;
}

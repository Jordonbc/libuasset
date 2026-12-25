#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged_edit.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package_writer.h"
#include "property/known_tagged_struct_value.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_writer.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

/** Owned exact tag and old value; only the originating live handle can apply it. */
struct lu_tagged_value_edit {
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
lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

/** Entire proved ordinary UObject export and its exact script. */
struct Frame {
    ParsedTaggedExport parsed;
    std::size_t script_size;

    std::span<const std::uint8_t> script() const noexcept {
        return parsed.payload.first(script_size);
    }

    std::span<const std::uint8_t> whole_tag(std::size_t ordinal) const noexcept {
        const TaggedPropertyTag& tag = parsed.stream.properties[ordinal];
        const std::size_t start = static_cast<std::size_t>(tag.tag_offset);
        const std::size_t end = static_cast<std::size_t>(tag.value_offset + tag.value_size);
        return script().subspan(start, end - start);
    }
};

/** Restore precisely the selected export, including a previous override, on failure. */
class ExportResizeTransaction {
  public:
    ExportResizeTransaction(Package& source, std::size_t index) noexcept
        : package_(source), index_(index), original_entry_(source.exports.entries()[index]),
          original_override_count_(source.export_payload_overrides.size()),
          original_modified_(source.modified),
          original_name_boundary_(source.summary.names_referenced_from_export_data_count) {
        if (index_ < original_override_count_) {
            original_override_present_ = package_.export_payload_overrides[index_].has_value();
            if (original_override_present_) {
                original_override_ = std::move(package_.export_payload_overrides[index_].value());
            }
        }
    }

    ExportResizeTransaction(const ExportResizeTransaction&) = delete;
    ExportResizeTransaction& operator=(const ExportResizeTransaction&) = delete;

    ~ExportResizeTransaction() {
        if (committed_) {
            return;
        }
        package_.exports.entries()[index_] = original_entry_;
        package_.modified = original_modified_;
        package_.summary.names_referenced_from_export_data_count = original_name_boundary_;
        if (index_ < original_override_count_) {
            if (original_override_present_) {
                package_.export_payload_overrides[index_].emplace(std::move(original_override_));
            } else {
                package_.export_payload_overrides[index_].reset();
            }
        }
        if (package_.export_payload_overrides.size() > original_override_count_) {
            package_.export_payload_overrides.resize(original_override_count_);
        }
    }

    void commit() noexcept {
        committed_ = true;
    }

  private:
    Package& package_;
    std::size_t index_;
    ExportEntry original_entry_;
    std::size_t original_override_count_;
    bool original_modified_;
    std::int32_t original_name_boundary_;
    std::vector<std::uint8_t> original_override_;
    /** True when the captured package override slot held a value. */
    bool original_override_present_ = false;
    bool committed_ = false;
};

/** Reuse authoritative UObject framing; reject any opaque prefix or native suffix. */
lu_status open_frame(lu_package& package, std::uint32_t export_index, std::optional<Frame>& out,
                     lu_error* error) {
    const Package& source = package.package;
    if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                      "Reconstruction requires authoritative export script offsets");
    }
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    const lu_status status =
        lu_package_read_export_properties(&package, export_index, &frame, &raw, error);
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)> list(
        raw, lu_tagged_property_list_release);
    if (status != LU_OK) {
        return status;
    }
    if (frame.stream.offset != 0 || frame.is_class_default_object != 0 ||
        frame.has_lazy_guid_marker == 0) {
        return report(error, LU_ERROR_PRESERVATION,
                      "Reconstruction requires a complete ordinary UObject without opaque bytes");
    }
    ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, frame.stream);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    if (parsed->payload.size() != frame.native_tail_offset ||
        frame.stream.length > parsed->payload.size()) {
        return report(error, LU_ERROR_PRESERVATION,
                      "Reconstruction requires a complete ordinary UObject without opaque bytes");
    }
    out.emplace(Frame{std::move(*parsed), static_cast<std::size_t>(frame.stream.length)});
    return LU_OK;
}

/** Prepare or apply only an exact non-terminator ordinal in the discovered frame. */
bool is_value_ordinal(const Frame& frame, std::uint32_t ordinal) {
    const std::vector<TaggedPropertyTag>& tags = frame.parsed.stream.properties;
    return ordinal < tags.size() && !tags[ordinal].terminator;
}

/** Use a stricter preflight for byte replacement that cannot authorize any movement. */
enum class TaggedEditLayout { ordinary, stationary };

/** Stage exactly one export transaction and publish it only after writer verification. */
lu_status commit_tagged_payload(Package& source, std::uint32_t export_index,
                                std::span<const std::uint8_t> replacement, std::size_t script_end,
                                TaggedEditLayout layout, lu_error* error) {
    constexpr std::uint64_t maximum =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (script_end > maximum) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Tagged script is too large");
    }
    ExportResizeTransaction transaction(source, export_index);
    const Status applied = source.set_export_payload(export_index, replacement, 0,
                                                     static_cast<std::int64_t>(script_end));
    if (!applied) {
        return set_error(error, applied.error());
    }
    const ValueResult<WriteResult> proof = layout == TaggedEditLayout::stationary
                                               ? serialize_stationary_package(source)
                                               : serialize_package(source);
    if (!proof) {
        return set_error(error, proof.error());
    }
    transaction.commit();
    return LU_OK;
}

/** Prove only the selected struct; unrelated length-framed sibling bytes do not move. */
Status prove_edit_target(const Package& source, const Frame& frame, std::uint32_t ordinal,
                         std::optional<KnownTaggedStructShape>& shape) {
    const TaggedPropertyStream& stream = frame.parsed.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    const std::span<const std::uint8_t> script = frame.script();
    if (tag.root_type_name != "StructProperty") {
        return prove_reconstructable_tagged_stream(source, stream, script);
    }
    if (!tag.modern || tag.type_tree.size() != 1U || !tag.has_value_bytes ||
        tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || tag.has_extensions || stream.root_control_mask != 0U ||
        stream.root_has_overridden_operation) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Requires an ordinary complete tagged StructProperty",
                                          GSection));
    }
    if (stream.consumed_size != script.size() || tag.tag_offset > script.size() ||
        tag.tag_size > script.size() - tag.tag_offset ||
        tag.value_offset != tag.tag_offset + tag.tag_size ||
        tag.value_size > script.size() - tag.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StructProperty is outside the authoritative script",
                                          GSection));
    }
    ValueResult<KnownTaggedStructShape> known =
        inspect_known_tagged_struct_value(source, tag,
                                          script.subspan(static_cast<std::size_t>(tag.value_offset),
                                                         static_cast<std::size_t>(tag.value_size)));
    if (!known) {
        return std::unexpected(known.error());
    }
    shape.emplace(std::move(*known));
    return {};
}

/** Replace only the matching struct's value bytes; do not regenerate tags or offsets. */
lu_status replace_stationary_struct(Package& source, std::uint32_t export_index, const Frame& frame,
                                    const TaggedPropertyTag& tag,
                                    const KnownTaggedStructShape& expected,
                                    std::span<const std::uint8_t> bytes, lu_error* error) {
    if (bytes.size() != tag.value_size) {
        return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                      "Tagged StructProperty replacement must keep the existing value size");
    }
    const std::size_t offset = static_cast<std::size_t>(tag.value_offset);
    if (std::ranges::equal(bytes, frame.script().subspan(offset, bytes.size()))) {
        return LU_OK;
    }
    const ValueResult<KnownTaggedStructShape> proposed =
        inspect_known_tagged_struct_value(source, tag, bytes);
    if (!proposed) {
        return set_error(error, proposed.error());
    }
    if (*proposed != expected) {
        return report(error, LU_ERROR_MALFORMED_PROPERTY,
                      "Replacement changes the existing tagged struct shape");
    }
    std::vector<std::uint8_t> payload(frame.parsed.payload.begin(), frame.parsed.payload.end());
    std::ranges::copy(bytes, std::span(payload).subspan(offset, bytes.size()).begin());
    return commit_tagged_payload(source, export_index, payload, frame.script_size,
                                 TaggedEditLayout::stationary, error);
}

/** Replace encoded bytes and preflight the ordinary writer within one transaction. */
lu_status reconstruct(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                      Frame& frame, std::span<const std::uint8_t> bytes, lu_error* error) {
    TaggedPropertyStream& stream = frame.parsed.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    const Status replacement_proved = prove_reconstructable_tagged_value(source, tag, bytes);
    if (!replacement_proved) {
        return set_error(error, replacement_proved.error());
    }
    const std::span<const std::uint8_t> script = frame.script();
    if (std::ranges::equal(bytes, script.subspan(static_cast<std::size_t>(tag.value_offset),
                                                 static_cast<std::size_t>(tag.value_size)))) {
        return LU_OK;
    }
    // The generic writer treats other explicit overrides as authorization to
    // relocate them. That does not prove opaque offsets in those pending edits.
    if (source.loaded_from_source && bytes.size() != tag.value_size) {
        for (std::size_t index = 0; index < source.export_payload_overrides.size(); ++index) {
            if (index != export_index && source.export_payload_overrides[index]) {
                return report(error, LU_ERROR_PRESERVATION,
                              "Another export has a pending replacement; save and reopen "
                              "before resizing");
            }
        }
    }
    stream.raw.assign(script.begin(), script.end());
    ValueResult<std::vector<std::uint8_t>> replacement =
        replace_tagged_property_value(stream, ordinal, bytes);
    if (!replacement) {
        return set_error(error, replacement.error());
    }
    const std::size_t script_end = replacement->size();
    const std::span<const std::uint8_t> annotation =
        frame.parsed.payload.subspan(frame.script_size);
    constexpr std::uint64_t maximum =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (annotation.size() > replacement->max_size() - script_end || script_end > maximum ||
        annotation.size() > maximum - script_end) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Resized export is too large");
    }
    replacement->insert(replacement->end(), annotation.begin(), annotation.end());
    return commit_tagged_payload(source, export_index, *replacement, script_end,
                                 TaggedEditLayout::ordinary, error);
}

} // namespace

lu_status libuasset::c_api_detail::resize_fstring_wire(lu_package& package,
                                                       std::uint32_t export_index,
                                                       std::uint32_t ordinal,
                                                       std::span<const std::uint8_t> wire,
                                                       lu_error* error) {
    std::optional<Frame> frame;
    const lu_status status = open_frame(package, export_index, frame, error);
    if (status != LU_OK) {
        return status;
    }
    if (!is_value_ordinal(*frame, ordinal)) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Invalid StrProperty ordinal");
    }
    const TaggedPropertyTag& tag = frame->parsed.stream.properties[ordinal];
    if (tag.root_type_name != "StrProperty") {
        return report(error, LU_ERROR_UNSUPPORTED_OPERATION, "Tag is not a standard StrProperty");
    }
    Package& source = package.package;
    const Status supported =
        prove_reconstructable_tagged_stream(source, frame->parsed.stream, frame->script());
    if (!supported) {
        return set_error(error, supported.error());
    }
    return reconstruct(source, export_index, ordinal, *frame, wire, error);
}

lu_status libuasset::c_api_detail::edit_tagged_stream_entry(
    lu_package& package, std::uint32_t export_index, std::uint32_t ordinal,
    TaggedStreamEditOperation operation, const PropertyTagDescriptor* descriptor,
    std::span<const std::uint8_t> value, lu_error* error) {
    if ((operation == TaggedStreamEditOperation::replace ||
         operation == TaggedStreamEditOperation::insert) &&
        descriptor == nullptr) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Stream edit requires a tag descriptor");
    }
    std::optional<Frame> frame;
    const lu_status opened = open_frame(package, export_index, frame, error);
    if (opened != LU_OK) {
        return opened;
    }
    Package& source = package.package;
    const ExportEntry original_entry = source.exports.entries()[export_index];
    const std::span<const std::uint8_t> old_payload = frame->parsed.payload;
    const Status old_proof = prove_offset_independent_uobject(source, original_entry, old_payload);
    if (!old_proof) {
        return set_error(error, old_proof.error());
    }
    TaggedPropertyStream& stream = frame->parsed.stream;
    const std::span<const std::uint8_t> script = frame->script();
    stream.raw.assign(script.begin(), script.end());
    PropertyTagEncodingContext context{&source, nullptr};
    ValueResult<std::vector<std::uint8_t>> edited =
        std::unexpected(make_error(ErrorCategory::internal_error, "Unset stream edit"));
    switch (operation) {
    case TaggedStreamEditOperation::replace:
        edited = replace_tagged_property_entry(stream, ordinal, *descriptor, value, context);
        break;
    case TaggedStreamEditOperation::insert:
        edited = insert_tagged_property_entry(stream, ordinal, *descriptor, value, context);
        break;
    case TaggedStreamEditOperation::remove:
        edited = remove_tagged_property_entry(stream, ordinal);
        break;
    default:
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Unknown stream edit operation");
    }
    if (!edited) {
        return set_error(error, edited.error());
    }
    const std::uint64_t script_end = edited->size();
    const std::span<const std::uint8_t> annotation = old_payload.subspan(frame->script_size);
    constexpr std::uint64_t maximum =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (annotation.size() > edited->max_size() - edited->size() || script_end > maximum ||
        annotation.size() > maximum - script_end) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Resized export is too large");
    }
    edited->insert(edited->end(), annotation.begin(), annotation.end());
    ExportEntry proposed_entry = original_entry;
    proposed_entry.script_serialization_start_offset = 0;
    proposed_entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    const Status new_proof = prove_offset_independent_uobject(source, proposed_entry, *edited);
    if (!new_proof) {
        return set_error(error, new_proof.error());
    }
    return commit_tagged_payload(source, export_index, *edited,
                                 static_cast<std::size_t>(script_end), TaggedEditLayout::ordinary,
                                 error);
}

lu_status lu_package_prepare_tagged_value_edit(lu_package* package, std::uint32_t export_index,
                                               std::uint32_t ordinal, lu_tagged_value_edit** out,
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or edit output");
            }
            std::optional<Frame> frame;
            const lu_status status = open_frame(*package, export_index, frame, error);
            if (status != LU_OK) {
                return status;
            }
            if (!is_value_ordinal(*frame, ordinal)) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Invalid tagged value ordinal");
            }
            std::optional<KnownTaggedStructShape> shape;
            const Status supported = prove_edit_target(package->package, *frame, ordinal, shape);
            if (!supported) {
                return set_error(error, supported.error());
            }
            const TaggedPropertyTag& tag = frame->parsed.stream.properties[ordinal];
            const std::span<const std::uint8_t> whole = frame->whole_tag(ordinal);
            std::unique_ptr<lu_tagged_value_edit> edit = std::make_unique<lu_tagged_value_edit>();
            edit->export_index = export_index;
            edit->ordinal = ordinal;
            edit->tag_offset = static_cast<std::size_t>(tag.tag_offset);
            edit->tag_size = static_cast<std::size_t>(tag.tag_size);
            edit->target_bytes.assign(whole.begin(), whole.end());
            edit->origin = capture_package_edit_owner(*package);
            *out = edit.release();
            return LU_OK;
        },
        GSection);
}

lu_status lu_tagged_value_edit_get_original_value(const lu_tagged_value_edit* edit,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (edit == nullptr || out_data == nullptr || out_size == nullptr) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing edit or value outputs");
            }
            const std::span<const std::uint8_t> wire =
                std::span(edit->target_bytes).subspan(edit->tag_size);
            *out_data = wire.data();
            *out_size = wire.size();
            return LU_OK;
        },
        GSection, "Unexpected tagged edit original value read failure");
}

lu_status lu_package_apply_tagged_value_edit(lu_package* package, const lu_tagged_value_edit* edit,
                                             const std::uint8_t* value, std::size_t value_size,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || edit == nullptr || value == nullptr ||
                !matches_package_edit_owner(*package, edit->origin)) {
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "A tagged edit belongs to its originating live package");
            }
            std::optional<Frame> frame;
            const lu_status status = open_frame(*package, edit->export_index, frame, error);
            if (status != LU_OK) {
                return status;
            }
            if (!is_value_ordinal(*frame, edit->ordinal)) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Tagged edit ordinal is stale");
            }
            Package& source = package->package;
            std::optional<KnownTaggedStructShape> shape;
            const Status supported = prove_edit_target(source, *frame, edit->ordinal, shape);
            if (!supported) {
                return set_error(error, supported.error());
            }
            const TaggedPropertyTag& tag = frame->parsed.stream.properties[edit->ordinal];
            if (tag.tag_offset != edit->tag_offset || tag.tag_size != edit->tag_size ||
                !std::ranges::equal(frame->whole_tag(edit->ordinal), edit->target_bytes)) {
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Tagged edit no longer points to the exact original tag and value");
            }
            if (shape) {
                return replace_stationary_struct(source, edit->export_index, *frame, tag, *shape,
                                                 {value, value_size}, error);
            }
            return reconstruct(source, edit->export_index, edit->ordinal, *frame,
                               {value, value_size}, error);
        },
        GSection);
}

void lu_tagged_value_edit_release(lu_tagged_value_edit* edit) {
    delete edit;
}

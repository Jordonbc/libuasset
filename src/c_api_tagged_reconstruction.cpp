#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged_edit.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "c_api_tagged_internal.h"
#include "c_api_tagged_reconstruction.h"
#include "name_property_codec.h"
#include "numeric_types.h"
#include "property_container_layout.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

/** Owned exact tag and old value; only the originating live handle can apply it. */
struct lu_tagged_value_edit {
    std::uintptr_t origin = 0;
    std::uint32_t export_index = 0;
    std::uint32_t ordinal = 0;
    std::size_t tag_offset = 0;
    std::size_t tag_size = 0;
    std::vector<std::uint8_t> target_bytes;
};

namespace {

constexpr const char* GSection = "tagged-value-edit";
constexpr std::size_t GMaximumValueBytes = GMaxNumericContainerValueBytes;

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
          original_modified_(source.modified) {
        if (index_ < original_override_count_) {
            original_override_ = std::move(package_.export_payload_overrides[index_]);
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
        if (index_ < original_override_count_) {
            package_.export_payload_overrides[index_] = std::move(original_override_);
        }
        if (package_.export_payload_overrides.size() > original_override_count_) {
            package_.export_payload_overrides.resize(original_override_count_);
        }
    }

    void commit() noexcept { committed_ = true; }

  private:
    Package& package_;
    std::size_t index_;
    ExportEntry original_entry_;
    std::size_t original_override_count_;
    bool original_modified_;
    std::optional<std::vector<std::uint8_t>> original_override_;
    bool committed_ = false;
};

/** Reuse authoritative UObject framing; reject any opaque prefix or native suffix. */
lu_status open_frame(lu_package& package, std::uint32_t export_index,
                      std::optional<Frame>& out, lu_error* error) {
    const Package& source = package.package;
    if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                      "Reconstruction requires authoritative export script offsets");
    }
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    const lu_status status =
        lu_package_read_export_properties(&package, export_index, &frame, &raw, error);
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>
        list(raw, lu_tagged_property_list_release);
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

/** Existing leaf framing without native/unknown/active override/external flags. */
bool supported_tag_header(const TaggedPropertyTag& tag) {
    return tag.has_value_bytes && !tag.skipped_serialize && !tag.bool_true &&
           !tag.has_unknown_flags && !tag.has_binary_or_native_serialize &&
           !(tag.has_overridable_information && tag.experimental_overridable_logic) &&
           !(tag.has_external_objects && tag.experimental_external_objects) &&
           (tag.modern ? !tag.type_tree.empty() && tag.type_tree.front().name.number == 0
                       : tag.legacy_type.number == 0);
}

/** Map/Set are excluded until identity and default ownership are proved. */
bool supported_unary_schema(const TypeNameNode& type) {
    const std::string_view name = type.name_text;
    if (name == "ArrayProperty" || name == "OptionalProperty") {
        return type.children.size() == 1U && supported_unary_schema(type.children.front());
    }
    return type.children.empty() &&
           (name == "StrProperty" || name == "NameProperty" || name == "BoolProperty" ||
            numeric_type(name) != nullptr);
}

/** Validate a complete value using only the exact source tag's schema and package order. */
Status check_value(const Package& source, const TaggedPropertyTag& tag,
                   std::span<const std::uint8_t> bytes) {
    if (!supported_tag_header(tag) || bytes.size() > GMaximumValueBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "A tag has unproved reconstruction framing or size",
                                          GSection));
    }
    const std::string_view type = tag.root_type_name;
    if (type == "ArrayProperty" || type == "OptionalProperty") {
        if (!tag.modern || tag.has_extensions || !supported_unary_schema(tag.type_tree.front())) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Only bare modern Array/Optional trees are supported",
                                              GSection));
        }
        const ValueResult<ContainerLayout> layout =
            read_container_layout(tag.type_tree.front(), bytes, source.byte_swapped, &source, true);
        return layout ? Status{} : Status{std::unexpected(layout.error())};
    }
    if (tag.modern && !tag.type_tree.front().children.empty()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unsupported tag type-tree shape", GSection));
    }
    if (type == "StrProperty") {
        BinaryReader reader(bytes, source.byte_swapped);
        const ValueResult<FString> value = reader.read_fstring(ParseLimits{});
        if (!value) {
            return std::unexpected(value.error());
        }
        if (!reader.at_end()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FString does not exactly consume the value",
                                              GSection, reader.position()));
        }
        return {};
    }
    if (type == "NameProperty") {
        const ValueResult<NameRef> value = read_bare_name_property(source, bytes);
        return value ? Status{} : Status{std::unexpected(value.error())};
    }
    const NumericType* type_info = numeric_type(type);
    if (type_info != nullptr && type_info->width == bytes.size()) {
        return {};
    }
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "Tag is not a proved value type with the required width",
                                      GSection));
}

/** Check every relocated sibling, not just the property being edited. */
Status check_stream(const Package& source, const Frame& frame) {
    const TaggedPropertyStream& stream = frame.parsed.stream;
    if (stream.root_control_mask != 0U || stream.root_has_overridden_operation) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Cannot reconstruct an overridden object stream",
                                          GSection));
    }
    const std::span<const std::uint8_t> script = frame.script();
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            continue;
        }
        if (tag.tag_offset > script.size() || tag.tag_size > script.size() - tag.tag_offset ||
            tag.value_offset != tag.tag_offset + tag.tag_size ||
            tag.value_size > script.size() - tag.value_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tag does not fit the proved script", GSection));
        }
        const Status supported = check_value(
            source, tag,
            script.subspan(static_cast<std::size_t>(tag.value_offset),
                           static_cast<std::size_t>(tag.value_size)));
        if (!supported) {
            return supported;
        }
    }
    return {};
}

/** Prepare or apply only an exact non-terminator ordinal in the discovered frame. */
bool is_value_ordinal(const Frame& frame, std::uint32_t ordinal) {
    const std::vector<TaggedPropertyTag>& tags = frame.parsed.stream.properties;
    return ordinal < tags.size() && !tags[ordinal].terminator;
}

/** Replace encoded bytes and preflight the ordinary writer within one transaction. */
lu_status reconstruct(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                       Frame& frame, std::span<const std::uint8_t> bytes, lu_error* error) {
    TaggedPropertyStream& stream = frame.parsed.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    const Status replacement_proved = check_value(source, tag, bytes);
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
    const std::span<const std::uint8_t> annotation = frame.parsed.payload.subspan(frame.script_size);
    constexpr std::uint64_t maximum =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (annotation.size() > replacement->max_size() - script_end || script_end > maximum ||
        annotation.size() > maximum - script_end) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Resized export is too large");
    }
    replacement->insert(replacement->end(), annotation.begin(), annotation.end());
    ExportResizeTransaction transaction(source, export_index);
    const Status applied = source.set_export_payload(export_index, *replacement, 0,
                                                     static_cast<std::int64_t>(script_end));
    if (!applied) {
        return set_error(error, applied.error());
    }
    const ValueResult<WriteResult> proof = serialize_package(source);
    if (!proof) {
        return set_error(error, proof.error());
    }
    transaction.commit();
    return LU_OK;
}

} // namespace

lu_status libuasset::c_api_detail::resize_fstring_wire(
    lu_package& package, std::uint32_t export_index, std::uint32_t ordinal,
    std::span<const std::uint8_t> wire, lu_error* error) {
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
    const Status supported = check_stream(source, *frame);
    if (!supported) {
        return set_error(error, supported.error());
    }
    return reconstruct(source, export_index, ordinal, *frame, wire, error);
}

lu_status lu_package_prepare_tagged_value_edit(lu_package* package, std::uint32_t export_index,
                                               std::uint32_t ordinal,
                                               lu_tagged_value_edit** out, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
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
        const Status supported = check_stream(package->package, *frame);
        if (!supported) {
            return set_error(error, supported.error());
        }
        const TaggedPropertyTag& tag = frame->parsed.stream.properties[ordinal];
        const std::span<const std::uint8_t> whole = frame->whole_tag(ordinal);
        std::unique_ptr<lu_tagged_value_edit> edit = std::make_unique<lu_tagged_value_edit>();
        edit->origin = reinterpret_cast<std::uintptr_t>(package);
        edit->export_index = export_index;
        edit->ordinal = ordinal;
        edit->tag_offset = static_cast<std::size_t>(tag.tag_offset);
        edit->tag_size = static_cast<std::size_t>(tag.tag_size);
        edit->target_bytes.assign(whole.begin(), whole.end());
        *out = edit.release();
        return LU_OK;
    }, GSection);
}

lu_status lu_tagged_value_edit_get_original_value(const lu_tagged_value_edit* edit,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, lu_error* error) {
    if (edit == nullptr || out_data == nullptr || out_size == nullptr) {
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing edit or value outputs");
    }
    const std::span<const std::uint8_t> wire =
        std::span(edit->target_bytes).subspan(edit->tag_size);
    *out_data = wire.data();
    *out_size = wire.size();
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_package_apply_tagged_value_edit(lu_package* package, const lu_tagged_value_edit* edit,
                                             const std::uint8_t* value, std::size_t value_size,
                                             lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (package == nullptr || edit == nullptr || value == nullptr ||
            reinterpret_cast<std::uintptr_t>(package) != edit->origin) {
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
        const Status supported = check_stream(source, *frame);
        if (!supported) {
            return set_error(error, supported.error());
        }
        const TaggedPropertyTag& tag = frame->parsed.stream.properties[edit->ordinal];
        if (tag.tag_offset != edit->tag_offset || tag.tag_size != edit->tag_size ||
            !std::ranges::equal(frame->whole_tag(edit->ordinal), edit->target_bytes)) {
            return report(error, LU_ERROR_INVALID_ARGUMENT,
                          "Tagged edit no longer points to the exact original tag and value");
        }
        return reconstruct(source, edit->export_index, edit->ordinal, *frame, {value, value_size},
                           error);
    }, GSection);
}

void lu_tagged_value_edit_release(lu_tagged_value_edit* edit) { delete edit; }

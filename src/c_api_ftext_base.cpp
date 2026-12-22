#include "libuasset/libuasset_ftext_base.h"

#include <algorithm>
#include <memory>

#include "c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
using FStringOwner = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;
} // namespace

/** Owned stored Base history and all of its lossless FString fields. */
struct lu_ftext_base_value {
    uint32_t flags = 0;
    FStringOwner name_space{nullptr, lu_fstring_release};
    FStringOwner key{nullptr, lu_fstring_release};
    FStringOwner source{nullptr, lu_fstring_release};
    FStringOwner dev_notes{nullptr, lu_fstring_release};
};

namespace {

constexpr const char* GSection = "ftext-base";
constexpr int32_t GUE4TextHistory = 368; // VER_UE4_FTEXT_HISTORY, supplied spec §12.3.
constexpr int8_t GHistoryBase = 0;
constexpr uint32_t GKnownFlags = 0x1f;
constexpr uint32_t GCultureInvariant = 0x02;

/** Report a failure through the public error object, if supplied. */
lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

/** Exact value and enclosing export spans for a validated TextProperty tag. */
struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    std::span<const uint8_t> wire() const noexcept {
        return payload.subspan(offset, size);
    }
};

/** Resolve a supported TextProperty ordinal without inferring a tagged stream. */
ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal) {
    if (!package.summary.versions.ue4_at_least(GUE4TextHistory))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Pre-history FText layout is not supported", GSection));
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid TextProperty ordinal", GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.root_type_name != "TextProperty" || !tag.has_value_bytes || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects) ||
        (tag.modern &&
         (!tag.type_tree.front().children.empty() || tag.type_tree.front().name.number != 0)) ||
        (!tag.modern && tag.legacy_type.number != 0))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported plain TextProperty", GSection));
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size)};
}

/** A serialized FString range relative to the start of its text value. */
struct StringPosition {
    size_t offset = 0;
    size_t size = 0;
};

/** Version-gated Base headers and FString ranges. */
struct Layout {
    uint32_t flags = 0;
    StringPosition name_space;
    StringPosition key;
    StringPosition source;
    StringPosition dev_notes;
    bool has_dev_notes = false;
};

/** Validate the entire Base history before exposing or modifying a field. */
ValueResult<Layout> base_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Layout layout{};
    Status status = reader.read_u32(layout.flags);
    if (!status)
        return std::unexpected(status.error());
    int8_t history = 0;
    status = reader.read_i8(history);
    if (!status)
        return std::unexpected(status.error());
    if (history != GHistoryBase || (layout.flags & ~GKnownFlags) ||
        (layout.flags & GCultureInvariant))
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "FText flags or history do not identify a supported Base record", GSection));
    const auto visit = [&](StringPosition& part) -> Status {
        part.offset = static_cast<size_t>(reader.position());
        const ValueResult<FString> parsed = reader.read_fstring(ParseLimits{});
        if (!parsed)
            return std::unexpected(parsed.error());
        part.size = static_cast<size_t>(reader.position()) - part.offset;
        return {};
    };
    for (StringPosition* part : {&layout.name_space, &layout.key, &layout.source}) {
        status = visit(*part);
        if (!status)
            return std::unexpected(status.error());
    }
    layout.has_dev_notes =
        versions.add_dev_notes_to_ftext() && !package.summary.is_filter_editor_only();
    if (layout.has_dev_notes) {
        status = visit(layout.dev_notes);
        if (!status)
            return std::unexpected(status.error());
    }
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Base FText does not exactly consume the tagged value",
                                          GSection, reader.position()));
    return layout;
}

/** Own an individual field through the existing raw FString codec. */
lu_status own_field(bool swapped, std::span<const uint8_t> wire, StringPosition part,
                    FStringOwner& out, lu_error* error) {
    lu_fstring_value* value = nullptr;
    const lu_status status =
        lu_fstring_decode(swapped, wire.data() + part.offset, part.size, &value, error);
    if (status == LU_OK)
        out.reset(value);
    return status;
}
} // namespace

lu_status lu_package_get_ftext_base(lu_package* package, const lu_tagged_stream_range* range,
                                    uint32_t ordinal, lu_ftext_base_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<Layout> layout = base_layout(package->package, wire);
            if (!layout)
                return set_error(error, layout.error());
            std::unique_ptr<lu_ftext_base_value> value = std::make_unique<lu_ftext_base_value>();
            value->flags = layout->flags;
            const bool swapped = package->package.byte_swapped;
            using PartOwner = std::pair<StringPosition, FStringOwner*>;
            for (const PartOwner& field_owner : {PartOwner{layout->name_space, &value->name_space},
                                                 {layout->key, &value->key},
                                                 {layout->source, &value->source}}) {
                const lu_status status =
                    own_field(swapped, wire, field_owner.first, *field_owner.second, error);
                if (status != LU_OK)
                    return status;
            }
            if (layout->has_dev_notes) {
                const lu_status status =
                    own_field(swapped, wire, layout->dev_notes, value->dev_notes, error);
                if (status != LU_OK)
                    return status;
            }
            *out = value.release();
            return LU_OK;
        },
        GSection);
}

lu_status lu_ftext_base_get_view(const lu_ftext_base_value* value, lu_ftext_base_view* out,
                                 lu_error* error) {
    if (!value || !out)
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing FText value or output");
    *out = {value->flags, value->name_space.get(), value->key.get(), value->source.get(),
            value->dev_notes.get()};
    if (error)
        lu_error_clear(error);
    return LU_OK;
}

void lu_ftext_base_release(lu_ftext_base_value* value) {
    delete value;
}

lu_status lu_package_set_ftext_base_source(lu_package* package, const lu_tagged_stream_range* range,
                                           uint32_t ordinal, const lu_fstring_value* source,
                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !source)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or source");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<Layout> layout = base_layout(package->package, field->wire());
            if (!layout)
                return set_error(error, layout.error());
            size_t width = 0;
            uint8_t* bytes = nullptr;
            const lu_status encoded =
                lu_fstring_encode(source, package->package.byte_swapped, &bytes, &width, error);
            if (encoded != LU_OK)
                return encoded;
            const std::unique_ptr<uint8_t, decltype(&lu_buffer_release)> owner(bytes,
                                                                               lu_buffer_release);
            if (width != layout->source.size)
                return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                              "FText source edit would change the wire length");
            const size_t offset = field->offset + layout->source.offset;
            if (std::equal(bytes, bytes + width, field->payload.data() + offset))
                return LU_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            std::copy_n(bytes, width, replacement.begin() + static_cast<ptrdiff_t>(offset));
            const ExportEntry& e = package->package.exports.entries()[range->export_index];
            const Status status = package->package.set_export_payload(
                range->export_index, replacement, e.script_serialization_start_offset,
                e.script_serialization_end_offset);
            return status ? LU_OK : set_error(error, status.error());
        },
        GSection);
}

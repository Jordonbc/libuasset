#include "libuasset/libuasset_ftext_base.h"

#include "ftext_history_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

using namespace libuasset::c_api_detail::ftext_wire;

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
constexpr int8_t GHistoryBase = 0;

/** Report a failure through the public error object, if supplied. */
lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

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
    const ValueResult<uint32_t> flags = read_prefix(reader, GHistoryBase, GSection);
    if (!flags)
        return std::unexpected(flags.error());
    layout.flags = *flags;
    for (StringPosition* part : {&layout.name_space, &layout.key, &layout.source}) {
        const ValueResult<StringPosition> field = read_string_position(reader, package.limits);
        if (!field)
            return std::unexpected(field.error());
        *part = *field;
    }
    layout.has_dev_notes =
        versions.add_dev_notes_to_ftext() && !package.summary.is_filter_editor_only();
    if (layout.has_dev_notes) {
        const ValueResult<StringPosition> notes = read_string_position(reader, package.limits);
        if (!notes)
            return std::unexpected(notes.error());
        layout.dev_notes = *notes;
    }
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Base FText does not exactly consume the tagged value",
                                          GSection, reader.position()));
    return layout;
}

} // namespace

lu_status lu_package_get_ftext_base(lu_package* package, const lu_tagged_stream_range* range,
                                    uint32_t ordinal, lu_ftext_base_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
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
                const lu_status status = own_field(swapped, wire, field_owner.first,
                                                   package->package.limits, *field_owner.second,
                                                   error);
                if (status != LU_OK)
                    return status;
            }
            if (layout->has_dev_notes) {
                const lu_status status = own_field(swapped, wire, layout->dev_notes,
                                                   package->package.limits, value->dev_notes,
                                                   error);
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
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!value || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing FText value or output");
            *out = {value->flags, value->name_space.get(), value->key.get(), value->source.get(),
                    value->dev_notes.get()};
            return LU_OK;
        },
        GSection);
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
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<Layout> layout = base_layout(package->package, field->wire());
            if (!layout)
                return set_error(error, layout.error());
            return replace_field(package->package, range->export_index, *field, layout->source,
                                 source, error, GSection);
        },
        GSection);
}

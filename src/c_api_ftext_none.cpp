#include "libuasset/libuasset_ftext_none.h"

#include "ftext_history_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::c_api_detail::ftext_wire;

/** Owned lossless value for explicit None, including its optional stored text. */
struct lu_ftext_none_value {
    uint32_t flags = 0;
    bool marker_serialized = false;
    FStringOwner invariant_string{nullptr, lu_fstring_release};
};

namespace {

constexpr const char* GSection = "ftext-none";
constexpr int8_t GHistoryNone = -1;
/** FEditorObjectVersion::CultureInvariantTextSerializationKeyStability. */
constexpr int32_t GInvariantKeyStability =
    custom_version::kEditorCultureInvariantTextSerializationKeyStability;
constexpr uint32_t GNoString = 0;
constexpr uint32_t GPresentString = 1;

/** Exact None layout and optional invariant FString range. */
struct NoneLayout {
    uint32_t flags = 0;
    bool marker_serialized = false;
    std::optional<StringPosition> invariant_string;
};

/** Validate None using only the stored custom-version entry and u32 marker. */
ValueResult<NoneLayout> none_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<uint32_t> flags = read_prefix(reader, GHistoryNone, GSection, true);
    if (!flags)
        return std::unexpected(flags.error());
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    NoneLayout result{};
    result.flags = *flags;
    // An absent or older Dev-Editor entry means no serialized marker.
    result.marker_serialized =
        versions.custom_at_least(kEditorObjectVersionKey, GInvariantKeyStability);
    if (result.marker_serialized) {
        uint32_t marker = GNoString;
        const Status status = reader.read_u32(marker);
        if (!status)
            return std::unexpected(status.error());
        if (marker != GNoString && marker != GPresentString)
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FText invariant string marker must be 0 or 1",
                                              GSection));
        if (marker == GPresentString) {
            const ValueResult<StringPosition> part =
                read_string_position(reader, package.limits);
            if (!part)
                return std::unexpected(part.error());
            result.invariant_string = *part;
        }
    }
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "None FText does not consume the full tagged value",
                                          GSection, reader.position()));
    return result;
}
} // namespace

lu_status lu_package_get_ftext_none(lu_package* package, const lu_tagged_stream_range* range,
                                    uint32_t ordinal, lu_ftext_none_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or None FText output", GSection);
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<NoneLayout> parsed = none_layout(package->package, wire);
            if (!parsed)
                return set_error(error, parsed.error());
            std::unique_ptr<lu_ftext_none_value> value = std::make_unique<lu_ftext_none_value>();
            value->flags = parsed->flags;
            value->marker_serialized = parsed->marker_serialized;
            if (parsed->invariant_string) {
                const lu_status status =
                    own_field(package->package.byte_swapped, wire, *parsed->invariant_string,
                              package->package.limits, value->invariant_string, error);
                if (status != LU_OK)
                    return status;
            }
            *out = value.release();
            return LU_OK;
        },
        GSection);
}

lu_status lu_ftext_none_get_view(const lu_ftext_none_value* value, lu_ftext_none_view* out,
                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!value || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing None FText value or output", GSection);
            *out = {value->flags, static_cast<uint8_t>(value->marker_serialized),
                    value->invariant_string.get()};
            return LU_OK;
        },
        GSection);
}

void lu_ftext_none_release(lu_ftext_none_value* value) {
    delete value;
}

lu_status lu_package_set_ftext_none_string(lu_package* package, const lu_tagged_stream_range* range,
                                           uint32_t ordinal, const lu_fstring_value* text,
                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !text)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or invariant string", GSection);
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<NoneLayout> parsed = none_layout(package->package, field->wire());
            if (!parsed)
                return set_error(error, parsed.error());
            if (!parsed->invariant_string)
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "None FText does not store an invariant string", GSection);
            return replace_field(package->package, range->export_index, *field,
                                 *parsed->invariant_string, text, error, GSection);
        },
        GSection);
}

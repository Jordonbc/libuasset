// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/ftext.h>

#include "api/advanced/property/ftext_history_wire.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_layout_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_detail;
using namespace libuasset::c_api_detail::ftext_wire;

/** Owned lossless value for explicit None, including its optional stored text. */
struct uasset_ftext_none_value {
    uint32_t flags = 0;
    bool marker_serialized = false;
    FStringOwner invariant_string{nullptr, uasset_fstring_release};
};

namespace {

constexpr const char* GSection = "ftext-none";

} // namespace

uasset_status uasset_package_get_ftext_none(uasset_package* package,
                                            const uasset_tagged_stream_range* range,
                                            uint32_t ordinal, uasset_ftext_none_value** out,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or None FText output", GSection);
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<NoneLayout> parsed = parse_none_layout(package->package, wire);
            if (!parsed)
                return set_error(error, parsed.error());
            std::unique_ptr<uasset_ftext_none_value> value =
                std::make_unique<uasset_ftext_none_value>();
            value->flags = parsed->flags;
            value->marker_serialized = parsed->marker_serialized;
            if (parsed->invariant_string) {
                const uasset_status status =
                    own_field(package->package.byte_swapped, wire, *parsed->invariant_string,
                              package->package.limits, value->invariant_string, error);
                if (status != UASSET_OK)
                    return status;
            }
            *out = value.release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_ftext_none_get_view(const uasset_ftext_none_value* value,
                                         uasset_ftext_none_view* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing None FText value or output", GSection);
            *out = {value->flags, static_cast<uint8_t>(value->marker_serialized),
                    value->invariant_string.get()};
            return UASSET_OK;
        },
        GSection);
}

void uasset_ftext_none_release(uasset_ftext_none_value* value) {
    delete value;
}

uasset_status uasset_package_set_ftext_none_string(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t ordinal,
                                                   const uasset_fstring_value* text,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !text)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or invariant string", GSection);
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<NoneLayout> parsed =
                parse_none_layout(package->package, field->wire());
            if (!parsed)
                return set_error(error, parsed.error());
            if (!parsed->invariant_string)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "None FText does not store an invariant string", GSection);
            return replace_field(package->package, range->export_index, *field,
                                 *parsed->invariant_string, text, error, GSection);
        },
        GSection);
}

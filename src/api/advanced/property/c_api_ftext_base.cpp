// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/ftext.h>

#include "api/advanced/property/ftext_history_wire.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_layout_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_detail;
using namespace libuasset::c_api_detail::ftext_wire;

/** Owned stored Base history and all of its lossless FString fields. */
struct uasset_ftext_base_value {
    uint32_t flags = 0;
    FStringOwner name_space{nullptr, uasset_fstring_release};
    FStringOwner key{nullptr, uasset_fstring_release};
    FStringOwner source{nullptr, uasset_fstring_release};
    FStringOwner dev_notes{nullptr, uasset_fstring_release};
};

namespace {

constexpr const char* GSection = "ftext-base";

/** Report a failure through the public error object, if supplied. */
uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

} // namespace

uasset_status uasset_package_get_ftext_base(uasset_package* package,
                                            const uasset_tagged_stream_range* range,
                                            uint32_t ordinal, uasset_ftext_base_value** out,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<BaseLayout> layout = parse_base_layout(package->package, wire);
            if (!layout)
                return set_error(error, layout.error());
            std::unique_ptr<uasset_ftext_base_value> value =
                std::make_unique<uasset_ftext_base_value>();
            value->flags = layout->flags;
            const bool swapped = package->package.byte_swapped;
            using PartOwner = std::pair<StringPosition, FStringOwner*>;
            for (const PartOwner& field_owner : {PartOwner{layout->name_space, &value->name_space},
                                                 {layout->key, &value->key},
                                                 {layout->source, &value->source}}) {
                const uasset_status status =
                    own_field(swapped, wire, field_owner.first, package->package.limits,
                              *field_owner.second, error);
                if (status != UASSET_OK)
                    return status;
            }
            if (layout->has_dev_notes) {
                const uasset_status status =
                    own_field(swapped, wire, layout->dev_notes, package->package.limits,
                              value->dev_notes, error);
                if (status != UASSET_OK)
                    return status;
            }
            *out = value.release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_ftext_base_get_view(const uasset_ftext_base_value* value,
                                         uasset_ftext_base_view* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing FText value or output");
            *out = {value->flags, value->name_space.get(), value->key.get(), value->source.get(),
                    value->dev_notes.get()};
            return UASSET_OK;
        },
        GSection);
}

void uasset_ftext_base_release(uasset_ftext_base_value* value) {
    delete value;
}

uasset_status uasset_package_set_ftext_base_source(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t ordinal,
                                                   const uasset_fstring_value* source,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !source)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or source");
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<BaseLayout> layout =
                parse_base_layout(package->package, field->wire());
            if (!layout)
                return set_error(error, layout.error());
            return replace_field(package->package, range->export_index, *field, layout->source,
                                 source, error, GSection);
        },
        GSection);
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/ftext.h>

#include "api/advanced/property/ftext_history_wire.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_layout_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_detail;
using namespace libuasset::c_api_detail::ftext_wire;

/** Owned key and copied history fields from one supported StringTableEntry. */
struct uasset_ftext_table_value {
    uint32_t flags = 0;
    uasset_name_ref table_id{};
    FStringOwner key{nullptr, uasset_fstring_release};
};

namespace {
constexpr const char* GSection = "ftext-string-table";
} // namespace

uasset_status uasset_package_get_ftext_table(uasset_package* package,
                                             const uasset_tagged_stream_range* range,
                                             uint32_t ordinal, uasset_ftext_table_value** out,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or FText table output", GSection);
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<TableLayout> table = parse_table_layout(package->package, wire);
            if (!table)
                return set_error(error, table.error());
            std::unique_ptr<uasset_ftext_table_value> value =
                std::make_unique<uasset_ftext_table_value>();
            value->flags = table->flags;
            value->table_id = {table->table_id.index, table->table_id.number};
            const uasset_status status = own_field(package->package.byte_swapped, wire, table->key,
                                                   package->package.limits, value->key, error);
            if (status != UASSET_OK)
                return status;
            *out = value.release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_ftext_table_get_view(const uasset_ftext_table_value* value,
                                          uasset_ftext_table_view* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing FText table value or output", GSection);
            *out = {value->flags, value->table_id, value->key.get()};
            return UASSET_OK;
        },
        GSection);
}

void uasset_ftext_table_release(uasset_ftext_table_value* value) {
    delete value;
}

uasset_status uasset_package_set_ftext_table_key(uasset_package* package,
                                                 const uasset_tagged_stream_range* range,
                                                 uint32_t ordinal, const uasset_fstring_value* key,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !key)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or FText table key", GSection);
            const ValueResult<Field> field =
                locate(package->package, translate_tagged_range(*range), ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<TableLayout> table =
                parse_table_layout(package->package, field->wire());
            if (!table)
                return set_error(error, table.error());
            return replace_field(package->package, range->export_index, *field, table->key, key,
                                 error, GSection);
        },
        GSection);
}

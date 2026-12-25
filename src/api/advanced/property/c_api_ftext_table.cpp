#include <libuasset/advanced/property/ftext.h>

#include "property/ftext_history_wire.h"
#include "property/name_property_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::c_api_detail::ftext_wire;

/** Owned key and copied history fields from one supported StringTableEntry. */
struct lu_ftext_table_value {
    uint32_t flags = 0;
    lu_name_ref table_id{};
    FStringOwner key{nullptr, lu_fstring_release};
};

namespace {
constexpr const char* GSection = "ftext-string-table";
constexpr int8_t GStringTableHistory = 11;

/** A fully validated StringTableEntry history with an editable key range. */
struct TableLayout {
    uint32_t flags;
    NameRef table_id;
    StringPosition key;
};

/** Validate exactly one table ID and key after the common FText prefix. */
ValueResult<TableLayout> table_layout(const Package& package, std::span<const uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<uint32_t> flags = read_prefix(reader, GStringTableHistory, GSection);
    if (!flags)
        return std::unexpected(flags.error());
    const ValueResult<std::span<const uint8_t>> name_bytes =
        reader.read_span(GNamePropertyWireBytes);
    if (!name_bytes)
        return std::unexpected(name_bytes.error());
    const ValueResult<NameRef> id = read_bare_name_property(package, *name_bytes);
    if (!id)
        return std::unexpected(id.error());
    const ValueResult<StringPosition> key = read_string_position(reader, package.limits);
    if (!key)
        return std::unexpected(key.error());
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StringTableEntry does not consume the full tagged value",
                                          GSection, reader.position()));
    return TableLayout{*flags, *id, *key};
}
} // namespace

lu_status lu_package_get_ftext_table(lu_package* package, const lu_tagged_stream_range* range,
                                     uint32_t ordinal, lu_ftext_table_value** out,
                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or FText table output", GSection);
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const std::span<const uint8_t> wire = field->wire();
            const ValueResult<TableLayout> table = table_layout(package->package, wire);
            if (!table)
                return set_error(error, table.error());
            std::unique_ptr<lu_ftext_table_value> value = std::make_unique<lu_ftext_table_value>();
            value->flags = table->flags;
            value->table_id = {table->table_id.index, table->table_id.number};
            const lu_status status = own_field(package->package.byte_swapped, wire, table->key,
                                               package->package.limits, value->key, error);
            if (status != LU_OK)
                return status;
            *out = value.release();
            return LU_OK;
        },
        GSection);
}

lu_status lu_ftext_table_get_view(const lu_ftext_table_value* value, lu_ftext_table_view* out,
                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!value || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing FText table value or output", GSection);
            *out = {value->flags, value->table_id, value->key.get()};
            return LU_OK;
        },
        GSection);
}

void lu_ftext_table_release(lu_ftext_table_value* value) {
    delete value;
}

lu_status lu_package_set_ftext_table_key(lu_package* package, const lu_tagged_stream_range* range,
                                         uint32_t ordinal, const lu_fstring_value* key,
                                         lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !key)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or FText table key", GSection);
            const ValueResult<Field> field =
                locate(package->package, *range, ordinal, false, GSection);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<TableLayout> table = table_layout(package->package, field->wire());
            if (!table)
                return set_error(error, table.error());
            return replace_field(package->package, range->export_index, *field, table->key, key,
                                 error, GSection);
        },
        GSection);
}

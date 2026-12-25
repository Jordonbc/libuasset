#include <libuasset/advanced/property/array.h>

#include <limits>

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr size_t kCountSize = sizeof(int32_t);
constexpr const char* kSection = "numeric-array";

lu_status report(lu_error* e, lu_status status, const char* message) {
    return tagged_error(e, status, message, kSection);
}

bool bytes_needed(const NumericType& type, uint32_t count, size_t& bytes) {
    if (count > ParseLimits{}.max_container_elements ||
        count > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) ||
        count > (std::numeric_limits<size_t>::max() - kCountSize) / type.width)
        return false;
    bytes = kCountSize + static_cast<size_t>(count) * type.width;
    return true;
}

lu_status read_count(const NumericType& type, bool swapped, std::span<const uint8_t> wire,
                     uint32_t& count, lu_error* error) {
    lu_numeric_value value{};
    size_t bytes = 0;
    if (wire.size() < kCountSize ||
        lu_numeric_decode(LU_NUMERIC_INT32, swapped, wire.data(), kCountSize, &value, nullptr) !=
            LU_OK ||
        value.value.i32 < 0 || !bytes_needed(type, static_cast<uint32_t>(value.value.i32), bytes) ||
        bytes != wire.size())
        return report(error, LU_ERROR_MALFORMED_PROPERTY,
                      "Array count is invalid or does not exactly consume the value");
    count = static_cast<uint32_t>(value.value.i32);
    return LU_OK;
}

bool check_values(const NumericType& type, const lu_numeric_value* values, uint32_t count) {
    if (count && !values)
        return false;
    for (uint32_t i = 0; i < count; ++i)
        if (values[i].kind != type.kind)
            return false;
    return true;
}

void encode_checked(const NumericType& type, bool swapped, const lu_numeric_value* values,
                    uint32_t count, uint8_t* wire) {
    // All inputs and widths have been checked before writing.
    lu_numeric_value value{};
    value.kind = LU_NUMERIC_INT32;
    value.value.i32 = static_cast<int32_t>(count);
    lu_numeric_encode(&value, swapped, wire, kCountSize, nullptr);
    for (uint32_t i = 0; i < count; ++i)
        lu_numeric_encode(&values[i], swapped, wire + kCountSize + i * type.width, type.width,
                          nullptr);
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    const NumericType* type;
    std::span<const uint8_t> wire() const {
        return payload.subspan(offset, size);
    }
};

ValueResult<Field> find_array(const Package& package, const lu_tagged_stream_range& range,
                              uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid array ordinal", kSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    const auto unsupported = [] {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported standard numeric array",
                                          kSection));
    };
    if (tag.root_type_name != "ArrayProperty" || !tag.has_value_bytes || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects))
        return unsupported();

    const NumericType* type = nullptr;
    if (tag.modern) {
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number || root.children.size() != 1)
            return unsupported();
        const TypeNameNode& inner = root.children.front();
        if (inner.name.number || !inner.children.empty())
            return unsupported();
        type = numeric_type(inner.name_text);
    } else {
        if (tag.legacy_type.number || !tag.has_legacy_inner_type || tag.legacy_inner_type.number)
            return unsupported();
        const ValueResult<std::string> inner = package.names.resolve_utf8(tag.legacy_inner_type);
        if (!inner)
            return std::unexpected(inner.error());
        type = numeric_type(*inner);
    }
    if (!type)
        return unsupported();
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size), type};
}
} // namespace

lu_status lu_numeric_array_wire_size(uint32_t kind, uint32_t count, size_t* out_size,
                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const NumericType* type = numeric_type(kind);
            size_t size = 0;
            if (!out_size || !type || !bytes_needed(*type, count, size))
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Invalid array kind, count or output");
            *out_size = size;
            return LU_OK;
        },
        kSection);
}

lu_status lu_numeric_array_decode(uint32_t kind, uint8_t swapped, const uint8_t* data, size_t size,
                                  lu_numeric_value* values, uint32_t capacity, uint32_t* out_count,
                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const NumericType* type = numeric_type(kind);
            if (!type || swapped > 1 || !data || !out_count || (!values && capacity))
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Invalid array input or output");
            uint32_t count = 0;
            const lu_status status = read_count(*type, swapped != 0, {data, size}, count, error);
            if (status != LU_OK)
                return status;
            if (values && capacity < count)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Array output is too small");
            if (values)
                for (uint32_t i = 0; i < count; ++i)
                    lu_numeric_decode(kind, swapped, data + kCountSize + i * type->width,
                                      type->width, &values[i], nullptr);
            *out_count = count;
            return LU_OK;
        },
        kSection);
}

lu_status lu_numeric_array_encode(uint32_t kind, uint8_t swapped, const lu_numeric_value* values,
                                  uint32_t count, uint8_t* out, size_t size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const NumericType* type = numeric_type(kind);
            size_t expected = 0;
            if (!type || swapped > 1 || !out || !bytes_needed(*type, count, expected) ||
                expected != size || !check_values(*type, values, count))
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Invalid array kind, count or output");
            encode_checked(*type, swapped != 0, values, count, out);
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_get_numeric_array(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, lu_numeric_value* values,
                                       uint32_t capacity, uint32_t* out_count, uint32_t* out_kind,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out_count || !out_kind)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const ValueResult<Field> field = find_array(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const lu_status status = lu_numeric_array_decode(
                field->type->kind, package->package.byte_swapped, field->wire().data(), field->size,
                values, capacity, out_count, error);
            if (status == LU_OK)
                *out_kind = field->type->kind;
            return status;
        },
        kSection);
}

lu_status lu_package_set_numeric_array(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint32_t kind,
                                       const lu_numeric_value* values, uint32_t count,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const ValueResult<Field> field = find_array(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            uint32_t stored = 0;
            const bool swapped = package->package.byte_swapped;
            const lu_status status =
                read_count(*field->type, swapped, field->wire(), stored, error);
            if (status != LU_OK)
                return status;
            if (kind != field->type->kind || count != stored ||
                !check_values(*field->type, values, count))
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Replacement changes array kind or count");
            if (count == 0)
                return LU_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            encode_checked(*field->type, swapped, values, count,
                           replacement.data() + field->offset);
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? LU_OK : set_error(error, result.error());
        },
        kSection);
}

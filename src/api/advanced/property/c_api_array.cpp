// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/array.h>

#include <limits>
#include <span>
#include <vector>

#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "property/numeric_scalar_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr size_t GCountSize = sizeof(int32_t);
constexpr const char* GSection = "numeric-array";

uasset_status report(uasset_error* e, uasset_status status, const char* message) {
    return tagged_error(e, status, message, GSection);
}

bool bytes_needed(const NumericType& type, uint32_t count, size_t& bytes) {
    if (count > ParseLimits{}.max_container_elements ||
        count > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) ||
        count > (std::numeric_limits<size_t>::max() - GCountSize) / type.width)
        return false;
    bytes = GCountSize + static_cast<size_t>(count) * type.width;
    return true;
}

uasset_status read_count(const NumericType& type, bool swapped, std::span<const uint8_t> wire,
                         uint32_t& count, uasset_error* error) {
    if (wire.size() < GCountSize)
        return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                      "Array count is invalid or does not exactly consume the value");
    const NumericType* int32_type = numeric_type_from_public(UASSET_NUMERIC_INT32);
    const ValueResult<NumericValue> value =
        decode_numeric_scalar(*int32_type, swapped, wire.first(GCountSize));
    size_t bytes = 0;
    if (!value || value->value.i32 < 0 ||
        !bytes_needed(type, static_cast<uint32_t>(value->value.i32), bytes) || bytes != wire.size())
        return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                      "Array count is invalid or does not exactly consume the value");
    count = static_cast<uint32_t>(value->value.i32);
    return UASSET_OK;
}

bool check_values(const NumericType& type, const uasset_numeric_value* values, uint32_t count) {
    if (count && !values)
        return false;
    for (uint32_t i = 0; i < count; ++i) {
        const NumericValue translated = numeric_value_from_public(values[i]);
        if (translated.kind != type.kind)
            return false;
    }
    return true;
}

void encode_checked(const NumericType& type, bool swapped, const uasset_numeric_value* values,
                    uint32_t count, uint8_t* wire) {
    // All inputs and widths have been checked before writing.
    NumericValue value{};
    value.kind = NumericKind::int32;
    value.value.i32 = static_cast<int32_t>(count);
    (void)encode_numeric_scalar(*numeric_type(NumericKind::int32), swapped, value,
                                std::span<uint8_t>(wire, GCountSize));
    for (uint32_t i = 0; i < count; ++i)
        (void)encode_numeric_scalar(
            type, swapped, numeric_value_from_public(values[i]),
            std::span<uint8_t>(wire + GCountSize + i * type.width, type.width));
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

ValueResult<Field> find_array(const Package& package, const uasset_tagged_stream_range& range,
                              uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid array ordinal", GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    const auto unsupported = [] {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported standard numeric array",
                                          GSection));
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

uasset_status uasset_numeric_array_wire_size(uint32_t kind, uint32_t count, size_t* out_size,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const NumericType* type = numeric_type_from_public(kind);
            size_t size = 0;
            if (!out_size || !type || !bytes_needed(*type, count, size))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid array kind, count or output");
            *out_size = size;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_numeric_array_decode(uint32_t kind, uint8_t swapped, const uint8_t* data,
                                          size_t size, uasset_numeric_value* values,
                                          uint32_t capacity, uint32_t* out_count,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const NumericType* type = numeric_type_from_public(kind);
            if (!type || swapped > 1 || !data || !out_count || (!values && capacity))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid array input or output");
            uint32_t count = 0;
            const uasset_status status =
                read_count(*type, swapped != 0, {data, size}, count, error);
            if (status != UASSET_OK)
                return status;
            if (values && capacity < count)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Array output is too small");
            if (values)
                for (uint32_t i = 0; i < count; ++i) {
                    const ValueResult<NumericValue> decoded = decode_numeric_scalar(
                        *type, swapped != 0, {data + GCountSize + i * type->width, type->width});
                    if (!decoded)
                        return set_error(error, decoded.error());
                    values[i] = public_numeric_value(*decoded);
                }
            *out_count = count;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_numeric_array_encode(uint32_t kind, uint8_t swapped,
                                          const uasset_numeric_value* values, uint32_t count,
                                          uint8_t* out, size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const NumericType* type = numeric_type_from_public(kind);
            size_t expected = 0;
            if (!type || swapped > 1 || !out || !bytes_needed(*type, count, expected) ||
                expected != size || !check_values(*type, values, count))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid array kind, count or output");
            encode_checked(*type, swapped != 0, values, count, out);
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_get_numeric_array(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uasset_numeric_value* values,
                                               uint32_t capacity, uint32_t* out_count,
                                               uint32_t* out_kind, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out_count || !out_kind)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<Field> field = find_array(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const uasset_status status = uasset_numeric_array_decode(
                public_numeric_kind(field->type->kind), package->package.byte_swapped,
                field->wire().data(), field->size, values, capacity, out_count, error);
            if (status == UASSET_OK)
                *out_kind = public_numeric_kind(field->type->kind);
            return status;
        },
        GSection);
}

uasset_status uasset_package_set_numeric_array(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uint32_t kind,
                                               const uasset_numeric_value* values, uint32_t count,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const ValueResult<Field> field = find_array(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            uint32_t stored = 0;
            const bool swapped = package->package.byte_swapped;
            const uasset_status status =
                read_count(*field->type, swapped, field->wire(), stored, error);
            if (status != UASSET_OK)
                return status;
            const std::optional<NumericKind> requested = numeric_kind_from_public(kind);
            if (!requested || *requested != field->type->kind || count != stored ||
                !check_values(*field->type, values, count))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Replacement changes array kind or count");
            if (count == 0)
                return UASSET_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            encode_checked(*field->type, swapped, values, count,
                           replacement.data() + field->offset);
            const ExportEntry& entry = package->package.exports[range->export_index];
            const Status result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? UASSET_OK : set_error(error, result.error());
        },
        GSection);
}

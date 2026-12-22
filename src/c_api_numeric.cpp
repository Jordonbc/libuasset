#include "libuasset/libuasset_numeric.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>

#include "c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

/** Name/width table shared by direct and tagged dispatch; never guess from Size. */
struct NumericType {
    lu_numeric_kind kind;
    std::string_view name;
    std::size_t width;
};

constexpr NumericType GNumericTypes[]{{LU_NUMERIC_INT8, "Int8Property", sizeof(int8_t)},
                                      {LU_NUMERIC_INT16, "Int16Property", sizeof(int16_t)},
                                      {LU_NUMERIC_INT32, "IntProperty", sizeof(int32_t)},
                                      {LU_NUMERIC_INT64, "Int64Property", sizeof(int64_t)},
                                      {LU_NUMERIC_UINT16, "UInt16Property", sizeof(uint16_t)},
                                      {LU_NUMERIC_UINT32, "UInt32Property", sizeof(uint32_t)},
                                      {LU_NUMERIC_UINT64, "UInt64Property", sizeof(uint64_t)},
                                      {LU_NUMERIC_FLOAT, "FloatProperty", sizeof(float)},
                                      {LU_NUMERIC_DOUBLE, "DoubleProperty", sizeof(double)}};

static_assert(sizeof(float) == sizeof(uint32_t) && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == sizeof(uint64_t) && std::numeric_limits<double>::is_iec559);
static_assert(std::endian::native == std::endian::little ||
              std::endian::native == std::endian::big);

/** Transfer scalar object representation without arithmetic or float conversion. */
void transfer_scalar(const void* src, void* dst, std::size_t width, bool swapped) {
    std::array<uint8_t, sizeof(uint64_t)> bytes{};
    std::memcpy(bytes.data(), src, width);
    if (swapped != (std::endian::native == std::endian::big)) {
        std::reverse(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(width));
    }
    std::memcpy(dst, bytes.data(), width);
}

/** Start the selected union member's lifetime before populating its bytes. */
void select_member(lu_numeric_value& result, lu_numeric_kind kind) {
    result.kind = static_cast<uint32_t>(kind);
    switch (kind) {
    case LU_NUMERIC_INT8:
        result.value.i8 = 0;
        break;
    case LU_NUMERIC_INT16:
        result.value.i16 = 0;
        break;
    case LU_NUMERIC_INT32:
        result.value.i32 = 0;
        break;
    case LU_NUMERIC_INT64:
        result.value.i64 = 0;
        break;
    case LU_NUMERIC_UINT16:
        result.value.u16 = 0;
        break;
    case LU_NUMERIC_UINT32:
        result.value.u32 = 0;
        break;
    case LU_NUMERIC_UINT64:
        result.value.u64 = 0;
        break;
    case LU_NUMERIC_FLOAT:
        result.value.f32 = 0;
        break;
    case LU_NUMERIC_DOUBLE:
        result.value.f64 = 0;
        break;
    }
}

constexpr const char* kNumericSection = "numeric-property";

lu_status numeric_error(lu_error* error, lu_status code, const char* description) noexcept {
    return tagged_error(error, code, description, kNumericSection);
}

/** Locate a numeric scalar only within a caller-declared tagged stream. */
struct Field {
    std::span<const uint8_t> export_bytes;
    const NumericType* type;
    std::size_t offset;
};

ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal) {
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Numeric property index is outside the stream"));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    const NumericType* type = nullptr;
    for (const NumericType& candidate : GNumericTypes) {
        if (candidate.name == tag.root_type_name) {
            type = &candidate;
            break;
        }
    }
    if (!type || !tag.has_value_bytes || tag.has_binary_or_native_serialize ||
        tag.has_unknown_flags ||
        (tag.modern &&
         (!tag.type_tree.front().children.empty() || tag.type_tree.front().name.number != 0)) ||
        (!tag.modern && tag.legacy_type.number != 0)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported plain numeric scalar"));
    }
    if (tag.value_size != type->width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored Size differs from the numeric type's width",
                                          "numeric-property", tag.tag_offset));
    }
    return Field{parsed->payload, type, static_cast<std::size_t>(range.offset + tag.value_offset)};
}

} // namespace

lu_status lu_numeric_decode(uint32_t kind, uint8_t swapped, const uint8_t* data, size_t size,
                            lu_numeric_value* out, lu_error* error) {
    if (error != nullptr)
        lu_error_clear(error);
    if (!out || !data || swapped > 1)
        return numeric_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid scalar input");
    for (const NumericType& type : GNumericTypes) {
        if (kind != type.kind)
            continue;
        if (size != type.width)
            return numeric_error(error, LU_ERROR_MALFORMED_PROPERTY, "Wrong scalar wire width");
        lu_numeric_value result{};
        select_member(result, type.kind);
        transfer_scalar(data, &result.value, size, swapped != 0);
        std::memcpy(out, &result, sizeof(result));
        return LU_OK;
    }
    return numeric_error(error, LU_ERROR_INVALID_ARGUMENT, "Unknown numeric kind");
}

lu_status lu_numeric_encode(const lu_numeric_value* value, uint8_t swapped, uint8_t* out,
                            size_t size, lu_error* error) {
    if (error != nullptr)
        lu_error_clear(error);
    if (!value || !out || swapped > 1)
        return numeric_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid scalar output");
    for (const NumericType& type : GNumericTypes) {
        if (value->kind != type.kind)
            continue;
        if (size != type.width)
            return numeric_error(error, LU_ERROR_INVALID_ARGUMENT, "Wrong scalar output width");
        transfer_scalar(&value->value, out, size, swapped != 0);
        return LU_OK;
    }
    return numeric_error(error, LU_ERROR_INVALID_ARGUMENT, "Unknown numeric kind");
}

lu_status lu_package_get_numeric_property(lu_package* package, const lu_tagged_stream_range* range,
                                          uint32_t property_index, lu_numeric_value* out,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return numeric_error(error, LU_ERROR_INVALID_ARGUMENT,
                                     "Missing package, range, or output");
            const ValueResult<Field> field = locate(package->package, *range, property_index);
            if (!field)
                return set_error(error, field.error());
            return lu_numeric_decode(field->type->kind, package->package.byte_swapped,
                                     field->export_bytes.data() + field->offset, field->type->width,
                                     out, error);
        },
        kNumericSection, "Unexpected numeric property error");
}

lu_status lu_package_set_numeric_property(lu_package* package, const lu_tagged_stream_range* range,
                                          uint32_t property_index, const lu_numeric_value* value,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !value)
                return numeric_error(error, LU_ERROR_INVALID_ARGUMENT,
                                     "Missing package, range, or value");
            const ValueResult<Field> field = locate(package->package, *range, property_index);
            if (!field)
                return set_error(error, field.error());
            if (value->kind != field->type->kind)
                return numeric_error(error, LU_ERROR_INVALID_ARGUMENT,
                                     "Replacement numeric kind does not match the tag");
            std::vector<uint8_t> replacement(field->export_bytes.begin(),
                                             field->export_bytes.end());
            const lu_status encoded =
                lu_numeric_encode(value, package->package.byte_swapped,
                                  replacement.data() + field->offset, field->type->width, error);
            if (encoded != LU_OK)
                return encoded;
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? LU_OK : set_error(error, result.error());
        },
        kNumericSection, "Unexpected numeric property error");
}

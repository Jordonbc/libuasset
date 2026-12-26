#include <libuasset/advanced/property/bool.h>

#include <cstring>
#include <span>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "property/bool_scalar_codec.h"
#include "property/property_values.h"
#include "property/typed_property_access.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using libuasset::GValueKindBool;

namespace {
constexpr const char* kSection = "bool-property";
constexpr uint8_t kTrue = 1;
constexpr unsigned GBool32Width = 4U;

uasset_status report(uasset_error* error, uasset_status status, const char* description) noexcept {
    return tagged_error(error, status, description, kSection);
}

uint8_t field_bool(const BoolPropertyField& field) noexcept {
    return (field.export_bytes[field.offset] & field.mask) ? kTrue : 0;
}
} // namespace

uasset_status uasset_bool_value_decode(const uint8_t* data, size_t size, uint8_t* out,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!data || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing bool input or output");
            const ValueResult<uint8_t> decoded = decode_bool_scalar({data, size});
            if (!decoded)
                return set_error(error, decoded.error());
            *out = *decoded;
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_archive_bool_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                         uint8_t* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!data || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing archive bool input or output");
            if (size != GBool32Width)
                return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                              "Generic archive bool requires exactly four bytes");
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped != 0U);
            bool value = false;
            if (!reader.read_bool32(value))
                return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                              "Generic archive bool must be 0 or 1");
            *out = value ? kTrue : 0U;
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_bool_property_value_get(const uasset_property_value* value,
                                             uint32_t node_index, uint8_t* out,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing property value or bool output");
            uasset_value_node_info info;
            std::memset(&info, 0, sizeof(info));
            const uasset_status status =
                uasset_property_value_get_node(value, node_index, &info, error);
            if (status != UASSET_OK)
                return status;
            if (info.kind != GValueKindBool)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Property value node is not a decoded Boolean value");
            *out = info.boolean != 0U ? kTrue : 0U;
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_bool_value_encode(uint8_t value, uint8_t* out, size_t size,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Expected 0 or 1 and one output byte");
            const Status encoded = encode_bool_scalar(value, {out, size});
            if (!encoded)
                return set_error(error, encoded.error());
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_archive_bool_encode(uint8_t value, uint8_t swapped, uint8_t* out, size_t size,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || swapped > 1U || size != GBool32Width || value > kTrue) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Expected 0 or 1, a byte order and four output bytes");
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_bool32(value != 0U);
            std::memcpy(out, writer.bytes().data(), GBool32Width);
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_get_bool_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uint8_t* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<BoolPropertyField> field = locate_bool_property_field(
                package->package, translate_tagged_range(*range), ordinal);
            if (!field)
                return set_error(error, field.error());
            *out = field_bool(*field);
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_set_bool_property(uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               uint32_t ordinal, uint8_t value,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || value > kTrue)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package or invalid bool input");
            const ValueResult<BoolPropertyField> field = locate_bool_property_field(
                package->package, translate_tagged_range(*range), ordinal);
            if (!field)
                return set_error(error, field.error());
            if (field_bool(*field) == value)
                return UASSET_OK;
            std::vector<uint8_t> replacement = copy_export_payload(field->export_bytes);
            uint8_t& encoded = replacement[field->offset];
            encoded = static_cast<uint8_t>((encoded & ~field->mask) | (value ? field->mask : 0));
            const Status result = commit_export_payload(package->package, range->export_index,
                                                        std::move(replacement));
            return result ? UASSET_OK : set_error(error, result.error());
        },
        kSection);
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/numeric.h>

#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "property/numeric_scalar_codec.h"
#include "property/typed_property_access.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GNumericSection = "numeric-property";

uasset_status numeric_error(uasset_error* error, uasset_status code,
                            const char* description) noexcept {
    return tagged_error(error, code, description, GNumericSection);
}

} // namespace

uasset_status uasset_numeric_decode(uint32_t kind, uint8_t swapped, const uint8_t* data,
                                    size_t size, uasset_numeric_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!out || !data || swapped > 1)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid scalar input");
            const NumericType* type = numeric_type_from_public(kind);
            if (type == nullptr)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Unknown numeric kind");
            const ValueResult<NumericValue> result =
                decode_numeric_scalar(*type, swapped != 0, std::span<const uint8_t>(data, size));
            if (!result)
                return set_error(error, result.error());
            *out = public_numeric_value(*result);
            return UASSET_OK;
        },
        GNumericSection, "Unexpected numeric scalar decode error");
}

uasset_status uasset_numeric_encode(const uasset_numeric_value* value, uint8_t swapped,
                                    uint8_t* out, size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out || swapped > 1)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid scalar output");
            const NumericType* type = numeric_type_from_public(value->kind);
            if (type == nullptr)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Unknown numeric kind");
            if (size != type->width) {
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     "Wrong scalar output width");
            }
            const NumericValue translated = numeric_value_from_public(*value);
            const Status result = encode_numeric_scalar(*type, swapped != 0, translated,
                                                        std::span<uint8_t>(out, size));
            return result ? UASSET_OK : set_error(error, result.error());
        },
        GNumericSection, "Unexpected numeric scalar encode error");
}

uasset_status uasset_package_get_numeric_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t property_index,
                                                  uasset_numeric_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     "Missing package, range, or output");
            const ValueResult<NumericPropertyField> field = locate_numeric_property_field(
                package->package, translate_tagged_range(*range), property_index);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<NumericValue> value = decode_numeric_scalar(
                *field->type, package->package.byte_swapped,
                field->export_bytes.subspan(field->offset, field->type->width));
            if (!value)
                return set_error(error, value.error());
            *out = public_numeric_value(*value);
            return UASSET_OK;
        },
        GNumericSection, "Unexpected numeric property error");
}

uasset_status uasset_package_set_numeric_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t property_index,
                                                  const uasset_numeric_value* value,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !value)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     "Missing package, range, or value");
            const ValueResult<NumericPropertyField> field = locate_numeric_property_field(
                package->package, translate_tagged_range(*range), property_index);
            if (!field)
                return set_error(error, field.error());
            const NumericValue translated = numeric_value_from_public(*value);
            if (translated.kind != field->type->kind)
                return numeric_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     "Replacement numeric kind does not match the tag");
            std::vector<uint8_t> replacement = copy_export_payload(field->export_bytes);
            const Status encoded = encode_numeric_scalar(
                *field->type, package->package.byte_swapped, translated,
                std::span<uint8_t>(replacement.data() + field->offset, field->type->width));
            if (!encoded)
                return set_error(error, encoded.error());
            const Status result = commit_export_payload(package->package, range->export_index,
                                                        std::move(replacement));
            return result ? UASSET_OK : set_error(error, result.error());
        },
        GNumericSection, "Unexpected numeric property error");
}

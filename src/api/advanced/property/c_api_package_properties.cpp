// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_numeric_internal.h"
#include "property/numeric_scalar_codec.h"
#include "property/object_property_frame.h"
#include "property/typed_property_access.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package-properties";

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

uasset_status missing_property(uasset_error* error, uint32_t ordinal) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             "Property ordinal " + std::to_string(ordinal) + " is out of range",
                             GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_property_count(uasset_package* package, uint32_t export_index,
                                            uint32_t* out_count, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package property count failure", [&]() -> uasset_status {
            if (package == nullptr || out_count == nullptr) {
                return invalid(error, "Package and count output must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::ObjectPropertyFrameRead> frame =
                libuasset::read_export_property_frame(package->package, export_index);
            if (!frame) {
                set_error(error, frame.error());
                return status_from_category(frame.error().category);
            }
            if (frame->parsed.properties.empty()) {
                return make_error_status(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                         ErrorCategory::malformed_property,
                                         "Parsed property stream has no terminator", GSection);
            }
            *out_count = static_cast<uint32_t>(frame->parsed.properties.size() - 1U);
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_property_name(uasset_package* package, uint32_t export_index,
                                               uint32_t ordinal, uasset_string* out_name,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property name query failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr) {
                return invalid(error, "Package and output string must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::ObjectPropertyFrameRead> frame =
                libuasset::read_export_property_frame(package->package, export_index);
            if (!frame) {
                set_error(error, frame.error());
                return status_from_category(frame.error().category);
            }
            const std::vector<libuasset::TaggedPropertyTag>& tags = frame->parsed.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator) {
                return missing_property(error, ordinal);
            }
            return make_uasset_string(tags[ordinal].name_text, out_name, error);
        });
}

uasset_status uasset_package_get_property_bool(uasset_package* package, uint32_t export_index,
                                               uint32_t ordinal, uint8_t* out_value,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected bool property query failure", [&]() -> uasset_status {
            if (package == nullptr || out_value == nullptr) {
                return invalid(error, "Package and bool output must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::BoolPropertyField> field =
                libuasset::locate_bool_property_field(package->package, export_index, ordinal);
            if (!field) {
                set_error(error, field.error());
                return status_from_category(field.error().category);
            }
            *out_value = (field->export_bytes[field->offset] & field->mask) ? 1U : 0U;
            return UASSET_OK;
        });
}

uasset_status uasset_package_set_property_bool(uasset_package* package, uint32_t export_index,
                                               uint32_t ordinal, uint8_t value,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected bool property mutation failure", [&]() -> uasset_status {
            if (package == nullptr || value > 1U) {
                return invalid(error, "Package must be non-NULL and bool value 0 or 1");
            }
            const libuasset::ValueResult<libuasset::BoolPropertyField> field =
                libuasset::locate_bool_property_field(package->package, export_index, ordinal);
            if (!field) {
                set_error(error, field.error());
                return status_from_category(field.error().category);
            }
            const uint8_t current = (field->export_bytes[field->offset] & field->mask) ? 1U : 0U;
            if (current == value) {
                return UASSET_OK;
            }
            std::vector<uint8_t> replacement = libuasset::copy_export_payload(field->export_bytes);
            uint8_t& byte = replacement[field->offset];
            byte = static_cast<uint8_t>((byte & ~field->mask) | (value != 0U ? field->mask : 0U));
            const libuasset::Status result = libuasset::commit_export_payload(
                package->package, export_index, std::move(replacement));
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_property_int32(uasset_package* package, uint32_t export_index,
                                                uint32_t ordinal, int32_t* out_value,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected int32 property query failure", [&]() -> uasset_status {
            if (package == nullptr || out_value == nullptr) {
                return invalid(error, "Package and int32 output must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::NumericPropertyField> field =
                libuasset::locate_numeric_property_field(package->package, export_index, ordinal);
            if (!field) {
                set_error(error, field.error());
                return status_from_category(field.error().category);
            }
            if (field->type->kind != libuasset::NumericKind::int32) {
                return invalid(error, "Property is not a plain IntProperty");
            }
            const libuasset::ValueResult<libuasset::NumericValue> decoded =
                libuasset::decode_numeric_scalar(
                    *field->type, package->package.byte_swapped != 0,
                    field->export_bytes.subspan(field->offset, field->type->width));
            if (!decoded) {
                set_error(error, decoded.error());
                return status_from_category(decoded.error().category);
            }
            *out_value = decoded->value.i32;
            return UASSET_OK;
        });
}

uasset_status uasset_package_set_property_int32(uasset_package* package, uint32_t export_index,
                                                uint32_t ordinal, int32_t value,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected int32 property mutation failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return invalid(error, "Package must be non-NULL");
            }
            const libuasset::ValueResult<libuasset::NumericPropertyField> field =
                libuasset::locate_numeric_property_field(package->package, export_index, ordinal);
            if (!field) {
                set_error(error, field.error());
                return status_from_category(field.error().category);
            }
            if (field->type->kind != libuasset::NumericKind::int32) {
                return invalid(error, "Property is not a plain IntProperty");
            }
            const libuasset::ValueResult<libuasset::NumericValue> current =
                libuasset::decode_numeric_scalar(
                    *field->type, package->package.byte_swapped != 0,
                    field->export_bytes.subspan(field->offset, field->type->width));
            if (!current) {
                set_error(error, current.error());
                return status_from_category(current.error().category);
            }
            if (current->value.i32 == value) {
                return UASSET_OK;
            }
            libuasset::NumericValue replacement_value{};
            replacement_value.kind = libuasset::NumericKind::int32;
            replacement_value.value.i32 = value;
            std::vector<uint8_t> replacement = libuasset::copy_export_payload(field->export_bytes);
            const libuasset::Status encoded = libuasset::encode_numeric_scalar(
                *field->type, package->package.byte_swapped != 0, replacement_value,
                std::span<uint8_t>(replacement.data() + field->offset, field->type->width));
            if (!encoded) {
                set_error(error, encoded.error());
                return status_from_category(encoded.error().category);
            }
            const libuasset::Status result = libuasset::commit_export_payload(
                package->package, export_index, std::move(replacement));
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            return UASSET_OK;
        });
}

} // extern "C"

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstring>
#include <new>
#include <span>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_variable.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::ValueResult;
using libuasset::blueprint_variable::DecodedVariable;
using libuasset::blueprint_variable::MetadataEntry;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::fill_pin_type;
using libuasset::c_api_blueprint_detail::PinTypeReleaseGuard;
using libuasset::c_api_blueprint_detail::UassetStringReleaseGuard;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

/** Returns the requested string field or nullptr when absent. */
const std::string* select_string(const DecodedVariable& variable, uint32_t field) {
    switch (field) {
    case UASSET_BLUEPRINT_VAR_STRING_VAR_NAME:
        return variable.has_var_name ? &variable.var_name_text : nullptr;
    case UASSET_BLUEPRINT_VAR_STRING_FRIENDLY_NAME:
        return variable.has_friendly_name ? &variable.friendly_name : nullptr;
    case UASSET_BLUEPRINT_VAR_STRING_CATEGORY:
        return variable.has_category_text ? &variable.category_text : nullptr;
    case UASSET_BLUEPRINT_VAR_STRING_REP_NOTIFY_FUNC:
        return variable.has_rep_notify ? &variable.rep_notify_text : nullptr;
    case UASSET_BLUEPRINT_VAR_STRING_REPLICATION_CONDITION:
        return variable.has_replication_condition_name ? &variable.replication_condition_text
                                                       : nullptr;
    case UASSET_BLUEPRINT_VAR_STRING_DEFAULT_VALUE:
        return variable.has_default_value ? &variable.default_value : nullptr;
    default:
        return nullptr;
    }
}

} // namespace

uasset_status uasset_blueprint_decode_variable(const uasset_package* package, const uint8_t* data,
                                               size_t size, const uasset_blueprint_format* format,
                                               uasset_blueprint_variable** out,
                                               size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            std::size_t consumed = 0U;
            ValueResult<DecodedVariable> decoded = libuasset::blueprint_variable::decode_variable(
                package->package, std::span<const std::uint8_t>(data, size), *parsed_format,
                consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            try {
                uasset_blueprint_variable* result = new uasset_blueprint_variable();
                result->data = std::move(*decoded);
                *out = result;
                *out_consumed = consumed;
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate variable snapshot");
            }
        },
        GSection, "Unexpected blueprint variable decode failure");
}

uasset_status uasset_blueprint_variable_get_info(const uasset_blueprint_variable* variable,
                                                 uasset_blueprint_variable_info* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            const DecodedVariable& source = variable->data;
            uasset_blueprint_variable_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.metadata_count = static_cast<std::uint32_t>(source.metadata.size());
            result.unknown_property_count = source.unknown_property_count;
            result.var_name_ref.index = source.var_name_ref.index;
            result.var_name_ref.number = source.var_name_ref.number;
            result.rep_notify_ref.index = source.rep_notify_ref.index;
            result.rep_notify_ref.number = source.rep_notify_ref.number;
            libuasset::c_api_blueprint_detail::store_guid_bytes(source.var_guid, result.var_guid);
            result.property_flags = source.property_flags;
            result.replication_condition = source.replication_condition;
            result.has_var_name = source.has_var_name ? 1U : 0U;
            result.has_var_guid = source.has_var_guid ? 1U : 0U;
            result.has_var_type = source.has_var_type ? 1U : 0U;
            result.has_friendly_name = source.has_friendly_name ? 1U : 0U;
            result.has_category = source.has_category ? 1U : 0U;
            result.has_category_text = source.has_category_text ? 1U : 0U;
            result.has_property_flags = source.has_property_flags ? 1U : 0U;
            result.has_rep_notify = source.has_rep_notify ? 1U : 0U;
            result.has_replication_condition = source.has_replication_condition ? 1U : 0U;
            result.has_replication_condition_name = source.has_replication_condition_name ? 1U : 0U;
            result.has_default_value = source.has_default_value ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint variable info failure");
}

uasset_status uasset_blueprint_variable_get_string(const uasset_blueprint_variable* variable,
                                                   uint32_t field, uasset_string* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            if (field > UASSET_BLUEPRINT_VAR_STRING_DEFAULT_VALUE) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable string field selector is invalid");
            }
            const std::string* selected = select_string(variable->data, field);
            if (selected == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Requested variable string field is not present");
            }
            uasset_string result{};
            const uasset_status status = copy_string(*selected, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint variable string failure");
}

uasset_status uasset_blueprint_variable_get_pin_type(const uasset_blueprint_variable* variable,
                                                     uasset_blueprint_pin_type* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            if (!variable->data.has_var_type) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Variable has no decoded VarType record");
            }
            uasset_blueprint_pin_type result{};
            PinTypeReleaseGuard result_guard(result);
            const uasset_status status = fill_pin_type(variable->data.var_type, result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            result_guard.dismiss();
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint variable pin type failure");
}

uasset_status uasset_blueprint_variable_get_metadata(const uasset_blueprint_variable* variable,
                                                     uint32_t index, uasset_string* out_key,
                                                     uasset_string* out_value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (variable == nullptr || (out_key == nullptr && out_value == nullptr) ||
                (out_key != nullptr && out_key == out_value) ||
                static_cast<std::size_t>(index) >= variable->data.metadata.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable, metadata index or output is invalid");
            }
            const MetadataEntry& entry = variable->data.metadata[index];
            uasset_string key{};
            uasset_string value{};
            UassetStringReleaseGuard key_guard(key);
            UassetStringReleaseGuard value_guard(value);
            if (out_key != nullptr) {
                const uasset_status status = copy_string(entry.key_text, &key, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            if (out_value != nullptr) {
                const uasset_status status = copy_string(entry.value, &value, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            if (out_key != nullptr) {
                *out_key = key;
                key_guard.dismiss();
            }
            if (out_value != nullptr) {
                *out_value = value;
                value_guard.dismiss();
            }
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint variable metadata failure");
}

uasset_status uasset_blueprint_variable_get_raw(const uasset_blueprint_variable* variable,
                                                const uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (variable == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            *out_data = variable->data.raw.empty() ? nullptr : variable->data.raw.data();
            *out_size = variable->data.raw.size();
            return UASSET_OK;
        },
        GSection, "Unexpected blueprint variable raw bytes failure");
}

void uasset_blueprint_variable_release(uasset_blueprint_variable* variable) {
    delete variable;
}

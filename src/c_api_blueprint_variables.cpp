#include "libuasset/libuasset_blueprint_objects.h"

#include <cstring>
#include <new>
#include <span>
#include <string>

#include "blueprint_decode.h"
#include "blueprint_variable.h"
#include "c_api_blueprint_convert.h"
#include "c_api_blueprint_internal.h"
#include "c_api_tagged_internal.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::ValueResult;
using libuasset::blueprint_variable::DecodedVariable;
using libuasset::blueprint_variable::MetadataEntry;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::fill_pin_type;
using libuasset::c_api_blueprint_detail::LuStringReleaseGuard;
using libuasset::c_api_blueprint_detail::PinTypeReleaseGuard;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

/** Returns the requested string field or nullptr when absent. */
const std::string* select_string(const DecodedVariable& variable, uint32_t field) {
    switch (field) {
    case LU_BLUEPRINT_VAR_STRING_VAR_NAME:
        return variable.has_var_name ? &variable.var_name_text : nullptr;
    case LU_BLUEPRINT_VAR_STRING_FRIENDLY_NAME:
        return variable.has_friendly_name ? &variable.friendly_name : nullptr;
    case LU_BLUEPRINT_VAR_STRING_CATEGORY:
        return variable.has_category_text ? &variable.category_text : nullptr;
    case LU_BLUEPRINT_VAR_STRING_REP_NOTIFY_FUNC:
        return variable.has_rep_notify ? &variable.rep_notify_text : nullptr;
    case LU_BLUEPRINT_VAR_STRING_REPLICATION_CONDITION:
        return variable.has_replication_condition_name ? &variable.replication_condition_text
                                                       : nullptr;
    case LU_BLUEPRINT_VAR_STRING_DEFAULT_VALUE:
        return variable.has_default_value ? &variable.default_value : nullptr;
    default:
        return nullptr;
    }
}

} // namespace

lu_status lu_blueprint_decode_variable(const lu_package* package, const uint8_t* data,
                                       size_t size, const lu_blueprint_format* format,
                                       lu_blueprint_variable** out, size_t* out_consumed,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || format == nullptr || out == nullptr ||
                out_consumed == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, data, format, output and consumed count are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::parse_blueprint_format(*format);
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
                lu_blueprint_variable* result = new lu_blueprint_variable();
                result->data = std::move(*decoded);
                *out = result;
                *out_consumed = consumed;
                return LU_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, LU_ERROR_INTERNAL, "Failed to allocate variable snapshot");
            }
        },
        GSection, "Unexpected blueprint variable decode failure");
}

lu_status lu_blueprint_variable_get_info(const lu_blueprint_variable* variable,
                                         lu_blueprint_variable_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            const DecodedVariable& source = variable->data;
            lu_blueprint_variable_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.metadata_count = static_cast<std::uint32_t>(source.metadata.size());
            result.unknown_property_count = source.unknown_property_count;
            result.var_name_ref.index = source.var_name_ref.index;
            result.var_name_ref.number = source.var_name_ref.number;
            result.rep_notify_ref.index = source.rep_notify_ref.index;
            result.rep_notify_ref.number = source.rep_notify_ref.number;
            libuasset::c_api_blueprint_detail::store_guid_bytes(source.var_guid,
                                                                 result.var_guid);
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
            result.has_replication_condition_name =
                source.has_replication_condition_name ? 1U : 0U;
            result.has_default_value = source.has_default_value ? 1U : 0U;
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected blueprint variable info failure");
}

lu_status lu_blueprint_variable_get_string(const lu_blueprint_variable* variable, uint32_t field,
                                           lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            if (field > LU_BLUEPRINT_VAR_STRING_DEFAULT_VALUE) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable string field selector is invalid");
            }
            const std::string* selected = select_string(variable->data, field);
            if (selected == nullptr) {
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Requested variable string field is not present");
            }
            lu_string result{};
            const lu_status status = copy_string(*selected, &result, error);
            if (status != LU_OK) {
                return status;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected blueprint variable string failure");
}

lu_status lu_blueprint_variable_get_pin_type(const lu_blueprint_variable* variable,
                                             lu_blueprint_pin_type* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (variable == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            if (!variable->data.has_var_type) {
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Variable has no decoded VarType record");
            }
            lu_blueprint_pin_type result{};
            PinTypeReleaseGuard result_guard(result);
            const lu_status status = fill_pin_type(variable->data.var_type, result, error);
            if (status != LU_OK) {
                return status;
            }
            *out = result;
            result_guard.dismiss();
            return LU_OK;
        },
        GSection, "Unexpected blueprint variable pin type failure");
}

lu_status lu_blueprint_variable_get_metadata(const lu_blueprint_variable* variable,
                                             uint32_t index, lu_string* out_key,
                                             lu_string* out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (variable == nullptr || (out_key == nullptr && out_value == nullptr) ||
                (out_key != nullptr && out_key == out_value) ||
                static_cast<std::size_t>(index) >= variable->data.metadata.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable, metadata index or output is invalid");
            }
            const MetadataEntry& entry = variable->data.metadata[index];
            lu_string key{};
            lu_string value{};
            LuStringReleaseGuard key_guard(key);
            LuStringReleaseGuard value_guard(value);
            if (out_key != nullptr) {
                const lu_status status = copy_string(entry.key_text, &key, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            if (out_value != nullptr) {
                const lu_status status = copy_string(entry.value, &value, error);
                if (status != LU_OK) {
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
            return LU_OK;
        },
        GSection, "Unexpected blueprint variable metadata failure");
}

lu_status lu_blueprint_variable_get_raw(const lu_blueprint_variable* variable,
                                        const uint8_t** out_data, size_t* out_size,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (variable == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Variable and output are required");
            }
            *out_data = variable->data.raw.empty() ? nullptr : variable->data.raw.data();
            *out_size = variable->data.raw.size();
            return LU_OK;
        },
        GSection, "Unexpected blueprint variable raw bytes failure");
}

void lu_blueprint_variable_release(lu_blueprint_variable* variable) { delete variable; }

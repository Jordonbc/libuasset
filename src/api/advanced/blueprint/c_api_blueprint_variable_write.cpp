// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_encode_convert.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_variable.h"
#include "core/parse_limits.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "blueprint-variable-write";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_status publish(const std::vector<std::uint8_t>& bytes, std::uint8_t** out_data,
                      std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Variable description output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

uasset_status encode_variable(const uasset_package* package_handle, const BlueprintFormat& format,
                              const uasset_blueprint_variable_desc& desc, std::uint8_t** out_data,
                              std::size_t* out_size, uasset_error* error) {
    const Package& package = package_handle->package;
    if (package.summary.versions.ue5 < libuasset::ue5_version::kPropertyTagCompleteTypeName) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "FBPVariableDescription legacy tag emission requires struct GUID metadata "
                    "not supplied by the clean-room descriptor");
    }
    if (package.byte_swapped != format.swapped) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Blueprint format byte order must match the package byte order");
    }
    if (desc.struct_size != sizeof(uasset_blueprint_variable_desc)) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid variable descriptor size");
    }
    if (desc.reserved[0] != 0U || desc.reserved[1] != 0U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Variable descriptor padding must be zero");
    }
    if ((desc.friendly_name_size > 0U && desc.friendly_name == nullptr) ||
        (desc.default_value_size > 0U && desc.default_value == nullptr) ||
        (desc.metadata_count > 0U && desc.metadata == nullptr)) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Missing variable string or metadata bytes");
    }
    if (desc.replication_condition_is_enum > 1U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "replication_condition_is_enum must be 0 or 1");
    }
    std::vector<libuasset::blueprint_variable::MetadataInput> metadata;
    metadata.reserve(desc.metadata_count);
    for (std::size_t index = 0U; index < desc.metadata_count; ++index) {
        const uasset_blueprint_variable_metadata_desc& entry = desc.metadata[index];
        metadata.push_back(libuasset::blueprint_variable::MetadataInput{
            {entry.key.index, entry.key.number}, entry.value, entry.value_size});
    }
    libuasset::blueprint_variable::VariableInput input;
    input.var_name_ref = {desc.var_name.index, desc.var_name.number};
    input.var_type_desc = libuasset::c_api_blueprint_detail::pin_type_desc(desc.var_type);
    input.var_guid = libuasset::c_api_blueprint_detail::load_guid_bytes(desc.var_guid);
    input.friendly_name = desc.friendly_name;
    input.friendly_name_size = desc.friendly_name_size;
    input.category_ftext = desc.category_ftext;
    input.category_ftext_size = desc.category_ftext_size;
    input.property_flags = desc.property_flags;
    input.rep_notify_ref = {desc.rep_notify_func.index, desc.rep_notify_func.number};
    input.replication_condition = desc.replication_condition;
    input.replication_condition_is_enum = desc.replication_condition_is_enum != 0U;
    input.replication_condition_enum = {desc.replication_condition_enum.index,
                                        desc.replication_condition_enum.number};
    input.replication_condition_enum_type_path = {desc.replication_condition_enum_type_path.index,
                                                  desc.replication_condition_enum_type_path.number};
    input.metadata = metadata;
    input.default_value = desc.default_value;
    input.default_value_size = desc.default_value_size;
    const ValueResult<std::vector<std::uint8_t>> encoded =
        libuasset::blueprint_variable::encode_variable(package, format, input);
    if (!encoded) {
        return set_error(error, encoded.error());
    }
    return publish(*encoded, out_data, out_size, error);
}

} // namespace

uasset_status uasset_blueprint_encode_variable_description(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_variable_desc* description, std::uint8_t** out_data,
    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || description == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, variable descriptor and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            return encode_variable(package, *parsed, *description, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint variable description encode failure");
}

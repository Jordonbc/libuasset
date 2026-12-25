#include <libuasset/advanced/schema/schema_registry.h>

#include <cstdint>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"

#include "api/advanced/schema/c_api_schema_registry_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/schema_c_internal.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace {

constexpr const char* GSection = "schema-registry";
constexpr std::uint32_t GMaxExternalExtras = 64U;
constexpr std::uint32_t GLargestExtraKind =
    static_cast<std::uint32_t>(LU_SCHEMA_EXTRA_NESTED_FIELD);
constexpr std::uint32_t GLargestNestedRole = static_cast<std::uint32_t>(UNDERLYING);
constexpr std::uint32_t GLargestPackageRefSlot =
    static_cast<std::uint32_t>(LU_SCHEMA_PACKAGE_REF_SECONDARY);

lu_status validate_registration(const lu_schema_field_registration& registration, lu_error* error) {
    if (registration.struct_size != sizeof(registration)) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INVALID_ARGUMENT, "Registration struct_size is invalid", GSection);
    }
    if (registration.field_type_name == nullptr || registration.field_type_name[0] == '\0') {
        return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                     "Field type name is required", GSection);
    }
    if (registration.extra_count > GMaxExternalExtras) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INVALID_ARGUMENT, "External extra count exceeds limit", GSection);
    }
    if (registration.extra_count != 0U && registration.extras == nullptr) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INVALID_ARGUMENT, "External extra descriptors are required", GSection);
    }
    for (std::uint32_t index = 0U; index < registration.extra_count; ++index) {
        const lu_schema_extra_descriptor& descriptor = registration.extras[index];
        if (descriptor.kind == 0U || descriptor.kind > GLargestExtraKind) {
            return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                         "Unknown external extra kind", GSection);
        }
        if (descriptor.kind == static_cast<std::uint32_t>(LU_SCHEMA_EXTRA_NESTED_FIELD)) {
            if (descriptor.role > GLargestNestedRole || descriptor.slot != 0U) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT, "Invalid nested field extra descriptor",
                    GSection);
            }
        } else if (descriptor.role != 0U) {
            return libuasset::c_api_detail::tagged_error(
                error, LU_ERROR_INVALID_ARGUMENT, "Non-nested extra cannot carry a role", GSection);
        }
        if (descriptor.kind == static_cast<std::uint32_t>(LU_SCHEMA_EXTRA_PACKAGE_REF)) {
            if (descriptor.slot > GLargestPackageRefSlot) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT, "Invalid package reference slot", GSection);
            }
        } else if (descriptor.slot != 0U) {
            return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                         "Non-reference extra cannot carry a slot",
                                                         GSection);
        }
    }
    return LU_OK;
}

} // namespace

lu_schema_registry* lu_schema_registry_create(lu_error* error) {
    try {
        if (error != nullptr) {
            lu_error_clear(error);
        }
        return new lu_schema_registry();
    } catch (const std::bad_alloc&) {
        libuasset::c_api_detail::tagged_error(error, LU_ERROR_INTERNAL, "Allocation failed",
                                              GSection);
        return nullptr;
    } catch (...) {
        libuasset::c_api_detail::tagged_error(error, LU_ERROR_INTERNAL,
                                              "Unexpected registry creation failure", GSection);
        return nullptr;
    }
}

lu_status lu_schema_registry_register_field(lu_schema_registry* registry,
                                            const lu_schema_field_registration* registration,
                                            lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (registry == nullptr || registration == nullptr) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INVALID_ARGUMENT, "Registry and registration are required", GSection);
    }
    const lu_status valid = validate_registration(*registration, error);
    if (valid != LU_OK) {
        return valid;
    }
    try {
        const std::string type_name(registration->field_type_name);
        if (libuasset::is_builtin_schema_property_type(type_name)) {
            return libuasset::c_api_detail::tagged_error(
                error, LU_ERROR_INVALID_ARGUMENT,
                "External registration collides with a built-in field type", GSection);
        }
        for (const libuasset::ExternalFieldSpec& existing : registry->registry.fields) {
            if (existing.type_name == type_name) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT, "External field type is already registered",
                    GSection);
            }
        }
        libuasset::ExternalFieldSpec spec;
        spec.type_name = type_name;
        spec.extras.reserve(registration->extra_count);
        for (std::uint32_t index = 0U; index < registration->extra_count; ++index) {
            const lu_schema_extra_descriptor& descriptor = registration->extras[index];
            libuasset::ExternalExtraSpec extra;
            extra.kind = static_cast<::lu_schema_extra_kind>(descriptor.kind);
            extra.role = descriptor.role;
            extra.slot = descriptor.slot;
            spec.extras.push_back(extra);
        }
        registry->registry.fields.push_back(std::move(spec));
        return LU_OK;
    } catch (const std::bad_alloc&) {
        return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INTERNAL, "Allocation failed",
                                                     GSection);
    } catch (...) {
        return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INTERNAL,
                                                     "Unexpected registration failure", GSection);
    }
}

void lu_schema_registry_release(lu_schema_registry* registry) {
    delete registry;
}

lu_status lu_package_decode_schema_list_with_registry(
    const lu_package* package, const lu_schema_registry* registry, const uint8_t* data, size_t size,
    uint8_t editor_metadata, lu_schema_list** out_list, size_t* out_consumed, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_list == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "Package, input bytes and output pointers are required", GSection);
            }
            if (editor_metadata != 1U) {
                return libuasset::c_api_detail::tagged_error(
                    error,
                    editor_metadata == 0U ? LU_ERROR_UNSUPPORTED_OPERATION
                                          : LU_ERROR_INVALID_ARGUMENT,
                    "Schema decoding requires editor metadata presence", GSection);
            }
            std::span<const std::uint8_t> bytes;
            if (size != 0U) {
                bytes = std::span<const std::uint8_t>(data, size);
            }
            libuasset::ValueResult<libuasset::ParsedSchemaList> parsed =
                libuasset::decode_schema_list(package->package, bytes, true,
                                              registry != nullptr ? &registry->registry : nullptr);
            if (!parsed) {
                return libuasset::c_api_detail::set_error(error, parsed.error());
            }
            std::unique_ptr<lu_schema_list> result = std::make_unique<lu_schema_list>();
            result->nodes = std::move(parsed->nodes);
            const std::size_t consumed = parsed->consumed;
            *out_list = result.release();
            *out_consumed = consumed;
            return LU_OK;
        },
        GSection, "Unexpected registered schema decode failure");
}

uint32_t lu_schema_list_node_extra_count(const lu_schema_list* list, uint32_t node_index) {
    if (list == nullptr || node_index >= list->nodes.size()) {
        return 0U;
    }
    const std::size_t count = list->nodes[node_index].external_extras.size();
    return count > UINT32_MAX ? 0U : static_cast<uint32_t>(count);
}

lu_status lu_schema_list_get_node_extra(const lu_schema_list* list, uint32_t node_index,
                                        uint32_t extra_index, lu_schema_extra_info* out,
                                        lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (list == nullptr || out == nullptr || node_index >= list->nodes.size() ||
                extra_index >= list->nodes[node_index].external_extras.size()) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "Invalid schema external extra index or output", GSection);
            }
            *out = list->nodes[node_index].external_extras[extra_index];
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected schema extra read failure");
}

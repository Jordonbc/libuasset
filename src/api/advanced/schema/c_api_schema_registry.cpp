// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/schema_registry.h>

#include <cstdint>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/advanced/schema/c_api_schema_registry_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace {

constexpr const char* GSection = "schema-registry";
constexpr std::uint32_t GMaxExternalExtras = 64U;
constexpr std::uint32_t GLargestExtraKind =
    static_cast<std::uint32_t>(libuasset::SchemaExtraKind::nested_field) +
    static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_UINT8);
constexpr std::uint32_t GLargestNestedRole = libuasset::GSchemaRoleUnderlying;
constexpr std::uint32_t GLargestPackageRefSlot =
    static_cast<std::uint32_t>(libuasset::SchemaPackageRefSlot::secondary);

} // namespace

namespace libuasset {

uasset_schema_extra_info project_schema_extra(const SchemaExtraRecord& extra) noexcept {
    uasset_schema_extra_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.kind = static_cast<std::uint32_t>(extra.kind) +
                static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_UINT8);
    info.role = extra.role;
    info.child_node_index = extra.child_node_index;
    info.name.index = extra.name.index;
    info.name.number = extra.name.number;
    info.reserved[0] = 0U;
    info.reserved[1] = 0U;
    info.reserved[2] = 0U;
    info.reserved[3] = 0U;
    info.reserved[4] = 0U;
    info.package_ref = extra.package_ref;
    info.unsigned_value = extra.unsigned_value;
    info.signed_value = extra.signed_value;
    info.floating_value = extra.floating_value;
    info.bool_value = extra.bool_value ? 1U : 0U;
    info.has_name = extra.has_name ? 1U : 0U;
    info.has_package_ref = extra.has_package_ref ? 1U : 0U;
    return info;
}

} // namespace libuasset

namespace {

uasset_status validate_registration(const uasset_schema_field_registration& registration,
                                    uasset_error* error) {
    if (registration.struct_size != sizeof(registration)) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_INVALID_ARGUMENT, "Registration struct_size is invalid", GSection);
    }
    if (registration.field_type_name == nullptr || registration.field_type_name[0] == '\0') {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                     "Field type name is required", GSection);
    }
    if (registration.extra_count > GMaxExternalExtras) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_INVALID_ARGUMENT, "External extra count exceeds limit", GSection);
    }
    if (registration.extra_count != 0U && registration.extras == nullptr) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                     "External extra descriptors are required",
                                                     GSection);
    }
    for (std::uint32_t index = 0U; index < registration.extra_count; ++index) {
        const uasset_schema_extra_descriptor& descriptor = registration.extras[index];
        if (descriptor.kind == 0U || descriptor.kind > GLargestExtraKind) {
            return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                         "Unknown external extra kind", GSection);
        }
        if (descriptor.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_NESTED_FIELD)) {
            if (descriptor.role > GLargestNestedRole || descriptor.slot != 0U) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid nested field extra descriptor",
                    GSection);
            }
        } else if (descriptor.role != 0U) {
            return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                         "Non-nested extra cannot carry a role",
                                                         GSection);
        }
        if (descriptor.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_PACKAGE_REF)) {
            if (descriptor.slot > GLargestPackageRefSlot) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Invalid package reference slot",
                                                             GSection);
            }
        } else if (descriptor.slot != 0U) {
            return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                         "Non-reference extra cannot carry a slot",
                                                         GSection);
        }
    }
    return UASSET_OK;
}

} // namespace

uasset_schema_registry* uasset_schema_registry_create(uasset_error* error) {
    try {
        if (error != nullptr) {
            uasset_error_clear(error);
        }
        return new uasset_schema_registry();
    } catch (const std::bad_alloc&) {
        libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INTERNAL, "Allocation failed",
                                              GSection);
        return nullptr;
    } catch (...) {
        libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INTERNAL,
                                              "Unexpected registry creation failure", GSection);
        return nullptr;
    }
}

uasset_status
uasset_schema_registry_register_field(uasset_schema_registry* registry,
                                      const uasset_schema_field_registration* registration,
                                      uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (registry == nullptr || registration == nullptr) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                     "Registry and registration are required",
                                                     GSection);
    }
    const uasset_status valid = validate_registration(*registration, error);
    if (valid != UASSET_OK) {
        return valid;
    }
    try {
        const std::string type_name(registration->field_type_name);
        if (libuasset::is_builtin_schema_property_type(type_name)) {
            return libuasset::c_api_detail::tagged_error(
                error, UASSET_ERROR_INVALID_ARGUMENT,
                "External registration collides with a built-in field type", GSection);
        }
        for (const libuasset::ExternalFieldSpec& existing : registry->registry.fields) {
            if (existing.type_name == type_name) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "External field type is already registered", GSection);
            }
        }
        libuasset::ExternalFieldSpec spec;
        spec.type_name = type_name;
        spec.extras.reserve(registration->extra_count);
        for (std::uint32_t index = 0U; index < registration->extra_count; ++index) {
            const uasset_schema_extra_descriptor& descriptor = registration->extras[index];
            libuasset::ExternalExtraSpec extra;
            extra.kind = static_cast<libuasset::SchemaExtraKind>(
                descriptor.kind - static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_UINT8));
            extra.role = descriptor.role;
            extra.slot = static_cast<libuasset::SchemaPackageRefSlot>(descriptor.slot);
            spec.extras.push_back(extra);
        }
        registry->registry.fields.push_back(std::move(spec));
        return UASSET_OK;
    } catch (const std::bad_alloc&) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INTERNAL,
                                                     "Allocation failed", GSection);
    } catch (...) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INTERNAL,
                                                     "Unexpected registration failure", GSection);
    }
}

void uasset_schema_registry_release(uasset_schema_registry* registry) {
    delete registry;
}

uasset_status uasset_package_decode_schema_list_with_registry(
    const uasset_package* package, const uasset_schema_registry* registry, const uint8_t* data,
    size_t size, uint8_t editor_metadata, uasset_schema_list** out_list, size_t* out_consumed,
    uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_list == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package, input bytes and output pointers are required", GSection);
            }
            if (editor_metadata != 1U) {
                return libuasset::c_api_detail::tagged_error(
                    error,
                    editor_metadata == 0U ? UASSET_ERROR_UNSUPPORTED_OPERATION
                                          : UASSET_ERROR_INVALID_ARGUMENT,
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
            std::unique_ptr<uasset_schema_list> result = std::make_unique<uasset_schema_list>();
            result->nodes = std::move(parsed->nodes);
            const std::size_t consumed = parsed->consumed;
            *out_list = result.release();
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected registered schema decode failure");
}

uint32_t uasset_schema_list_node_extra_count(const uasset_schema_list* list, uint32_t node_index) {
    if (list == nullptr || node_index >= list->nodes.size()) {
        return 0U;
    }
    const std::size_t count = list->nodes[node_index].external_extras.size();
    return count > UINT32_MAX ? 0U : static_cast<uint32_t>(count);
}

uasset_status uasset_schema_list_get_node_extra(const uasset_schema_list* list, uint32_t node_index,
                                                uint32_t extra_index, uasset_schema_extra_info* out,
                                                uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr || node_index >= list->nodes.size() ||
                extra_index >= list->nodes[node_index].external_extras.size()) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Invalid schema external extra index or output", GSection);
            }
            *out = libuasset::project_schema_extra(
                list->nodes[node_index].external_extras[extra_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected schema extra read failure");
}

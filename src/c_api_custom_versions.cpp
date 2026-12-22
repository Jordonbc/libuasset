#include <libuasset/libuasset_custom_versions.h>

#include <new>
#include <string>

#include "c_api_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
Guid guid(lu_custom_version_key key) noexcept { return {key.a, key.b, key.c, key.d}; }

lu_status allocation_error(lu_error* error) noexcept {
    if (error != nullptr) {
        lu_error_clear(error);
        error->code = LU_ERROR_INTERNAL;
        error->severity = LU_SEVERITY_ERROR;
        copy_c_string(error->category, sizeof(error->category), "internal-error");
        copy_c_string(error->message, sizeof(error->message), "Custom version allocation failed");
    }
    return LU_ERROR_INTERNAL;
}
} // namespace

lu_status lu_package_find_custom_version(const lu_package* package, lu_custom_version_key key,
                                         uint8_t* out_found, int32_t* out_version,
                                         lu_error* error) try {
    lu_error_clear(error);
    if (package == nullptr || out_found == nullptr || out_version == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Package and both custom version outputs are required");
    }
    const auto stored = package->package.summary.custom_versions.version(guid(key));
    *out_found = stored.has_value() ? 1U : 0U;
    *out_version = stored.value_or(0);
    return LU_OK;
} catch (const std::bad_alloc&) {
    return allocation_error(error);
}

lu_status lu_custom_version_register(lu_custom_version_key key, const char* name,
                                     int32_t latest_supported, uint8_t has_latest_supported,
                                     lu_error* error) try {
    lu_error_clear(error);
    if (name == nullptr || name[0] == '\0') {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Custom version registration requires a non-empty name",
                                 "custom-versions");
    }
    std::string descriptor_name(name);
    const Status status = register_custom_version(guid(key), std::move(descriptor_name),
                                                  latest_supported,
                                                  has_latest_supported != 0U);
    if (!status) {
        return set_error(error, status.error());
    }
    return LU_OK;
} catch (const std::bad_alloc&) {
    return allocation_error(error);
} catch (...) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Unexpected failure registering custom version",
                             "custom-versions");
}

lu_status lu_package_declare_custom_version(lu_package* package, lu_custom_version_key key,
                                            int32_t version, lu_error* error) try {
    lu_error_clear(error);
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Package is required");
    }
    auto& p = package->package;
    if (!p.programmatic || !p.exports.entries().empty()) {
        return make_error_status(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                 ErrorCategory::unsupported_operation,
                                 "Declare custom versions on a new package before adding exports",
                                 "custom-versions");
    }
    auto& versions = p.summary.custom_versions;
    const auto id = guid(key);
    if (const auto existing = versions.version(id)) {
        if (*existing == version) {
            return LU_OK;
        }
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "A different custom version is already declared for this GUID",
                                 "custom-versions");
    }
    if (versions.size() >= ParseLimits{}.max_section_entries) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Too many custom versions", "custom-versions");
    }
    if (const auto valid = validate_custom_version(id, version, nullptr); !valid) {
        return set_error(error, valid.error());
    }
    CustomVersionEntry entry;
    entry.key = id;
    entry.version = version;
    versions.add(std::move(entry));
    p.modified = true;
    return LU_OK;
} catch (const std::bad_alloc&) {
    return allocation_error(error);
}

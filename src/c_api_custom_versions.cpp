#include <libuasset/libuasset_custom_versions.h>

#include <new>
#include <stdexcept>
#include <string>

#include "c_api_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
Guid guid(lu_custom_version_key key) noexcept { return {key.a, key.b, key.c, key.d}; }

lu_status allocation_error(lu_error* error) noexcept {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Custom version allocation failed", {});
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
    const std::optional<std::int32_t> stored =
        package->package.summary.custom_versions.version(guid(key));
    *out_found = stored.has_value() ? 1U : 0U;
    *out_version = stored.value_or(0);
    return LU_OK;
} catch (const std::bad_alloc&) {
    return allocation_error(error);
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             "custom-versions");
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL,
                             "Unexpected failure reading custom version", "custom-versions");
}

lu_status lu_package_custom_version_at_least(const lu_package* package, lu_custom_version_key key,
                                             int32_t threshold, uint8_t* out_at_least,
                                             lu_error* error) try {
    lu_error_clear(error);
    if (package == nullptr || out_at_least == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Package and custom version gate output are required");
    }
    const CustomVersionEntry* entry =
        package->package.summary.custom_versions.find(guid(key));
    const bool has_version = entry != nullptr;
    const std::int32_t stored_version = has_version ? entry->version : 0;
    *out_at_least =
        custom_version_gate_at_least(has_version, stored_version, threshold) ? 1U : 0U;
    return LU_OK;
} catch (const std::bad_alloc&) {
    return allocation_error(error);
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             "custom-versions");
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL,
                             "Unexpected failure evaluating custom version", "custom-versions");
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
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             "custom-versions");
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL,
                             "Unexpected failure registering custom version", "custom-versions");
}

lu_status lu_package_declare_custom_version(lu_package* package, lu_custom_version_key key,
                                            int32_t version, lu_error* error) try {
    lu_error_clear(error);
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "Package is required");
    }
    Package& p = package->package;
    if (!p.programmatic || !p.exports.entries().empty()) {
        return make_error_status(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                 ErrorCategory::unsupported_operation,
                                 "Declare custom versions on a new package before adding exports",
                                 "custom-versions");
    }
    CustomVersionContainer& versions = p.summary.custom_versions;
    const Guid id = guid(key);
    const std::optional<std::int32_t> existing = versions.version(id);
    if (existing.has_value()) {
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
    const Status valid = validate_custom_version(id, version, nullptr);
    if (!valid) {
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
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             "custom-versions");
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL,
                             "Unexpected failure declaring custom version", "custom-versions");
}

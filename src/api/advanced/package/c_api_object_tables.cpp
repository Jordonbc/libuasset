// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_export_append.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package";

uasset_status make_invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

} // namespace

extern "C" {

uint32_t uasset_package_import_count(uasset_package* package) {
    return package == nullptr ? 0U : static_cast<uint32_t>(package->package.imports.size());
}

uint32_t uasset_package_export_count(uasset_package* package) {
    return package == nullptr ? 0U : static_cast<uint32_t>(package->package.exports.size());
}

uasset_status uasset_package_get_import(uasset_package* package, uint32_t import_index,
                                        uasset_import_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import table query failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_invalid(error, "Package and output info must be non-NULL");
            }
            if (import_index >= package->package.imports.size()) {
                return make_invalid(error, "Import index is out of range");
            }
            fill_import_info(package->package.imports[import_index], *out_info);
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_export(uasset_package* package, uint32_t export_index,
                                        uasset_export_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export table query failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_invalid(error, "Package and output info must be non-NULL");
            }
            if (export_index >= package->package.exports.size()) {
                return make_invalid(error, "Export index is out of range");
            }
            const libuasset::ExportEntry& entry = package->package.exports[export_index];
            fill_export_info(entry, *out_info);
            return UASSET_OK;
        });
}

uasset_status uasset_package_add_import(uasset_package* package, const uasset_import_info* info,
                                        uint32_t* out_import_index, uasset_error* error) {
    return guard_c_api_operation(
        error, "package-mutations", "Unexpected import table append failure",
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_import_index == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package, import info and output index must be non-NULL");
            }
            libuasset::ImportEntry entry;
            const uasset_status converted =
                import_entry_from_info(*info, entry, "package-mutations", error);
            if (converted != UASSET_OK) {
                return converted;
            }
            std::uint32_t index = 0;
            const libuasset::Status status = package->package.add_import(entry, index);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_import_index = index;
            return UASSET_OK;
        });
}

uasset_status uasset_package_add_export(uasset_package* package, const uasset_export_info* info,
                                        const uint8_t* payload, size_t payload_size,
                                        uint32_t* out_export_index, uasset_error* error) {
    return guard_c_api_operation(
        error, "package-mutations", "Unexpected export table append failure",
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_export_index == nullptr ||
                (payload == nullptr && payload_size != 0)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Package, export info, payload and output index are invalid");
            }
            if (!supported_byte_count(payload_size)) {
                return make_invalid(error, "Export payload size exceeds supported bounds");
            }
            libuasset::ExportEntry entry;
            const bool stores_offsets = package->package.summary.versions.ue5 >=
                                        libuasset::ue5_version::kScriptSerializationOffset;
            const uasset_status converted =
                export_entry_from_info(*info, stores_offsets, entry, "package-mutations", error);
            if (converted != UASSET_OK) {
                return converted;
            }
            std::span<const std::uint8_t> bytes;
            if (payload_size != 0) {
                bytes = std::span<const std::uint8_t>(payload, payload_size);
            }
            libuasset::ValueResult<std::uint32_t> appended =
                libuasset::append_export_entry(package->package, entry, bytes);
            if (!appended) {
                set_error(error, appended.error());
                return status_from_category(appended.error().category);
            }
            *out_export_index = *appended;
            return UASSET_OK;
        });
}

} // extern "C"

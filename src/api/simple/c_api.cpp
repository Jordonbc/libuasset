#include <libuasset/libuasset.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "format/saved_hash.h"
#include "package/package.h"
#include "package/package_writer.h"
#include <libuasset/version.h>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Error section for package lifecycle and summary queries. */
constexpr const char* GSection = "package";
/** Allocation-free fallback reported if version text initialization fails. */
constexpr const char* kFallbackVersion = "unknown";

} // namespace

extern "C" {

const char* lu_project_name(void) {
    return "libuasset";
}

const char* lu_version_string(void) try {
    static const std::string version_string(libuasset::version);
    return version_string.c_str();
} catch (...) {
    return kFallbackVersion;
}

const char* lu_status_name(lu_status status) {
    using StatusBits = std::underlying_type_t<lu_status>;
    const StatusBits status_bits = enum_storage_bits(status);
    switch (status_bits) {
    case static_cast<StatusBits>(LU_OK):
        return "ok";
    case static_cast<StatusBits>(LU_ERROR_INVALID_ARGUMENT):
        return "invalid-argument";
    case static_cast<StatusBits>(LU_ERROR_IO):
        return "io-error";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_VERSION):
        return "unsupported-version";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_COOKED):
        return "unsupported-cooked";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_SEGMENT):
        return "unsupported-segment";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_UNVERSIONED):
        return "unsupported-unversioned";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_CONTAINER):
        return "unsupported-container";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_TEXT_FORMAT):
        return "unsupported-text-format";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_COMPRESSION):
        return "unsupported-compression";
    case static_cast<StatusBits>(LU_ERROR_MALFORMED_STRUCTURE):
        return "malformed-structure";
    case static_cast<StatusBits>(LU_ERROR_MALFORMED_PROPERTY):
        return "malformed-property";
    case static_cast<StatusBits>(LU_ERROR_SCHEMA_UNRESOLVED):
        return "schema-unresolved";
    case static_cast<StatusBits>(LU_ERROR_HASH_MISMATCH):
        return "hash-mismatch";
    case static_cast<StatusBits>(LU_ERROR_PRESERVATION):
        return "preservation-error";
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_OPERATION):
        return "unsupported-operation";
    case static_cast<StatusBits>(LU_ERROR_INTERNAL):
        return "internal-error";
    }
    return "internal-error";
}

void lu_error_clear(lu_error* error) {
    if (error == nullptr) {
        return;
    }
    std::memset(error, 0, sizeof(*error));
    error->struct_size = static_cast<std::uint32_t>(sizeof(lu_error));
    error->code = LU_OK;
    error->severity = LU_SEVERITY_INFO;
}

void lu_string_release(lu_string* string) {
    if (string == nullptr) {
        return;
    }
    std::free(string->data);
    string->data = nullptr;
    string->length = 0;
}

void lu_buffer_release(uint8_t* data) {
    std::free(data);
}

void lu_open_options_init(lu_open_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(lu_open_options));
}

void lu_write_options_init(lu_write_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(lu_write_options));
    options->verify_after_write = 1U;
    options->verify_saved_hash = 1U;
}

lu_package* lu_package_open_file(const char* path_utf8, const lu_open_options* options,
                                 lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    libuasset::ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error : "lu_open_options is invalid");
        return nullptr;
    }
    if (path_utf8 != nullptr) {
        open_options.source_name = path_utf8;
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_file(*path, open_options);
    if (!loaded) {
        set_error(error, loaded.error());
        return nullptr;
    }
    std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
    handle->package = std::move(*loaded);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds", GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected package open failure", GSection);
    return nullptr;
}

lu_package* lu_package_open_memory(const uint8_t* data, size_t size, const lu_open_options* options,
                                   lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (data == nullptr && size != 0) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Memory buffer is NULL with nonzero size");
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error : "lu_open_options is invalid");
        return nullptr;
    }
    if (open_options.source_name.empty()) {
        open_options.source_name = "<memory>";
    }
    std::span<const std::uint8_t> bytes;
    if (size != 0) {
        bytes = std::span<const std::uint8_t>(data, size);
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, open_options);
    if (!loaded) {
        set_error(error, loaded.error());
        return nullptr;
    }
    std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
    handle->package = std::move(*loaded);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds", GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected package open failure", GSection);
    return nullptr;
}

lu_package* lu_package_create(lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    if (!created) {
        set_error(error, created.error());
        return nullptr;
    }
    std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
    handle->package = std::move(*created);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds", GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected package creation failure", GSection);
    return nullptr;
}

void lu_package_release(lu_package* package) {
    delete package;
}

lu_status lu_package_get_info(lu_package* package, lu_package_info* out_info, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package info query failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            std::memset(out_info, 0, sizeof(*out_info));
            const libuasset::Package& p = package->package;
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_package_info));
            out_info->package_flags = p.summary.package_flags;
            out_info->effective_package_flags = p.summary.effective_package_flags();
            out_info->legacy_file_version = p.summary.versions.legacy_file_version;
            out_info->legacy_ue3_version = p.summary.versions.legacy_ue3_version;
            out_info->file_version_ue4 = p.summary.versions.ue4;
            out_info->file_version_ue5 = p.summary.versions.ue5;
            out_info->file_version_licensee = p.summary.versions.licensee;
            out_info->custom_version_count =
                static_cast<std::uint32_t>(p.summary.custom_versions.size());
            out_info->name_count = static_cast<std::uint32_t>(p.names.entries().size());
            out_info->import_count = static_cast<std::uint32_t>(p.imports.entries().size());
            out_info->export_count = static_cast<std::uint32_t>(p.exports.entries().size());
            out_info->depends_export_count =
                static_cast<std::uint32_t>(p.depends_map.export_dependencies.size());
            out_info->soft_package_reference_count =
                static_cast<std::uint32_t>(p.soft_package_references.references.size());
            out_info->soft_object_path_count =
                static_cast<std::uint32_t>(p.soft_object_paths.entries.size());
            out_info->total_header_size = p.summary.total_header_size;
            out_info->bulk_data_start_offset = p.summary.bulk_data_start_offset;
            out_info->payload_toc_offset = p.summary.payload_toc_offset;
            out_info->data_resource_offset = p.summary.data_resource_offset;
            out_info->has_saved_hash = p.summary.has_saved_hash ? 1U : 0U;
            out_info->saved_hash_verified = p.saved_hash_verified ? 1U : 0U;
            std::memcpy(out_info->saved_hash, p.summary.saved_hash.data(),
                        libuasset::kSavedHashSize);
            out_info->has_trailer = p.has_trailer ? 1U : 0U;
            out_info->byte_swapped = p.byte_swapped ? 1U : 0U;
            out_info->diagnostic_count = static_cast<std::uint32_t>(p.diagnostics.items().size());
            return LU_OK;
        });
}

uint32_t lu_package_name_count(lu_package* package) {
    return package == nullptr ? 0U : static_cast<uint32_t>(package->package.names.entries().size());
}

uint32_t lu_package_import_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.imports.entries().size());
}

uint32_t lu_package_export_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.exports.entries().size());
}

lu_status lu_package_get_name(lu_package* package, uint32_t name_index, lu_string* out_string,
                              lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package name query failure", [&]() -> lu_status {
            if (package == nullptr || out_string == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            const libuasset::NameEntry* entry =
                package->package.names.get(static_cast<std::int32_t>(name_index));
            if (entry == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Name index is out of range");
            }
            const lu_status status = make_lu_string(entry->name.to_utf8(), out_string, error);
            return status;
        });
}

lu_status lu_package_resolve_name(lu_package* package, lu_name_ref name, lu_string* out_string,
                                  lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected display name resolution failure", [&]() -> lu_status {
            if (package == nullptr || out_string == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            libuasset::NameRef reference;
            reference.index = name.index;
            reference.number = name.number;
            libuasset::ValueResult<std::string> resolved =
                libuasset::resolve_name_ref(package->package, reference);
            if (!resolved) {
                set_error(error, resolved.error());
                return status_from_category(resolved.error().category);
            }
            return make_lu_string(*resolved, out_string, error);
        });
}

lu_status lu_package_get_import(lu_package* package, uint32_t import_index,
                                lu_import_info* out_info, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import table query failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            if (import_index >= package->package.imports.entries().size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Import index is out of range");
            }
            const libuasset::ImportEntry& entry = package->package.imports.entries()[import_index];
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->class_package =
                lu_name_ref{entry.class_package.index, entry.class_package.number};
            out_info->class_name = lu_name_ref{entry.class_name.index, entry.class_name.number};
            out_info->outer_index = entry.outer_index;
            out_info->object_name = lu_name_ref{entry.object_name.index, entry.object_name.number};
            out_info->package_name =
                lu_name_ref{entry.package_name.index, entry.package_name.number};
            out_info->has_package_name = entry.has_package_name ? 1U : 0U;
            out_info->import_optional = entry.import_optional ? 1U : 0U;
            return LU_OK;
        });
}

lu_status lu_package_get_export(lu_package* package, uint32_t export_index,
                                lu_export_info* out_info, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export table query failure", [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            if (export_index >= package->package.exports.entries().size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export index is out of range");
            }
            const libuasset::ExportEntry& entry = package->package.exports.entries()[export_index];
            fill_export_info(entry, *out_info);
            return LU_OK;
        });
}

lu_status lu_package_get_export_payload(lu_package* package, uint32_t export_index,
                                        const uint8_t** out_data, size_t* out_size,
                                        lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export payload query failure", [&]() -> lu_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(export_index, payload)) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export index is out of range or payload unavailable");
            }
            *out_data = payload.data();
            *out_size = payload.size();
            return LU_OK;
        });
}

} // extern "C"

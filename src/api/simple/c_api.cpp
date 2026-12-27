// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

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

const char* uasset_project_name(void) {
    return "libuasset";
}

const char* uasset_version_string(void) try {
    static const std::string version_string(libuasset::version);
    return version_string.c_str();
} catch (...) {
    return kFallbackVersion;
}

const char* uasset_status_name(uasset_status status) {
    using StatusBits = std::underlying_type_t<uasset_status>;
    const StatusBits status_bits = enum_storage_bits(status);
    switch (status_bits) {
    case static_cast<StatusBits>(UASSET_OK):
        return "ok";
    case static_cast<StatusBits>(UASSET_ERROR_INVALID_ARGUMENT):
        return "invalid-argument";
    case static_cast<StatusBits>(UASSET_ERROR_IO):
        return "io-error";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_VERSION):
        return "unsupported-version";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_COOKED):
        return "unsupported-cooked";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_SEGMENT):
        return "unsupported-segment";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_UNVERSIONED):
        return "unsupported-unversioned";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_CONTAINER):
        return "unsupported-container";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT):
        return "unsupported-text-format";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_COMPRESSION):
        return "unsupported-compression";
    case static_cast<StatusBits>(UASSET_ERROR_MALFORMED_STRUCTURE):
        return "malformed-structure";
    case static_cast<StatusBits>(UASSET_ERROR_MALFORMED_PROPERTY):
        return "malformed-property";
    case static_cast<StatusBits>(UASSET_ERROR_SCHEMA_UNRESOLVED):
        return "schema-unresolved";
    case static_cast<StatusBits>(UASSET_ERROR_HASH_MISMATCH):
        return "hash-mismatch";
    case static_cast<StatusBits>(UASSET_ERROR_PRESERVATION):
        return "preservation-error";
    case static_cast<StatusBits>(UASSET_ERROR_UNSUPPORTED_OPERATION):
        return "unsupported-operation";
    case static_cast<StatusBits>(UASSET_ERROR_INTERNAL):
        return "internal-error";
    }
    return "internal-error";
}

void uasset_error_clear(uasset_error* error) {
    if (error == nullptr) {
        return;
    }
    std::memset(error, 0, sizeof(*error));
    error->struct_size = static_cast<std::uint32_t>(sizeof(uasset_error));
    error->code = UASSET_OK;
    error->severity = UASSET_SEVERITY_INFO;
}

void uasset_string_release(uasset_string* string) {
    if (string == nullptr) {
        return;
    }
    std::free(string->data);
    string->data = nullptr;
    string->length = 0;
}

void uasset_buffer_release(uint8_t* data) {
    std::free(data);
}

void uasset_open_options_init(uasset_open_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(uasset_open_options));
}

void uasset_write_options_init(uasset_write_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(uasset_write_options));
    options->verify_after_write = 1U;
    options->verify_saved_hash = 1U;
}

uasset_package* uasset_package_open_file(const char* path_utf8, const uasset_open_options* options,
                                         uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    libuasset::ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error
                                                  : "uasset_open_options is invalid");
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
    std::unique_ptr<uasset_package> handle = std::make_unique<uasset_package>();
    handle->package = std::move(*loaded);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Operation exceeded supported bounds",
                      GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Unexpected package open failure", GSection);
    return nullptr;
}

uasset_package* uasset_package_open_memory(const uint8_t* data, size_t size,
                                           const uasset_open_options* options,
                                           uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (data == nullptr && size != 0) {
        make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Memory buffer is NULL with nonzero size");
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error
                                                  : "uasset_open_options is invalid");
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
    std::unique_ptr<uasset_package> handle = std::make_unique<uasset_package>();
    handle->package = std::move(*loaded);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Operation exceeded supported bounds",
                      GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Unexpected package open failure", GSection);
    return nullptr;
}

uasset_package* uasset_package_create(uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    if (!created) {
        set_error(error, created.error());
        return nullptr;
    }
    std::unique_ptr<uasset_package> handle = std::make_unique<uasset_package>();
    handle->package = std::move(*created);
    return handle.release();
} catch (const std::bad_alloc&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Operation exceeded supported bounds",
                      GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, UASSET_ERROR_INTERNAL, "Unexpected package creation failure",
                      GSection);
    return nullptr;
}

void uasset_package_release(uasset_package* package) {
    delete package;
}

} // extern "C"

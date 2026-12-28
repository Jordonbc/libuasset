// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "core/error.h"
#include "package/package.h"
#include "package/package_writer.h"
#include "validation/validation_report.h"
#include <libuasset/version.h>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr std::size_t GMinimumAllocationSize = 1;
constexpr const char* GTempFileSuffix = ".libuasset-tmp-";
constexpr std::size_t GMaxTempFileAttempts = 1024;
constexpr const char* GSection = "package-mutations";

#if defined(_WIN32)
constexpr DWORD GWindowsMaxWriteChunk = 0x7FFFFFFFul;
#else
constexpr mode_t GTempFileMode = 0600;
constexpr std::size_t GPosixMaxWriteChunk = 0x7FFFF000U;
#endif

std::atomic<std::uint64_t> GTempFileSequence{0};

/**
 * Builds a unique sibling temporary path next to the destination.
 *
 * The name combines a suffix, process identifier, sequence number and retry
 * index so concurrent writers and pre-existing files never collide.
 *
 * @param target Destination file path.
 * @param attempt Collision retry index.
 * @return Unique sibling path in the destination directory.
 */
std::filesystem::path build_temp_path(const std::filesystem::path& target, std::size_t attempt) {
    std::filesystem::path temp_path = target;
    temp_path += GTempFileSuffix;
#if defined(_WIN32)
    temp_path += std::to_wstring(GetCurrentProcessId());
#else
    temp_path += std::to_string(static_cast<long long>(::getpid()));
#endif
    temp_path += "-";
    temp_path += std::to_string(GTempFileSequence.fetch_add(1));
    temp_path += "-";
    temp_path += std::to_string(attempt);
    return temp_path;
}

void remove_own_temp_file(const std::filesystem::path& temp_path) {
#if defined(_WIN32)
    DeleteFileW(temp_path.c_str());
#else
    ::unlink(temp_path.c_str());
#endif
}

/**
 * Writes bytes to an exclusively-created sibling temporary file and replaces
 * the destination atomically.
 *
 * @param target Destination file path.
 * @param bytes Serialized package bytes.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_IO.
 */
uasset_status write_staged_file(const std::filesystem::path& target,
                                const std::vector<std::uint8_t>& bytes, uasset_error* error) {
#if defined(_WIN32)
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::filesystem::path temp_path;
    bool created = false;
    for (std::size_t attempt = 0; attempt < GMaxTempFileAttempts; ++attempt) {
        temp_path = build_temp_path(target, attempt);
        handle = CreateFileW(temp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            created = true;
            break;
        }
        if (GetLastError() != ERROR_FILE_EXISTS) {
            break;
        }
    }
    if (!created) {
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Unable to create temporary output file");
    }
    bool write_ok = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining = std::min<std::size_t>(
            bytes.size() - offset, static_cast<std::size_t>(GWindowsMaxWriteChunk));
        DWORD written = 0;
        if (WriteFile(handle, bytes.data() + offset, static_cast<DWORD>(remaining), &written,
                      nullptr) == 0 ||
            written == 0) {
            write_ok = false;
            break;
        }
        offset += static_cast<std::size_t>(written);
    }
    if (write_ok && CloseHandle(handle) == 0) {
        handle = INVALID_HANDLE_VALUE;
        write_ok = false;
    } else if (write_ok) {
        handle = INVALID_HANDLE_VALUE;
    }
    if (!write_ok) {
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
        remove_own_temp_file(temp_path);
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    if (MoveFileExW(temp_path.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file");
    }
    return UASSET_OK;
#else
    int fd = -1;
    std::filesystem::path temp_path;
    for (std::size_t attempt = 0; attempt < GMaxTempFileAttempts; ++attempt) {
        temp_path = build_temp_path(target, attempt);
        fd = ::open(temp_path.c_str(), O_WRONLY | O_CREAT | O_EXCL, GTempFileMode);
        if (fd >= 0) {
            break;
        }
        if (errno != EEXIST) {
            break;
        }
    }
    if (fd < 0) {
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Unable to create temporary output file");
    }
    bool write_ok = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining =
            std::min<std::size_t>(bytes.size() - offset, GPosixMaxWriteChunk);
        const ssize_t written = ::write(fd, bytes.data() + offset, remaining);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            write_ok = false;
            break;
        }
        if (written == 0) {
            write_ok = false;
            break;
        }
        offset += static_cast<std::size_t>(written);
    }
    if (!write_ok) {
        ::close(fd);
        remove_own_temp_file(temp_path);
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    if (::close(fd) != 0) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    std::error_code rename_error;
    std::filesystem::rename(temp_path, target, rename_error);
    if (rename_error) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file: " +
                                     rename_error.message());
    }
    return UASSET_OK;
#endif
}

} // namespace

extern "C" {

uasset_status uasset_package_validate(uasset_package* package, uint8_t verify_saved_hash,
                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package validation failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            libuasset::ValidationReportOptions options;
            options.verify_saved_hash = verify_saved_hash != 0U;
            options.validation_mode = package->package.validation_mode;
            options.suppress_unresolved_external_soft_dependencies =
                options.validation_mode == libuasset::ValidationMode::strict;
            const libuasset::ValidationReport report = libuasset::build_validation_report(
                package->package, std::span<const libuasset::Diagnostic>(), options);
            for (const libuasset::ValidationReportEntry& entry : report.entries) {
                if (entry.diagnostic.severity != libuasset::Severity::error) {
                    continue;
                }
                const libuasset::Diagnostic& diagnostic = entry.diagnostic;
                libuasset::Error failure;
                failure.category = diagnostic.category;
                failure.message = diagnostic.message;
                failure.section = diagnostic.section;
                failure.offset = diagnostic.offset;
                failure.has_offset = diagnostic.has_offset;
                failure.path = diagnostic.path;
                failure.limit = diagnostic.limit;
                failure.no_output = diagnostic.no_output;
                failure.custom_version = diagnostic.custom_version;
                return set_error(error, failure);
            }
            if (options.verify_saved_hash &&
                report.saved_hash.state == libuasset::SavedHashReportState::unsupported) {
                libuasset::Error unsupported = libuasset::make_error(
                    ErrorCategory::unsupported_operation,
                    "SavedHash verification is unsupported for modified or programmatic "
                    "packages carrying a stored digest; no serialization was performed",
                    "saved-hash", report.saved_hash.field_offset);
                unsupported.path = "summary.SavedHash";
                unsupported.limit = "unmodified-source-bytes-required";
                return set_error(error, unsupported);
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_write_memory(uasset_package* package,
                                          const uasset_write_options* options, uint8_t** out_data,
                                          size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package memory write failure", [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    option_error != nullptr ? option_error : "Invalid uasset_write_options");
            }
            libuasset::ValueResult<libuasset::WriteResult> result =
                libuasset::serialize_package(package->package, write_options);
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            const size_t size = result->bytes.size();
            uint8_t* buffer =
                static_cast<uint8_t*>(std::malloc(size == 0 ? GMinimumAllocationSize : size));
            if (buffer == nullptr) {
                return make_error_status(error, UASSET_ERROR_INTERNAL,
                                         ErrorCategory::internal_error,
                                         "Failed to allocate output buffer");
            }
            if (size != 0) {
                std::memcpy(buffer, result->bytes.data(), size);
            }
            *out_data = buffer;
            *out_size = size;
            return UASSET_OK;
        });
}

uasset_status uasset_package_write_file(uasset_package* package, const char* path_utf8,
                                        const uasset_write_options* options, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package file write failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            libuasset::ValueResult<std::filesystem::path> target_path = path_from_utf8(path_utf8);
            if (!target_path) {
                set_error(error, target_path.error());
                return status_from_category(target_path.error().category);
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    option_error != nullptr ? option_error : "Invalid uasset_write_options");
            }
            libuasset::ValueResult<libuasset::WriteResult> result =
                libuasset::serialize_package(package->package, write_options);
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            return write_staged_file(*target_path, result->bytes, error);
        });
}

} // extern "C"

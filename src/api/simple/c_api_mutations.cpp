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

#include "format/saved_hash.h"
#include "package/package.h"
#include "package/package_writer.h"
#include <libuasset/version.h>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr std::size_t kMinimumAllocationSize = 1;
constexpr const char* kTempFileSuffix = ".libuasset-tmp-";
constexpr std::size_t kMaxTempFileAttempts = 1024;
constexpr const char* GSection = "package-mutations";

#if defined(_WIN32)
constexpr DWORD kWindowsMaxWriteChunk = 0x7FFFFFFFul;
#else
constexpr mode_t kTempFileMode = 0600;
constexpr std::size_t kPosixMaxWriteChunk = 0x7FFFF000U;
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
    temp_path += kTempFileSuffix;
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

/** Snapshot and no-throw rollback for an interrupted export table append. */
struct ExportAppendCheckpoint {
    std::size_t export_count = 0U;
    std::size_t override_count = 0U;
    std::size_t depends_count = 0U;
    std::size_t proof_count = 0U;
    std::int32_t summary_export_count = 0;
    std::int32_t export_data_name_boundary = 0;
    bool depends_present = false;
    bool modified = false;
};

ExportAppendCheckpoint capture_export_append(const libuasset::Package& package) {
    ExportAppendCheckpoint checkpoint;
    checkpoint.export_count = package.exports.entries().size();
    checkpoint.override_count = package.export_payload_overrides.size();
    checkpoint.depends_count = package.depends_map.export_dependencies.size();
    checkpoint.proof_count = package.loaded_export_append_proofs.size();
    checkpoint.summary_export_count = package.summary.export_count;
    checkpoint.export_data_name_boundary = package.summary.names_referenced_from_export_data_count;
    checkpoint.depends_present = package.depends_map.present;
    checkpoint.modified = package.modified;
    return checkpoint;
}

void rollback_export_append(libuasset::Package& package,
                            const ExportAppendCheckpoint& checkpoint) noexcept {
    while (package.exports.entries().size() > checkpoint.export_count) {
        package.exports.entries().pop_back();
    }
    while (package.export_payload_overrides.size() > checkpoint.override_count) {
        package.export_payload_overrides.pop_back();
    }
    while (package.depends_map.export_dependencies.size() > checkpoint.depends_count) {
        package.depends_map.export_dependencies.pop_back();
    }
    while (package.loaded_export_append_proofs.size() > checkpoint.proof_count) {
        package.loaded_export_append_proofs.pop_back();
    }
    package.summary.export_count = checkpoint.summary_export_count;
    package.summary.names_referenced_from_export_data_count = checkpoint.export_data_name_boundary;
    package.depends_map.present = checkpoint.depends_present;
    package.modified = checkpoint.modified;
}

/**
 * Writes bytes to an exclusively-created sibling temporary file and replaces
 * the destination atomically.
 *
 * @param target Destination file path.
 * @param bytes Serialized package bytes.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_IO.
 */
lu_status write_staged_file(const std::filesystem::path& target,
                            const std::vector<std::uint8_t>& bytes, lu_error* error) {
#if defined(_WIN32)
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::filesystem::path temp_path;
    bool created = false;
    for (std::size_t attempt = 0; attempt < kMaxTempFileAttempts; ++attempt) {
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
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Unable to create temporary output file");
    }
    bool write_ok = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining = std::min<std::size_t>(
            bytes.size() - offset, static_cast<std::size_t>(kWindowsMaxWriteChunk));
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
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    if (MoveFileExW(temp_path.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file");
    }
    return LU_OK;
#else
    int fd = -1;
    std::filesystem::path temp_path;
    for (std::size_t attempt = 0; attempt < kMaxTempFileAttempts; ++attempt) {
        temp_path = build_temp_path(target, attempt);
        fd = ::open(temp_path.c_str(), O_WRONLY | O_CREAT | O_EXCL, kTempFileMode);
        if (fd >= 0) {
            break;
        }
        if (errno != EEXIST) {
            break;
        }
    }
    if (fd < 0) {
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Unable to create temporary output file");
    }
    bool write_ok = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining =
            std::min<std::size_t>(bytes.size() - offset, kPosixMaxWriteChunk);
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
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    if (::close(fd) != 0) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed while writing temporary output file");
    }
    std::error_code rename_error;
    std::filesystem::rename(temp_path, target, rename_error);
    if (rename_error) {
        remove_own_temp_file(temp_path);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file: " +
                                     rename_error.message());
    }
    return LU_OK;
#endif
}

} // namespace

extern "C" {

lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package validation failure", [&]() -> lu_status {
            if (package == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            if (verify_saved_hash == 0U || !package->package.loaded_from_source ||
                package->package.modified) {
                if (verify_saved_hash == 0U) {
                    return LU_OK;
                }
                libuasset::WriteOptions options;
                options.verify_after_write = true;
                options.verify_saved_hash = true;
                libuasset::ValueResult<libuasset::WriteResult> serialized =
                    libuasset::serialize_package(package->package, options);
                if (!serialized) {
                    set_error(error, serialized.error());
                    return status_from_category(serialized.error().category);
                }
                return LU_OK;
            }
            const libuasset::Package& p = package->package;
            if (!p.summary.has_saved_hash) {
                return LU_OK;
            }
            const libuasset::SavedHashCheck hash_check = libuasset::check_saved_hash(
                p.summary, std::span<const std::uint8_t>(p.original_bytes));
            if (hash_check.status == libuasset::SavedHashCheckStatus::invalid_range) {
                return make_error_status(error, LU_ERROR_HASH_MISMATCH,
                                         ErrorCategory::hash_mismatch,
                                         "SavedHash coverage range is invalid");
            }
            if (hash_check.status == libuasset::SavedHashCheckStatus::mismatch) {
                return make_error_status(
                    error, LU_ERROR_HASH_MISMATCH, ErrorCategory::hash_mismatch,
                    "SavedHash mismatch: recomputed Blake3 digest does not match "
                    "stored value");
            }
            return LU_OK;
        });
}

lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                        const uint8_t* data, size_t size, int64_t script_start,
                                        int64_t script_end, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export payload mutation failure", [&]() -> lu_status {
            if (package == nullptr || (data == nullptr && size != 0)) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL and data must match size");
            }
            std::span<const std::uint8_t> bytes;
            if (size != 0) {
                bytes = std::span<const std::uint8_t>(data, size);
            }
            const libuasset::Status status =
                package->package.set_export_payload(export_index, bytes, script_start, script_end);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            return LU_OK;
        });
}

lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package flag mutation failure", [&]() -> lu_status {
            if (package == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            const libuasset::Status status = package->package.set_package_flags(flags);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            return LU_OK;
        });
}

lu_status lu_package_add_name(lu_package* package, const char* utf8_name, uint32_t* out_name_index,
                              lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name table append failure", [&]() -> lu_status {
            if (package == nullptr || utf8_name == nullptr || out_name_index == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package, name and output index must be non-NULL");
            }
            std::uint32_t index = 0;
            const libuasset::Status status = package->package.add_name(utf8_name, index);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_name_index = index;
            return LU_OK;
        });
}

lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                uint32_t* out_import_index, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import table append failure", [&]() -> lu_status {
            if (package == nullptr || info == nullptr || out_import_index == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package, import info and output index must be non-NULL");
            }
            libuasset::ImportEntry entry;
            entry.class_package.index = info->class_package.index;
            entry.class_package.number = info->class_package.number;
            entry.class_name.index = info->class_name.index;
            entry.class_name.number = info->class_name.number;
            entry.outer_index = info->outer_index;
            entry.object_name.index = info->object_name.index;
            entry.object_name.number = info->object_name.number;
            entry.package_name.index = info->package_name.index;
            entry.package_name.number = info->package_name.number;
            entry.has_package_name = info->has_package_name != 0U;
            entry.import_optional = info->import_optional != 0U;
            std::uint32_t index = 0;
            const libuasset::Status status = package->package.add_import(entry, index);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_import_index = index;
            return LU_OK;
        });
}

lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                const uint8_t* payload, size_t payload_size,
                                uint32_t* out_export_index, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export table append failure", [&]() -> lu_status {
            if (package == nullptr || info == nullptr || out_export_index == nullptr ||
                (payload == nullptr && payload_size != 0)) {
                return make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Package, export info, payload and output index are invalid");
            }
            libuasset::ExportEntry entry;
            entry.class_index = info->class_index;
            entry.super_index = info->super_index;
            entry.template_index = info->template_index;
            entry.outer_index = info->outer_index;
            entry.object_name.index = info->object_name.index;
            entry.object_name.number = info->object_name.number;
            entry.object_flags = info->object_flags;
            entry.forced_export = info->forced_export != 0U;
            entry.not_for_client = info->not_for_client != 0U;
            entry.not_for_server = info->not_for_server != 0U;
            entry.is_inherited_instance = info->is_inherited_instance != 0U;
            entry.not_always_loaded_for_editor_game = info->not_always_loaded_for_editor_game != 0U;
            entry.is_asset = info->is_asset != 0U;
            entry.generate_public_hash = info->generate_public_hash != 0U;
            entry.package_flags = info->package_flags;
            entry.first_export_dependency = info->first_export_dependency;
            entry.serialization_before_serialization_dependencies =
                info->serialization_before_serialization_dependencies;
            entry.create_before_serialization_dependencies =
                info->create_before_serialization_dependencies;
            entry.serialization_before_create_dependencies =
                info->serialization_before_create_dependencies;
            entry.create_before_create_dependencies = info->create_before_create_dependencies;
            entry.has_script_offsets = package->package.summary.versions.ue5 >=
                                       libuasset::ue5_version::kScriptSerializationOffset;
            entry.script_serialization_start_offset = info->script_serialization_start_offset;
            entry.script_serialization_end_offset = info->script_serialization_end_offset;
            std::span<const std::uint8_t> bytes;
            if (payload_size != 0) {
                bytes = std::span<const std::uint8_t>(payload, payload_size);
            }
            std::uint32_t index = 0;
            const ExportAppendCheckpoint checkpoint = capture_export_append(package->package);
            libuasset::Status status;
            try {
                const libuasset::LoadedExportAppendProof proof =
                    package->package.programmatic
                        ? libuasset::LoadedExportAppendProof::none
                        : libuasset::LoadedExportAppendProof::canonical_offset_independent_uobject;
                status = package->package.add_export(entry, bytes, index, proof);
            } catch (...) {
                rollback_export_append(package->package, checkpoint);
                throw;
            }
            if (!status) {
                rollback_export_append(package->package, checkpoint);
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_export_index = index;
            return LU_OK;
        });
}

lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                  uint8_t** out_data, size_t* out_size, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package memory write failure", [&]() -> lu_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    option_error != nullptr ? option_error : "Invalid lu_write_options");
            }
            libuasset::ValueResult<libuasset::WriteResult> result =
                libuasset::serialize_package(package->package, write_options);
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            const size_t size = result->bytes.size();
            uint8_t* buffer =
                static_cast<uint8_t*>(std::malloc(size == 0 ? kMinimumAllocationSize : size));
            if (buffer == nullptr) {
                return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                                         "Failed to allocate output buffer");
            }
            if (size != 0) {
                std::memcpy(buffer, result->bytes.data(), size);
            }
            *out_data = buffer;
            *out_size = size;
            return LU_OK;
        });
}

lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                const lu_write_options* options, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package file write failure", [&]() -> lu_status {
            if (package == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    option_error != nullptr ? option_error : "Invalid lu_write_options");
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

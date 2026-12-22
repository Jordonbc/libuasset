#include "libuasset/libuasset.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "blake3.h"
#include "package.h"
#include "package_writer.h"
#include <libuasset/version.h>

#include "c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr std::size_t kSavedHashSize = 20;
constexpr std::size_t kMinimumAllocationSize = 1;

} // namespace

extern "C" {

lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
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
    const std::uint64_t file_size = static_cast<std::uint64_t>(p.original_bytes.size());
    const std::uint64_t hash_end = p.summary.payload_toc_offset > 0
                                       ? static_cast<std::uint64_t>(p.summary.payload_toc_offset)
                                       : file_size;
    if (hash_end > file_size || p.summary.saved_hash_offset + kSavedHashSize > hash_end) {
        return make_error_status(error, LU_ERROR_HASH_MISMATCH, ErrorCategory::hash_mismatch,
                                 "SavedHash coverage range is invalid");
    }
    const std::array<std::uint8_t, kSavedHashSize> computed =
        libuasset::blake3_20_with_zeroed_range(
            std::span<const std::uint8_t>(p.original_bytes.data(),
                                          static_cast<std::size_t>(hash_end)),
            static_cast<std::size_t>(p.summary.saved_hash_offset), kSavedHashSize);
    if (computed != p.summary.saved_hash) {
        return make_error_status(error, LU_ERROR_HASH_MISMATCH, ErrorCategory::hash_mismatch,
                                 "SavedHash mismatch: recomputed Blake3 digest does not match "
                                 "stored value");
    }
    return LU_OK;
}

lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                        const uint8_t* data, size_t size,
                                        int64_t script_start, int64_t script_end,
                                        lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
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
}

lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    const libuasset::Status status = package->package.set_package_flags(flags);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    return LU_OK;
}

lu_status lu_package_add_name(lu_package* package, const char* utf8_name,
                              uint32_t* out_name_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || utf8_name == nullptr || out_name_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package, name and output index must be non-NULL");
    }
    std::uint32_t index = 0;
    const libuasset::Status status =
        package->package.add_name(utf8_name, index);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    *out_name_index = index;
    return LU_OK;
}

lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                uint32_t* out_import_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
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
}

lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                const uint8_t* payload, size_t payload_size,
                                uint32_t* out_export_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || info == nullptr || out_export_index == nullptr ||
        (payload == nullptr && payload_size != 0)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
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
    entry.not_always_loaded_for_editor_game =
        info->not_always_loaded_for_editor_game != 0U;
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
    entry.has_script_offsets =
        package->package.summary.versions.ue5 >= libuasset::ue5_version::kScriptSerializationOffset;
    entry.script_serialization_start_offset = info->script_serialization_start_offset;
    entry.script_serialization_end_offset = info->script_serialization_end_offset;
    std::span<const std::uint8_t> bytes;
    if (payload_size != 0) {
        bytes = std::span<const std::uint8_t>(payload, payload_size);
    }
    std::uint32_t index = 0;
    const libuasset::Status status = package->package.add_export(entry, bytes, index);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    *out_export_index = index;
    return LU_OK;
}

lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                  uint8_t** out_data, size_t* out_size, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    libuasset::WriteOptions write_options;
    if (!parse_write_options(options, write_options)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "lu_write_options.struct_size is too small");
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
}

lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                const lu_write_options* options, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    libuasset::ValueResult<std::filesystem::path> target_path = path_from_utf8(path_utf8);
    if (!target_path) {
        set_error(error, target_path.error());
        return status_from_category(target_path.error().category);
    }
    libuasset::WriteOptions write_options;
    if (!parse_write_options(options, write_options)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "lu_write_options.struct_size is too small");
    }
    libuasset::ValueResult<libuasset::WriteResult> result =
        libuasset::serialize_package(package->package, write_options);
    if (!result) {
        set_error(error, result.error());
        return status_from_category(result.error().category);
    }
    std::filesystem::path temp_path = *target_path;
    temp_path += ".libuasset-tmp";
    {
        std::ofstream stream(temp_path, std::ios::binary | std::ios::trunc);
        if (!stream) {
            return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                     "Unable to create temporary output file");
        }
        if (!result->bytes.empty()) {
            stream.write(reinterpret_cast<const char*>(result->bytes.data()),
                         static_cast<std::streamsize>(result->bytes.size()));
        }
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code remove_error;
            std::filesystem::remove(temp_path, remove_error);
            return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                     "Failed while writing temporary output file");
        }
    }
#if defined(_WIN32)
    if (MoveFileExW(temp_path.c_str(), target_path->c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file");
    }
#else
    std::error_code rename_error;
    std::filesystem::rename(temp_path, *target_path, rename_error);
    if (rename_error) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file: " +
                                     rename_error.message());
    }
#endif
    return LU_OK;
}

} // extern "C"

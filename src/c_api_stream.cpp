#include "libuasset/libuasset_stream.h"

#include <cstddef>
#include <memory>
#include <new>
#include <span>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package_writer.h"

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::parse_open_options;
using libuasset::c_api_detail::parse_write_options;
using libuasset::c_api_detail::path_from_utf8;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "stream";
constexpr std::size_t GReadChunkBytes = 64U << 10;

/** Validates callback option struct sizes before invoking callbacks. */
bool valid_callback_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

} // namespace

lu_package* lu_package_open_stream(const lu_read_callbacks* callbacks,
                                   const lu_open_options* options, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (callbacks == nullptr ||
        !valid_callback_size(callbacks->struct_size, sizeof(lu_read_callbacks)) ||
        callbacks->read == nullptr) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Read callbacks and read function are required", GSection);
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small", GSection);
        return nullptr;
    }
    if (open_options.source_name.empty()) {
        open_options.source_name = "<stream>";
    }
    try {
        std::vector<std::uint8_t> bytes;
        std::vector<std::uint8_t> chunk(GReadChunkBytes);
        while (true) {
            std::size_t count = 0U;
            const int result = callbacks->read(callbacks->user, chunk.data(), chunk.size(), &count);
            if (result != 0) {
                make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                  "Read callback reported failure", GSection);
                return nullptr;
            }
            if (count > chunk.size()) {
                make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                  "Read callback returned more bytes than capacity", GSection);
                return nullptr;
            }
            if (count == 0U) {
                break;
            }
            if (bytes.size() > bytes.max_size() - count) {
                make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                  "Stream input exceeds addressable size", GSection);
                return nullptr;
            }
            bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + count);
        }
        ValueResult<libuasset::Package> loaded = libuasset::load_package_from_memory(
            std::span<const std::uint8_t>(bytes.data(), bytes.size()), open_options);
        if (!loaded) {
            set_error(error, loaded.error());
            return nullptr;
        }
        std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
        handle->package = std::move(*loaded);
        return handle.release();
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate stream package handle");
        return nullptr;
    } catch (const std::length_error&) {
        make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                          "Stream input exceeds supported bounds", GSection);
        return nullptr;
    } catch (...) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Unexpected stream open failure", GSection);
        return nullptr;
    }
}

lu_package* lu_package_open_file_mapped(const char* path_utf8, const lu_open_options* options,
                                        lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    libuasset::ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small", GSection);
        return nullptr;
    }
    open_options.source_name = path_utf8;
    try {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_file_mapped(*path, open_options);
        if (!loaded) {
            set_error(error, loaded.error());
            return nullptr;
        }
        std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
        handle->package = std::move(*loaded);
        return handle.release();
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate mapped package handle", GSection);
        return nullptr;
    } catch (...) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Unexpected mapped package open failure", GSection);
        return nullptr;
    }
}

uint8_t lu_package_is_memory_mapped(const lu_package* package) {
    return package != nullptr && package->package.original_bytes.is_mapped() ? 1U : 0U;
}

lu_status lu_package_write_stream(lu_package* package, const lu_write_callbacks* callbacks,
                                  const lu_write_options* options, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || callbacks == nullptr ||
                !valid_callback_size(callbacks->struct_size, sizeof(lu_write_callbacks)) ||
                callbacks->write == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, write callbacks and write function are required",
                                    GSection);
            }
            libuasset::WriteOptions write_options;
            if (!parse_write_options(options, write_options)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "lu_write_options.struct_size is too small", GSection);
            }
            ValueResult<libuasset::WriteResult> serialized =
                libuasset::serialize_package(package->package, write_options);
            if (!serialized) {
                return set_error(error, serialized.error());
            }
            const std::vector<std::uint8_t>& bytes = serialized->bytes;
            if (bytes.empty()) {
                return tagged_error(error, LU_ERROR_INTERNAL,
                                    "Serialized package unexpectedly produced no bytes", GSection);
            }
            if (callbacks->write(callbacks->user, bytes.data(), bytes.size()) != 0) {
                return tagged_error(error, LU_ERROR_IO, "Write callback reported failure",
                                    GSection);
            }
            if (error != nullptr) {
                lu_error_clear(error);
            }
            return LU_OK;
        },
        GSection, "Unexpected stream write failure");
}

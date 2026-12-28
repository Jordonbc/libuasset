// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>

#include <cstddef>
#include <memory>
#include <new>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package_writer.h"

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

uasset_package* uasset_package_open_stream(const uasset_read_callbacks* callbacks,
                                           const uasset_open_options* options,
                                           uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (callbacks == nullptr ||
        !valid_callback_size(callbacks->struct_size, sizeof(uasset_read_callbacks)) ||
        callbacks->read == nullptr) {
        make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Read callbacks and read function are required", GSection);
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error : "uasset_open_options is invalid",
                          GSection);
        return nullptr;
    }
    if (open_options.source_name.empty()) {
        open_options.source_name = "<stream>";
    }
    {
        std::vector<std::uint8_t> bytes;
        std::vector<std::uint8_t> chunk(GReadChunkBytes);
        while (true) {
            std::size_t count = 0U;
            const int result = callbacks->read(callbacks->user, chunk.data(), chunk.size(), &count);
            if (result != 0) {
                make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                  "Read callback reported failure", GSection);
                return nullptr;
            }
            if (count > chunk.size()) {
                make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                  "Read callback returned more bytes than capacity", GSection);
                return nullptr;
            }
            if (count == 0U) {
                break;
            }
            if (bytes.size() > bytes.max_size() - count) {
                make_error_status(error, UASSET_ERROR_IO, ErrorCategory::io_error,
                                  "Stream input exceeds addressable size", GSection);
                return nullptr;
            }
            bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + count);
        }
        ValueResult<libuasset::Package> loaded = libuasset::load_package_from_storage(
            libuasset::ByteStorage(std::move(bytes)), open_options);
        if (!loaded) {
            set_error(error, loaded.error());
            return nullptr;
        }
        std::unique_ptr<uasset_package> handle = std::make_unique<uasset_package>();
        handle->package = std::move(*loaded);
        return handle.release();
    }
} catch (const std::bad_alloc&) {
    tagged_error(error, UASSET_ERROR_INTERNAL, "Stream allocation failed", GSection);
    return nullptr;
} catch (const std::length_error&) {
    tagged_error(error, UASSET_ERROR_IO, "Stream input exceeds supported bounds", GSection);
    return nullptr;
} catch (...) {
    tagged_error(error, UASSET_ERROR_INTERNAL, "Unexpected stream open failure", GSection);
    return nullptr;
}

uasset_package* uasset_package_open_file_mapped(const char* path_utf8,
                                                const uasset_open_options* options,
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
                          option_error != nullptr ? option_error : "uasset_open_options is invalid",
                          GSection);
        return nullptr;
    }
    open_options.source_name = path_utf8;
    {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_file_mapped(*path, open_options);
        if (!loaded) {
            set_error(error, loaded.error());
            return nullptr;
        }
        std::unique_ptr<uasset_package> handle = std::make_unique<uasset_package>();
        handle->package = std::move(*loaded);
        return handle.release();
    }
} catch (const std::bad_alloc&) {
    tagged_error(error, UASSET_ERROR_INTERNAL, "Mapped package allocation failed", GSection);
    return nullptr;
} catch (...) {
    tagged_error(error, UASSET_ERROR_INTERNAL, "Unexpected mapped package open failure", GSection);
    return nullptr;
}

uint8_t uasset_package_is_memory_mapped(const uasset_package* package) {
    return package != nullptr && package->package.original_bytes.is_mapped() ? 1U : 0U;
}

uasset_status uasset_package_write_stream(uasset_package* package,
                                          const uasset_write_callbacks* callbacks,
                                          const uasset_write_options* options,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || callbacks == nullptr ||
                !valid_callback_size(callbacks->struct_size, sizeof(uasset_write_callbacks)) ||
                callbacks->write == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, write callbacks and write function are required",
                                    GSection);
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    option_error != nullptr ? option_error
                                                            : "Invalid uasset_write_options",
                                    GSection);
            }
            ValueResult<libuasset::WriteResult> serialized =
                libuasset::serialize_package(package->package, write_options);
            if (!serialized) {
                return set_error(error, serialized.error());
            }
            const std::vector<std::uint8_t>& bytes = serialized->bytes;
            if (bytes.empty()) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Serialized package unexpectedly produced no bytes", GSection);
            }
            if (callbacks->write(callbacks->user, bytes.data(), bytes.size()) != 0) {
                return tagged_error(error, UASSET_ERROR_IO, "Write callback reported failure",
                                    GSection);
            }
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected stream write failure");
}

uasset_status uasset_package_get_original_bytes(const uasset_package* package,
                                                const uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, "raw-package", "Unexpected raw package query failure", [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package and output pointers are required", "raw-package");
            }
            const libuasset::ByteStorage& bytes = package->package.original_bytes;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return UASSET_OK;
        });
}

// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "core/error.h"
#include "format/byte_source.h"

namespace libuasset {

/** RAII owner for one read-only memory-mapped regular file region. */
class MappedFileRegion {
  public:
    MappedFileRegion() = default;
    MappedFileRegion(const MappedFileRegion&) = delete;
    MappedFileRegion& operator=(const MappedFileRegion&) = delete;
    ~MappedFileRegion();

    /** Returns the borrowed view of mapped bytes (empty for zero-size files). */
    std::span<const std::uint8_t> bytes() const noexcept;

    /** Creates a mapping for path; returns io_error Error on failure. */
    static ValueResult<std::shared_ptr<MappedFileRegion>> create(const std::filesystem::path& path);

  private:
#if defined(_WIN32)
    void* file_ = nullptr;
    void* mapping_ = nullptr;
    void* view_ = nullptr;
#else
    void* address_ = nullptr;
#endif
    std::size_t size_ = 0U;
};

/**
 * Opens a regular file for positioned reads using pread/ReadFile.
 *
 * @param path Regular package file path.
 * @return Positioned byte source or io_error Error on failure.
 */
ValueResult<std::shared_ptr<ByteSource>>
open_positioned_file_source(const std::filesystem::path& path);

/**
 * Opens and maps a regular file for read-only inspection.
 *
 * @param path Regular package file path.
 * @return Mapped byte source or io_error Error on failure.
 */
ValueResult<std::shared_ptr<ByteSource>> open_mapped_file_source(const std::filesystem::path& path);

} // namespace libuasset

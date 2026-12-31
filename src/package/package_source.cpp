// SPDX-License-Identifier: MPL-2.0

#include "package/package_source.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace libuasset {

namespace {

Status validate_source_range(std::uint64_t source_size, std::uint64_t offset, std::uint64_t count) {
    if (offset > source_size || count > source_size - offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Byte source read range [" + std::to_string(offset) + ", +" + std::to_string(count) +
                ") exceeds source size " + std::to_string(source_size),
            "byte-source", offset));
    }
    return {};
}

#if !defined(_WIN32)
constexpr std::size_t GPreadChunkMax =
    static_cast<std::size_t>(std::numeric_limits<ssize_t>::max());

/** Stack RAII owner for a raw POSIX descriptor during open/validation. */
class ScopedDescriptor {
  public:
    explicit ScopedDescriptor(int descriptor) noexcept : descriptor_(descriptor) {}
    ScopedDescriptor(const ScopedDescriptor&) = delete;
    ScopedDescriptor& operator=(const ScopedDescriptor&) = delete;
    ~ScopedDescriptor() {
        if (descriptor_ >= 0) {
            ::close(descriptor_);
        }
    }
    int get() const noexcept {
        return descriptor_;
    }
    void release() noexcept {
        descriptor_ = -1;
    }

  private:
    int descriptor_ = -1;
};

/** Positioned-file source backed by an owned descriptor. */
class PositionedFileSource final : public ByteSource {
  public:
    PositionedFileSource() = default;
    PositionedFileSource(const PositionedFileSource&) = delete;
    PositionedFileSource& operator=(const PositionedFileSource&) = delete;
    ~PositionedFileSource() override {
        if (descriptor_ >= 0) {
            ::close(descriptor_);
        }
    }

    void adopt(int descriptor, std::uint64_t size) noexcept {
        descriptor_ = descriptor;
        size_ = size;
    }

    std::uint64_t size() const noexcept override {
        return size_;
    }

    Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        const Status bounds = validate_source_range(size_, offset, dst.size());
        if (!bounds) {
            return bounds;
        }
        std::size_t done = 0U;
        while (done < dst.size()) {
            const std::size_t remaining = dst.size() - done;
            const std::size_t chunk = std::min(remaining, GPreadChunkMax);
            const std::uint64_t position = offset + done;
            if (position > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
                return std::unexpected(
                    make_error(ErrorCategory::io_error,
                               "Package file offset exceeds platform positioned-read range",
                               "byte-source", position));
            }
            const ssize_t count =
                ::pread(descriptor_, dst.data() + done, chunk, static_cast<off_t>(position));
            if (count < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return std::unexpected(make_error(ErrorCategory::io_error,
                                                  "Positioned package file read failed (errno " +
                                                      std::to_string(errno) + ")",
                                                  "byte-source", position));
            }
            if (count == 0) {
                return std::unexpected(
                    make_error(ErrorCategory::io_error,
                               "Unexpected end of package file during positioned read",
                               "byte-source", position));
            }
            done += static_cast<std::size_t>(count);
        }
        return {};
    }

  private:
    int descriptor_ = -1;
    std::uint64_t size_ = 0U;
};

#else
/** Stack RAII owner for a raw Win32 handle during open/validation. */
class ScopedHandle {
  public:
    explicit ScopedHandle(HANDLE handle) noexcept : handle_(handle) {}
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    ~ScopedHandle() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }
    HANDLE get() const noexcept {
        return handle_;
    }
    void release() noexcept {
        handle_ = INVALID_HANDLE_VALUE;
    }

  private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

/** Positioned-file source backed by an owned overlapped file handle. */
class PositionedFileSource final : public ByteSource {
  public:
    PositionedFileSource() = default;
    PositionedFileSource(const PositionedFileSource&) = delete;
    PositionedFileSource& operator=(const PositionedFileSource&) = delete;
    ~PositionedFileSource() override {
        if (handle_ != reinterpret_cast<void*>(INVALID_HANDLE_VALUE)) {
            CloseHandle(static_cast<HANDLE>(handle_));
        }
    }

    void adopt(HANDLE handle, std::uint64_t size) noexcept {
        handle_ = static_cast<void*>(handle);
        size_ = size;
    }

    std::uint64_t size() const noexcept override {
        return size_;
    }

    Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        const Status bounds = validate_source_range(size_, offset, dst.size());
        if (!bounds) {
            return bounds;
        }
        constexpr std::size_t kMaxReadChunk = 1U << 30;
        std::size_t done = 0U;
        while (done < dst.size()) {
            const std::size_t chunk = std::min(dst.size() - done, kMaxReadChunk);
            const std::uint64_t position = offset + done;
            OVERLAPPED overlapped{};
            overlapped.Offset = static_cast<DWORD>(position & 0xFFFFFFFFULL);
            overlapped.OffsetHigh = static_cast<DWORD>(position >> 32U);
            DWORD read = 0U;
            const HANDLE handle = static_cast<HANDLE>(handle_);
            if (!ReadFile(handle, dst.data() + done, static_cast<DWORD>(chunk), &read,
                          &overlapped)) {
                const DWORD error = GetLastError();
                if (error != ERROR_IO_PENDING) {
                    return std::unexpected(
                        make_error(ErrorCategory::io_error,
                                   "Positioned package file read failed (Win32 error " +
                                       std::to_string(error) + ")",
                                   "byte-source", position));
                }
                if (!GetOverlappedResult(handle, &overlapped, &read, TRUE)) {
                    return std::unexpected(
                        make_error(ErrorCategory::io_error,
                                   "Positioned package file overlapped read failed (Win32 error " +
                                       std::to_string(GetLastError()) + ")",
                                   "byte-source", position));
                }
            }
            if (read == 0U) {
                return std::unexpected(
                    make_error(ErrorCategory::io_error,
                               "Unexpected end of package file during positioned read",
                               "byte-source", position));
            }
            done += static_cast<std::size_t>(read);
        }
        return {};
    }

  private:
    void* handle_ = reinterpret_cast<void*>(INVALID_HANDLE_VALUE);
    std::uint64_t size_ = 0U;
};
#endif

/** Memory-mapped source retaining its mapping for the read lifetime. */
class MappedFileSource final : public ByteSource {
  public:
    explicit MappedFileSource(std::shared_ptr<MappedFileRegion> region)
        : region_(std::move(region)) {}
    MappedFileSource(const MappedFileSource&) = delete;
    MappedFileSource& operator=(const MappedFileSource&) = delete;

    std::uint64_t size() const noexcept override {
        return static_cast<std::uint64_t>(region_->bytes().size());
    }

    Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        const Status bounds = validate_source_range(size(), offset, dst.size());
        if (!bounds) {
            return bounds;
        }
        if (!dst.empty()) {
            std::memcpy(dst.data(), region_->bytes().data() + offset, dst.size());
        }
        return {};
    }

  private:
    std::shared_ptr<MappedFileRegion> region_;
};

} // namespace

#if defined(_WIN32)
MappedFileRegion::~MappedFileRegion() {
    if (view_ != nullptr) {
        UnmapViewOfFile(view_);
    }
    if (mapping_ != nullptr && mapping_ != reinterpret_cast<void*>(INVALID_HANDLE_VALUE)) {
        CloseHandle(static_cast<HANDLE>(mapping_));
    }
    if (file_ != nullptr && file_ != reinterpret_cast<void*>(INVALID_HANDLE_VALUE)) {
        CloseHandle(static_cast<HANDLE>(file_));
    }
}

std::span<const std::uint8_t> MappedFileRegion::bytes() const noexcept {
    if (size_ == 0U) {
        return {};
    }
    return std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(view_), size_);
}

ValueResult<std::shared_ptr<MappedFileRegion>>
MappedFileRegion::create(const std::filesystem::path& path) {
    std::shared_ptr<MappedFileRegion> region = std::make_shared<MappedFileRegion>();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to open package file for mapping"));
    }
    region->file_ = file;
    LARGE_INTEGER file_size{};
    if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart < 0) {
        return std::unexpected(make_error(ErrorCategory::io_error,
                                          "Unable to determine package file size for mapping"));
    }
    if (static_cast<std::uint64_t>(file_size.QuadPart) >
        static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package file is too large for this platform"));
    }
    region->size_ = static_cast<std::size_t>(file_size.QuadPart);
    if (region->size_ == 0U) {
        return region;
    }
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0U, 0U, nullptr);
    if (mapping == nullptr || mapping == INVALID_HANDLE_VALUE) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to create package file mapping"));
    }
    region->mapping_ = mapping;
    region->view_ = MapViewOfFile(mapping, FILE_MAP_READ, 0U, 0U, 0U);
    if (region->view_ == nullptr) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to map package file view"));
    }
    return region;
}
#else
MappedFileRegion::~MappedFileRegion() {
    if (address_ != nullptr && size_ != 0U) {
        munmap(address_, size_);
    }
}

std::span<const std::uint8_t> MappedFileRegion::bytes() const noexcept {
    if (size_ == 0U) {
        return {};
    }
    return std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(address_), size_);
}

ValueResult<std::shared_ptr<MappedFileRegion>>
MappedFileRegion::create(const std::filesystem::path& path) {
    std::shared_ptr<MappedFileRegion> region = std::make_shared<MappedFileRegion>();
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to open package file for mapping"));
    }
    struct stat status{};
    if (::fstat(fd, &status) != 0) {
        ::close(fd);
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to stat package file for mapping"));
    }
    if (!S_ISREG(status.st_mode)) {
        ::close(fd);
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package mapping requires a regular file"));
    }
    if (status.st_size < 0 ||
        static_cast<std::uint64_t>(status.st_size) >
            static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        ::close(fd);
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package file is too large for this platform"));
    }
    region->size_ = static_cast<std::size_t>(status.st_size);
    if (region->size_ == 0U) {
        ::close(fd);
        return region;
    }
    void* mapped = ::mmap(nullptr, region->size_, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (mapped == MAP_FAILED) {
        return std::unexpected(make_error(ErrorCategory::io_error, "Unable to map package file"));
    }
    region->address_ = mapped;
    return region;
}
#endif

ValueResult<std::shared_ptr<ByteSource>>
open_positioned_file_source(const std::filesystem::path& path) {
#if defined(_WIN32)
    std::shared_ptr<PositionedFileSource> source = std::make_shared<PositionedFileSource>();
    HANDLE raw_handle =
        CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (raw_handle == INVALID_HANDLE_VALUE) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to open package file for reading"));
    }
    ScopedHandle handle(raw_handle);
    if (GetFileType(handle.get()) != FILE_TYPE_DISK) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package reading requires a regular file"));
    }
    LARGE_INTEGER file_size{};
    if (!GetFileSizeEx(handle.get(), &file_size) || file_size.QuadPart < 0) {
        return std::unexpected(make_error(ErrorCategory::io_error,
                                          "Unable to determine package file size for reading"));
    }
    const std::uint64_t size = static_cast<std::uint64_t>(file_size.QuadPart);
    source->adopt(handle.get(), size);
    handle.release();
    return std::static_pointer_cast<ByteSource>(source);
#else
    std::shared_ptr<PositionedFileSource> source = std::make_shared<PositionedFileSource>();
    const int raw_descriptor = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (raw_descriptor < 0) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to open package file for reading"));
    }
    ScopedDescriptor descriptor(raw_descriptor);
    struct stat status{};
    if (::fstat(descriptor.get(), &status) != 0) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Unable to stat package file for reading"));
    }
    if (!S_ISREG(status.st_mode)) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package reading requires a regular file"));
    }
    if (status.st_size < 0 || static_cast<std::uint64_t>(status.st_size) >
                                  static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::io_error, "Package file is too large for this platform"));
    }
    const std::uint64_t size = static_cast<std::uint64_t>(status.st_size);
    source->adopt(descriptor.get(), size);
    descriptor.release();
    return std::static_pointer_cast<ByteSource>(source);
#endif
}

ValueResult<std::shared_ptr<ByteSource>>
open_mapped_file_source(const std::filesystem::path& path) {
    ValueResult<std::shared_ptr<MappedFileRegion>> region = MappedFileRegion::create(path);
    if (!region) {
        return std::unexpected(region.error());
    }
    return std::make_shared<MappedFileSource>(std::move(*region));
}

} // namespace libuasset

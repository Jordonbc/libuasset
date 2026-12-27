// SPDX-License-Identifier: MPL-2.0

#include "package/package.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "package/package_util.h"

namespace libuasset {

namespace {

/**
 * Describes a cooked split-segment suffix for classification and sibling checks.
 */
struct SplitSegmentSuffix {
    /** Lowercase filename suffix. */
    const char* suffix;
    /** Human-readable segment kind used in error messages. */
    const char* description;
};

/** All recognized cooked split-segment suffixes. */
constexpr SplitSegmentSuffix kSplitSegmentSuffixes[] = {
    {".m.ubulk", "cooked split memory-mapped bulk segment"},
    {".uexp", "cooked split export data segment"},
    {".ubulk", "cooked split bulk data segment"},
    {".uptnl", "cooked split optional bulk data segment"},
};

/**
 * Lowercases ASCII bytes of a string.
 *
 * @param text Input text.
 * @return Lowercased copy.
 */
std::string lowercase_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char value : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(value))));
    }
    return result;
}

/**
 * Checks whether text ends with suffix ignoring ASCII case.
 *
 * @param text Text to inspect.
 * @param suffix Candidate suffix.
 * @return True when suffix matches the end of text case-insensitively.
 */
bool ends_with_ci(std::string_view text, std::string_view suffix) {
    if (suffix.size() > text.size()) {
        return false;
    }
    return lowercase_ascii(text.substr(text.size() - suffix.size())) == lowercase_ascii(suffix);
}

/** RAII owner for one read-only memory-mapped file region. */
class MappedFileRegion {
  public:
    MappedFileRegion() = default;
    MappedFileRegion(const MappedFileRegion&) = delete;
    MappedFileRegion& operator=(const MappedFileRegion&) = delete;

    ~MappedFileRegion() {
#if defined(_WIN32)
        if (view_ != nullptr) {
            UnmapViewOfFile(view_);
        }
        if (mapping_ != nullptr && mapping_ != INVALID_HANDLE_VALUE) {
            CloseHandle(mapping_);
        }
        if (file_ != INVALID_HANDLE_VALUE) {
            CloseHandle(file_);
        }
#else
        if (address_ != nullptr && size_ != 0U) {
            munmap(address_, size_);
        }
#endif
    }

    /** Returns the borrowed view of mapped bytes (empty for zero-size files). */
    std::span<const std::uint8_t> bytes() const noexcept {
        if (size_ == 0U) {
            return {};
        }
#if defined(_WIN32)
        return std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(view_), size_);
#else
        return std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(address_), size_);
#endif
    }

    /** Creates a mapping for path; returns io_error Error on failure. */
    static ValueResult<std::shared_ptr<MappedFileRegion>>
    create(const std::filesystem::path& path) {
        std::shared_ptr<MappedFileRegion> region = std::make_shared<MappedFileRegion>();
#if defined(_WIN32)
        region->file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (region->file_ == INVALID_HANDLE_VALUE) {
            return std::unexpected(
                make_error(ErrorCategory::io_error, "Unable to open package file for mapping"));
        }
        LARGE_INTEGER file_size{};
        if (!GetFileSizeEx(region->file_, &file_size) || file_size.QuadPart < 0) {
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
        region->mapping_ =
            CreateFileMappingW(region->file_, nullptr, PAGE_READONLY, 0U, 0U, nullptr);
        if (region->mapping_ == nullptr || region->mapping_ == INVALID_HANDLE_VALUE) {
            return std::unexpected(
                make_error(ErrorCategory::io_error, "Unable to create package file mapping"));
        }
        region->view_ = MapViewOfFile(region->mapping_, FILE_MAP_READ, 0U, 0U, 0U);
        if (region->view_ == nullptr) {
            return std::unexpected(
                make_error(ErrorCategory::io_error, "Unable to map package file view"));
        }
        return std::static_pointer_cast<MappedFileRegion>(region);
#else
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
            return std::unexpected(
                make_error(ErrorCategory::io_error, "Unable to map package file"));
        }
        region->address_ = mapped;
        return region;
#endif
    }

  private:
#if defined(_WIN32)
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE mapping_ = nullptr;
    void* view_ = nullptr;
#else
    void* address_ = nullptr;
#endif
    std::size_t size_ = 0U;
};

} // namespace

Status classify_package_path(const std::filesystem::path& path) {
    const std::string filename = lowercase_ascii(path.filename().string());
    const std::string source_path = path.string();
    for (const SplitSegmentSuffix& segment : kSplitSegmentSuffixes) {
        if (ends_with_ci(filename, segment.suffix)) {
            Error error = make_error(ErrorCategory::unsupported_segment,
                                     "Input extension " + std::string(segment.suffix) +
                                         " identifies a " + segment.description,
                                     "path-classification");
            error.path = source_path;
            error.limit = segment.suffix;
            return std::unexpected(std::move(error));
        }
    }
    const std::string extension = lowercase_ascii(path.extension().string());
    if (extension == ".utxt" || extension == ".utxtmap") {
        Error error = make_error(
            ErrorCategory::unsupported_text_format,
            "Input extension " + extension +
                " identifies a text structured-archive package; its grammar is unresolved in the "
                "supplied specification",
            "path-classification");
        error.path = source_path;
        error.limit = extension;
        return std::unexpected(std::move(error));
    }
    if (extension == ".pak" || extension == ".utoc" || extension == ".ucas") {
        Error error = make_error(ErrorCategory::unsupported_container,
                                 "Input extension " + extension +
                                     " identifies an unsupported packaged-game container",
                                 "path-classification");
        error.path = source_path;
        error.limit = extension;
        return std::unexpected(std::move(error));
    }
    if (extension == ".upayload") {
        Error error =
            make_error(ErrorCategory::unsupported_container,
                       "A standalone .upayload file is a payload sidecar, not a package file",
                       "path-classification");
        error.path = source_path;
        error.limit = "requires-package-companion";
        return std::unexpected(std::move(error));
    }
    if (extension == ".bin") {
        Error error = make_error(
            ErrorCategory::unsupported_container,
            "Input extension .bin identifies a standalone asset-registry state sidecar, not a "
            "package file; it cannot be parsed as an Unreal package",
            "path-classification");
        error.path = source_path;
        error.limit = "sidecar-not-package";
        return std::unexpected(std::move(error));
    }
    return {};
}

Status check_split_segments(const std::filesystem::path& path) {
    // Specifications/22 classifies companion split segments at file level
    // before magic/version parsing; Specifications/27 lists split segments
    // after summary flags/compression. The file loader keeps the earlier
    // file-level classification and never opens the sibling segment.
    std::filesystem::path stem = path;
    stem.replace_extension();
    for (const SplitSegmentSuffix& segment : kSplitSegmentSuffixes) {
        std::filesystem::path sibling = stem;
        sibling += segment.suffix;
        std::error_code error;
        if (std::filesystem::exists(sibling, error) && !error) {
            Error failure =
                make_error(ErrorCategory::unsupported_segment,
                           "Package has companion cooked split segment '" + sibling.string() +
                               "'; split cooked layouts are unsupported",
                           "split-segments");
            failure.path = sibling.string();
            failure.limit = segment.suffix;
            return std::unexpected(std::move(failure));
        }
    }
    return {};
}

ValueResult<Package> load_package_from_file(const std::filesystem::path& path,
                                            const OpenOptions& options) {
    OpenOptions effective = options;
    if (effective.source_name.empty()) {
        effective.source_name = path.string();
    }
    const Status classification = classify_package_path(path);
    if (!classification) {
        return std::unexpected(add_source_context(classification.error(), effective.source_name));
    }
    const Status siblings = check_split_segments(path);
    if (!siblings) {
        return std::unexpected(add_source_context(siblings.error(), effective.source_name));
    }
    std::error_code error;
    const std::uintmax_t file_size = std::filesystem::file_size(path, error);
    if (error) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error, "Unable to stat package file: " + error.message()),
            effective.source_name));
    }
    if (file_size > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error, "Package file is too large for this platform"),
            effective.source_name));
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error, "Unable to open package file for reading"),
            effective.source_name));
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file_size));
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        if (!stream || static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::io_error, "Failed to read complete package file"),
                effective.source_name));
        }
    }
    return load_package_from_storage(ByteStorage(std::move(bytes)), effective);
}

ValueResult<Package> load_package_from_file_mapped(const std::filesystem::path& path,
                                                   const OpenOptions& options) {
    OpenOptions effective = options;
    if (effective.source_name.empty()) {
        effective.source_name = path.string();
    }
    const Status classification = classify_package_path(path);
    if (!classification) {
        return std::unexpected(add_source_context(classification.error(), effective.source_name));
    }
    const Status siblings = check_split_segments(path);
    if (!siblings) {
        return std::unexpected(add_source_context(siblings.error(), effective.source_name));
    }
    ValueResult<std::shared_ptr<MappedFileRegion>> region = MappedFileRegion::create(path);
    if (!region) {
        return std::unexpected(add_source_context(region.error(), effective.source_name));
    }
    std::shared_ptr<const void> owner = std::static_pointer_cast<const void>(*region);
    return load_package_from_mapped_memory((*region)->bytes(), std::move(owner), effective);
}

namespace {

/** Adds a known byte interval if nonempty and in bounds. */
void add_known_interval(std::vector<std::pair<std::uint64_t, std::uint64_t>>& intervals,
                        std::uint64_t offset, std::uint64_t end, std::uint64_t file_size) {
    if (end <= offset || offset >= file_size) {
        return;
    }
    intervals.emplace_back(offset, std::min(end, file_size));
}

/** Adds a SectionRange when present and nonempty. */
void add_section_interval(std::vector<std::pair<std::uint64_t, std::uint64_t>>& intervals,
                          const SectionRange& range, std::uint64_t file_size) {
    if (range.present) {
        add_known_interval(intervals, range.offset, range.end, file_size);
    }
}

} // namespace

std::vector<UnknownByteRange> collect_unknown_ranges(const Package& package) {
    std::vector<UnknownByteRange> result;
    if (!package.loaded_from_source || package.original_bytes.empty()) {
        return result;
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    const std::uint64_t header_limit =
        package.summary.total_header_size > 0
            ? static_cast<std::uint64_t>(package.summary.total_header_size)
            : 0U;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> known;
    add_section_interval(known, package.summary_range, file_size);
    add_section_interval(known, package.name_range, file_size);
    add_section_interval(known, package.soft_path_range, file_size);
    add_section_interval(known, package.gatherable_range, file_size);
    add_section_interval(known, package.metadata_range, file_size);
    add_section_interval(known, package.import_range, file_size);
    add_section_interval(known, package.export_range, file_size);
    add_section_interval(known, package.depends_range, file_size);
    add_section_interval(known, package.soft_ref_range, file_size);
    add_section_interval(known, package.searchable_range, file_size);
    add_section_interval(known, package.ith_range, file_size);
    add_section_interval(known, package.thumbnail_table_range, file_size);
    for (const SectionRange& range : package.thumbnail_payload_ranges) {
        add_section_interval(known, range, file_size);
    }
    add_section_interval(known, package.registry_main_range, file_size);
    add_section_interval(known, package.registry_dep_range, file_size);
    add_section_interval(known, package.world_tile_range, file_size);
    add_section_interval(known, package.preload_range, file_size);
    if (package.offset_table.present) {
        if (!package.offset_table.table_ranges.empty()) {
            for (const OffsetTableRange& range : package.offset_table.table_ranges) {
                add_known_interval(known, range.offset, range.end, file_size);
            }
        } else {
            add_known_interval(known, package.offset_table.offset, package.offset_table.end_offset,
                               file_size);
        }
    }
    if (package.original_export_offsets.size() == package.exports.entries().size() &&
        package.original_export_sizes.size() == package.exports.entries().size()) {
        for (std::size_t index = 0; index < package.original_export_offsets.size(); ++index) {
            const std::int64_t offset = package.original_export_offsets[index];
            const std::int64_t size = package.original_export_sizes[index];
            if (offset >= 0 && size > 0) {
                add_known_interval(known, static_cast<std::uint64_t>(offset),
                                   static_cast<std::uint64_t>(offset) +
                                       static_cast<std::uint64_t>(size),
                                   file_size);
            }
        }
    } else {
        for (const ExportEntry& entry : package.exports.entries()) {
            if (entry.serial_offset >= 0 && entry.serial_size > 0) {
                add_known_interval(known, static_cast<std::uint64_t>(entry.serial_offset),
                                   static_cast<std::uint64_t>(entry.serial_offset) +
                                       static_cast<std::uint64_t>(entry.serial_size),
                                   file_size);
            }
        }
    }
    if (package.trailer.present) {
        add_known_interval(known, package.trailer.offset,
                           package.trailer.offset + package.trailer.trailer_length, file_size);
    }
    add_known_interval(known, package.end_tag_offset, package.end_tag_offset + 4U, file_size);

    std::sort(known.begin(), known.end());
    std::vector<std::pair<std::uint64_t, std::uint64_t>> merged;
    for (const auto& interval : known) {
        if (!merged.empty() && interval.first <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, interval.second);
        } else {
            merged.emplace_back(interval.first, interval.second);
        }
    }
    std::vector<std::uint64_t> boundaries = {0U, header_limit, package.end_tag_offset,
                                             package.end_tag_offset + 4U, file_size};
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    auto classify = [&](std::uint64_t start) {
        if (start < header_limit) {
            return UnknownRangeRegion::header_gap;
        }
        if (start >= package.end_tag_offset + 4U) {
            return UnknownRangeRegion::trailer_gap;
        }
        return UnknownRangeRegion::data_gap;
    };
    std::uint64_t cursor = 0U;
    auto append_gap = [&](std::uint64_t start, std::uint64_t end) {
        if (end <= start) {
            return;
        }
        std::uint64_t piece = start;
        for (std::uint64_t boundary : boundaries) {
            if (boundary <= piece) {
                continue;
            }
            const std::uint64_t piece_end = std::min(end, boundary);
            if (piece_end > piece) {
                result.push_back(UnknownByteRange{piece, piece_end - piece, classify(piece)});
                piece = piece_end;
            }
            if (piece >= end) {
                break;
            }
        }
        if (piece < end) {
            result.push_back(UnknownByteRange{piece, end - piece, classify(piece)});
        }
    };
    for (const auto& interval : merged) {
        if (interval.first > cursor) {
            append_gap(cursor, interval.first);
        }
        cursor = std::max(cursor, interval.second);
    }
    if (cursor < file_size) {
        append_gap(cursor, file_size);
    }
    return result;
}

} // namespace libuasset

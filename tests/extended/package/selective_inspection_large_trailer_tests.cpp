// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "format/byte_source.h"
#include "package/package_section_inspection.h"
#include "support/package/golden_packages.h"
#include "support/package/sparse_package_fixture.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;
bool GSparseTrailerExecuted = false;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kAllSections = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
constexpr std::size_t kPayloadTocFieldOffset = test_fixtures::trailer::kPayloadTocFieldOffset;
constexpr std::size_t kEndTagBytes = test_fixtures::kSparseEndTagBytes;

class SparseRecordingSource final : public libuasset::ByteSource {
  public:
    SparseRecordingSource(std::vector<std::uint8_t> prefix, std::uint64_t region_offset,
                          std::vector<std::uint8_t> region, std::uint64_t total_size)
        : prefix_(std::move(prefix)), region_offset_(region_offset), region_(std::move(region)),
          total_size_(total_size) {}

    std::uint64_t size() const noexcept override {
        return total_size_;
    }

    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > total_size_ || dst.size() > total_size_ - offset) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                      "sparse virtual source bounds", "byte-source", offset));
        }
        if (!dst.empty()) {
            reads_.emplace_back(offset, static_cast<std::uint64_t>(dst.size()));
        }
        for (std::size_t index = 0U; index < dst.size(); ++index) {
            const std::uint64_t position = offset + index;
            std::uint8_t value = 0U;
            if (position < prefix_.size()) {
                value = prefix_[static_cast<std::size_t>(position)];
            } else if (position >= region_offset_ && position - region_offset_ < region_.size()) {
                value = region_[static_cast<std::size_t>(position - region_offset_)];
            }
            dst[index] = value;
        }
        return {};
    }

    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& reads() const noexcept {
        return reads_;
    }

  private:
    std::vector<std::uint8_t> prefix_;
    std::uint64_t region_offset_ = 0U;
    std::vector<std::uint8_t> region_;
    std::uint64_t total_size_ = 0U;
    mutable std::vector<std::pair<std::uint64_t, std::uint64_t>> reads_;
};

void append_u32(std::string& out, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<char>((value >> (index * 8U)) & 0xFFU));
    }
}

void append_u64(std::string& out, std::uint64_t value) {
    for (std::size_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<char>((value >> (index * 8U)) & 0xFFU));
    }
}

void append_text(std::string& out, const std::string& text) {
    append_u32(out, static_cast<std::uint32_t>(text.size()));
    out.append(text);
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

std::string capture_selected_metadata(const uasset_package_inspection* inspection,
                                      bool include_offset) {
    std::string out;
    uasset_error error{};
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    append_u32(out, summary.requested_sections);
    append_u32(out, summary.loaded_sections);
    append_u32(out, summary.name_count);
    append_u32(out, summary.import_count);
    append_u32(out, summary.export_count);
    append_u32(out, summary.total_header_size);
    append_u32(out, summary.has_trailer);
    append_u32(out, summary.byte_swapped);
    for (std::uint32_t index = 0U; index < summary.name_count; ++index) {
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(inspection, index, &name, &error) == UASSET_OK);
        append_text(out, take_string(name));
    }
    for (std::uint32_t index = 0U; index < summary.import_count; ++index) {
        uasset_import_info info{};
        CHECK(uasset_package_inspection_get_import(inspection, index, &info, &error) == UASSET_OK);
        append_u32(out, static_cast<std::uint32_t>(info.class_package.index));
        append_u32(out, static_cast<std::uint32_t>(info.class_name.index));
        append_u32(out, static_cast<std::uint32_t>(info.outer_index));
        append_u32(out, static_cast<std::uint32_t>(info.object_name.index));
    }
    for (std::uint32_t index = 0U; index < summary.export_count; ++index) {
        uasset_export_info info{};
        CHECK(uasset_package_inspection_get_export(inspection, index, &info, &error) == UASSET_OK);
        append_u32(out, static_cast<std::uint32_t>(info.class_index));
        append_u32(out, static_cast<std::uint32_t>(info.object_name.index));
        append_u64(out, static_cast<std::uint64_t>(info.serial_size));
        append_u64(out, static_cast<std::uint64_t>(info.serial_offset));
    }
    uasset_trailer_info trailer{};
    CHECK(uasset_package_inspection_trailer_info(inspection, &trailer, &error) == UASSET_OK);
    append_u32(out, static_cast<std::uint32_t>(trailer.version));
    append_u32(out, static_cast<std::uint32_t>(trailer.num_payloads));
    append_u32(out, trailer.header_length);
    append_u32(out, trailer.entry_count);
    append_u64(out, trailer.payloads_data_length);
    append_u64(out, trailer.trailer_length);
    append_u32(out, trailer.present);
    if (include_offset) {
        append_u64(out, trailer.offset);
    }
    const std::uint32_t entry_count = uasset_package_inspection_trailer_entry_count(inspection);
    append_u32(out, entry_count);
    for (std::uint32_t index = 0U; index < entry_count; ++index) {
        uasset_trailer_entry_info entry{};
        uasset_string access_mode{};
        CHECK(uasset_package_inspection_get_trailer_entry(inspection, index, &entry, &access_mode,
                                                          &error) == UASSET_OK);
        append_u32(out, entry.flags);
        append_u32(out, entry.filter_flags);
        append_u32(out, entry.access_mode);
        append_u64(out, static_cast<std::uint64_t>(entry.offset_in_file));
        append_u64(out, entry.compressed_size);
        append_u64(out, entry.raw_size);
        append_u32(out, entry.identifier[0]);
        append_text(out, take_string(access_mode));
    }
    return out;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

struct FixtureParts {
    std::vector<std::uint8_t> compact;
    std::vector<std::uint8_t> prefix;
    std::vector<std::uint8_t> end_tag;
    std::vector<std::uint8_t> trailer;
    std::uint64_t trailer_offset = 0U;
    std::uint64_t file_size = 0U;
};

FixtureParts build_parts() {
    FixtureParts parts{};
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        7U, static_cast<std::uint64_t>(buffer.size()), static_cast<std::uint64_t>(raw.size()));
    parts.trailer = test_fixtures::trailer::build_trailer(2, {entry}, buffer);
    parts.compact = test_fixtures::trailer::attach_trailer(f1, parts.trailer);
    parts.prefix.assign(parts.compact.begin(),
                        parts.compact.begin() + static_cast<std::ptrdiff_t>(f1.size()));
    parts.end_tag.assign(f1.end() - static_cast<std::ptrdiff_t>(kEndTagBytes), f1.end());
    parts.trailer_offset = test_fixtures::kSparseAboveFourGiB;
    parts.file_size = parts.trailer_offset + static_cast<std::uint64_t>(parts.trailer.size());
    test_fixtures::trailer::patch_u64(parts.prefix, kPayloadTocFieldOffset, parts.trailer_offset);
    return parts;
}

#if !defined(_WIN32)
bool create_sparse_trailer_fixture(const std::string& path, const FixtureParts& parts) {
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return false;
    }
    bool ok = ::ftruncate(fd, static_cast<off_t>(parts.file_size)) == 0;
    if (ok) {
        ok = test_fixtures::sparse_write_all_at(fd, parts.prefix.data(), parts.prefix.size(), 0);
    }
    if (ok) {
        ok = test_fixtures::sparse_write_all_at(
            fd, parts.end_tag.data(), parts.end_tag.size(),
            static_cast<off_t>(parts.trailer_offset - static_cast<std::uint64_t>(kEndTagBytes)));
    }
    if (ok) {
        ok = test_fixtures::sparse_write_all_at(fd, parts.trailer.data(), parts.trailer.size(),
                                                static_cast<off_t>(parts.trailer_offset));
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        ::unlink(path.c_str());
        return false;
    }
    struct stat status{};
    if (::stat(path.c_str(), &status) != 0 ||
        (status.st_blocks > 0 &&
         static_cast<std::uint64_t>(status.st_blocks) * test_fixtures::kSparseStatBlockBytes >=
             parts.file_size / test_fixtures::kSparseAllocatedDivisor)) {
        ::unlink(path.c_str());
        return false;
    }
    return true;
}
#endif

void test_large_sparse_trailer_inspection(const std::filesystem::path& path) {
    const FixtureParts parts = build_parts();
    uasset_error error{};
    uasset_package_inspection* compact_inspection = uasset_package_inspection_open_memory(
        parts.compact.data(), parts.compact.size(), kAllSections, nullptr, &error);
    CHECK(compact_inspection != nullptr);
    if (compact_inspection == nullptr) {
        return;
    }
#if defined(_WIN32)
    uasset_package_inspection_release(compact_inspection);
    std::printf("[SKIP] extended.selective_inspection_large_trailer: POSIX sparse required\n");
#else
    if (!create_sparse_trailer_fixture(path.string(), parts)) {
        uasset_package_inspection_release(compact_inspection);
        std::printf(
            "[FAIL] extended.selective_inspection_large_trailer: sparse file unavailable\n");
        ++GFailures;
        return;
    }
    GSparseTrailerExecuted = true;
    const std::string compact_text = capture_selected_metadata(compact_inspection, false);
    uasset_package_inspection* positioned =
        uasset_package_inspection_open_file(path.string().c_str(), kAllSections, nullptr, &error);
    uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
        path.string().c_str(), kAllSections, nullptr, &error);
    CHECK(positioned != nullptr);
    CHECK(mapped != nullptr);
    for (uasset_package_inspection* inspection : {positioned, mapped}) {
        if (inspection == nullptr) {
            continue;
        }
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
        CHECK(summary.file_size == parts.file_size);
        CHECK(summary.payload_toc_offset == static_cast<std::int64_t>(parts.trailer_offset));
        CHECK(summary.has_trailer != 0U);
        CHECK(capture_selected_metadata(inspection, false) == compact_text);
        uasset_trailer_info trailer{};
        CHECK(uasset_package_inspection_trailer_info(inspection, &trailer, &error) == UASSET_OK);
        CHECK(trailer.offset == parts.trailer_offset);
        CHECK(trailer.present != 0U);
        CHECK(uasset_package_inspection_trailer_entry_count(inspection) == 1U);
    }
    uasset_package_inspection_release(positioned);
    uasset_package_inspection_release(mapped);
    uasset_package_inspection_release(compact_inspection);
    std::filesystem::remove(path);

    const std::uint64_t region_offset =
        parts.trailer_offset - static_cast<std::uint64_t>(kEndTagBytes);
    std::vector<std::uint8_t> region = parts.end_tag;
    region.insert(region.end(), parts.trailer.begin(), parts.trailer.end());
    const std::uint32_t source_masks[] = {
        UASSET_INSPECTION_TRAILER,
        kAllSections,
    };
    for (const std::uint32_t mask : source_masks) {
        const std::shared_ptr<SparseRecordingSource> source =
            std::make_shared<SparseRecordingSource>(parts.prefix, region_offset, region,
                                                    parts.file_size);
        libuasset::ParseLimits limits;
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> snapshot =
            libuasset::inspect_package_sections_source(source, mask, limits);
        CHECK(snapshot.has_value());
        if (!snapshot) {
            continue;
        }
        CHECK(!source->reads().empty());
        const std::uint64_t summary_end =
            parts.prefix.empty() ? 0U : snapshot->summary.summary_end_offset;
        const std::uint64_t prefix_limit =
            mask == UASSET_INSPECTION_TRAILER ? summary_end : parts.prefix.size();
        for (const std::pair<std::uint64_t, std::uint64_t>& read : source->reads()) {
            const bool in_prefix = read.first + read.second <= prefix_limit;
            const bool in_trailer =
                read.first >= region_offset && read.first + read.second <= parts.file_size;
            CHECK(in_prefix || in_trailer);
        }
    }
#endif
}

void test_boundary_invalid_offsets(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    const std::filesystem::path file = base.string() + ".large_trailer_invalid.uasset";
    struct Case {
        const char* label;
        std::size_t offset;
        std::uint64_t value;
        std::uint32_t flags;
    };
    const Case cases[] = {
        {"payload_toc_int64_max", kPayloadTocFieldOffset,
         static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()),
         UASSET_INSPECTION_TRAILER},
        {"payload_toc_past_eof", kPayloadTocFieldOffset, 665U, UASSET_INSPECTION_TRAILER},
        {"name_offset_int32_max", 104U,
         static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()),
         UASSET_INSPECTION_NAMES},
        {"name_count_int32_max", 100U,
         static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()),
         UASSET_INSPECTION_NAMES},
    };
    for (const Case& item : cases) {
        std::vector<std::uint8_t> bytes = f1;
        test_fixtures::trailer::patch_u64(bytes, item.offset, item.value);
        uasset_error error{};
        uasset_package_inspection* memory = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), item.flags, nullptr, &error);
        CHECK(memory == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        std::string category = error.category;
        CHECK(category == "malformed-structure");
        write_file(file, bytes);
        uasset_package_inspection* positioned =
            uasset_package_inspection_open_file(file.string().c_str(), item.flags, nullptr, &error);
        CHECK(positioned == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
            file.string().c_str(), item.flags, nullptr, &error);
        CHECK(mapped == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    std::filesystem::remove(file);
}

bool GProbeExecuted = false;
bool GProbePassed = false;

bool run_probe(const std::filesystem::path& base) {
    const char* unsupported = test_fixtures::sparse_files_unsupported_reason();
    if (unsupported != nullptr) {
        std::printf("[SKIP] extended.selective_inspection_large_trailer: %s\n", unsupported);
        return true;
    }
    const std::filesystem::path sparse_path = base.string() + ".large_trailer.uasset";
    test_large_sparse_trailer_inspection(sparse_path);
    CHECK(GSparseTrailerExecuted);
    test_boundary_invalid_offsets(base);
    return GFailures == 0;
}

bool run_once(const std::filesystem::path& base) {
    if (!GProbeExecuted) {
        GProbePassed = run_probe(base);
        GProbeExecuted = true;
    }
    return GProbePassed;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base = argc > 1
                                           ? std::filesystem::path(argv[1])
                                           : std::filesystem::temp_directory_path() /
                                                 "libuasset_selective_inspection_large_trailer";
    const bool passed = rc::check("extended.package.selective_inspection_large_trailer",
                                  [&base] { RC_ASSERT(run_once(base)); });
    if (passed) {
        std::printf("[PASS] extended.selective_inspection_large_trailer\n");
        return 0;
    }
    return 1;
}

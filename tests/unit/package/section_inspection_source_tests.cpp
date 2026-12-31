// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "format/byte_source.h"
#include "package/package_section_inspection.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kFillerBytes = 64ULL * 1024ULL;
constexpr std::uint64_t kEndTagBytes = 4U;

class RecordingSource final : public libuasset::ByteSource {
  public:
    RecordingSource(std::vector<std::uint8_t> bytes, std::uint64_t fail_offset = UINT64_MAX)
        : bytes_(std::move(bytes)), fail_offset_(fail_offset) {}

    std::uint64_t size() const noexcept override {
        return static_cast<std::uint64_t>(bytes_.size());
    }

    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > bytes_.size() || dst.size() > bytes_.size() - offset) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                      "test source bounds", "byte-source", offset));
        }
        if (fail_offset_ != UINT64_MAX && offset <= fail_offset_ &&
            fail_offset_ < offset + dst.size()) {
            return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::io_error,
                                                         "injected source read failure",
                                                         "byte-source", offset));
        }
        if (!dst.empty()) {
            std::memcpy(dst.data(), bytes_.data() + offset, dst.size());
            reads_.emplace_back(offset, static_cast<std::uint64_t>(dst.size()));
        }
        return {};
    }

    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& reads() const noexcept {
        return reads_;
    }

  private:
    std::vector<std::uint8_t> bytes_;
    std::uint64_t fail_offset_ = UINT64_MAX;
    mutable std::vector<std::pair<std::uint64_t, std::uint64_t>> reads_;
};

std::vector<std::uint8_t> build_padded_f1() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> padded(base.begin(), base.end() - kEndTagBytes);
    padded.resize(padded.size() + kFillerBytes, 0xA5U);
    padded.insert(padded.end(), base.end() - kEndTagBytes, base.end());
    return padded;
}

void check_reads_within_header(const RecordingSource& source, std::uint64_t header_size) {
    for (const std::pair<std::uint64_t, std::uint64_t>& read : source.reads()) {
        CHECK(read.first + read.second <= header_size);
    }
}

void test_source_reads_stay_in_header() {
    const std::vector<std::uint8_t> bytes = build_padded_f1();
    {
        const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
        const std::uint64_t base_header_size = [&]() {
            libuasset::ParseLimits limits;
            const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> snapshot =
                libuasset::inspect_package_sections(base, 0U, limits);
            if (!snapshot) {
                return std::uint64_t{0};
            }
            return static_cast<std::uint64_t>(snapshot->summary.total_header_size);
        }();
        CHECK(base_header_size > 0U && base_header_size <= base.size());
        const std::shared_ptr<RecordingSource> summary_source =
            std::make_shared<RecordingSource>(bytes);
        libuasset::ParseLimits limits;
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> summary =
            libuasset::inspect_package_sections_source(summary_source, 0U, limits);
        CHECK(summary.has_value());
        CHECK(!summary_source->reads().empty());
        check_reads_within_header(*summary_source, base_header_size);

        const std::shared_ptr<RecordingSource> names_source =
            std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> names =
            libuasset::inspect_package_sections_source(names_source, libuasset::kInspectionNames,
                                                       limits);
        CHECK(names.has_value());
        CHECK(!names_source->reads().empty());
        check_reads_within_header(*names_source, base_header_size);
        CHECK(names_source->reads().size() > summary_source->reads().size());
    }
}

void test_source_io_error_propagates() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes, 8U);
    libuasset::ParseLimits limits;
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
        libuasset::inspect_package_sections_source(source, 0U, limits);
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::io_error);
    }
}

void test_source_null_rejected() {
    libuasset::ParseLimits limits;
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> result =
        libuasset::inspect_package_sections_source(nullptr, 0U, limits);
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::invalid_argument);
    }
}

} // namespace

int main() {
    test_source_reads_stay_in_header();
    test_source_io_error_propagates();
    test_source_null_rejected();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_source\n";
        return 0;
    }
    return 1;
}

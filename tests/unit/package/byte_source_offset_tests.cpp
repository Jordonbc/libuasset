// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/byte_source.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kHighBase = 0x100000010ULL;
constexpr std::uint64_t kSourceSize = 0x180000000ULL;

class SparseSource final : public libuasset::ByteSource {
  public:
    std::uint64_t size() const noexcept override {
        return kSourceSize;
    }

    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > kSourceSize || dst.size() > kSourceSize - offset) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                      "sparse bounds", "byte-source", offset));
        }
        last_offset = offset;
        last_size = dst.size();
        for (std::size_t index = 0U; index < dst.size(); ++index) {
            dst[index] = static_cast<std::uint8_t>((offset + index) & 0xFFU);
        }
        return {};
    }

    mutable std::uint64_t last_offset = UINT64_MAX;
    mutable std::uint64_t last_size = 0U;
};

} // namespace

int main() {
    std::shared_ptr<SparseSource> source = std::make_shared<SparseSource>();
    libuasset::BinaryReader reader(source, kHighBase, 64U);
    std::uint32_t value = 0U;
    CHECK(reader.read_u32(value).has_value());
    const std::uint8_t expected[4] = {static_cast<std::uint8_t>(kHighBase & 0xFFU),
                                      static_cast<std::uint8_t>((kHighBase + 1U) & 0xFFU),
                                      static_cast<std::uint8_t>((kHighBase + 2U) & 0xFFU),
                                      static_cast<std::uint8_t>((kHighBase + 3U) & 0xFFU)};
    const std::uint32_t expected_value = static_cast<std::uint32_t>(expected[0]) |
                                         (static_cast<std::uint32_t>(expected[1]) << 8U) |
                                         (static_cast<std::uint32_t>(expected[2]) << 16U) |
                                         (static_cast<std::uint32_t>(expected[3]) << 24U);
    CHECK(value == expected_value);
    CHECK(source->last_offset == kHighBase && source->last_size == 4U);
    const libuasset::ValueResult<std::vector<std::uint8_t>> copied = reader.copy_at(8U, 4U);
    CHECK(copied.has_value());
    if (copied) {
        CHECK(source->last_offset == kHighBase + 8U);
        CHECK((*copied)[0] == static_cast<std::uint8_t>((kHighBase + 8U) & 0xFFU));
    }
    CHECK(reader.position() == 4U);
    CHECK(!reader.reader_at(kHighBase, 1U).has_value());
    CHECK(!reader.copy_at(62U, 4U).has_value());
    if (GFailures == 0) {
        return 0;
    }
    return 1;
}

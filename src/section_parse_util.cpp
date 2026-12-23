#include "section_parse_util.h"

#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace libuasset {

namespace {

constexpr std::uint64_t kInt32SizeBytes = 4U;
constexpr std::uint64_t kUint64SizeBytes = 8U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kBitsPerUint32 = 32U;
constexpr std::uint32_t kBytesPerUint32 = kBitsPerUint32 / kBitsPerByte;
constexpr std::uint32_t kUint32BitMask = kBitsPerUint32 - 1U;

} // namespace

Status read_limited_count(BinaryReader& reader, std::int32_t& count, std::string_view section,
                          const ParseLimits& limits) {
    std::int32_t decoded = 0;
    const Status status = reader.read_i32(decoded);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (decoded < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Negative count in " + std::string(section),
                                          std::string(section),
                                          reader.position() - kInt32SizeBytes));
    }
    if (static_cast<std::uint64_t>(decoded) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Count exceeds configured limit in " +
                                              std::string(section),
                                          std::string(section),
                                          reader.position() - kInt32SizeBytes));
    }
    count = decoded;
    return {};
}

Status read_bounded_collection_count(BinaryReader& reader, std::int32_t& count,
                                     std::uint64_t min_element_bytes, std::size_t max_entries,
                                     std::string_view section) {
    std::int32_t decoded = 0;
    const Status status = reader.read_i32(decoded);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (decoded < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Negative collection count in " + std::string(section),
                                          std::string(section),
                                          reader.position() - kInt32SizeBytes));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(decoded);
    if (unsigned_count > static_cast<std::uint64_t>(max_entries)) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Collection count " + std::to_string(unsigned_count) + " exceeds limit " +
                std::to_string(max_entries) + " in " + std::string(section),
            std::string(section), reader.position() - kInt32SizeBytes));
    }
    if (min_element_bytes != 0U && unsigned_count > reader.remaining() / min_element_bytes) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Collection count exceeds remaining input in " + std::string(section),
            std::string(section), reader.position()));
    }
    count = decoded;
    return {};
}

std::uint64_t combine_40(std::uint8_t high, std::uint32_t low) noexcept {
    return (static_cast<std::uint64_t>(high) << kBitsPerUint32) |
           static_cast<std::uint64_t>(low);
}

std::uint32_t read_big_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << (3U * kBitsPerByte)) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << (2U * kBitsPerByte)) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << kBitsPerByte) |
           static_cast<std::uint32_t>(bytes[offset + 3]);
}

std::uint64_t read_big_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < kUint64SizeBytes; ++index) {
        value = (value << kBitsPerByte) | static_cast<std::uint64_t>(bytes[offset + index]);
    }
    return value;
}

Status read_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                      std::string_view section, const ParseLimits& limits,
                      Diagnostics& diagnostics) {
    std::int32_t num_bits = 0;
    Status status = reader.read_i32(num_bits);
    if (!status) {
        return status;
    }
    if (num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray NumBits is negative", std::string(section),
                                          reader.position() - kInt32SizeBytes));
    }
    if (expected_bits >= 0 && num_bits != expected_bits) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " TBitArray NumBits " + std::to_string(num_bits) +
                " does not match expected " + std::to_string(expected_bits),
            std::string(section), reader.position() - kInt32SizeBytes));
    }
    const std::uint64_t word_count =
        (static_cast<std::uint64_t>(num_bits) + kUint32BitMask) / kBitsPerUint32;
    if (word_count > limits.max_container_elements ||
        word_count > reader.remaining() / kBytesPerUint32) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray word count exceeds remaining input",
                                          std::string(section), reader.position()));
    }
    std::vector<std::uint32_t> words(static_cast<std::size_t>(word_count));
    for (std::uint32_t& word : words) {
        status = reader.read_u32(word);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (!words.empty() && (num_bits & kUint32BitMask) != 0) {
        const std::uint32_t valid_mask =
            (1U << (static_cast<std::uint32_t>(num_bits) & kUint32BitMask)) - 1U;
        if ((words.back() & ~valid_mask) != 0U) {
            diagnostics.warning(ErrorCategory::none,
                                std::string(section) + " TBitArray has nonzero slack bits",
                                std::string(section), true,
                                reader.position() - kInt32SizeBytes);
        }
    }
    array.num_bits = num_bits;
    array.words = std::move(words);
    return {};
}

Status write_bit_array(BinaryWriter& writer, const BitArray& array, std::string_view section) {
    if (array.num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) + " NumBits is negative"));
    }
    const std::size_t required_words =
        (static_cast<std::size_t>(array.num_bits) + kUint32BitMask) / kBitsPerUint32;
    if (array.words.size() < required_words) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) +
                                              " TBitArray has too few words"));
    }
    writer.write_i32(array.num_bits);
    for (std::size_t index = 0; index < required_words; ++index) {
        std::uint32_t word = array.words[index];
        if (index + 1 == required_words && (array.num_bits & kUint32BitMask) != 0) {
            const std::uint32_t valid_mask =
                (1U << (static_cast<std::uint32_t>(array.num_bits) & kUint32BitMask)) - 1U;
            word &= valid_mask;
        }
        writer.write_u32(word);
    }
    return {};
}

} // namespace libuasset

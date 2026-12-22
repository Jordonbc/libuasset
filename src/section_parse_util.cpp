#include "section_parse_util.h"

#include <limits>
#include <string>

namespace libuasset {

Status read_limited_count(BinaryReader& reader, std::int32_t& count, std::string_view section,
                          const ParseLimits& limits) {
    const Status status = reader.read_i32(count);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Negative count in " + std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Count exceeds configured limit in " +
                                              std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    return {};
}

std::uint64_t combine_40(std::uint8_t high, std::uint32_t low) noexcept {
    return (static_cast<std::uint64_t>(high) << 32) | static_cast<std::uint64_t>(low);
}

std::uint32_t read_big_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) |
           static_cast<std::uint32_t>(bytes[offset + 3]);
}

std::uint64_t read_big_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value = (value << 8) | static_cast<std::uint64_t>(bytes[offset + index]);
    }
    return value;
}

Status read_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                      std::string_view section, const ParseLimits& limits,
                      Diagnostics& diagnostics) {
    Status status = reader.read_i32(array.num_bits);
    if (!status) {
        return status;
    }
    if (array.num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray NumBits is negative", std::string(section),
                                          reader.position() - 4));
    }
    if (expected_bits >= 0 && array.num_bits != expected_bits) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " TBitArray NumBits " + std::to_string(array.num_bits) +
                " does not match expected " + std::to_string(expected_bits),
            std::string(section), reader.position() - 4));
    }
    const std::uint64_t word_count =
        (static_cast<std::uint64_t>(array.num_bits) + 31U) / 32U;
    if (word_count > limits.max_container_elements || word_count > reader.remaining() / 4U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray word count exceeds remaining input",
                                          std::string(section), reader.position()));
    }
    array.words.resize(static_cast<std::size_t>(word_count));
    for (std::uint32_t& word : array.words) {
        status = reader.read_u32(word);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (!array.words.empty() && (array.num_bits & 31) != 0) {
        const std::uint32_t valid_mask = (1U << (array.num_bits & 31)) - 1U;
        if ((array.words.back() & ~valid_mask) != 0U) {
            diagnostics.warning(ErrorCategory::none,
                                std::string(section) + " TBitArray has nonzero slack bits",
                                std::string(section), true, reader.position() - 4);
        }
    }
    return {};
}

Status write_bit_array(BinaryWriter& writer, const BitArray& array, std::string_view section) {
    if (array.num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) + " NumBits is negative"));
    }
    const std::size_t required_words =
        (static_cast<std::size_t>(array.num_bits) + 31U) / 32U;
    if (array.words.size() < required_words) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) +
                                              " TBitArray has too few words"));
    }
    writer.write_i32(array.num_bits);
    for (std::size_t index = 0; index < required_words; ++index) {
        std::uint32_t word = array.words[index];
        if (index + 1 == required_words && (array.num_bits & 31) != 0) {
            const std::uint32_t valid_mask = (1U << (array.num_bits & 31)) - 1U;
            word &= valid_mask;
        }
        writer.write_u32(word);
    }
    return {};
}

} // namespace libuasset

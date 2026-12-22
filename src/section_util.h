#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "binary_io.hpp"
#include "error.hpp"

namespace libuasset {

inline Status make_header_reader(BinaryReader& source, std::uint64_t offset,
                                 std::uint64_t header_limit, std::string_view section,
                                 std::uint64_t minimum_size, BinaryReader& out) {
    if (offset >= source.size() || offset >= header_limit) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " offset " + std::to_string(offset) +
                " is outside the header",
            std::string(section), offset));
    }
    if (minimum_size > header_limit - offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " minimum size exceeds remaining header",
            std::string(section), offset));
    }
    ValueResult<BinaryReader> reader = source.reader_at(offset, header_limit - offset);
    if (!reader) {
        return std::unexpected(reader.error());
    }
    out = *reader;
    return {};
}

inline Status make_reader_at(BinaryReader& source, std::uint64_t offset,
                             std::uint64_t length, std::string_view section, BinaryReader& out) {
    ValueResult<BinaryReader> reader = source.reader_at(offset, length);
    if (!reader) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " range [" + std::to_string(offset) + ", +" +
                std::to_string(length) + ") exceeds file bounds",
            std::string(section), offset));
    }
    out = *reader;
    return {};
}

} // namespace libuasset

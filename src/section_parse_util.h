#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "binary_io.h"
#include "error.h"
#include "limits.h"
#include "package_sections.h"

namespace libuasset {

Status read_limited_count(BinaryReader& reader, std::int32_t& count, std::string_view section,
                          const ParseLimits& limits);

std::uint64_t combine_40(std::uint8_t high, std::uint32_t low) noexcept;
std::uint32_t read_big_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept;
std::uint64_t read_big_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept;

Status read_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                      std::string_view section, const ParseLimits& limits,
                      Diagnostics& diagnostics);
Status write_bit_array(BinaryWriter& writer, const BitArray& array, std::string_view section);

} // namespace libuasset

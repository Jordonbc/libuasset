#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "limits.h"

namespace libuasset {

class BinaryReader {
public:
    BinaryReader() = default;
    BinaryReader(std::span<const std::uint8_t> data, bool byte_swapped = false);

    const std::uint8_t* data() const noexcept { return data_.data(); }
    std::uint64_t size() const noexcept { return static_cast<std::uint64_t>(data_.size()); }
    std::uint64_t position() const noexcept { return position_; }
    std::uint64_t remaining() const noexcept { return size() - position_; }
    bool byte_swapped() const noexcept { return byte_swapped_; }
    bool at_end() const noexcept { return position_ == size(); }

    void set_byte_swapped(bool swapped) noexcept { byte_swapped_ = swapped; }

    Status seek(std::uint64_t absolute_position);
    Status skip(std::uint64_t count);
    Status read_bytes(std::uint64_t count, std::span<const std::uint8_t>& out);
    ValueResult<std::span<const std::uint8_t>> read_span(std::uint64_t count);
    ValueResult<BinaryReader> subreader(std::uint64_t count);
    ValueResult<BinaryReader> reader_at(std::uint64_t absolute_offset,
                                        std::uint64_t length) const;

    Status read_u8(std::uint8_t& out);
    Status read_i8(std::int8_t& out);
    Status read_u16(std::uint16_t& out);
    Status read_i16(std::int16_t& out);
    Status read_u32(std::uint32_t& out);
    Status read_i32(std::int32_t& out);
    Status read_u64(std::uint64_t& out);
    Status read_i64(std::int64_t& out);
    Status read_f32(float& out);
    Status read_f64(double& out);
    Status read_bool32(bool& out);
    Status read_bool8(bool& out);
    Status read_guid(Guid& out);
    Status read_name_ref(NameRef& out);

    ValueResult<FString> read_fstring(const ParseLimits& limits,
                                      std::size_t max_characters = 0);
    ValueResult<FUtf8String> read_utf8_string(const ParseLimits& limits);
    ValueResult<FAnsiString> read_ansi_string(const ParseLimits& limits);
    ValueResult<std::string> read_compact_bytes(const ParseLimits& limits);
    ValueResult<EngineVersion> read_engine_version(const ParseLimits& limits);
    ValueResult<std::uint64_t> read_packed_uint(unsigned max_bytes);
    ValueResult<std::uint32_t> read_packed_u32();
    ValueResult<std::uint64_t> read_packed_u64();

private:
    Status require_bytes(std::uint64_t count, std::uint64_t& offset) const;
    std::uint16_t swap16(std::uint16_t value) const noexcept;
    std::uint32_t swap32(std::uint32_t value) const noexcept;
    std::uint64_t swap64(std::uint64_t value) const noexcept;

    std::span<const std::uint8_t> data_;
    std::uint64_t position_ = 0;
    bool byte_swapped_ = false;
};

class BinaryWriter {
public:
    explicit BinaryWriter(bool byte_swapped = false);

    std::uint64_t size() const noexcept { return static_cast<std::uint64_t>(bytes_.size()); }
    const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }
    std::vector<std::uint8_t> take_bytes() noexcept { return std::move(bytes_); }
    std::span<const std::uint8_t> view() const noexcept {
        return std::span<const std::uint8_t>(bytes_.data(), bytes_.size());
    }
    bool byte_swapped() const noexcept { return byte_swapped_; }

    void set_byte_swapped(bool swapped) noexcept { byte_swapped_ = swapped; }
    void reserve(std::size_t count) { bytes_.reserve(count); }

    void write_u8(std::uint8_t value);
    void write_i8(std::int8_t value);
    void write_u16(std::uint16_t value);
    void write_i16(std::int16_t value);
    void write_u32(std::uint32_t value);
    void write_i32(std::int32_t value);
    void write_u64(std::uint64_t value);
    void write_i64(std::int64_t value);
    void write_f32(float value);
    void write_f64(double value);
    void write_bool32(bool value);
    void write_bool8(bool value);
    void write_guid(const Guid& value);
    void write_name_ref(const NameRef& value);
    void write_bytes(std::span<const std::uint8_t> bytes);
    void write_bytes(std::string_view bytes);

    Status write_fstring(const FString& value);
    Status write_utf8_string(const FUtf8String& value);
    Status write_ansi_string(const FAnsiString& value);
    Status write_compact_bytes(std::string_view bytes);
    void write_engine_version(const EngineVersion& value);
    void write_packed_u32(std::uint32_t value);
    void write_packed_u64(std::uint64_t value);

    Status patch_bytes(std::uint64_t offset, std::span<const std::uint8_t> bytes);
    Status patch_u32(std::uint64_t offset, std::uint32_t value);
    Status patch_i32(std::uint64_t offset, std::int32_t value);
    Status patch_u64(std::uint64_t offset, std::uint64_t value);
    Status patch_i64(std::uint64_t offset, std::int64_t value);

private:
    std::uint16_t swap16(std::uint16_t value) const noexcept;
    std::uint32_t swap32(std::uint32_t value) const noexcept;
    std::uint64_t swap64(std::uint64_t value) const noexcept;

    std::vector<std::uint8_t> bytes_;
    bool byte_swapped_ = false;
};

} // namespace libuasset

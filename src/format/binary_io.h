// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "format/byte_source.h"

namespace libuasset {

/**
 * Cursor over a contiguous byte span or a bounded window of a ByteSource.
 *
 * Contiguous readers keep the original borrowed-span fast path. Source-backed
 * readers perform exact positioned reads only for consumed bytes; borrowed
 * spans and data() are unavailable for them.
 */
class BinaryReader {
  public:
    /** Constructs an empty reader. */
    BinaryReader() = default;
    /**
     * Constructs a reader over data starting at position 0.
     *
     * @param data Borrowed byte buffer.
     * @param byte_swapped True to byte-swap multi-byte reads.
     */
    BinaryReader(std::span<const std::uint8_t> data, bool byte_swapped = false);
    /**
     * Constructs a reader over a bounded window of a byte source.
     *
     * @param source Non-null shared byte source.
     * @param window_offset Absolute byte offset of the window start.
     * @param window_length Window length in bytes.
     * @param byte_swapped True to byte-swap multi-byte reads.
     */
    BinaryReader(std::shared_ptr<const ByteSource> source, std::uint64_t window_offset,
                 std::uint64_t window_length, bool byte_swapped = false);

    /** Returns the underlying buffer start pointer, or null for source-backed readers. */
    const std::uint8_t* data() const noexcept {
        return data_.data();
    }
    /** Returns the window size in bytes. */
    std::uint64_t size() const noexcept {
        return source_ != nullptr ? window_length_ : static_cast<std::uint64_t>(data_.size());
    }
    /** Returns the current read offset from the buffer start. */
    std::uint64_t position() const noexcept {
        return position_;
    }
    /** Returns the number of unread bytes remaining. */
    std::uint64_t remaining() const noexcept {
        return size() - position_;
    }
    /** Returns true when multi-byte values are byte-swapped. */
    bool byte_swapped() const noexcept {
        return byte_swapped_;
    }
    /** Returns true when the cursor is at the end of the buffer. */
    bool at_end() const noexcept {
        return position_ == size();
    }

    /** Changes the byte-swap mode for subsequent reads. */
    void set_byte_swapped(bool swapped) noexcept {
        byte_swapped_ = swapped;
    }

    /**
     * Moves the cursor to an absolute position.
     *
     * @param absolute_position Target offset, at most size().
     * @return Empty Status on success or malformed_structure if past end.
     */
    Status seek(std::uint64_t absolute_position);
    /**
     * Advances the cursor by count bytes.
     *
     * @param count Number of bytes to skip, at most remaining().
     * @return Empty Status on success or malformed_structure if past end.
     */
    Status skip(std::uint64_t count);
    /**
     * Reads a borrowed span of count bytes and advances the cursor.
     *
     * @param count Number of bytes to read.
     * @param out Receives a span into the underlying buffer.
     * @return Empty Status on success or malformed_structure on truncation.
     */
    Status read_bytes(std::uint64_t count, std::span<const std::uint8_t>& out);
    /**
     * Reads exactly dst.size() bytes into caller-owned storage and advances.
     *
     * @param dst Destination bytes.
     * @return Empty Status on success or a structured bounds/source Error.
     */
    Status read_into(std::span<std::uint8_t> dst);
    /**
     * Copies count bytes at absolute_offset without moving this cursor.
     *
     * @param absolute_offset Absolute byte offset within this reader.
     * @param length Number of bytes to copy.
     * @return Owned bytes or a structured bounds/source Error.
     */
    ValueResult<std::vector<std::uint8_t>> copy_at(std::uint64_t absolute_offset,
                                                   std::uint64_t length) const;
    /**
     * Reads count bytes and returns a borrowed span.
     *
     * @param count Number of bytes to read.
     * @return Borrowed bytes or malformed_structure Error on truncation.
     */
    ValueResult<std::span<const std::uint8_t>> read_span(std::uint64_t count);
    /**
     * Reads count bytes and wraps them in a subreader sharing byte-swap mode.
     *
     * @param count Number of bytes consumed from this reader.
     * @return Subreader over the consumed slice or truncation Error.
     */
    ValueResult<BinaryReader> subreader(std::uint64_t count);
    /**
     * Creates a non-advancing reader over a slice without moving this cursor.
     *
     * @param absolute_offset Slice start offset.
     * @param length Slice length in bytes.
     * @return Reader over the slice or malformed_structure Error if out of bounds.
     */
    ValueResult<BinaryReader> reader_at(std::uint64_t absolute_offset, std::uint64_t length) const;

    /** Reads a uint8 value; advances the cursor on success. */
    Status read_u8(std::uint8_t& out);
    /** Reads an int8 value; advances the cursor on success. */
    Status read_i8(std::int8_t& out);
    /** Reads a little-endian/byte-swapped uint16. */
    Status read_u16(std::uint16_t& out);
    /** Reads a little-endian/byte-swapped int16. */
    Status read_i16(std::int16_t& out);
    /** Reads a little-endian/byte-swapped uint32. */
    Status read_u32(std::uint32_t& out);
    /** Reads a little-endian/byte-swapped int32. */
    Status read_i32(std::int32_t& out);
    /** Reads a little-endian/byte-swapped uint64. */
    Status read_u64(std::uint64_t& out);
    /** Reads a little-endian/byte-swapped int64. */
    Status read_i64(std::int64_t& out);
    /** Reads an IEEE-754 float32. */
    Status read_f32(float& out);
    /** Reads an IEEE-754 float64. */
    Status read_f64(double& out);
    /** Reads a 32-bit boolean encoded as 0/1; rejects other values. */
    Status read_bool32(bool& out);
    /** Reads an 8-bit boolean encoded as 0/1; rejects other values. */
    Status read_bool8(bool& out);
    /** Reads a 16-byte Guid as four uint32 words. */
    Status read_guid(Guid& out);
    /** Reads an 8-byte NameRef (index, number). */
    Status read_name_ref(NameRef& out);

    /**
     * Reads a serialized FString.
     *
     * @param limits Parsing limits; max_string_characters applies when
     *        max_characters is 0.
     * @param max_characters Optional character bound override; 0 uses limits.
     * @return Parsed FString or malformed_structure Error.
     */
    ValueResult<FString> read_fstring(const ParseLimits& limits, std::size_t max_characters = 0);
    /**
     * Reads a compact UTF-8 string (int32 byte count followed by bytes).
     *
     * @param limits Parsing limits.
     * @return Parsed FUtf8String or malformed_structure Error.
     */
    ValueResult<FUtf8String> read_utf8_string(const ParseLimits& limits);
    /**
     * Reads a compact ANSI string (int32 byte count followed by bytes).
     *
     * @param limits Parsing limits.
     * @return Parsed FAnsiString or malformed_structure Error.
     */
    ValueResult<FAnsiString> read_ansi_string(const ParseLimits& limits);
    /**
     * Reads an int32 byte count and that many raw bytes.
     *
     * @param limits Parsing limits; count is bounded by max_string_characters.
     * @return Raw bytes or malformed_structure Error.
     */
    ValueResult<std::string> read_compact_bytes(const ParseLimits& limits);
    /**
     * Reads a serialized EngineVersion (major/minor/patch/changelist/branch).
     *
     * @param limits Parsing limits for the branch FString.
     * @return Parsed EngineVersion or Error.
     */
    ValueResult<EngineVersion> read_engine_version(const ParseLimits& limits);
    /**
     * Reads a packed unsigned integer encoded in at most max_bytes bytes.
     *
     * Each byte contributes 7 payload bits; bit 0 continues the encoding.
     * Rejects encodings exceeding max_bytes or overflowing 64 bits.
     *
     * @param max_bytes Maximum allowed encoded byte count.
     * @return Decoded value or malformed_structure Error.
     */
    ValueResult<std::uint64_t> read_packed_uint(unsigned max_bytes);
    /**
     * Reads a packed 32-bit unsigned integer.
     *
     * @return Decoded value or Error when invalid or outside uint32 range.
     */
    ValueResult<std::uint32_t> read_packed_u32();
    /**
     * Reads a packed 64-bit unsigned integer (up to 10 bytes).
     *
     * @return Decoded value or Error when invalid or overflowing.
     */
    ValueResult<std::uint64_t> read_packed_u64();

  private:
    Status require_bytes(std::uint64_t count, std::uint64_t& offset) const;
    Status read_raw(std::uint64_t count, std::span<std::uint8_t> dst);
    Error translate_source_error(Error error) const;
    std::uint16_t swap16(std::uint16_t value) const noexcept;
    std::uint32_t swap32(std::uint32_t value) const noexcept;
    std::uint64_t swap64(std::uint64_t value) const noexcept;

    std::span<const std::uint8_t> data_;
    std::shared_ptr<const ByteSource> source_;
    std::uint64_t source_offset_ = 0;
    std::uint64_t window_length_ = 0;
    std::uint64_t position_ = 0;
    bool byte_swapped_ = false;
};

/**
 * Owning byte-buffer writer with optional byte swapping.
 *
 * Serialization methods append to an internal byte vector; write_* methods
 * that validate encodings return Status, while primitive writes are infallible.
 */
class BinaryWriter {
  public:
    /**
     * Constructs an empty writer.
     *
     * @param byte_swapped True to byte-swap multi-byte values on write.
     */
    explicit BinaryWriter(bool byte_swapped = false);

    /** Returns the number of bytes written so far. */
    std::uint64_t size() const noexcept {
        return static_cast<std::uint64_t>(bytes_.size());
    }
    /** Returns the written bytes. */
    const std::vector<std::uint8_t>& bytes() const noexcept {
        return bytes_;
    }
    /** Moves the written bytes out of the writer, leaving it empty. */
    std::vector<std::uint8_t> take_bytes() noexcept {
        return std::move(bytes_);
    }
    /** Returns a non-owning view of the written bytes. */
    std::span<const std::uint8_t> view() const noexcept {
        return std::span<const std::uint8_t>(bytes_.data(), bytes_.size());
    }
    /** Returns true when multi-byte values are byte-swapped on write. */
    bool byte_swapped() const noexcept {
        return byte_swapped_;
    }

    /** Changes the byte-swap mode for subsequent writes. */
    void set_byte_swapped(bool swapped) noexcept {
        byte_swapped_ = swapped;
    }
    /** Reserves capacity for at least count bytes. */
    void reserve(std::size_t count) {
        bytes_.reserve(count);
    }

    /** Appends a uint8 value. */
    void write_u8(std::uint8_t value);
    /** Appends an int8 value. */
    void write_i8(std::int8_t value);
    /** Appends a little-endian/byte-swapped uint16. */
    void write_u16(std::uint16_t value);
    /** Appends a little-endian/byte-swapped int16. */
    void write_i16(std::int16_t value);
    /** Appends a little-endian/byte-swapped uint32. */
    void write_u32(std::uint32_t value);
    /** Appends a little-endian/byte-swapped int32. */
    void write_i32(std::int32_t value);
    /** Appends a little-endian/byte-swapped uint64. */
    void write_u64(std::uint64_t value);
    /** Appends a little-endian/byte-swapped int64. */
    void write_i64(std::int64_t value);
    /** Appends an IEEE-754 float32. */
    void write_f32(float value);
    /** Appends an IEEE-754 float64. */
    void write_f64(double value);
    /** Appends a boolean encoded as a 32-bit 0/1 value. */
    void write_bool32(bool value);
    /** Appends a boolean encoded as an 8-bit 0/1 value. */
    void write_bool8(bool value);
    /** Appends a Guid as four uint32 words. */
    void write_guid(const Guid& value);
    /** Appends a NameRef as (index, number) int32 pair. */
    void write_name_ref(const NameRef& value);
    /** Appends a byte span. */
    void write_bytes(std::span<const std::uint8_t> bytes);
    /** Appends string_view bytes verbatim. */
    void write_bytes(std::string_view bytes);

    /** Serializes an FString, preserving its encoded form. */
    Status write_fstring(const FString& value);
    /** Serializes a compact UTF-8 string. */
    Status write_utf8_string(const FUtf8String& value);
    /** Serializes a compact ANSI string. */
    Status write_ansi_string(const FAnsiString& value);
    /** Serializes raw compact string bytes with an int32 length prefix. */
    Status write_compact_bytes(std::string_view bytes);
    /** Serializes an EngineVersion; branch FString length errors are ignored. */
    void write_engine_version(const EngineVersion& value);
    /** Appends a packed 32-bit unsigned integer. */
    void write_packed_u32(std::uint32_t value);
    /** Appends a packed 64-bit unsigned integer. */
    void write_packed_u64(std::uint64_t value);

    /** Overwrites an existing byte range; returns internal_error if out of bounds. */
    Status patch_bytes(std::uint64_t offset, std::span<const std::uint8_t> bytes);
    /** Patches a uint32 in place using the writer's byte order. */
    Status patch_u32(std::uint64_t offset, std::uint32_t value);
    /** Patches an int32 in place using the writer's byte order. */
    Status patch_i32(std::uint64_t offset, std::int32_t value);
    /** Patches a uint64 in place using the writer's byte order. */
    Status patch_u64(std::uint64_t offset, std::uint64_t value);
    /** Patches an int64 in place using the writer's byte order. */
    Status patch_i64(std::uint64_t offset, std::int64_t value);

  private:
    std::uint16_t swap16(std::uint16_t value) const noexcept;
    std::uint32_t swap32(std::uint32_t value) const noexcept;
    std::uint64_t swap64(std::uint64_t value) const noexcept;

    std::vector<std::uint8_t> bytes_;
    bool byte_swapped_ = false;
};

} // namespace libuasset

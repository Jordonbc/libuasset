// SPDX-License-Identifier: MPL-2.0

#include "format/binary_io.h"

#include <bit>
#include <cstring>
#include <limits>

namespace libuasset {

namespace {

constexpr std::uint64_t GBitsPerByte = 8U;
constexpr std::uint32_t GByteMask = 0xFFU;
constexpr std::uint64_t GUint16SizeBytes = 2U;
constexpr std::uint64_t GUint32SizeBytes = 4U;
constexpr std::uint64_t GUint64SizeBytes = 8U;
constexpr std::uint64_t GUtf16UnitSizeBytes = 2U;
constexpr std::uint64_t GFstringTerminatorSize = 1U;
constexpr std::int32_t GLegacyEmptyUtf16Length = -1;
constexpr std::int32_t GLegacyEmptyAnsiLength = 1;
constexpr std::uint32_t GBooleanTrueValue = 1U;
constexpr std::uint64_t GPackedPayloadMask = 0x7FU;
constexpr std::uint64_t GPackedContinuationFlag = 1U;
constexpr unsigned GPackedPayloadShift = 1U;
constexpr unsigned GPackedPayloadBits = 7U;
constexpr unsigned GPackedMaxBytes = 10U;
constexpr std::uint64_t GUint64Bits = 64U;

} // namespace

BinaryReader::BinaryReader(std::span<const std::uint8_t> data, bool byte_swapped)
    : data_(data), byte_swapped_(byte_swapped) {}

BinaryReader::BinaryReader(std::shared_ptr<const ByteSource> source, std::uint64_t window_offset,
                           std::uint64_t window_length, bool byte_swapped)
    : source_(std::move(source)), source_offset_(window_offset), window_length_(window_length),
      byte_swapped_(byte_swapped) {}

Status BinaryReader::seek(std::uint64_t absolute_position) {
    if (absolute_position > size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Seek position " + std::to_string(absolute_position) +
                                              " exceeds buffer size " + std::to_string(size()),
                                          "binary-reader", position_));
    }
    position_ = absolute_position;
    return {};
}

Status BinaryReader::skip(std::uint64_t count) {
    if (count > remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Skip of " + std::to_string(count) +
                                              " bytes exceeds remaining " +
                                              std::to_string(remaining()),
                                          "binary-reader", position_));
    }
    position_ += count;
    return {};
}

Status BinaryReader::require_bytes(std::uint64_t count, std::uint64_t& offset) const {
    if (count > remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Truncated input: need " + std::to_string(count) +
                                              " bytes, have " + std::to_string(remaining()),
                                          "binary-reader", position_));
    }
    offset = position_;
    return {};
}

Error BinaryReader::translate_source_error(Error error) const {
    if (error.has_offset && error.offset >= source_offset_) {
        error.offset -= source_offset_;
    }
    if (error.section == "byte-source") {
        error.section = "binary-reader";
    }
    return error;
}

Status BinaryReader::read_raw(std::uint64_t count, std::span<std::uint8_t> dst) {
    std::uint64_t offset = 0;
    const Status status = require_bytes(count, offset);
    if (!status) {
        return status;
    }
    if (source_ == nullptr) {
        if (count != 0U) {
            std::memcpy(dst.data(), data_.data() + static_cast<std::size_t>(offset),
                        static_cast<std::size_t>(count));
        }
        position_ += count;
        return {};
    }
    const Status read_status = source_->read_exact(source_offset_ + offset, dst);
    if (!read_status) {
        return std::unexpected(translate_source_error(read_status.error()));
    }
    position_ += count;
    return {};
}

Status BinaryReader::read_into(std::span<std::uint8_t> dst) {
    return read_raw(static_cast<std::uint64_t>(dst.size()), dst);
}

ValueResult<std::vector<std::uint8_t>> BinaryReader::copy_at(std::uint64_t absolute_offset,
                                                             std::uint64_t length) const {
    if (absolute_offset > size() || length > size() - absolute_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Range [" + std::to_string(absolute_offset) + ", +" +
                                              std::to_string(length) + ") exceeds buffer size " +
                                              std::to_string(size()),
                                          "binary-reader", absolute_offset));
    }
    std::vector<std::uint8_t> out(static_cast<std::size_t>(length));
    if (length == 0U) {
        return out;
    }
    if (source_ == nullptr) {
        std::memcpy(out.data(), data_.data() + static_cast<std::size_t>(absolute_offset),
                    static_cast<std::size_t>(length));
        return out;
    }
    const Status read_status = source_->read_exact(source_offset_ + absolute_offset,
                                                   std::span<std::uint8_t>(out.data(), out.size()));
    if (!read_status) {
        return std::unexpected(translate_source_error(read_status.error()));
    }
    return out;
}

Status BinaryReader::read_bytes(std::uint64_t count, std::span<const std::uint8_t>& out) {
    std::uint64_t offset = 0;
    const Status status = require_bytes(count, offset);
    if (!status) {
        return status;
    }
    if (source_ != nullptr) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error,
                       "Borrowed byte spans are unavailable for source-backed readers",
                       "binary-reader", offset));
    }
    out = data_.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(count));
    position_ += count;
    return {};
}

ValueResult<std::span<const std::uint8_t>> BinaryReader::read_span(std::uint64_t count) {
    std::span<const std::uint8_t> out;
    const Status status = read_bytes(count, out);
    if (!status) {
        return std::unexpected(status.error());
    }
    return out;
}

ValueResult<BinaryReader> BinaryReader::subreader(std::uint64_t count) {
    std::uint64_t offset = 0;
    const Status bounds = require_bytes(count, offset);
    if (!bounds) {
        return std::unexpected(bounds.error());
    }
    if (source_ != nullptr) {
        BinaryReader child(source_, source_offset_ + offset, count, byte_swapped_);
        position_ += count;
        return child;
    }
    BinaryReader child(
        data_.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(count)),
        byte_swapped_);
    position_ += count;
    return child;
}

ValueResult<BinaryReader> BinaryReader::reader_at(std::uint64_t absolute_offset,
                                                  std::uint64_t length) const {
    if (absolute_offset > size() || length > size() - absolute_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Range [" + std::to_string(absolute_offset) + ", +" +
                                              std::to_string(length) + ") exceeds buffer size " +
                                              std::to_string(size()),
                                          "binary-reader", absolute_offset));
    }
    if (source_ != nullptr) {
        return BinaryReader(source_, source_offset_ + absolute_offset, length, byte_swapped_);
    }
    return BinaryReader(
        data_.subspan(static_cast<std::size_t>(absolute_offset), static_cast<std::size_t>(length)),
        byte_swapped_);
}

std::uint16_t BinaryReader::swap16(std::uint16_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

std::uint32_t BinaryReader::swap32(std::uint32_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

std::uint64_t BinaryReader::swap64(std::uint64_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

Status BinaryReader::read_u8(std::uint8_t& out) {
    return read_raw(1U, std::span<std::uint8_t>(&out, 1U));
}

Status BinaryReader::read_i8(std::int8_t& out) {
    std::uint8_t byte = 0;
    const Status status = read_u8(byte);
    if (!status) {
        return status;
    }
    out = static_cast<std::int8_t>(byte);
    return {};
}

Status BinaryReader::read_u16(std::uint16_t& out) {
    std::uint8_t bytes[GUint16SizeBytes];
    const Status status = read_raw(GUint16SizeBytes, bytes);
    if (!status) {
        return status;
    }
    const std::uint16_t raw =
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[0]) |
                                   (static_cast<std::uint16_t>(bytes[1]) << GBitsPerByte));
    out = swap16(raw);
    return {};
}

Status BinaryReader::read_i16(std::int16_t& out) {
    std::uint16_t raw = 0;
    const Status status = read_u16(raw);
    if (!status) {
        return status;
    }
    out = static_cast<std::int16_t>(raw);
    return {};
}

Status BinaryReader::read_u32(std::uint32_t& out) {
    std::uint8_t bytes[GUint32SizeBytes];
    const Status status = read_raw(GUint32SizeBytes, bytes);
    if (!status) {
        return status;
    }
    const std::uint32_t raw = static_cast<std::uint32_t>(bytes[0]) |
                              (static_cast<std::uint32_t>(bytes[1]) << GBitsPerByte) |
                              (static_cast<std::uint32_t>(bytes[2]) << (2U * GBitsPerByte)) |
                              (static_cast<std::uint32_t>(bytes[3]) << (3U * GBitsPerByte));
    out = swap32(raw);
    return {};
}

Status BinaryReader::read_i32(std::int32_t& out) {
    std::uint32_t raw = 0;
    const Status status = read_u32(raw);
    if (!status) {
        return status;
    }
    out = static_cast<std::int32_t>(raw);
    return {};
}

Status BinaryReader::read_u64(std::uint64_t& out) {
    std::uint8_t bytes[GUint64SizeBytes];
    const Status status = read_raw(GUint64SizeBytes, bytes);
    if (!status) {
        return status;
    }
    std::uint64_t raw = 0;
    for (std::uint64_t index = 0; index < GUint64SizeBytes; ++index) {
        raw |= static_cast<std::uint64_t>(bytes[static_cast<std::size_t>(index)])
               << (index * GBitsPerByte);
    }
    out = swap64(raw);
    return {};
}

Status BinaryReader::read_i64(std::int64_t& out) {
    std::uint64_t raw = 0;
    const Status status = read_u64(raw);
    if (!status) {
        return status;
    }
    out = static_cast<std::int64_t>(raw);
    return {};
}

Status BinaryReader::read_f32(float& out) {
    std::uint32_t bits = 0;
    const Status status = read_u32(bits);
    if (!status) {
        return status;
    }
    out = std::bit_cast<float>(bits);
    return {};
}

Status BinaryReader::read_f64(double& out) {
    std::uint64_t bits = 0;
    const Status status = read_u64(bits);
    if (!status) {
        return status;
    }
    out = std::bit_cast<double>(bits);
    return {};
}

Status BinaryReader::read_bool32(bool& out) {
    std::uint32_t raw = 0;
    const Status status = read_u32(raw);
    if (!status) {
        return status;
    }
    if (raw > GBooleanTrueValue) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Generic 32-bit boolean has invalid value " + std::to_string(raw),
                       "binary-reader", position_ - GUint32SizeBytes));
    }
    out = raw == GBooleanTrueValue;
    return {};
}

Status BinaryReader::read_bool8(bool& out) {
    std::uint8_t raw = 0;
    const Status status = read_u8(raw);
    if (!status) {
        return status;
    }
    if (raw > GBooleanTrueValue) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Direct 8-bit boolean has invalid value " + std::to_string(raw),
                       "binary-reader", position_ - 1));
    }
    out = raw == GBooleanTrueValue;
    return {};
}

Status BinaryReader::read_guid(Guid& out) {
    Status status = read_u32(out.a);
    if (!status) {
        return status;
    }
    status = read_u32(out.b);
    if (!status) {
        return status;
    }
    status = read_u32(out.c);
    if (!status) {
        return status;
    }
    return read_u32(out.d);
}

Status BinaryReader::read_name_ref(NameRef& out) {
    Status status = read_i32(out.index);
    if (!status) {
        return status;
    }
    return read_i32(out.number);
}

ValueResult<FString> BinaryReader::read_fstring(const ParseLimits& limits,
                                                std::size_t max_characters) {
    const std::size_t limit = max_characters == 0 ? limits.max_string_characters : max_characters;
    std::int32_t length = 0;
    const Status length_status = read_i32(length);
    if (!length_status) {
        return std::unexpected(length_status.error());
    }
    if (length == 0) {
        return FString::empty();
    }
    if (length == std::numeric_limits<std::int32_t>::min()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString length INT32_MIN cannot be negated", "fstring",
                                          position_ - GUint32SizeBytes));
    }
    if (length > 0) {
        const std::uint64_t count = static_cast<std::uint64_t>(length);
        if (count - GFstringTerminatorSize > limit) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FString ANSI length " + std::to_string(count) +
                                                  " exceeds limit " + std::to_string(limit),
                                              "fstring", position_ - GUint32SizeBytes));
        }
        std::uint64_t offset = 0U;
        const Status bounds = require_bytes(count, offset);
        if (!bounds) {
            return std::unexpected(bounds.error());
        }
        FString value;
        value.encoding = FString::Encoding::ansi;
        value.encoded_as_zero_length = false;
        value.ansi.resize(static_cast<std::size_t>(count));
        const Status bytes_status = read_into(std::span<std::uint8_t>(
            reinterpret_cast<std::uint8_t*>(value.ansi.data()), value.ansi.size()));
        if (!bytes_status) {
            return std::unexpected(bytes_status.error());
        }
        if (value.ansi.back() != '\0') {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FString ANSI payload is missing NUL terminator",
                                              "fstring", position_ - count));
        }
        value.ansi.pop_back();
        return value;
    }
    const std::uint64_t units = static_cast<std::uint64_t>(-static_cast<std::int64_t>(length));
    if (units - GFstringTerminatorSize > limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString UTF-16 length " + std::to_string(units) +
                                              " exceeds limit " + std::to_string(limit),
                                          "fstring", position_ - GUint32SizeBytes));
    }
    if (units > remaining() / GUtf16UnitSizeBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Truncated FString UTF-16 payload", "fstring",
                                          position_ - GUint32SizeBytes));
    }
    FString value;
    value.encoding = FString::Encoding::utf16;
    value.encoded_as_zero_length = false;
    value.utf16.resize(static_cast<std::size_t>(units));
    for (std::size_t index = 0; index < value.utf16.size(); ++index) {
        std::uint16_t unit = 0;
        const Status status = read_u16(unit);
        if (!status) {
            return std::unexpected(status.error());
        }
        value.utf16[index] = static_cast<char16_t>(unit);
    }
    if (value.utf16.back() != u'\0') {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FString UTF-16 payload is missing NUL terminator",
                                          "fstring", position_ - units * GUtf16UnitSizeBytes));
    }
    value.utf16.pop_back();
    return value;
}

ValueResult<std::string> BinaryReader::read_compact_bytes(const ParseLimits& limits) {
    std::int32_t count = 0;
    const Status count_status = read_i32(count);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Compact string length is negative", "compact-string",
                                          position_ - GUint32SizeBytes));
    }
    const std::uint64_t length = static_cast<std::uint64_t>(count);
    if (length > limits.max_string_characters) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Compact string length exceeds configured limit",
                                          "compact-string", position_ - GUint32SizeBytes));
    }
    std::uint64_t offset = 0U;
    const Status bounds = require_bytes(length, offset);
    if (!bounds) {
        return std::unexpected(bounds.error());
    }
    std::string result;
    result.resize(static_cast<std::size_t>(length));
    if (length != 0U) {
        const Status bytes_status = read_into(std::span<std::uint8_t>(
            reinterpret_cast<std::uint8_t*>(result.data()), static_cast<std::size_t>(length)));
        if (!bytes_status) {
            return std::unexpected(bytes_status.error());
        }
    }
    return result;
}

ValueResult<FUtf8String> BinaryReader::read_utf8_string(const ParseLimits& limits) {
    const ValueResult<std::string> bytes = read_compact_bytes(limits);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    FUtf8String value;
    value.bytes = *bytes;
    return value;
}

ValueResult<FAnsiString> BinaryReader::read_ansi_string(const ParseLimits& limits) {
    const ValueResult<std::string> bytes = read_compact_bytes(limits);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    FAnsiString value;
    value.bytes = *bytes;
    return value;
}

ValueResult<EngineVersion> BinaryReader::read_engine_version(const ParseLimits& limits) {
    EngineVersion version;
    Status status = read_u16(version.major);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_u16(version.minor);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_u16(version.patch);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_u32(version.changelist);
    if (!status) {
        return std::unexpected(status.error());
    }
    ValueResult<FString> branch = read_fstring(limits);
    if (!branch) {
        return std::unexpected(branch.error());
    }
    version.branch = std::move(*branch);
    return version;
}

ValueResult<std::uint64_t> BinaryReader::read_packed_uint(unsigned max_bytes) {
    std::uint64_t value = 0;
    unsigned shift = 0;
    for (unsigned byte_index = 0; byte_index < max_bytes; ++byte_index) {
        std::uint8_t byte = 0;
        const Status status = read_u8(byte);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::uint64_t group =
            static_cast<std::uint64_t>((byte >> GPackedPayloadShift) & GPackedPayloadMask);
        if (shift >= GUint64Bits || group > (std::numeric_limits<std::uint64_t>::max() >> shift)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Packed integer overflows 64 bits", "packed-integer",
                                              position_ - 1));
        }
        value |= group << shift;
        shift += GPackedPayloadBits;
        if ((byte & GPackedContinuationFlag) == 0U) {
            return value;
        }
    }
    return std::unexpected(
        make_error(ErrorCategory::malformed_structure,
                   "Packed integer exceeds maximum byte count " + std::to_string(max_bytes),
                   "packed-integer", position_));
}

ValueResult<std::uint32_t> BinaryReader::read_packed_u32() {
    const ValueResult<std::uint64_t> value = read_packed_uint(GPackedMaxBytes);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (*value > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Packed 32-bit integer exceeds uint32 range",
                                          "packed-integer", position_));
    }
    return static_cast<std::uint32_t>(*value);
}

ValueResult<std::uint64_t> BinaryReader::read_packed_u64() {
    return read_packed_uint(GPackedMaxBytes);
}

BinaryWriter::BinaryWriter(bool byte_swapped) : byte_swapped_(byte_swapped) {}

std::uint16_t BinaryWriter::swap16(std::uint16_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

std::uint32_t BinaryWriter::swap32(std::uint32_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

std::uint64_t BinaryWriter::swap64(std::uint64_t value) const noexcept {
    return byte_swapped_ ? std::byteswap(value) : value;
}

void BinaryWriter::write_u8(std::uint8_t value) {
    bytes_.push_back(value);
}

void BinaryWriter::write_i8(std::int8_t value) {
    bytes_.push_back(static_cast<std::uint8_t>(value));
}

void BinaryWriter::write_u16(std::uint16_t value) {
    const std::uint16_t stored = swap16(value);
    bytes_.push_back(static_cast<std::uint8_t>(stored & GByteMask));
    bytes_.push_back(static_cast<std::uint8_t>((stored >> GBitsPerByte) & GByteMask));
}

void BinaryWriter::write_i16(std::int16_t value) {
    write_u16(static_cast<std::uint16_t>(value));
}

void BinaryWriter::write_u32(std::uint32_t value) {
    const std::uint32_t stored = swap32(value);
    bytes_.push_back(static_cast<std::uint8_t>(stored & GByteMask));
    bytes_.push_back(static_cast<std::uint8_t>((stored >> GBitsPerByte) & GByteMask));
    bytes_.push_back(static_cast<std::uint8_t>((stored >> (2U * GBitsPerByte)) & GByteMask));
    bytes_.push_back(static_cast<std::uint8_t>((stored >> (3U * GBitsPerByte)) & GByteMask));
}

void BinaryWriter::write_i32(std::int32_t value) {
    write_u32(static_cast<std::uint32_t>(value));
}

void BinaryWriter::write_u64(std::uint64_t value) {
    const std::uint64_t stored = swap64(value);
    for (std::uint64_t index = 0; index < GUint64SizeBytes; ++index) {
        bytes_.push_back(static_cast<std::uint8_t>((stored >> (index * GBitsPerByte)) & GByteMask));
    }
}

void BinaryWriter::write_i64(std::int64_t value) {
    write_u64(static_cast<std::uint64_t>(value));
}

void BinaryWriter::write_f32(float value) {
    write_u32(std::bit_cast<std::uint32_t>(value));
}

void BinaryWriter::write_f64(double value) {
    write_u64(std::bit_cast<std::uint64_t>(value));
}

void BinaryWriter::write_bool32(bool value) {
    write_u32(value ? GBooleanTrueValue : 0U);
}

void BinaryWriter::write_bool8(bool value) {
    write_u8(value ? GBooleanTrueValue : 0U);
}

void BinaryWriter::write_guid(const Guid& value) {
    write_u32(value.a);
    write_u32(value.b);
    write_u32(value.c);
    write_u32(value.d);
}

void BinaryWriter::write_name_ref(const NameRef& value) {
    write_i32(value.index);
    write_i32(value.number);
}

void BinaryWriter::write_bytes(std::span<const std::uint8_t> bytes) {
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
}

void BinaryWriter::write_bytes(std::string_view bytes) {
    for (char value : bytes) {
        bytes_.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
}

Status BinaryWriter::write_fstring(const FString& value) {
    if (value.encoded_as_zero_length || value.is_semantically_empty()) {
        if (!value.encoded_as_zero_length && value.is_semantically_empty()) {
            // Preserve N == 1 / N == -1 legacy empty strings.
            if (value.encoding == FString::Encoding::utf16) {
                write_i32(GLegacyEmptyUtf16Length);
                write_u16(0);
            } else {
                write_i32(GLegacyEmptyAnsiLength);
                write_u8(0);
            }
            return {};
        }
        write_i32(0);
        return {};
    }
    if (value.encoding == FString::Encoding::utf16) {
        const std::uint64_t units =
            static_cast<std::uint64_t>(value.utf16.size()) + GFstringTerminatorSize;
        if (units > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "FString is too long for int32 length"));
        }
        write_i32(-static_cast<std::int32_t>(units));
        for (char16_t unit : value.utf16) {
            write_u16(static_cast<std::uint16_t>(unit));
        }
        write_u16(0);
        return {};
    }
    const std::uint64_t bytes =
        static_cast<std::uint64_t>(value.ansi.size()) + GFstringTerminatorSize;
    if (bytes > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "FString is too long for int32 length"));
    }
    write_i32(static_cast<std::int32_t>(bytes));
    write_bytes(std::string_view(value.ansi));
    write_u8(0);
    return {};
}

Status BinaryWriter::write_compact_bytes(std::string_view bytes) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Compact string is too long for int32 length"));
    }
    write_i32(static_cast<std::int32_t>(bytes.size()));
    write_bytes(bytes);
    return {};
}

Status BinaryWriter::write_utf8_string(const FUtf8String& value) {
    return write_compact_bytes(value.bytes);
}

Status BinaryWriter::write_ansi_string(const FAnsiString& value) {
    return write_compact_bytes(value.bytes);
}

void BinaryWriter::write_engine_version(const EngineVersion& value) {
    write_u16(value.major);
    write_u16(value.minor);
    write_u16(value.patch);
    write_u32(value.changelist);
    const Status status = write_fstring(value.branch);
    (void)status;
}

void BinaryWriter::write_packed_u32(std::uint32_t value) {
    std::uint32_t remaining = value;
    while (remaining > GPackedPayloadMask) {
        write_u8(static_cast<std::uint8_t>(
            ((static_cast<std::uint64_t>(remaining) & GPackedPayloadMask) << GPackedPayloadShift) |
            GPackedContinuationFlag));
        remaining >>= GPackedPayloadBits;
    }
    write_u8(static_cast<std::uint8_t>(remaining << GPackedPayloadShift));
}

void BinaryWriter::write_packed_u64(std::uint64_t value) {
    std::uint64_t remaining = value;
    while (remaining > GPackedPayloadMask) {
        write_u8(static_cast<std::uint8_t>(
            ((remaining & GPackedPayloadMask) << GPackedPayloadShift) | GPackedContinuationFlag));
        remaining >>= GPackedPayloadBits;
    }
    write_u8(static_cast<std::uint8_t>(remaining << GPackedPayloadShift));
}

Status BinaryWriter::patch_bytes(std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    if (offset > size() || bytes.size() > size() - offset) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Patch range exceeds writer buffer", "binary-writer",
                                          offset));
    }
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes_[static_cast<std::size_t>(offset) + index] = bytes[index];
    }
    return {};
}

Status BinaryWriter::patch_u32(std::uint64_t offset, std::uint32_t value) {
    BinaryWriter temp(byte_swapped_);
    temp.write_u32(value);
    return patch_bytes(offset, temp.view());
}

Status BinaryWriter::patch_i32(std::uint64_t offset, std::int32_t value) {
    return patch_u32(offset, static_cast<std::uint32_t>(value));
}

Status BinaryWriter::patch_u64(std::uint64_t offset, std::uint64_t value) {
    BinaryWriter temp(byte_swapped_);
    temp.write_u64(value);
    return patch_bytes(offset, temp.view());
}

Status BinaryWriter::patch_i64(std::uint64_t offset, std::int64_t value) {
    return patch_u64(offset, static_cast<std::uint64_t>(value));
}

} // namespace libuasset

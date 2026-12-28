// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset::blueprint_wire {

/** Section name shared by Blueprint decoder errors. */
inline constexpr const char* GBlueprintSection = "blueprint";

/** Converts a BinaryReader framing error into a Blueprint property error. */
Error reader_error(const Error& source, const char* field);

/** Reads one strict generic archive boolean (32-bit 0/1). */
Status read_bool_field(BinaryReader& reader, const char* field, bool& out);

/** Reads one strict 32-bit signed field. */
Status read_i32_field(BinaryReader& reader, const char* field, std::int32_t& out);

/** Reads one little-endian/byte-swapped uint32 field. */
Status read_u32_field(BinaryReader& reader, const char* field, std::uint32_t& out);

/** Reads one FGuid field. */
Status read_guid_field(BinaryReader& reader, const char* field, Guid& out);

/** Decodes an exact 16-byte FGuid byte slice, or returns nullopt on size/decode failure. */
std::optional<Guid> decode_guid_bytes(std::span<const std::uint8_t> bytes, bool swapped) noexcept;

/** Reads one one-byte enum field. */
Status read_u8_field(BinaryReader& reader, const char* field, std::uint8_t& out);

/** Validates a package index reference against package import/export tables. */
Status validate_package_ref(const Package& package, std::int32_t raw_index, const char* field,
                            std::uint64_t offset);

/** Decodes pin/name text from FName or legacy FString form. */
ValueResult<std::string> decode_name_text(BinaryReader& reader, const Package& package,
                                          bool use_fname, const char* field);

/** Decodes an FName reference and validates its name table index. */
ValueResult<NameRef> decode_validated_name_ref(BinaryReader& reader, const Package& package,
                                               const char* field);

/** Decodes one standard FString and converts it to UTF-8 text. */
ValueResult<std::string> decode_fstring_utf8(BinaryReader& reader, const ParseLimits& limits,
                                             const char* field);

} // namespace libuasset::blueprint_wire

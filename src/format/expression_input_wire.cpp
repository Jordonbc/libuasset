// SPDX-License-Identifier: MPL-2.0

#include "format/expression_input_wire.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include "core/parse_limits.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

Error malformed(const char* message, const char* section) {
    return make_error(ErrorCategory::malformed_structure, message, section);
}

Error invalid(const char* message, const char* section) {
    return make_error(ErrorCategory::invalid_argument, message, section);
}

/** Transfers the shared FExpressionInput wire layout in one direction-agnostic pass. */
template <SerializationArchive Archive>
Status transfer_expression_input_fields(Archive& archive, ExpressionInputWireFields& fields,
                                        bool pins_store_fname, bool linear_color,
                                        ExpressionInputTailKind tail_kind,
                                        std::span<const std::uint8_t> legacy_input_name,
                                        std::span<const std::uint8_t>* loaded_legacy_input_name,
                                        const char* section) {
    if constexpr (Archive::is_saving) {
        if (tail_kind == ExpressionInputTailKind::none && fields.use_constant) {
            return std::unexpected(invalid("Expression-only input forbids UseConstant", section));
        }
        if (!pins_store_fname) {
            BinaryReader reader(legacy_input_name, archive.byte_swapped());
            const ValueResult<FString> text = reader.read_fstring(ParseLimits{});
            if (!text || !reader.at_end()) {
                return std::unexpected(invalid("Legacy InputName must be one FString", section));
            }
        }
    }
    Status status = archive.i32(fields.expression_ref);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(malformed("ExpressionInput reference is truncated", section));
        } else {
            return status;
        }
    }
    status = archive.i32(fields.output_index);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(malformed("ExpressionInput OutputIndex is truncated", section));
        } else {
            return status;
        }
    }
    if (pins_store_fname) {
        status = archive.name_ref(fields.input_name);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(
                    malformed("ExpressionInput InputName is truncated", section));
            } else {
                return status;
            }
        }
    } else if constexpr (Archive::is_loading) {
        const std::uint64_t legacy_start = archive.position();
        std::span<const std::uint8_t> prefix;
        status = archive.bytes(prefix, archive.remaining());
        if (!status) {
            return std::unexpected(
                malformed("ExpressionInput legacy InputName FString is truncated", section));
        }
        BinaryReader string_reader(prefix, archive.byte_swapped());
        const ValueResult<FString> legacy = string_reader.read_fstring(ParseLimits{});
        if (!legacy) {
            return std::unexpected(
                malformed("ExpressionInput legacy InputName FString is truncated", section));
        }
        // read_span consumed to end; rewind to the FString start and advance
        // exactly the parsed bytes while keeping the outer absolute cursor.
        const Status restored = archive.seek(legacy_start);
        if (!restored) {
            return std::unexpected(restored.error());
        }
        const Status jumped = archive.skip(string_reader.position());
        if (!jumped) {
            return std::unexpected(jumped.error());
        }
        if (loaded_legacy_input_name != nullptr) {
            *loaded_legacy_input_name =
                prefix.subspan(0U, static_cast<std::size_t>(string_reader.position()));
        }
    } else {
        status = archive.bytes(legacy_input_name);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t& mask : fields.masks) {
        status = archive.i32(mask);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(
                    malformed("ExpressionInput mask field is truncated", section));
            } else {
                return status;
            }
        }
    }
    if (tail_kind != ExpressionInputTailKind::none) {
        if constexpr (Archive::is_loading) {
            std::uint32_t raw_bool = 0U;
            if (!archive.u32(raw_bool)) {
                return std::unexpected(
                    malformed("ExpressionInput UseConstant bool is truncated or invalid", section));
            }
            fields.has_use_constant = true;
            fields.use_constant = raw_bool != 0U;
        } else {
            status = archive.u32(fields.use_constant ? 1U : 0U);
            if (!status) {
                return status;
            }
        }
    }
    const std::size_t words =
        expression_input_tail_words(tail_kind, linear_color, fields.use_constant);
    const bool tail_is_float = expression_input_tail_is_float(tail_kind, linear_color);
    for (std::size_t index = 0U; index < words; ++index) {
        if constexpr (Archive::is_loading) {
            std::uint32_t bits = 0U;
            if (!archive.u32(bits)) {
                return std::unexpected(malformed("ExpressionInput constant is truncated", section));
            }
            if (tail_is_float) {
                fields.float_values[index] = std::bit_cast<float>(bits);
            } else {
                fields.word_value = bits;
            }
        } else {
            const std::uint32_t bits =
                tail_is_float ? std::bit_cast<std::uint32_t>(fields.float_values[index])
                              : fields.word_value;
            status = archive.u32(bits);
            if (!status) {
                return status;
            }
        }
    }
    if constexpr (Archive::is_loading) {
        fields.consumed = static_cast<std::size_t>(archive.position());
    }
    return {};
}

} // namespace

bool expression_input_tail_is_float(ExpressionInputTailKind tail_kind, bool linear_color) noexcept {
    return (tail_kind == ExpressionInputTailKind::color && linear_color) ||
           tail_kind == ExpressionInputTailKind::scalar ||
           tail_kind == ExpressionInputTailKind::vector ||
           tail_kind == ExpressionInputTailKind::vector2;
}

std::size_t expression_input_tail_words(ExpressionInputTailKind tail_kind, bool linear_color,
                                        bool use_constant) noexcept {
    (void)use_constant;
    switch (tail_kind) {
    case ExpressionInputTailKind::none:
        return 0U;
    case ExpressionInputTailKind::color:
        return linear_color ? 4U : 1U;
    case ExpressionInputTailKind::scalar:
    case ExpressionInputTailKind::shading_model:
    case ExpressionInputTailKind::substrate:
        return 1U;
    case ExpressionInputTailKind::vector:
        return 3U;
    case ExpressionInputTailKind::vector2:
        return 2U;
    }
    return 0U;
}

ValueResult<ExpressionInputWireFields>
read_expression_input_wire(BinaryReader& reader, bool pins_store_fname, bool linear_color,
                           ExpressionInputTailKind tail_kind, const char* section,
                           std::span<const std::uint8_t>* legacy_input_name) {
    LoadArchive archive(reader);
    ExpressionInputWireFields result;
    const Status status = transfer_expression_input_fields(
        archive, result, pins_store_fname, linear_color, tail_kind, {}, legacy_input_name, section);
    if (!status) {
        return std::unexpected(status.error());
    }
    return result;
}

Status write_expression_input_wire(BinaryWriter& writer, const ExpressionInputWireFields& fields,
                                   bool pins_store_fname, bool linear_color,
                                   ExpressionInputTailKind tail_kind,
                                   std::span<const std::uint8_t> legacy_input_name,
                                   const char* section) {
    SaveArchive archive(writer);
    ExpressionInputWireFields copy = fields;
    return transfer_expression_input_fields(archive, copy, pins_store_fname, linear_color,
                                            tail_kind, legacy_input_name, nullptr, section);
}

} // namespace libuasset

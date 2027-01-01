// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "core/error.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace libuasset {

/** Shared FExpressionInput wire layout: core prefix plus typed constant tail. */
enum class ExpressionInputTailKind : std::uint8_t {
    none = 0,
    color = 1,
    scalar = 2,
    shading_model = 3,
    substrate = 4,
    vector = 5,
    vector2 = 6,
};

/** Raw FExpressionInput fields and typed constant tail decoded without interpretation. */
struct ExpressionInputWireFields {
    std::int32_t expression_ref = 0;
    std::int32_t output_index = 0;
    NameRef input_name{};
    std::array<std::int32_t, 5> masks{};
    bool has_use_constant = false;
    bool use_constant = false;
    std::uint32_t word_value = 0;
    std::array<float, 4> float_values{};
    std::size_t consumed = 0;
};

/** Number of 32-bit constant words following UseConstant for one tail kind. */
std::size_t expression_input_tail_words(ExpressionInputTailKind tail_kind, bool linear_color,
                                        bool use_constant) noexcept;

/** True when constant words are raw IEEE-754 float lanes; otherwise raw uint32 words. */
bool expression_input_tail_is_float(ExpressionInputTailKind tail_kind, bool linear_color) noexcept;

/**
 * Reads the FExpressionInput prefix and optional typed constant tail in wire order.
 *
 * InputName uses a NameRef when pins_store_fname is true and a framed legacy
 * FString otherwise (returned verbatim in legacy_input_name when non-NULL).
 * tail_kind none stops after the five mask words.
 */
ValueResult<ExpressionInputWireFields>
read_expression_input_wire(BinaryReader& reader, bool pins_store_fname, bool linear_color,
                           ExpressionInputTailKind tail_kind, const char* section,
                           std::span<const std::uint8_t>* legacy_input_name = nullptr);

/** Writes the FExpressionInput prefix and optional typed constant tail in wire order. */
Status write_expression_input_wire(BinaryWriter& writer, const ExpressionInputWireFields& fields,
                                   bool pins_store_fname, bool linear_color,
                                   ExpressionInputTailKind tail_kind,
                                   std::span<const std::uint8_t> legacy_input_name,
                                   const char* section);

} // namespace libuasset

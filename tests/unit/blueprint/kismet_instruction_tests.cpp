// SPDX-License-Identifier: MPL-2.0

#include "blueprint/kismet_bytecode.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace libuasset;
using namespace libuasset::blueprint_kismet;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

class Wire {
  public:
    explicit Wire(bool swapped = false) : swapped_(swapped) {}

    Wire& u8(std::uint8_t value) {
        bytes_.push_back(value);
        return *this;
    }
    Wire& u16(std::uint16_t value) {
        for (std::uint32_t index = 0U; index < 2U; ++index) {
            bytes_.push_back(static_cast<std::uint8_t>((value >> shift(8U, index)) & 0xFFU));
        }
        return *this;
    }
    Wire& u32(std::uint32_t value) {
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            bytes_.push_back(static_cast<std::uint8_t>((value >> shift(24U, index)) & 0xFFU));
        }
        return *this;
    }
    Wire& i32(std::int32_t value) {
        return u32(static_cast<std::uint32_t>(value));
    }
    Wire& u64(std::uint64_t value) {
        for (std::uint32_t index = 0U; index < 8U; ++index) {
            bytes_.push_back(static_cast<std::uint8_t>((value >> shift(56U, index)) & 0xFFU));
        }
        return *this;
    }
    Wire& name(std::int32_t index, std::int32_t number = 0) {
        return i32(index).i32(number);
    }
    Wire& field_path(std::initializer_list<std::int32_t> segments, std::int32_t owner = 0,
                     bool with_owner = true) {
        i32(static_cast<std::int32_t>(segments.size()));
        for (std::int32_t segment : segments) {
            name(segment);
        }
        if (with_owner) {
            i32(owner);
        }
        return *this;
    }
    Wire& append(const Wire& other) {
        bytes_.insert(bytes_.end(), other.bytes_.begin(), other.bytes_.end());
        return *this;
    }
    Wire& str8(const char* text) {
        const std::size_t length = std::strlen(text);
        for (std::size_t index = 0U; index <= length; ++index) {
            u8(static_cast<std::uint8_t>(text[index]));
        }
        return *this;
    }
    Wire& str16(const char* text) {
        const std::size_t length = std::strlen(text);
        for (std::size_t index = 0U; index <= length; ++index) {
            u16(static_cast<std::uint16_t>(text[index]));
        }
        return *this;
    }
    const std::vector<std::uint8_t>& bytes() const noexcept {
        return bytes_;
    }
    std::vector<std::uint8_t>& bytes() noexcept {
        return bytes_;
    }

  private:
    unsigned shift(unsigned high, std::uint32_t index) const noexcept {
        return swapped_ ? high - 8U * index : 8U * index;
    }
    bool swapped_ = false;
    std::vector<std::uint8_t> bytes_;
};

ScriptCodecOptions modern_options(std::uint32_t script_size, std::uint32_t archive_size,
                                  bool swapped = false, bool owner_gate = true,
                                  std::int32_t ue5 = 1018) {
    ScriptCodecOptions options;
    options.versions.ue4 = kCurrentUE4Version;
    options.versions.ue5 = ue5;
    options.versions.licensee = kCurrentLicenseeVersion;
    options.script_bytecode_size = script_size;
    options.serialized_script_size = archive_size;
    options.byte_swapped = swapped;
    options.owner_gate_override = owner_gate;
    return options;
}

/** Verifies decode, validation, round-trip and block framing for one expression stream. */
void expect_valid(const Wire& expr, std::uint32_t script_size, bool swapped = false,
                  bool owner_gate = true, std::int32_t ue5 = 1018) {
    const std::uint32_t archive_size = static_cast<std::uint32_t>(expr.bytes().size());
    ScriptCodecOptions options =
        modern_options(script_size, archive_size, swapped, owner_gate, ue5);
    CodecResult result;
    DecodedScript decoded = decode_script(expr.bytes(), options, result);
    if (!result.ok) {
        std::fprintf(stderr, "decode failed (%s): %s\n",
                     error_class_name(result.error_class).data(), result.message.c_str());
    }
    CHECK(result.ok);
    CHECK(decoded.script_bytes == script_size);
    CHECK(decoded.archive_bytes == archive_size);
    std::vector<std::uint8_t> reencoded = encode_script(decoded, options, result);
    CHECK(result.ok);
    CHECK(reencoded == expr.bytes());
    CodecResult block_result;
    std::vector<std::uint8_t> block = encode_script_block(decoded, options, block_result);
    CHECK(block_result.ok);
    CHECK(block_result.encoded_serialized_size == archive_size);
    CHECK(block.size() == archive_size + 8U);
    BinaryReader reader(block, swapped);
    std::int32_t stored_buffer = 0;
    std::int32_t stored_archive = 0;
    CHECK(static_cast<bool>(reader.read_i32(stored_buffer)));
    CHECK(static_cast<bool>(reader.read_i32(stored_archive)));
    CHECK(static_cast<std::uint32_t>(stored_buffer) == script_size);
    CHECK(static_cast<std::uint32_t>(stored_archive) == archive_size);
    std::span<const std::uint8_t> body;
    CHECK(static_cast<bool>(reader.read_bytes(archive_size, body)));
    CHECK(std::vector<std::uint8_t>(body.begin(), body.end()) == expr.bytes());
}

void test_token_assignment(void) {
    CHECK(GAssignedTokenCount == 101U);
    std::uint32_t count = 0U;
    for (std::uint32_t token = 0U; token <= GLastAssignedToken; ++token) {
        if (is_assigned_token(static_cast<std::uint8_t>(token))) {
            ++count;
        }
    }
    CHECK(count == 101U);
    CHECK(token_name(ExprToken::AutoRtfmAbort) == "AutoRtfmAbort");
    CHECK(token_name(ExprToken::InstrumentationEvent) == "InstrumentationEvent");
    CHECK(!is_assigned_token(GExprMaxSentinel));
    CHECK(!is_assigned_token(0x03U));
    CHECK(!is_assigned_token(0x74U));
}

void test_worked_example_and_framing(void) {
    /* §8: IntZero, Return, IntConst 42 => 7 archived/script bytes. */
    Wire expr;
    expr.u8(0x25U).u8(0x04U).u8(0x1DU).u32(0x2AU);
    expect_valid(expr, 7U);

    for (std::uint8_t kind = 0U; kind <= 5U; ++kind) {
        Wire text;
        text.u8(0x29U).u8(kind);
        switch (kind) {
        case 0U:
            break;
        case 1U:
            text.u8(0x1FU).str8("src").u8(0x1FU).str8("key").u8(0x1FU).str8("ns");
            break;
        case 2U:
            text.u8(0x1FU).str8("src").u8(0x1FU).str8("key").u8(0x1FU).str8("ns").u8(0x1FU).str8(
                "notes");
            break;
        case 3U:
        case 4U:
            text.u8(0x34U).str16("Hello");
            break;
        case 5U:
            text.i32(-3).u8(0x1FU).str8("tableid").u8(0x1FU).str8("key");
            break;
        }
        CodecResult result;
        const std::uint32_t archive_size = static_cast<std::uint32_t>(text.bytes().size());
        ScriptCodecOptions options =
            modern_options(archive_size + (kind == 5U ? 4U : 0U), archive_size);
        DecodedScript decoded = decode_script(text.bytes(), options, result);
        if (!result.ok) {
            std::fprintf(stderr, "TextConst kind %u failed: %s\n", kind, result.message.c_str());
        }
        CHECK(result.ok);
        CHECK(decoded.roots.size() == 1U);
        CHECK(decoded.roots[0].text_kind == kind);
    }

    CodecResult result;
    ScriptCodecOptions short_options = modern_options(6U, 7U);
    decode_script(expr.bytes(), short_options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::script_size_mismatch);

    ScriptCodecOptions large_options = modern_options(8U, 7U);
    decode_script(expr.bytes(), large_options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::script_size_mismatch);

    ScriptCodecOptions wrong_archive = modern_options(7U, 6U);
    decode_script(expr.bytes(), wrong_archive, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::archive_size_mismatch);

    /* ScriptBytecodeSize > SerializedScriptSize is valid with reference slots. */
    Wire reference;
    reference.u8(0x00U).field_path({1, 2}, -7);
    // FieldRef: 1 token + 4 count + 2*8 names + 4 owner = 25 archive bytes;
    // script buffer: 1 token + 8 field pointer = 9 bytes.
    expect_valid(reference, 9U);
}

void test_lwc_and_version_gates(void) {
    for (std::int32_t ue5 : {1003, 1004}) {
        const bool lwc = ue5 >= 1004;
        for (ExprToken token : {ExprToken::RotationConst, ExprToken::VectorConst}) {
            Wire expr;
            expr.u8(static_cast<std::uint8_t>(token));
            for (std::uint32_t index = 0U; index < 3U; ++index) {
                if (lwc) {
                    expr.u64(0x400921FB54442D18ULL);
                } else if (token == ExprToken::RotationConst) {
                    expr.i32(static_cast<std::int32_t>(index + 1U));
                } else {
                    expr.u32(0x3F800000U);
                }
            }
            expect_valid(expr, lwc ? 25U : 13U, false, true, ue5);
        }
        Wire transform;
        transform.u8(0x2BU);
        for (std::uint32_t index = 0U; index < 10U; ++index) {
            if (lwc) {
                transform.u64(0x3FF0000000000000ULL);
            } else {
                transform.u32(0x3F800000U);
            }
        }
        expect_valid(transform, lwc ? 81U : 41U, false, true, ue5);
    }
    Wire vec3f;
    vec3f.u8(0x41U).u32(0x3F800000U).u32(0x40000000U).u32(0x40400000U);
    expect_valid(vec3f, 13U, false, true, 1003);

    /* Pre-minimum script VM version is skip/defer territory. */
    Wire expr;
    expr.u8(0x0BU);
    ScriptCodecOptions old_versions = modern_options(1U, 1U);
    old_versions.versions.ue4 = 399;
    CodecResult result;
    decode_script(expr.bytes(), old_versions, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::unsupported);
}

void test_text_variants(void) {
    for (std::uint8_t kind = 0U; kind <= 5U; ++kind) {
        Wire expr;
        expr.u8(0x29U).u8(kind);
        switch (kind) {
        case 0U:
            break;
        case 1U:
            expr.u8(0x1FU).str8("src").u8(0x1FU).str8("key").u8(0x1FU).str8("ns");
            break;
        case 2U:
            expr.u8(0x1FU).str8("src").u8(0x1FU).str8("key").u8(0x1FU).str8("ns").u8(0x1FU).str8(
                "notes");
            break;
        case 3U:
        case 4U:
            expr.u8(0x34U).str16("Hello");
            break;
        case 5U:
            expr.i32(-3).u8(0x1FU).str8("tableid").u8(0x1FU).str8("key");
            break;
        }
        CodecResult result;
        const std::uint32_t archive_size = static_cast<std::uint32_t>(expr.bytes().size());
        ScriptCodecOptions options =
            modern_options(archive_size + (kind == 5U ? 4U : 0U), archive_size);
        DecodedScript decoded = decode_script(expr.bytes(), options, result);
        if (!result.ok) {
            std::fprintf(stderr, "TextConst kind %u failed: %s\n", kind, result.message.c_str());
        }
        CHECK(result.ok);
        CHECK(decoded.roots.size() == 1U);
        CHECK(decoded.roots[0].text_kind == kind);
    }
    for (bool swapped : {false, true}) {
        for (std::int32_t table_ref : {0, -3, 2}) {
            Wire text(swapped);
            text.u8(0x29U).u8(5U).i32(table_ref).u8(0x1FU).str8("tableid").u8(0x1FU).str8("key");
            const std::uint32_t archive_size = static_cast<std::uint32_t>(text.bytes().size());
            ScriptCodecOptions options = modern_options(archive_size + 4U, archive_size, swapped);
            CodecResult result;
            DecodedScript decoded = decode_script(text.bytes(), options, result);
            CHECK(result.ok);
            if (result.ok) {
                CHECK(decoded.roots.size() == 1U);
                CHECK(decoded.roots[0].object_refs.size() == 1U);
                CHECK(decoded.roots[0].object_refs[0] == table_ref);
                CHECK(decoded.roots[0].children.size() == 2U);
                CHECK(decoded.script_bytes == archive_size + 4U);
                CHECK(decoded.archive_bytes == archive_size);
                std::vector<std::uint8_t> reencoded = encode_script(decoded, options, result);
                CHECK(result.ok && reencoded == text.bytes());
            }
        }
    }
    {
        Wire truncated_ref;
        truncated_ref.u8(0x29U).u8(5U).u8(0xFD).u8(0xFF);
        CodecResult result;
        ScriptCodecOptions options = modern_options(6U, 4U);
        decode_script(truncated_ref.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
    }
    {
        Wire missing_second_expr;
        missing_second_expr.u8(0x29U).u8(5U).i32(0).u8(0x1FU).str8("tableid");
        CodecResult result;
        ScriptCodecOptions options =
            modern_options(static_cast<std::uint32_t>(missing_second_expr.bytes().size()) + 4U,
                           static_cast<std::uint32_t>(missing_second_expr.bytes().size()));
        decode_script(missing_second_expr.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
    }
    Wire bad;
    bad.u8(0x29U).u8(6U);
    ScriptCodecOptions options = modern_options(2U, 2U);
    CodecResult result;
    decode_script(bad.bytes(), options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
}

void test_jumps_context_and_switch(void) {
    /* Jump(11) to the boundary at script index 11, followed by JumpIfNot. */
    Wire expr;
    {
        Wire jump;
        jump.u8(0x06U).u32(11U);
        expr.append(jump);
    }
    const std::uint32_t boundary = static_cast<std::uint32_t>(expr.bytes().size());
    CHECK(boundary == 5U);
    expr.u8(0x07U).u32(0U).u8(0x27U);
    /* Compute the actual boundary for the second root: 5 + (1 + 4 + 1) = 11. */
    Wire fixed;
    fixed.u8(0x06U).u32(11U).u8(0x07U).u32(boundary).u8(0x27U);
    expect_valid(fixed, 11U);

    Wire bad_target;
    bad_target.u8(0x06U).u32(6U);
    ScriptCodecOptions options = modern_options(5U, 5U);
    CodecResult result;
    decode_script(bad_target.bytes(), options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);

    /* Context: Self, relative skip length, FieldRef, IntZero. */
    CodecResult context_result;
    // The relative skip length is 1 (the IntZero context expression).
    Wire fixed_context;
    fixed_context.u8(0x19U).u8(0x17U).u32(1U).field_path({3}, 0).u8(0x25U);
    ScriptCodecOptions context_options =
        modern_options(15U, static_cast<std::uint32_t>(fixed_context.bytes().size()));
    DecodedScript decoded = decode_script(fixed_context.bytes(), context_options, context_result);
    if (!context_result.ok) {
        std::fprintf(stderr, "context failed: %s\n", context_result.message.c_str());
    }
    CHECK(context_result.ok);
    CHECK(decoded.roots[0].context_skips.size() == 1U);
    CHECK(decoded.roots[0].context_skips[0].second == 1U);
    std::vector<std::uint8_t> reencoded = encode_script(decoded, context_options, context_result);
    if (!context_result.ok) {
        std::fprintf(stderr, "context encode failed: %s\n", context_result.message.c_str());
    }
    CHECK(context_result.ok && reencoded == fixed_context.bytes());

    Wire bad_context = fixed_context;
    bad_context.bytes()[2U] = 2U;
    decode_script(bad_context.bytes(), context_options, context_result);
    CHECK(!context_result.ok &&
          context_result.error_class == BytecodeErrorClass::boundary_mismatch);

    /* SwitchValue with one case, computed absolute offsets. */
    Wire switch_expr;
    switch_expr.u8(0x69U).u16(1U);
    switch_expr.u32(15U).u8(0x25U);
    // case value IntZero at 8, OffsetToNextCase at 9 -> default start 14,
    // case body Nothing at 13, default Nothing at 14, switch end at 15.
    switch_expr.u8(0x25U).u32(14U).u8(0x0BU).u8(0x0BU);
    expect_valid(switch_expr, 15U);

    Wire bad_switch = switch_expr;
    bad_switch.bytes()[3U] = 9U;
    CodecResult bad_switch_result;
    ScriptCodecOptions switch_options = modern_options(15U, 15U);
    decode_script(bad_switch.bytes(), switch_options, bad_switch_result);
    CHECK(!bad_switch_result.ok &&
          bad_switch_result.error_class == BytecodeErrorClass::boundary_mismatch);
}

void test_default_and_unknown_tokens(void) {
    /* Exercise every remaining token with zero/minimal operands. */
    for (std::uint32_t token = 0U; token <= GLastAssignedToken; ++token) {
        if (!is_assigned_token(static_cast<std::uint8_t>(token))) {
            continue;
        }
        Wire expr;
        expr.u8(static_cast<std::uint8_t>(token));
        switch (static_cast<ExprToken>(token)) {
        case ExprToken::Nothing:
        case ExprToken::EndParmValue:
        case ExprToken::EndFunctionParms:
        case ExprToken::Self:
        case ExprToken::IntZero:
        case ExprToken::IntOne:
        case ExprToken::True:
        case ExprToken::False:
        case ExprToken::NoObject:
        case ExprToken::NoInterface:
        case ExprToken::EndStructConst:
        case ExprToken::EndArray:
        case ExprToken::EndSet:
        case ExprToken::EndMap:
        case ExprToken::EndSetConst:
        case ExprToken::EndMapConst:
        case ExprToken::DeprecatedOp4A:
        case ExprToken::PopExecutionFlow:
        case ExprToken::Breakpoint:
        case ExprToken::EndOfScript:
        case ExprToken::WireTracepoint:
        case ExprToken::Tracepoint:
        case ExprToken::EndArrayConst:
        case ExprToken::AutoRtfmAbort:
            expect_valid(expr, 1U);
            break;
        case ExprToken::InstrumentationEvent:
            /* Archive token only; the script walk advances one event-kind slot. */
            expect_valid(expr, 2U);
            break;
        case ExprToken::NothingInt32:
        case ExprToken::IntConst:
        case ExprToken::FloatConst:
            expr.u32(0U);
            expect_valid(expr, 5U);
            break;
        case ExprToken::Jump:
        case ExprToken::PushExecutionFlow:
        case ExprToken::SkipOffsetConst:
            expr.u32(0U);
            expect_valid(expr, 5U, false, true, 1018);
            break;
        default:
            break;
        }
    }

    /* Unknown assigned-range gap, EX_Max sentinel and truncated operand. */
    for (std::uint32_t unknown_value :
         {0x03U, 0x47U, 0x6EU, static_cast<std::uint32_t>(GExprMaxSentinel)}) {
        const std::uint8_t unknown = static_cast<std::uint8_t>(unknown_value);
        Wire expr;
        expr.u8(unknown);
        ScriptCodecOptions options = modern_options(1U, 1U);
        CodecResult result;
        decode_script(expr.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
    }
    Wire truncated;
    truncated.u8(0x1DU).u16(0U);
    ScriptCodecOptions options = modern_options(5U, 3U);
    CodecResult result;
    decode_script(truncated.bytes(), options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
}

void test_pointer_field_and_sequence_widths(void) {
    /* FinalFunction FuncRef(-1) + args (IntOne, EndFunctionParms). */
    Wire call;
    call.u8(0x1CU).i32(-1).u8(0x26U).u8(0x16U);
    // Archive: 1+4+1+1 = 7; script: 1+8+1+1 = 11.
    expect_valid(call, 11U);

    /* StructConst with one member terminated by EndStructConst. */
    Wire struct_const;
    struct_const.u8(0x2FU).i32(2).u32(2).u8(0x27U).u8(0x30U);
    // Archive: 1+4+4+1+1 = 11; script: 1+8+4+1+1 = 15.
    expect_valid(struct_const, 15U);

    /* SetArray legacy FieldRef form under pre-302 gate. */
    Wire legacy_array;
    legacy_array.u8(0x31U).field_path({1}, 0, false).u8(0x32U);
    ScriptCodecOptions legacy =
        modern_options(10U, static_cast<std::uint32_t>(legacy_array.bytes().size()), false, false);
    legacy.versions.ue4 = 301;
    legacy.legacy_set_array_field_ref = true;
    CodecResult result;
    DecodedScript decoded = decode_script(legacy_array.bytes(), legacy, result);
    if (!result.ok) {
        std::fprintf(stderr, "legacy decode failed: %s\n", result.message.c_str());
    }
    CHECK(result.ok);
    if (result.ok) {
        CHECK(decoded.roots.size() == 1U);
        CHECK(decoded.roots[0].field_paths.size() == 1U);
        CHECK(decoded.roots[0].field_paths[0].size() == 1U);
        CHECK(decoded.roots[0].field_paths[0][0].index == 1);
        std::vector<std::uint8_t> reencoded = encode_script(decoded, legacy, result);
        if (!result.ok) {
            std::fprintf(stderr, "legacy encode failed: %s\n", result.message.c_str());
        } else if (reencoded != legacy_array.bytes()) {
            std::fprintf(stderr, "legacy mismatch: %zu vs %zu\n", reencoded.size(),
                         legacy_array.bytes().size());
        }
        CHECK(result.ok && reencoded == legacy_array.bytes());
    }

    /* AutoRtfmTransact transaction 7, target 0, StopTransact(7, 1). */
    Wire rtfm;
    rtfm.u8(0x70U).u32(7U).u32(0U).u8(0x71U).u32(7U).u8(1U);
    expect_valid(rtfm, 15U);
}

void test_remaining_token_families(void) {
    {
        Wire expr;
        expr.u8(0x09U).u16(12U).u8(3U).u8(0x27U);
        expect_valid(expr, 5U);
    }
    {
        Wire expr;
        expr.u8(0x0FU).field_path({2}, 0).u8(0x26U).u8(0x27U);
        expect_valid(expr, 11U);
    }
    {
        Wire expr;
        expr.u8(0x11U).field_path({2}, 0).u8(5U);
        expect_valid(expr, 10U);
    }
    {
        Wire expr;
        expr.u8(0x1BU).name(3, 1).u8(0x26U).u8(0x16U);
        expect_valid(expr, 11U);
    }
    {
        Wire expr;
        expr.u8(0x1CU).i32(-1).u8(0x16U);
        expect_valid(expr, 10U);
    }
    {
        Wire expr;
        expr.u8(0x20U).i32(1);
        expect_valid(expr, 9U);
    }
    {
        Wire expr;
        expr.u8(0x21U).name(2, 4);
        expect_valid(expr, 9U);
    }
    {
        Wire expr;
        expr.u8(0x24U).u8(7U);
        expect_valid(expr, 2U);
    }
    {
        Wire expr;
        expr.u8(0x2CU).u8(9U);
        expect_valid(expr, 2U);
    }
    {
        Wire expr;
        expr.u8(0x39U).u8(0x25U).i32(0).u8(0x3AU);
        expect_valid(expr, 7U);
    }
    {
        Wire expr;
        expr.u8(0x3BU).u8(0x25U).i32(0).u8(0x3CU);
        expect_valid(expr, 7U);
    }
    {
        Wire expr;
        expr.u8(0x3DU).field_path({2}, 0).i32(0).u8(0x3EU);
        expect_valid(expr, 14U);
    }
    {
        Wire expr;
        expr.u8(0x3FU).field_path({2}, 0).field_path({3}, 0).i32(0).u8(0x40U);
        expect_valid(expr, 22U);
    }
    {
        Wire expr;
        expr.u8(0x42U).field_path({2}, 0).u8(0x25U);
        expect_valid(expr, 10U);
    }
    {
        Wire expr;
        expr.u8(0x4BU).name(2, 0);
        expect_valid(expr, 9U);
    }
    {
        Wire expr;
        expr.u8(0x61U).name(2, 0).u8(0x25U).u8(0x25U);
        expect_valid(expr, 11U);
    }
    {
        Wire expr;
        expr.u8(0x63U).i32(-1).u8(0x25U).u8(0x16U);
        expect_valid(expr, 11U);
    }
    {
        Wire expr;
        expr.u8(0x67U).u8(0x1FU).str8("x");
        expect_valid(expr, 4U);
    }
    {
        Wire expr;
        expr.u8(0x68U).i32(-1).u8(0x16U);
        expect_valid(expr, 10U);
    }
    {
        Wire expr;
        expr.u8(0x6BU).u8(0x25U).u8(0x25U);
        expect_valid(expr, 3U);
    }
    {
        Wire expr;
        expr.u8(0x6CU).field_path({2}, 0);
        expect_valid(expr, 9U);
    }
    {
        Wire expr;
        expr.u8(0x6DU).u8(0x25U);
        expect_valid(expr, 2U);
    }
    {
        Wire expr;
        expr.u8(0x64U).field_path({2}, 0).u8(0x25U);
        expect_valid(expr, 10U);
    }
    {
        Wire expr;
        expr.u8(0x31U).u8(0x25U).u8(0x32U);
        expect_valid(expr, 3U);
    }
}

void expect_malformed(const Wire& expr, std::uint32_t script_size) {
    CodecResult result;
    ScriptCodecOptions options =
        modern_options(script_size, static_cast<std::uint32_t>(expr.bytes().size()));
    decode_script(expr.bytes(), options, result);
    CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
}

void test_container_counts(void) {
    {
        Wire expr;
        expr.u8(0x39U).u8(0x25U).i32(2).u8(0x25U).u8(0x26U).u8(0x3AU);
        expect_valid(expr, 9U);
        Wire mismatch;
        mismatch.u8(0x39U).u8(0x25U).i32(1).u8(0x25U).u8(0x26U).u8(0x3AU);
        expect_malformed(mismatch, 9U);
        Wire negative;
        negative.u8(0x39U).u8(0x25U).i32(-1).u8(0x3AU);
        expect_malformed(negative, 7U);
        Wire oversized;
        oversized.u8(0x39U).u8(0x25U).i32(64).u8(0x3AU);
        expect_malformed(oversized, 7U);
        Wire empty;
        empty.u8(0x39U).u8(0x25U).i32(0).u8(0x3AU);
        expect_valid(empty, 7U);
    }
    {
        Wire expr;
        expr.u8(0x3BU).u8(0x25U).i32(1).u8(0x25U).u8(0x26U).u8(0x3CU);
        expect_valid(expr, 9U);
        Wire odd;
        odd.u8(0x3BU).u8(0x25U).i32(1).u8(0x25U).u8(0x3CU);
        expect_malformed(odd, 8U);
        Wire mismatch;
        mismatch.u8(0x3BU).u8(0x25U).i32(2).u8(0x25U).u8(0x26U).u8(0x3CU);
        expect_malformed(mismatch, 9U);
    }
    {
        Wire expr;
        expr.u8(0x3DU).field_path({2}, 0).i32(1).u8(0x25U).u8(0x3EU);
        expect_valid(expr, 15U);
        Wire mismatch;
        mismatch.u8(0x3DU).field_path({2}, 0).i32(0).u8(0x25U).u8(0x3EU);
        expect_malformed(mismatch, 15U);
        Wire negative;
        negative.u8(0x3DU).field_path({2}, 0).i32(-2).u8(0x3EU);
        expect_malformed(negative, 14U);
    }
    {
        Wire expr;
        expr.u8(0x3FU).field_path({2}, 0).field_path({3}, 0).i32(1).u8(0x25U).u8(0x26U).u8(0x40U);
        expect_valid(expr, 24U);
        Wire mismatch;
        mismatch.u8(0x3FU).field_path({2}, 0).field_path({3}, 0).i32(2).u8(0x25U).u8(0x26U).u8(
            0x40U);
        expect_malformed(mismatch, 24U);
        Wire missing_value;
        missing_value.u8(0x3FU).field_path({2}, 0).field_path({3}, 0).i32(1).u8(0x25U).u8(0x40U);
        expect_malformed(missing_value, 23U);
    }
    {
        Wire expr;
        expr.u8(0x65U).field_path({2}, 0).i32(2).u8(0x25U).u8(0x26U).u8(0x66U);
        expect_valid(expr, 16U);
        Wire mismatch;
        mismatch.u8(0x65U).field_path({2}, 0).i32(1).u8(0x25U).u8(0x26U).u8(0x66U);
        expect_malformed(mismatch, 16U);
    }
    /* Encoder rejects count/entry disagreement in a decoded tree. */
    for (std::uint8_t token : {std::uint8_t{0x39U}, std::uint8_t{0x3BU}, std::uint8_t{0x3DU},
                               std::uint8_t{0x3FU}, std::uint8_t{0x65U}}) {
        Wire expr;
        expr.u8(token);
        switch (static_cast<ExprToken>(token)) {
        case ExprToken::SetSet:
            expr.u8(0x25U).i32(1).u8(0x25U).u8(0x3AU);
            break;
        case ExprToken::SetMap:
            expr.u8(0x25U).i32(1).u8(0x25U).u8(0x26U).u8(0x3CU);
            break;
        case ExprToken::SetConst:
            expr.field_path({2}, 0).i32(1).u8(0x25U).u8(0x3EU);
            break;
        case ExprToken::MapConst:
            expr.field_path({2}, 0).field_path({3}, 0).i32(1).u8(0x25U).u8(0x26U).u8(0x40U);
            break;
        default:
            expr.field_path({2}, 0).i32(1).u8(0x25U).u8(0x66U);
            break;
        }
        CodecResult result;
        const std::uint32_t archive_size = static_cast<std::uint32_t>(expr.bytes().size());
        std::uint32_t script_size = archive_size;
        if (token == 0x3DU || token == 0x65U) {
            script_size -= 8U;
        } else if (token == 0x3FU) {
            script_size -= 16U;
        }
        ScriptCodecOptions options = modern_options(script_size, archive_size);
        DecodedScript decoded = decode_script(expr.bytes(), options, result);
        CHECK(result.ok);
        if (!result.ok) {
            continue;
        }
        decoded.roots[0].scalar32[0] += 1U;
        encode_script(decoded, options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::malformed);
    }
}

void test_unresolved_targets_rejected(void) {
    for (std::uint8_t token : {std::uint8_t{0x06U}, std::uint8_t{0x4CU}, std::uint8_t{0x5BU}}) {
        Wire expr;
        expr.u8(token).u32(0xFFFFFFFFU);
        ScriptCodecOptions options = modern_options(5U, 5U);
        CodecResult result;
        decode_script(expr.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    for (std::uint8_t token : {std::uint8_t{0x07U}, std::uint8_t{0x18U}}) {
        Wire expr;
        expr.u8(token).u32(0xFFFFFFFFU).u8(0x25U);
        ScriptCodecOptions options = modern_options(6U, 6U);
        CodecResult result;
        decode_script(expr.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    {
        Wire expr;
        expr.u8(0x70U).u32(1U).u32(0xFFFFFFFFU).u8(0x71U).u32(1U).u8(0U);
        ScriptCodecOptions options = modern_options(15U, 15U);
        CodecResult result;
        decode_script(expr.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    {
        Wire context;
        context.u8(0x19U).u8(0x17U).u32(0xFFFFFFFFU).field_path({3}, 0).u8(0x25U);
        ScriptCodecOptions options =
            modern_options(15U, static_cast<std::uint32_t>(context.bytes().size()));
        CodecResult result;
        decode_script(context.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    {
        Wire switch_end;
        switch_end.u8(0x69U).u16(0U).u32(0xFFFFFFFFU).u8(0x25U).u8(0x0BU);
        ScriptCodecOptions options = modern_options(9U, 9U);
        CodecResult result;
        decode_script(switch_end.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    {
        Wire switch_next;
        switch_next.u8(0x69U)
            .u16(1U)
            .u32(14U)
            .u8(0x25U)
            .u8(0x25U)
            .u32(0xFFFFFFFFU)
            .u8(0x0BU)
            .u8(0x0BU);
        ScriptCodecOptions options = modern_options(15U, 15U);
        CodecResult result;
        decode_script(switch_next.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
    {
        Wire near_limit;
        near_limit.u8(0x06U).u32(0xFFFFFFFEU);
        ScriptCodecOptions options = modern_options(5U, 5U);
        CodecResult result;
        decode_script(near_limit.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::boundary_mismatch);
    }
}

void test_byte_swapped_and_instrumentation(void) {
    Wire expr(true);
    expr.u8(0x1DU).u32(0x12345678U);
    expect_valid(expr, 5U, true);

    /* InstrumentationEvent archive token only; script walk advances one extra event slot. */
    Wire instrumented;
    instrumented.u8(0x6AU).u8(0x0BU);
    expect_valid(instrumented, 3U);

    Wire instrumented_end;
    instrumented_end.u8(0x6AU).u8(0x53U);
    expect_valid(instrumented_end, 3U);

    Wire instrumented_only;
    instrumented_only.u8(0x6AU);
    expect_valid(instrumented_only, 2U);

    {
        Wire ambiguous;
        ambiguous.u8(0x6AU).u8(0x53U);
        CodecResult result;
        ScriptCodecOptions options = modern_options(4U, 2U);
        decode_script(ambiguous.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::unsupported);
    }
    {
        Wire mismatch;
        mismatch.u8(0x6AU).u8(0x53U);
        CodecResult result;
        ScriptCodecOptions options = modern_options(2U, 2U);
        decode_script(mismatch.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::unsupported);
    }
    {
        Wire too_short;
        too_short.u8(0x6AU);
        CodecResult result;
        ScriptCodecOptions options = modern_options(1U, 1U);
        decode_script(too_short.bytes(), options, result);
        CHECK(!result.ok && result.error_class == BytecodeErrorClass::unsupported);
    }

    /* Script-buffer image with InlineEvent(4) inline FScriptName slot. */
    Wire image;
    image.u8(0x6AU).u8(4U).u64(0U).u8(0x0BU);
    ScriptCodecOptions image_options = modern_options(11U, 11U);
    image_options.script_buffer_image = true;
    CodecResult result;
    DecodedScript decoded = decode_script(image.bytes(), image_options, result);
    CHECK(result.ok);
    if (result.ok) {
        CHECK(decoded.roots.size() == 2U);
        CHECK(decoded.roots[0].has_inline_script_name);
        CHECK(decoded.roots[0].second_byte == 4U);
        std::vector<std::uint8_t> reencoded = encode_script(decoded, image_options, result);
        CHECK(result.ok && reencoded == image.bytes());
    }
    {
        Wire truncated_image;
        truncated_image.u8(0x6AU).u8(4U).u8(0U);
        CodecResult malformed;
        ScriptCodecOptions options = modern_options(3U, 3U);
        options.script_buffer_image = true;
        decode_script(truncated_image.bytes(), options, malformed);
        CHECK(!malformed.ok && malformed.error_class == BytecodeErrorClass::malformed);
    }
}

} // namespace

int main() {
    test_token_assignment();
    test_worked_example_and_framing();
    test_lwc_and_version_gates();
    test_text_variants();
    test_jumps_context_and_switch();
    test_default_and_unknown_tokens();
    test_pointer_field_and_sequence_widths();
    test_remaining_token_families();
    test_container_counts();
    test_unresolved_targets_rejected();
    test_byte_swapped_and_instrumentation();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.blueprint.kismet_instruction_tests\n");
    return 0;
}

// SPDX-License-Identifier: MPL-2.0

#include "blueprint/kismet_bytecode.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"

namespace libuasset::blueprint_kismet {

namespace {

constexpr const char* GSection = "kismet-bytecode";
constexpr std::uint32_t GFieldPathCountBytes = 4U;
constexpr std::uint32_t GInt32Bytes = 4U;
constexpr std::uint32_t GInt64Bytes = 8U;
constexpr std::uint32_t GByteBytes = 1U;
constexpr std::uint32_t GUInt16Bytes = 2U;
constexpr std::uint32_t GVectorComponentCount = 3U;
constexpr std::uint32_t GTransformComponentCount = 10U;
constexpr std::uint32_t GContextOperandCount = 4U;
constexpr std::uint32_t GSwitchCaseOperandCount = 3U;
constexpr std::uint32_t GFieldPathSlotBytes = 8U;

/** Returns the hex text for one byte value. */
std::string hex_byte(std::uint8_t value) {
    static const char digits[] = "0123456789ABCDEF";
    std::string text = "0x";
    text.push_back(digits[(value >> 4U) & 0x0FU]);
    text.push_back(digits[value & 0x0FU]);
    return text;
}

/** Returns a codec error. */
CodecResult fail(BytecodeErrorClass error_class, std::string message,
                 std::uint32_t script_offset = 0U, std::uint32_t archive_offset = 0U) {
    CodecResult result;
    result.ok = false;
    result.error_class = error_class;
    result.message = std::move(message);
    result.script_offset = script_offset;
    result.archive_offset = archive_offset;
    return result;
}

/** Cursor over both the archived bytes and the in-memory script-buffer index. */
struct Walker {
    std::span<const std::uint8_t> archive;
    std::uint64_t archive_pos = 0U;
    std::uint64_t script_pos = 0U;
    std::uint32_t script_limit = 0U;
    std::uint32_t archive_limit = 0U;
    bool swapped = false;
    bool lwc = false;
    bool owner_gate = false;
    bool legacy_set_array = false;
    bool buffer_image = false;
    bool seen_archive_instrumentation = false;
    ParseLimits limits{};
    std::size_t depth = 0U;
    std::vector<std::uint32_t> boundary_markers;

    /** Reports a malformed failure at the current position. */
    CodecResult malformed(std::string message) const {
        return fail(BytecodeErrorClass::malformed, std::move(message),
                    static_cast<std::uint32_t>(script_pos),
                    static_cast<std::uint32_t>(archive_pos));
    }

    /** Ensures at least count archived bytes and script-buffer slots remain. */
    bool require(std::uint64_t archive_count, std::uint64_t script_count, CodecResult& out,
                 const char* what) {
        if (archive_count > archive.size() - archive_pos) {
            out = malformed(std::string("Truncated ") + what);
            return false;
        }
        if (script_count > script_limit - script_pos) {
            out = fail(BytecodeErrorClass::script_size_mismatch,
                       std::string("Expression walk exceeds ScriptBytecodeSize at ") + what,
                       static_cast<std::uint32_t>(script_pos),
                       static_cast<std::uint32_t>(archive_pos));
            return false;
        }
        return true;
    }

    /** Reads an archive primitive and advances the script index by script_width. */
    bool read(std::uint64_t archive_count, std::uint64_t script_width, CodecResult& out,
              const char* what) {
        if (!require(archive_count, script_width, out, what)) {
            return false;
        }
        archive_pos += archive_count;
        script_pos += script_width;
        return true;
    }

    /** Advances archived bytes only, without consuming script-buffer slots. */
    bool read_archive_only(std::uint64_t count, CodecResult& out, const char* what) {
        if (count > archive.size() - archive_pos) {
            out = malformed(std::string("Truncated ") + what);
            return false;
        }
        archive_pos += count;
        return true;
    }

    bool u8(std::uint8_t& value, CodecResult& out, const char* what) {
        if (!read(GByteBytes, GByteBytes, out, what)) {
            return false;
        }
        value = archive[static_cast<std::size_t>(archive_pos - 1U)];
        return true;
    }

    bool u16(std::uint16_t& value, CodecResult& out, const char* what) {
        if (!read(GUInt16Bytes, GUInt16Bytes, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GUInt16Bytes), GUInt16Bytes),
            swapped);
        return static_cast<bool>(reader.read_u16(value));
    }

    bool u32(std::uint32_t& value, CodecResult& out, const char* what) {
        if (!read(GInt32Bytes, GInt32Bytes, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GInt32Bytes), GInt32Bytes),
            swapped);
        return static_cast<bool>(reader.read_u32(value));
    }

    bool i32_width(std::int32_t& value, std::uint64_t script_width, CodecResult& out,
                   const char* what) {
        if (!read(GInt32Bytes, script_width, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GInt32Bytes), GInt32Bytes),
            swapped);
        return static_cast<bool>(reader.read_i32(value));
    }

    bool i32(std::int32_t& value, CodecResult& out, const char* what) {
        return i32_width(value, GInt32Bytes, out, what);
    }

    bool i32_archive(std::int32_t& value, CodecResult& out, const char* what) {
        if (!read_archive_only(GInt32Bytes, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GInt32Bytes), GInt32Bytes),
            swapped);
        return static_cast<bool>(reader.read_i32(value));
    }

    bool u64(std::uint64_t& value, CodecResult& out, const char* what) {
        if (!read(GInt64Bytes, GInt64Bytes, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GInt64Bytes), GInt64Bytes),
            swapped);
        return static_cast<bool>(reader.read_u64(value));
    }

    bool i64(std::int64_t& value, CodecResult& out, const char* what) {
        if (!read(GInt64Bytes, GInt64Bytes, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GInt64Bytes), GInt64Bytes),
            swapped);
        return static_cast<bool>(reader.read_i64(value));
    }

    bool name_ref(NameRef& value, CodecResult& out, const char* what) {
        std::int32_t index = 0;
        std::int32_t number = 0;
        if (!i32_width(index, GNameRefBytes, out, what) || !i32_archive(number, out, what)) {
            return false;
        }
        value.index = index;
        value.number = number;
        return true;
    }

    bool name_ref_archive(NameRef& value, CodecResult& out, const char* what) {
        std::int32_t index = 0;
        std::int32_t number = 0;
        if (!i32_archive(index, out, what) || !i32_archive(number, out, what)) {
            return false;
        }
        value.index = index;
        value.number = number;
        return true;
    }

    bool field_path(std::vector<NameRef>& segments, std::int32_t& owner, CodecResult& out) {
        if (!require(0U, GFieldPathSlotBytes, out, "FieldPath reference slot")) {
            return false;
        }
        script_pos += GFieldPathSlotBytes;
        std::int32_t count = 0;
        if (!i32_archive(count, out, "FieldPath segment count")) {
            return false;
        }
        if (count < 0) {
            out = malformed("FieldPath segment count is negative");
            return false;
        }
        const std::uint64_t count64 = static_cast<std::uint64_t>(count);
        if (count64 > limits.max_container_elements ||
            count64 > (archive.size() - archive_pos) / GNameRefBytes) {
            out = malformed("FieldPath segment count exceeds remaining wire bounds");
            return false;
        }
        segments.clear();
        segments.reserve(static_cast<std::size_t>(count64));
        for (std::int32_t index = 0; index < count; ++index) {
            NameRef reference{};
            if (!name_ref_archive(reference, out, "FieldPath segment name")) {
                return false;
            }
            segments.push_back(reference);
        }
        owner = 0;
        if (owner_gate) {
            if (!i32_archive(owner, out, "FieldPath owner package index")) {
                return false;
            }
        }
        return true;
    }

    bool object_ref(std::int32_t& value, CodecResult& out, const char* what) {
        return i32_width(value, 8U, out, what);
    }

    bool code_offset(std::uint32_t& value, CodecResult& out, const char* what) {
        if (!read(GCodeSkipSizeBytes, 4U, out, what)) {
            return false;
        }
        BinaryReader reader(
            archive.subspan(static_cast<std::size_t>(archive_pos - GCodeSkipSizeBytes),
                            GCodeSkipSizeBytes),
            swapped);
        return static_cast<bool>(reader.read_u32(value));
    }

    bool bytes_string(bool wide, std::vector<std::uint8_t>& target, CodecResult& out) {
        const std::uint32_t unit = wide ? GUInt16Bytes : GByteBytes;
        target.clear();
        for (;;) {
            if (!require(unit, unit, out, wide ? "UnicodeStringConst" : "StringConst")) {
                return false;
            }
            const std::uint64_t start = archive_pos;
            archive_pos += unit;
            script_pos += unit;
            if (target.size() + unit > limits.max_string_characters) {
                out = malformed("Inline string exceeds configured limit");
                return false;
            }
            target.push_back(archive[static_cast<std::size_t>(start)]);
            if (wide) {
                target.push_back(archive[static_cast<std::size_t>(start + 1U)]);
                if (archive[static_cast<std::size_t>(start)] == 0U &&
                    archive[static_cast<std::size_t>(start + 1U)] == 0U) {
                    return true;
                }
            } else if (archive[static_cast<std::size_t>(start)] == 0U) {
                return true;
            }
        }
    }
};

/** Forward declaration for recursive expression parsing. */
bool parse_expr(Walker& walker, ExprNode& node, CodecResult& out);

/** Starts one expression, checking nesting depth and recording its position. */
bool begin_expr(Walker& walker, ExprNode& node, CodecResult& out) {
    if (walker.depth >= effective_max_nesting_depth(walker.limits)) {
        out = walker.malformed("Expression nesting exceeds configured depth");
        return false;
    }
    node = ExprNode{};
    node.script_offset = static_cast<std::uint32_t>(walker.script_pos);
    node.archive_offset = static_cast<std::uint32_t>(walker.archive_pos);
    std::uint8_t token = 0U;
    if (!walker.u8(token, out, "expression token")) {
        return false;
    }
    if (!is_assigned_token(token)) {
        out = fail(BytecodeErrorClass::malformed,
                   "Unknown Kismet expression token 0x" + hex_byte(token), node.script_offset,
                   node.archive_offset);
        return false;
    }
    node.token = static_cast<ExprToken>(token);
    ++walker.depth;
    return true;
}

/** Finishes an expression by recording its widths. */
void end_expr(Walker& walker, ExprNode& node) {
    --walker.depth;
    node.script_size = static_cast<std::uint32_t>(walker.script_pos) - node.script_offset;
    node.archive_size = static_cast<std::uint32_t>(walker.archive_pos) - node.archive_offset;
}

/** Parses one child expression. */
bool child_expr(Walker& walker, ExprNode& parent, CodecResult& out, bool is_field_ref = false) {
    ExprNode child;
    if (!parse_expr(walker, child, out)) {
        return false;
    }
    parent.children.push_back(std::move(child));
    parent.operand_is_field_ref.push_back(is_field_ref);
    return true;
}

/** Parses a FieldRef operand. */
bool field_ref_operand(Walker& walker, ExprNode& node, CodecResult& out) {
    std::vector<NameRef> segments;
    std::int32_t owner = 0;
    if (!walker.field_path(segments, owner, out)) {
        return false;
    }
    // Preserve stored path segments and owner exactly for lossless re-encoding;
    // §3 load-time normalization is a semantic view, not an on-disk rewrite.
    node.field_paths.push_back(std::move(segments));
    node.field_owners.push_back(owner);
    return true;
}

/** Parses a sequence terminated by a single terminator token. */
bool terminator_sequence(Walker& walker, ExprNode& node, CodecResult& out, ExprToken terminator,
                         const char* what) {
    for (;;) {
        if (walker.archive_pos >= walker.archive.size()) {
            out = walker.malformed(std::string("Missing terminator for ") + what);
            return false;
        }
        const std::uint8_t next = walker.archive[static_cast<std::size_t>(walker.archive_pos)];
        if (next == static_cast<std::uint8_t>(terminator)) {
            return child_expr(walker, node, out);
        }
        if (!child_expr(walker, node, out)) {
            return false;
        }
    }
}

/** Parses a count-bearing terminator sequence and verifies the declared entry count. */
bool counted_terminator_sequence(Walker& walker, ExprNode& node, CodecResult& out,
                                 ExprToken terminator, std::int32_t count,
                                 std::uint32_t expressions_per_entry, const char* what) {
    if (count < 0) {
        out = walker.malformed(std::string("Negative entry count for ") + what);
        return false;
    }
    const std::uint64_t declared = static_cast<std::uint64_t>(count);
    if (declared > walker.limits.max_container_elements ||
        declared * expressions_per_entry > walker.archive.size() - walker.archive_pos) {
        out = walker.malformed(std::string("Container count exceeds remaining wire bounds for ") +
                               what);
        return false;
    }
    std::uint64_t entries = 0U;
    for (;;) {
        if (walker.archive_pos >= walker.archive.size()) {
            out = walker.malformed(std::string("Missing terminator for ") + what);
            return false;
        }
        const std::uint8_t next = walker.archive[static_cast<std::size_t>(walker.archive_pos)];
        if (next == static_cast<std::uint8_t>(terminator)) {
            if (entries != declared) {
                out = walker.malformed(std::string("Container count disagrees with parsed "
                                                   "entries for ") +
                                       what);
                return false;
            }
            return child_expr(walker, node, out);
        }
        for (std::uint32_t index = 0U; index < expressions_per_entry; ++index) {
            if (!child_expr(walker, node, out)) {
                return false;
            }
        }
        ++entries;
    }
}

/** Parses a TextConst literal-kind payload. */
bool text_const_payload(Walker& walker, ExprNode& node, CodecResult& out) {
    std::uint8_t kind = 0U;
    if (!walker.u8(kind, out, "TextConst kind")) {
        return false;
    }
    node.text_kind = kind;
    switch (kind) {
    case 0U:
        return true;
    case 1U:
        for (int index = 0; index < 3; ++index) {
            if (!child_expr(walker, node, out)) {
                return false;
            }
        }
        return true;
    case 2U:
        for (int index = 0; index < 4; ++index) {
            if (!child_expr(walker, node, out)) {
                return false;
            }
        }
        return true;
    case 3U:
    case 4U:
        return child_expr(walker, node, out);
    case 5U: {
        std::int32_t table_ref = 0;
        if (!walker.object_ref(table_ref, out, "TextConst StringTableEntry table")) {
            return false;
        }
        node.object_refs.push_back(table_ref);
        return child_expr(walker, node, out) && child_expr(walker, node, out);
    }
    default:
        out = walker.malformed("Unknown TextConst literal kind " + std::to_string(kind));
        return false;
    }
}

/** Parses a context layout (ClassContext/Context/Context_FailSilent). */
bool context_layout(Walker& walker, ExprNode& node, CodecResult& out) {
    if (!child_expr(walker, node, out)) {
        return false;
    }
    std::uint32_t skip = 0U;
    if (!walker.code_offset(skip, out, "context skip length")) {
        return false;
    }
    node.code_offsets.push_back(skip);
    if (!field_ref_operand(walker, node, out)) {
        return false;
    }
    const std::uint32_t body_start = static_cast<std::uint32_t>(walker.script_pos);
    node.context_skips.emplace_back(body_start, skip);
    return child_expr(walker, node, out);
}

/** Parses a SwitchValue layout. */
bool switch_layout(Walker& walker, ExprNode& node, CodecResult& out) {
    std::uint16_t cases = 0U;
    if (!walker.u16(cases, out, "SwitchValue NumCases")) {
        return false;
    }
    node.scalar32.push_back(cases);
    std::uint32_t to_end = 0U;
    if (!walker.code_offset(to_end, out, "SwitchValue OffsetToEnd")) {
        return false;
    }
    node.code_offsets.push_back(to_end);
    if (!child_expr(walker, node, out)) {
        return false;
    }
    const std::uint64_t case_minimum = GSwitchCaseOperandCount * 2U;
    if (static_cast<std::uint64_t>(cases) * case_minimum >
            walker.archive.size() - walker.archive_pos ||
        static_cast<std::uint64_t>(cases) * case_minimum >
            walker.script_limit - walker.script_pos) {
        out = walker.malformed("SwitchValue case count exceeds remaining wire bounds");
        return false;
    }
    for (std::uint16_t index = 0U; index < cases; ++index) {
        if (!child_expr(walker, node, out)) {
            return false;
        }
        std::uint32_t to_next = 0U;
        if (!walker.code_offset(to_next, out, "SwitchValue OffsetToNextCase")) {
            return false;
        }
        node.code_offsets.push_back(to_next);
        if (!child_expr(walker, node, out)) {
            return false;
        }
    }
    return child_expr(walker, node, out);
}

/** Parses an InstrumentationEvent token, including optional script-buffer image slots. */
bool instrumentation_layout(Walker& walker, ExprNode& node, CodecResult& out) {
    if (!walker.buffer_image) {
        // §4.3: the archive stores only the token, but the script-buffer walk
        // advances one event-kind byte. Do not infer InlineEvent/SuspendState
        // slots from the archive.
        walker.seen_archive_instrumentation = true;
        if (!walker.require(0U, 1U, out, "InstrumentationEvent script event slot")) {
            return false;
        }
        walker.script_pos += 1U;
        return true;
    }
    std::uint8_t event_type = 0U;
    if (!walker.u8(event_type, out, "InstrumentationEvent event type")) {
        return false;
    }
    node.second_byte = event_type;
    if (event_type == GInstrumentationInlineEvent) {
        if (!walker.require(GScriptNameSlotBytes, GScriptNameSlotBytes, out,
                            "InstrumentationEvent inline script name")) {
            return false;
        }
        walker.archive_pos += GScriptNameSlotBytes;
        walker.script_pos += GScriptNameSlotBytes;
        node.has_inline_script_name = true;
    }
    if (event_type == GInstrumentationSuspendState) {
        if (!walker.require(GCodeSkipSizeBytes, GCodeSkipSizeBytes, out,
                            "InstrumentationEvent SuspendState skip")) {
            return false;
        }
        std::uint32_t skip = 0U;
        if (!walker.code_offset(skip, out, "InstrumentationEvent SuspendState skip")) {
            return false;
        }
        node.has_suspend_skip = true;
    }
    return true;
}

/** Parses one expression token and its operands. */
bool parse_expr(Walker& walker, ExprNode& node, CodecResult& out) {
    if (!begin_expr(walker, node, out)) {
        return false;
    }
    bool ok = true;
    switch (node.token) {
    case ExprToken::LocalVariable:
    case ExprToken::InstanceVariable:
    case ExprToken::DefaultVariable:
    case ExprToken::PropertyConst:
    case ExprToken::LocalOutVariable:
    case ExprToken::ClassSparseDataVariable:
        ok = field_ref_operand(walker, node, out);
        break;
    case ExprToken::Return:
    case ExprToken::InterfaceContext:
    case ExprToken::ComputedJump:
    case ExprToken::PopExecutionFlowIfNot:
    case ExprToken::ClearMulticastDelegate:
    case ExprToken::FieldPathConst:
    case ExprToken::SoftObjectConst:
    case ExprToken::AutoRtfmAbortIfNot:
        ok = child_expr(walker, node, out);
        break;
    case ExprToken::Jump:
    case ExprToken::PushExecutionFlow:
    case ExprToken::SkipOffsetConst: {
        std::uint32_t target = 0U;
        ok = walker.code_offset(target, out, "code offset");
        if (ok) {
            node.code_offsets.push_back(target);
        }
        break;
    }
    case ExprToken::JumpIfNot:
    case ExprToken::Skip: {
        std::uint32_t target = 0U;
        ok = walker.code_offset(target, out, "code offset") && child_expr(walker, node, out);
        if (ok) {
            node.code_offsets.push_back(target);
        }
        break;
    }
    case ExprToken::Assert: {
        std::uint16_t line = 0U;
        std::uint8_t mode = 0U;
        ok = walker.u16(line, out, "Assert line") && walker.u8(mode, out, "Assert mode") &&
             child_expr(walker, node, out);
        if (ok) {
            node.scalar32.push_back(line);
            node.byte_value = mode;
        }
        break;
    }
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
        break;
    case ExprToken::NothingInt32: {
        std::int32_t value = 0;
        ok = walker.i32(value, out, "NothingInt32");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(value));
        }
        break;
    }
    case ExprToken::Let:
        ok = field_ref_operand(walker, node, out) && child_expr(walker, node, out) &&
             child_expr(walker, node, out);
        break;
    case ExprToken::BitFieldConst: {
        std::uint8_t value = 0U;
        ok = field_ref_operand(walker, node, out) && walker.u8(value, out, "BitFieldConst");
        if (ok) {
            node.byte_value = value;
        }
        break;
    }
    case ExprToken::ClassContext:
    case ExprToken::Context:
    case ExprToken::Context_FailSilent:
        ok = context_layout(walker, node, out);
        break;
    case ExprToken::MetaCast:
    case ExprToken::DynamicCast:
    case ExprToken::ObjToInterfaceCast:
    case ExprToken::CrossInterfaceCast:
    case ExprToken::InterfaceToObjCast: {
        std::int32_t class_ref = 0;
        ok = walker.object_ref(class_ref, out, "cast class reference") &&
             child_expr(walker, node, out);
        if (ok) {
            node.object_refs.push_back(class_ref);
        }
        break;
    }
    case ExprToken::LetBool:
    case ExprToken::LetMulticastDelegate:
    case ExprToken::LetDelegate:
    case ExprToken::LetObj:
    case ExprToken::LetWeakObjPtr:
    case ExprToken::AddMulticastDelegate:
    case ExprToken::RemoveMulticastDelegate:
    case ExprToken::ArrayGetByRef:
        ok = child_expr(walker, node, out) && child_expr(walker, node, out);
        break;
    case ExprToken::VirtualFunction:
    case ExprToken::LocalVirtualFunction: {
        NameRef name{};
        ok =
            walker.name_ref(name, out, "function name") &&
            terminator_sequence(walker, node, out, ExprToken::EndFunctionParms, "EndFunctionParms");
        if (ok) {
            node.name_refs.push_back(name);
        }
        break;
    }
    case ExprToken::FinalFunction:
    case ExprToken::LocalFinalFunction:
    case ExprToken::CallMath:
    case ExprToken::CallMulticastDelegate: {
        std::int32_t function_ref = 0;
        ok =
            walker.object_ref(function_ref, out, "function reference") &&
            terminator_sequence(walker, node, out, ExprToken::EndFunctionParms, "EndFunctionParms");
        if (ok) {
            node.object_refs.push_back(function_ref);
        }
        break;
    }
    case ExprToken::IntConst: {
        std::int32_t value = 0;
        ok = walker.i32(value, out, "IntConst");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(value));
        }
        break;
    }
    case ExprToken::FloatConst: {
        std::uint32_t bits = 0U;
        ok = walker.u32(bits, out, "FloatConst");
        if (ok) {
            node.scalar32.push_back(bits);
        }
        break;
    }
    case ExprToken::StringConst:
        ok = walker.bytes_string(false, node.string_bytes, out);
        break;
    case ExprToken::UnicodeStringConst:
        ok = walker.bytes_string(true, node.string_bytes, out);
        node.string_is_wide = true;
        break;
    case ExprToken::ObjectConst: {
        std::int32_t object = 0;
        ok = walker.object_ref(object, out, "ObjectConst");
        if (ok) {
            node.object_refs.push_back(object);
        }
        break;
    }
    case ExprToken::NameConst: {
        NameRef name{};
        ok = walker.name_ref(name, out, "NameConst");
        if (ok) {
            node.name_refs.push_back(name);
        }
        break;
    }
    case ExprToken::RotationConst:
    case ExprToken::VectorConst:
    case ExprToken::TransformConst: {
        const std::uint32_t count = node.token == ExprToken::TransformConst
                                        ? GTransformComponentCount
                                        : GVectorComponentCount;
        for (std::uint32_t index = 0U; ok && index < count; ++index) {
            if (walker.lwc) {
                std::uint64_t bits = 0U;
                ok = walker.u64(bits, out, "LWC geometry component");
                if (ok) {
                    node.scalar64.push_back(bits);
                }
            } else if (node.token == ExprToken::RotationConst) {
                std::int32_t value = 0;
                ok = walker.i32(value, out, "RotationConst component");
                if (ok) {
                    node.scalar32.push_back(static_cast<std::uint32_t>(value));
                }
            } else {
                std::uint32_t bits = 0U;
                ok = walker.u32(bits, out, "geometry component");
                if (ok) {
                    node.scalar32.push_back(bits);
                }
            }
        }
        break;
    }
    case ExprToken::ByteConst:
    case ExprToken::IntConstByte: {
        std::uint8_t value = 0U;
        ok = walker.u8(value, out, "byte constant");
        if (ok) {
            node.byte_value = value;
        }
        break;
    }
    case ExprToken::TextConst:
        ok = text_const_payload(walker, node, out);
        break;
    case ExprToken::StructConst: {
        std::int32_t struct_ref = 0;
        std::int32_t serialized_size = 0;
        ok = walker.object_ref(struct_ref, out, "StructConst struct reference");
        if (ok) {
            node.object_refs.push_back(struct_ref);
            ok = walker.i32(serialized_size, out, "StructConst serialized size");
        }
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(serialized_size));
            ok =
                terminator_sequence(walker, node, out, ExprToken::EndStructConst, "EndStructConst");
        }
        break;
    }
    case ExprToken::SetArray:
        if (walker.legacy_set_array) {
            ok = field_ref_operand(walker, node, out);
        } else {
            ok = child_expr(walker, node, out);
        }
        if (ok) {
            ok = terminator_sequence(walker, node, out, ExprToken::EndArray, "EndArray");
        }
        break;
    case ExprToken::Int64Const:
    case ExprToken::UInt64Const:
    case ExprToken::DoubleConst: {
        std::uint64_t value = 0U;
        ok = walker.u64(value, out, "64-bit constant");
        if (ok) {
            node.scalar64.push_back(value);
        }
        break;
    }
    case ExprToken::Cast: {
        std::uint8_t kind = 0U;
        ok = walker.u8(kind, out, "Cast kind") && child_expr(walker, node, out);
        if (ok) {
            if (kind > 4U && kind != 0xFFU) {
                out = walker.malformed("Unknown Cast kind " + std::to_string(kind));
                return false;
            }
            node.cast_kind = kind;
        }
        break;
    }
    case ExprToken::SetSet:
    case ExprToken::SetMap: {
        std::int32_t count = 0;
        ok = child_expr(walker, node, out) && walker.i32(count, out, "container count");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(count));
            ok = counted_terminator_sequence(
                walker, node, out,
                node.token == ExprToken::SetSet ? ExprToken::EndSet : ExprToken::EndMap, count,
                node.token == ExprToken::SetSet ? 1U : 2U, "container terminator");
        }
        break;
    }
    case ExprToken::SetConst:
    case ExprToken::ArrayConst: {
        std::int32_t count = 0;
        ok = field_ref_operand(walker, node, out) && walker.i32(count, out, "const count");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(count));
            ok = counted_terminator_sequence(walker, node, out,
                                             node.token == ExprToken::SetConst
                                                 ? ExprToken::EndSetConst
                                                 : ExprToken::EndArrayConst,
                                             count, 1U, "const terminator");
        }
        break;
    }
    case ExprToken::MapConst: {
        std::int32_t count = 0;
        ok = field_ref_operand(walker, node, out) && field_ref_operand(walker, node, out) &&
             walker.i32(count, out, "MapConst count");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(count));
            ok = counted_terminator_sequence(walker, node, out, ExprToken::EndMapConst, count, 2U,
                                             "EndMapConst");
        }
        break;
    }
    case ExprToken::Vector3fConst: {
        for (std::uint32_t index = 0U; ok && index < GVectorComponentCount; ++index) {
            std::uint32_t bits = 0U;
            ok = walker.u32(bits, out, "Vector3fConst component");
            if (ok) {
                node.scalar32.push_back(bits);
            }
        }
        break;
    }
    case ExprToken::StructMemberContext:
        ok = field_ref_operand(walker, node, out) && child_expr(walker, node, out);
        break;
    case ExprToken::InstanceDelegate:
    case ExprToken::BindDelegate: {
        NameRef name{};
        ok = walker.name_ref(name, out, "delegate name");
        if (ok) {
            node.name_refs.push_back(name);
            if (node.token == ExprToken::BindDelegate) {
                ok = child_expr(walker, node, out) && child_expr(walker, node, out);
            }
        }
        break;
    }
    case ExprToken::LetValueOnPersistentFrame:
        ok = field_ref_operand(walker, node, out) && child_expr(walker, node, out);
        break;
    case ExprToken::SwitchValue:
        ok = switch_layout(walker, node, out);
        break;
    case ExprToken::InstrumentationEvent:
        ok = instrumentation_layout(walker, node, out);
        break;
    case ExprToken::AutoRtfmTransact: {
        std::int32_t transaction = 0;
        std::uint32_t offset = 0U;
        ok = walker.i32(transaction, out, "AutoRtfmTransact id");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(transaction));
            ok = walker.code_offset(offset, out, "AutoRtfmTransact code offset");
        }
        if (ok) {
            node.code_offsets.push_back(offset);
            ok = terminator_sequence(walker, node, out, ExprToken::AutoRtfmStopTransact,
                                     "AutoRtfmStopTransact");
        }
        break;
    }
    case ExprToken::AutoRtfmStopTransact: {
        std::int32_t transaction = 0;
        std::uint8_t stop_mode = 0U;
        ok = walker.i32(transaction, out, "AutoRtfmStopTransact id");
        if (ok) {
            node.scalar32.push_back(static_cast<std::uint32_t>(transaction));
            ok = walker.u8(stop_mode, out, "AutoRtfmStopTransact stop mode");
        }
        if (ok) {
            node.byte_value = stop_mode;
        }
        break;
    }
    }
    if (!ok) {
        --walker.depth;
        return false;
    }
    end_expr(walker, node);
    return true;
}

} // namespace

bool is_assigned_token(std::uint8_t token) noexcept {
    if (token > GLastAssignedToken) {
        return false;
    }
    switch (static_cast<ExprToken>(token)) {
    case ExprToken::LocalVariable:
    case ExprToken::InstanceVariable:
    case ExprToken::DefaultVariable:
    case ExprToken::Return:
    case ExprToken::Jump:
    case ExprToken::JumpIfNot:
    case ExprToken::Assert:
    case ExprToken::Nothing:
    case ExprToken::NothingInt32:
    case ExprToken::Let:
    case ExprToken::BitFieldConst:
    case ExprToken::ClassContext:
    case ExprToken::MetaCast:
    case ExprToken::LetBool:
    case ExprToken::EndParmValue:
    case ExprToken::EndFunctionParms:
    case ExprToken::Self:
    case ExprToken::Skip:
    case ExprToken::Context:
    case ExprToken::Context_FailSilent:
    case ExprToken::VirtualFunction:
    case ExprToken::FinalFunction:
    case ExprToken::IntConst:
    case ExprToken::FloatConst:
    case ExprToken::StringConst:
    case ExprToken::ObjectConst:
    case ExprToken::NameConst:
    case ExprToken::RotationConst:
    case ExprToken::VectorConst:
    case ExprToken::ByteConst:
    case ExprToken::IntZero:
    case ExprToken::IntOne:
    case ExprToken::True:
    case ExprToken::False:
    case ExprToken::TextConst:
    case ExprToken::NoObject:
    case ExprToken::TransformConst:
    case ExprToken::IntConstByte:
    case ExprToken::NoInterface:
    case ExprToken::DynamicCast:
    case ExprToken::StructConst:
    case ExprToken::EndStructConst:
    case ExprToken::SetArray:
    case ExprToken::EndArray:
    case ExprToken::PropertyConst:
    case ExprToken::UnicodeStringConst:
    case ExprToken::Int64Const:
    case ExprToken::UInt64Const:
    case ExprToken::DoubleConst:
    case ExprToken::Cast:
    case ExprToken::SetSet:
    case ExprToken::EndSet:
    case ExprToken::SetMap:
    case ExprToken::EndMap:
    case ExprToken::SetConst:
    case ExprToken::EndSetConst:
    case ExprToken::MapConst:
    case ExprToken::EndMapConst:
    case ExprToken::Vector3fConst:
    case ExprToken::StructMemberContext:
    case ExprToken::LetMulticastDelegate:
    case ExprToken::LetDelegate:
    case ExprToken::LocalVirtualFunction:
    case ExprToken::LocalFinalFunction:
    case ExprToken::LocalOutVariable:
    case ExprToken::DeprecatedOp4A:
    case ExprToken::InstanceDelegate:
    case ExprToken::PushExecutionFlow:
    case ExprToken::PopExecutionFlow:
    case ExprToken::ComputedJump:
    case ExprToken::PopExecutionFlowIfNot:
    case ExprToken::Breakpoint:
    case ExprToken::InterfaceContext:
    case ExprToken::ObjToInterfaceCast:
    case ExprToken::EndOfScript:
    case ExprToken::CrossInterfaceCast:
    case ExprToken::InterfaceToObjCast:
    case ExprToken::WireTracepoint:
    case ExprToken::SkipOffsetConst:
    case ExprToken::AddMulticastDelegate:
    case ExprToken::ClearMulticastDelegate:
    case ExprToken::Tracepoint:
    case ExprToken::LetObj:
    case ExprToken::LetWeakObjPtr:
    case ExprToken::BindDelegate:
    case ExprToken::RemoveMulticastDelegate:
    case ExprToken::CallMulticastDelegate:
    case ExprToken::LetValueOnPersistentFrame:
    case ExprToken::ArrayConst:
    case ExprToken::EndArrayConst:
    case ExprToken::SoftObjectConst:
    case ExprToken::CallMath:
    case ExprToken::SwitchValue:
    case ExprToken::InstrumentationEvent:
    case ExprToken::ArrayGetByRef:
    case ExprToken::ClassSparseDataVariable:
    case ExprToken::FieldPathConst:
    case ExprToken::AutoRtfmTransact:
    case ExprToken::AutoRtfmStopTransact:
    case ExprToken::AutoRtfmAbortIfNot:
    case ExprToken::AutoRtfmAbort:
        return true;
    }
    return false;
}

std::string_view token_name(ExprToken token) noexcept {
    switch (token) {
    case ExprToken::LocalVariable:
        return "LocalVariable";
    case ExprToken::InstanceVariable:
        return "InstanceVariable";
    case ExprToken::DefaultVariable:
        return "DefaultVariable";
    case ExprToken::Return:
        return "Return";
    case ExprToken::Jump:
        return "Jump";
    case ExprToken::JumpIfNot:
        return "JumpIfNot";
    case ExprToken::Assert:
        return "Assert";
    case ExprToken::Nothing:
        return "Nothing";
    case ExprToken::NothingInt32:
        return "NothingInt32";
    case ExprToken::Let:
        return "Let";
    case ExprToken::BitFieldConst:
        return "BitFieldConst";
    case ExprToken::ClassContext:
        return "ClassContext";
    case ExprToken::MetaCast:
        return "MetaCast";
    case ExprToken::LetBool:
        return "LetBool";
    case ExprToken::EndParmValue:
        return "EndParmValue";
    case ExprToken::EndFunctionParms:
        return "EndFunctionParms";
    case ExprToken::Self:
        return "Self";
    case ExprToken::Skip:
        return "Skip";
    case ExprToken::Context:
        return "Context";
    case ExprToken::Context_FailSilent:
        return "Context_FailSilent";
    case ExprToken::VirtualFunction:
        return "VirtualFunction";
    case ExprToken::FinalFunction:
        return "FinalFunction";
    case ExprToken::IntConst:
        return "IntConst";
    case ExprToken::FloatConst:
        return "FloatConst";
    case ExprToken::StringConst:
        return "StringConst";
    case ExprToken::ObjectConst:
        return "ObjectConst";
    case ExprToken::NameConst:
        return "NameConst";
    case ExprToken::RotationConst:
        return "RotationConst";
    case ExprToken::VectorConst:
        return "VectorConst";
    case ExprToken::ByteConst:
        return "ByteConst";
    case ExprToken::IntZero:
        return "IntZero";
    case ExprToken::IntOne:
        return "IntOne";
    case ExprToken::True:
        return "True";
    case ExprToken::False:
        return "False";
    case ExprToken::TextConst:
        return "TextConst";
    case ExprToken::NoObject:
        return "NoObject";
    case ExprToken::TransformConst:
        return "TransformConst";
    case ExprToken::IntConstByte:
        return "IntConstByte";
    case ExprToken::NoInterface:
        return "NoInterface";
    case ExprToken::DynamicCast:
        return "DynamicCast";
    case ExprToken::StructConst:
        return "StructConst";
    case ExprToken::EndStructConst:
        return "EndStructConst";
    case ExprToken::SetArray:
        return "SetArray";
    case ExprToken::EndArray:
        return "EndArray";
    case ExprToken::PropertyConst:
        return "PropertyConst";
    case ExprToken::UnicodeStringConst:
        return "UnicodeStringConst";
    case ExprToken::Int64Const:
        return "Int64Const";
    case ExprToken::UInt64Const:
        return "UInt64Const";
    case ExprToken::DoubleConst:
        return "DoubleConst";
    case ExprToken::Cast:
        return "Cast";
    case ExprToken::SetSet:
        return "SetSet";
    case ExprToken::EndSet:
        return "EndSet";
    case ExprToken::SetMap:
        return "SetMap";
    case ExprToken::EndMap:
        return "EndMap";
    case ExprToken::SetConst:
        return "SetConst";
    case ExprToken::EndSetConst:
        return "EndSetConst";
    case ExprToken::MapConst:
        return "MapConst";
    case ExprToken::EndMapConst:
        return "EndMapConst";
    case ExprToken::Vector3fConst:
        return "Vector3fConst";
    case ExprToken::StructMemberContext:
        return "StructMemberContext";
    case ExprToken::LetMulticastDelegate:
        return "LetMulticastDelegate";
    case ExprToken::LetDelegate:
        return "LetDelegate";
    case ExprToken::LocalVirtualFunction:
        return "LocalVirtualFunction";
    case ExprToken::LocalFinalFunction:
        return "LocalFinalFunction";
    case ExprToken::LocalOutVariable:
        return "LocalOutVariable";
    case ExprToken::DeprecatedOp4A:
        return "DeprecatedOp4A";
    case ExprToken::InstanceDelegate:
        return "InstanceDelegate";
    case ExprToken::PushExecutionFlow:
        return "PushExecutionFlow";
    case ExprToken::PopExecutionFlow:
        return "PopExecutionFlow";
    case ExprToken::ComputedJump:
        return "ComputedJump";
    case ExprToken::PopExecutionFlowIfNot:
        return "PopExecutionFlowIfNot";
    case ExprToken::Breakpoint:
        return "Breakpoint";
    case ExprToken::InterfaceContext:
        return "InterfaceContext";
    case ExprToken::ObjToInterfaceCast:
        return "ObjToInterfaceCast";
    case ExprToken::EndOfScript:
        return "EndOfScript";
    case ExprToken::CrossInterfaceCast:
        return "CrossInterfaceCast";
    case ExprToken::InterfaceToObjCast:
        return "InterfaceToObjCast";
    case ExprToken::WireTracepoint:
        return "WireTracepoint";
    case ExprToken::SkipOffsetConst:
        return "SkipOffsetConst";
    case ExprToken::AddMulticastDelegate:
        return "AddMulticastDelegate";
    case ExprToken::ClearMulticastDelegate:
        return "ClearMulticastDelegate";
    case ExprToken::Tracepoint:
        return "Tracepoint";
    case ExprToken::LetObj:
        return "LetObj";
    case ExprToken::LetWeakObjPtr:
        return "LetWeakObjPtr";
    case ExprToken::BindDelegate:
        return "BindDelegate";
    case ExprToken::RemoveMulticastDelegate:
        return "RemoveMulticastDelegate";
    case ExprToken::CallMulticastDelegate:
        return "CallMulticastDelegate";
    case ExprToken::LetValueOnPersistentFrame:
        return "LetValueOnPersistentFrame";
    case ExprToken::ArrayConst:
        return "ArrayConst";
    case ExprToken::EndArrayConst:
        return "EndArrayConst";
    case ExprToken::SoftObjectConst:
        return "SoftObjectConst";
    case ExprToken::CallMath:
        return "CallMath";
    case ExprToken::SwitchValue:
        return "SwitchValue";
    case ExprToken::InstrumentationEvent:
        return "InstrumentationEvent";
    case ExprToken::ArrayGetByRef:
        return "ArrayGetByRef";
    case ExprToken::ClassSparseDataVariable:
        return "ClassSparseDataVariable";
    case ExprToken::FieldPathConst:
        return "FieldPathConst";
    case ExprToken::AutoRtfmTransact:
        return "AutoRtfmTransact";
    case ExprToken::AutoRtfmStopTransact:
        return "AutoRtfmStopTransact";
    case ExprToken::AutoRtfmAbortIfNot:
        return "AutoRtfmAbortIfNot";
    case ExprToken::AutoRtfmAbort:
        return "AutoRtfmAbort";
    }
    return "Unknown";
}

std::string_view error_class_name(BytecodeErrorClass error_class) noexcept {
    switch (error_class) {
    case BytecodeErrorClass::none:
        return "none";
    case BytecodeErrorClass::invalid_argument:
        return "invalid-argument";
    case BytecodeErrorClass::unsupported:
        return "unsupported";
    case BytecodeErrorClass::malformed:
        return "malformed";
    case BytecodeErrorClass::script_size_mismatch:
        return "script-size-mismatch";
    case BytecodeErrorClass::archive_size_mismatch:
        return "archive-size-mismatch";
    case BytecodeErrorClass::boundary_mismatch:
        return "boundary-mismatch";
    }
    return "unknown";
}

ErrorCategory error_category(BytecodeErrorClass error_class) noexcept {
    switch (error_class) {
    case BytecodeErrorClass::invalid_argument:
        return ErrorCategory::invalid_argument;
    case BytecodeErrorClass::unsupported:
        return ErrorCategory::unsupported_operation;
    case BytecodeErrorClass::none:
        return ErrorCategory::none;
    case BytecodeErrorClass::malformed:
    case BytecodeErrorClass::script_size_mismatch:
    case BytecodeErrorClass::archive_size_mismatch:
    case BytecodeErrorClass::boundary_mismatch:
        return ErrorCategory::malformed_property;
    }
    return ErrorCategory::malformed_property;
}

bool uses_lwc(const ScriptCodecOptions& options) noexcept {
    return options.versions.ue5_at_least(GLargeWorldCoordinatesUe5);
}

bool uses_field_path_owner(const ScriptCodecOptions& options) noexcept {
    return options.owner_gate_override;
}

bool uses_legacy_set_array(const ScriptCodecOptions& options) noexcept {
    return options.legacy_set_array_field_ref ||
           !options.versions.ue4_at_least(GChangeSetArrayBytecodeUe4);
}

bool script_semantics_enabled(const PackageFileVersion& versions) noexcept {
    return versions.ue4_at_least(GMinScriptVmUe4) && versions.licensee >= GMinScriptVmLicensee;
}

namespace {

/** Expression boundary markers collected while validating control-flow targets. */
struct BoundaryTable {
    std::vector<std::uint32_t> offsets;

    bool contains(std::uint32_t value) const noexcept {
        return std::binary_search(offsets.begin(), offsets.end(), value);
    }
};

/** Records every expression start offset (including nested children). */
void collect_boundaries(const ExprNode& node, BoundaryTable& table) {
    table.offsets.push_back(node.script_offset);
    for (const ExprNode& child : node.children) {
        collect_boundaries(child, table);
    }
}

/** Validates one control-flow target against the boundary table. */
bool check_target(const BoundaryTable& table, std::uint32_t target, std::uint32_t script_limit,
                  std::uint32_t offset, const char* what, CodecResult& out) {
    if (target > script_limit) {
        out = fail(BytecodeErrorClass::boundary_mismatch,
                   std::string(what) + " target " + std::to_string(target) +
                       " is outside ScriptBytecodeSize " + std::to_string(script_limit),
                   offset, offset);
        return false;
    }
    if (!table.contains(target)) {
        out = fail(BytecodeErrorClass::boundary_mismatch,
                   std::string(what) + " target " + std::to_string(target) +
                       " is not an expression boundary",
                   offset, offset);
        return false;
    }
    return true;
}

/** Validates offsets and script sizes after the expression walk. */
bool validate_script(const DecodedScript& script, const ScriptCodecOptions& options,
                     CodecResult& out) {
    const std::uint32_t script_limit = options.script_bytecode_size;
    BoundaryTable table;
    for (const ExprNode& root : script.roots) {
        collect_boundaries(root, table);
    }
    table.offsets.push_back(script_limit);
    std::sort(table.offsets.begin(), table.offsets.end());
    table.offsets.erase(std::unique(table.offsets.begin(), table.offsets.end()),
                        table.offsets.end());

    /** Recursively validates node-level targets. */
    struct Validator {
        const BoundaryTable& table;
        std::uint32_t script_limit;
        CodecResult& out;

        bool visit(const ExprNode& node) {
            const bool context = node.token == ExprToken::ClassContext ||
                                 node.token == ExprToken::Context ||
                                 node.token == ExprToken::Context_FailSilent;
            for (std::size_t index = 0U; index < node.code_offsets.size(); ++index) {
                if (context && index == 0U) {
                    continue;
                }
                if (!check_target(table, node.code_offsets[index], script_limit, node.script_offset,
                                  "Control-flow", out)) {
                    return false;
                }
            }
            for (const std::pair<std::uint32_t, std::uint32_t>& skip : node.context_skips) {
                const std::uint64_t end = static_cast<std::uint64_t>(skip.first) + skip.second;
                const std::uint32_t expected_end = node.script_offset + node.script_size;
                if (end > script_limit) {
                    out = fail(BytecodeErrorClass::boundary_mismatch,
                               "Context skip length exceeds ScriptBytecodeSize", node.script_offset,
                               node.archive_offset);
                    return false;
                }
                if (end != node.script_offset + node.script_size) {
                    out = fail(BytecodeErrorClass::boundary_mismatch,
                               "Context skip length does not reach the context expression end",
                               node.script_offset, node.archive_offset);
                    return false;
                }
                if (!table.contains(static_cast<std::uint32_t>(expected_end))) {
                    out = fail(BytecodeErrorClass::boundary_mismatch,
                               "Context end is not an expression boundary", node.script_offset,
                               node.archive_offset);
                    return false;
                }
            }
            if (node.token == ExprToken::SwitchValue) {
                if (!validate_switch(node)) {
                    return false;
                }
            }
            for (const ExprNode& child : node.children) {
                if (!visit(child)) {
                    return false;
                }
            }
            return true;
        }

        bool validate_switch(const ExprNode& node) {
            if (node.scalar32.empty() || node.code_offsets.empty()) {
                out = fail(BytecodeErrorClass::malformed, "SwitchValue missing header operands");
                return false;
            }
            const std::uint32_t cases = node.scalar32[0];
            if (node.code_offsets.size() != static_cast<std::size_t>(cases) + 1U ||
                node.children.size() != static_cast<std::size_t>(cases) * 2U + 2U) {
                out = fail(BytecodeErrorClass::malformed,
                           "SwitchValue case operand count disagrees with NumCases");
                return false;
            }
            const std::uint32_t switch_end = node.script_offset + node.script_size;
            const ExprNode& default_expr = node.children.back();
            const std::uint32_t to_end = node.code_offsets[0];
            if (to_end != default_expr.script_offset && to_end != switch_end) {
                out = fail(BytecodeErrorClass::boundary_mismatch,
                           "SwitchValue OffsetToEnd does not target the default/end",
                           node.script_offset, node.archive_offset);
                return false;
            }
            for (std::uint32_t index = 0U; index < cases; ++index) {
                const std::uint32_t target = node.code_offsets[index + 1U];
                const ExprNode& next_case =
                    index + 1U < cases ? node.children[1U + 2U * (index + 1U)] : default_expr;
                if (target != next_case.script_offset &&
                    !(index + 1U == cases && target == switch_end)) {
                    out = fail(BytecodeErrorClass::boundary_mismatch,
                               "SwitchValue OffsetToNextCase does not target the next case",
                               node.script_offset, node.archive_offset);
                    return false;
                }
            }
            return true;
        }
    };
    Validator validator{table, script_limit, out};
    for (const ExprNode& root : script.roots) {
        if (!validator.visit(root)) {
            return false;
        }
    }
    return true;
}

} // namespace

DecodedScript decode_script(std::span<const std::uint8_t> archive,
                            const ScriptCodecOptions& options, CodecResult& result) {
    result = CodecResult{};
    DecodedScript script;
    if (options.serialized_script_size != archive.size()) {
        result = fail(BytecodeErrorClass::archive_size_mismatch,
                      "Archive span does not equal SerializedScriptSize");
        return script;
    }
    if (!script_semantics_enabled(options.versions) && !options.legacy_set_array_field_ref) {
        result = fail(BytecodeErrorClass::unsupported,
                      "Script VM version is below the minimum semantic decoding gate");
        return script;
    }
    if (options.script_bytecode_size == 0U && archive.empty()) {
        result.ok = true;
        return script;
    }
    if (options.script_bytecode_size == 0U) {
        result = fail(BytecodeErrorClass::script_size_mismatch,
                      "Serialized bytes present with ScriptBytecodeSize zero");
        return script;
    }
    Walker walker;
    walker.archive = archive;
    walker.script_limit = options.script_bytecode_size;
    walker.archive_limit = options.serialized_script_size;
    walker.swapped = options.byte_swapped;
    walker.lwc = uses_lwc(options);
    walker.owner_gate = uses_field_path_owner(options);
    walker.legacy_set_array = uses_legacy_set_array(options);
    walker.buffer_image = options.script_buffer_image;
    walker.limits = options.limits;
    auto ambiguous_instrumentation = [&]() {
        if (!walker.seen_archive_instrumentation) {
            return;
        }
        if (result.error_class == BytecodeErrorClass::script_size_mismatch ||
            result.error_class == BytecodeErrorClass::archive_size_mismatch) {
            result.error_class = BytecodeErrorClass::unsupported;
            result.message =
                "InstrumentationEvent archive/script layout is ambiguous; raw bytes are preserved";
        }
    };
    while (walker.script_pos < walker.script_limit) {
        if (walker.archive_pos >= walker.archive.size()) {
            result = fail(BytecodeErrorClass::script_size_mismatch,
                          "Expression walk exhausted the archive before ScriptBytecodeSize",
                          static_cast<std::uint32_t>(walker.script_pos),
                          static_cast<std::uint32_t>(walker.archive_pos));
            ambiguous_instrumentation();
            return script;
        }
        ExprNode root;
        if (!parse_expr(walker, root, result)) {
            ambiguous_instrumentation();
            return script;
        }
        script.roots.push_back(std::move(root));
    }
    if (walker.script_pos != walker.script_limit) {
        result = fail(BytecodeErrorClass::script_size_mismatch,
                      "Expression walk does not end at ScriptBytecodeSize",
                      static_cast<std::uint32_t>(walker.script_pos),
                      static_cast<std::uint32_t>(walker.archive_pos));
        ambiguous_instrumentation();
        return script;
    }
    if (walker.archive_pos != archive.size()) {
        result = fail(BytecodeErrorClass::archive_size_mismatch,
                      "Expression walk does not end at SerializedScriptSize",
                      static_cast<std::uint32_t>(walker.script_pos),
                      static_cast<std::uint32_t>(walker.archive_pos));
        ambiguous_instrumentation();
        return script;
    }
    script.script_bytes = static_cast<std::uint32_t>(walker.script_pos);
    script.archive_bytes = static_cast<std::uint32_t>(walker.archive_pos);
    script.serialized_script_size = options.serialized_script_size;
    if (!validate_script(script, options, result)) {
        return script;
    }
    result.ok = true;
    return script;
}

namespace {

/** Writes an expression tree back into archive and script-buffer writers. */
bool write_expr(const ExprNode& node, BinaryWriter& archive, BinaryWriter& script,
                const ScriptCodecOptions& options, std::uint32_t& archive_cursor,
                std::uint32_t& script_cursor, CodecResult& out) {
    const std::uint32_t expected_archive = node.archive_offset;
    const std::uint32_t expected_script = node.script_offset;
    if (archive_cursor != expected_archive || script_cursor != expected_script) {
        out = fail(BytecodeErrorClass::boundary_mismatch,
                   "Expression tree offsets do not match sequential encoding");
        return false;
    }
    std::uint8_t token = static_cast<std::uint8_t>(node.token);
    if (!is_assigned_token(token)) {
        out = fail(BytecodeErrorClass::malformed, "Unknown Kismet expression token");
        return false;
    }
    if (token == static_cast<std::uint8_t>(ExprToken::Breakpoint) && !options.preserve_breakpoint) {
        token = static_cast<std::uint8_t>(ExprToken::Tracepoint);
    }
    const ExprToken original_token = node.token;
    archive.write_u8(token);
    script.write_u8(token);
    ++archive_cursor;
    ++script_cursor;

    auto script_advance = [&](std::uint64_t count) {
        for (std::uint64_t index = 0U; index < count; ++index) {
            script.write_u8(0U);
        }
        script_cursor += static_cast<std::uint32_t>(count);
    };

    std::size_t field_index = 0U;
    std::size_t object_index = 0U;
    std::size_t name_index = 0U;
    std::size_t code_index = 0U;
    std::size_t scalar32_index = 0U;
    std::size_t scalar64_index = 0U;
    std::size_t child_index = 0U;

    auto next_child = [&](bool field_ref) -> const ExprNode* {
        if (child_index >= node.children.size()) {
            return nullptr;
        }
        if (field_ref) {
            return nullptr;
        }
        return &node.children[child_index++];
    };
    auto write_field_ref = [&]() -> bool {
        if (field_index >= node.field_paths.size() || field_index >= node.field_owners.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing FieldRef operand");
            return false;
        }
        const std::vector<NameRef>& path = node.field_paths[field_index];
        const std::int32_t owner = node.field_owners[field_index];
        ++field_index;
        const std::uint64_t start = archive.size();
        archive.write_i32(static_cast<std::int32_t>(path.size()));
        for (const NameRef& segment : path) {
            archive.write_name_ref(segment);
        }
        if (uses_field_path_owner(options)) {
            archive.write_i32(owner);
        }
        (void)start;
        archive_cursor += static_cast<std::uint32_t>(archive.size() - start);
        script_advance(GFieldPathSlotBytes);
        return true;
    };
    auto write_child = [&](bool field_ref) -> bool {
        if (field_ref) {
            return write_field_ref();
        }
        const ExprNode* child = next_child(false);
        if (child == nullptr) {
            out = fail(BytecodeErrorClass::malformed, "Missing nested expression operand");
            return false;
        }
        return write_expr(*child, archive, script, options, archive_cursor, script_cursor, out);
    };
    auto write_object = [&]() -> bool {
        if (object_index >= node.object_refs.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing object reference operand");
            return false;
        }
        archive.write_i32(node.object_refs[object_index]);
        archive_cursor += GPackageIndexBytes;
        script_advance(GFieldPathSlotBytes);
        ++object_index;
        return true;
    };
    auto write_name = [&]() -> bool {
        if (name_index >= node.name_refs.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing FName operand");
            return false;
        }
        archive.write_name_ref(node.name_refs[name_index]);
        archive_cursor += GNameRefBytes;
        script.write_name_ref(node.name_refs[name_index]);
        script_cursor += GNameRefBytes;
        ++name_index;
        return true;
    };
    auto write_code = [&]() -> bool {
        if (code_index >= node.code_offsets.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing code offset operand");
            return false;
        }
        archive.write_u32(node.code_offsets[code_index]);
        script.write_u32(node.code_offsets[code_index]);
        archive_cursor += GCodeSkipSizeBytes;
        script_cursor += GCodeSkipSizeBytes;
        ++code_index;
        return true;
    };
    auto write_assert_u16 = [&](std::uint32_t value) {
        archive.write_u16(static_cast<std::uint16_t>(value));
        archive_cursor += 2U;
        script.write_u16(static_cast<std::uint16_t>(value));
        script_cursor += 2U;
    };
    auto write_assert_u8 = [&](std::uint8_t value) {
        archive.write_u8(value);
        archive_cursor += 1U;
        script.write_u8(0U);
        script_cursor += 1U;
    };
    auto write_switch_u16 = [&](std::uint32_t value) {
        archive.write_u16(static_cast<std::uint16_t>(value));
        archive_cursor += 2U;
        script.write_u16(static_cast<std::uint16_t>(value));
        script_cursor += 2U;
    };
    auto write_instrumentation_byte = [&](std::uint8_t value) {
        archive.write_u8(value);
        archive_cursor += 1U;
        script.write_u8(value);
        script_cursor += 1U;
    };
    auto write_instrumentation_slot = [&](std::uint64_t count) {
        for (std::uint64_t index = 0U; index < count; ++index) {
            archive.write_u8(0U);
            script.write_u8(0U);
        }
        archive_cursor += static_cast<std::uint32_t>(count);
        script_cursor += static_cast<std::uint32_t>(count);
    };
    auto write_instrumentation_code = [&]() -> bool {
        if (code_index >= node.code_offsets.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing code offset operand");
            return false;
        }
        archive.write_u32(node.code_offsets[code_index]);
        archive_cursor += GCodeSkipSizeBytes;
        script.write_u32(node.code_offsets[code_index]);
        script_cursor += GCodeSkipSizeBytes;
        ++code_index;
        return true;
    };
    auto write_u8 = [&](std::uint8_t value) {
        archive.write_u8(value);
        script.write_u8(value);
        archive_cursor += 1U;
        script_cursor += 1U;
    };
    auto write_u32 = [&](std::uint32_t value) {
        archive.write_u32(value);
        script.write_u32(value);
        archive_cursor += 4U;
        script_cursor += 4U;
    };
    auto write_u64 = [&](std::uint64_t value) {
        archive.write_u64(value);
        script.write_u64(value);
        archive_cursor += 8U;
        script_cursor += 8U;
    };
    auto next32 = [&](std::uint32_t& value) -> bool {
        if (scalar32_index >= node.scalar32.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing 32-bit scalar operand");
            return false;
        }
        value = node.scalar32[scalar32_index++];
        return true;
    };
    auto next64 = [&](std::uint64_t& value) -> bool {
        if (scalar64_index >= node.scalar64.size()) {
            out = fail(BytecodeErrorClass::malformed, "Missing 64-bit scalar operand");
            return false;
        }
        value = node.scalar64[scalar64_index++];
        return true;
    };
    auto write_sequence = [&](ExprToken terminator) -> bool {
        for (;;) {
            if (child_index >= node.children.size()) {
                out = fail(BytecodeErrorClass::malformed, "Missing sequence terminator");
                return false;
            }
            const ExprNode& child = node.children[child_index];
            if (child.token == terminator) {
                return write_child(false);
            }
            if (!write_child(false)) {
                return false;
            }
        }
    };
    auto write_counted_sequence = [&](ExprToken terminator, std::uint32_t count,
                                      std::uint32_t expressions_per_entry) -> bool {
        if (static_cast<std::int32_t>(count) < 0) {
            out = fail(BytecodeErrorClass::malformed, "Negative container count operand");
            return false;
        }
        std::uint64_t entries = 0U;
        for (;;) {
            if (child_index >= node.children.size()) {
                out = fail(BytecodeErrorClass::malformed, "Missing sequence terminator");
                return false;
            }
            const ExprNode& child = node.children[child_index];
            if (child.token == terminator) {
                if (entries != static_cast<std::uint64_t>(count)) {
                    out = fail(BytecodeErrorClass::malformed,
                               "Container count disagrees with encoded entries");
                    return false;
                }
                return write_child(false);
            }
            for (std::uint32_t index = 0U; index < expressions_per_entry; ++index) {
                if (!write_child(false)) {
                    return false;
                }
            }
            ++entries;
        }
    };
    auto write_geometry = [&](std::uint32_t count, bool rotation) -> bool {
        for (std::uint32_t index = 0U; index < count; ++index) {
            if (uses_lwc(options)) {
                std::uint64_t bits = 0U;
                if (!next64(bits)) {
                    return false;
                }
                write_u64(bits);
            } else if (rotation) {
                std::uint32_t value = 0U;
                if (!next32(value)) {
                    return false;
                }
                write_u32(value);
            } else {
                std::uint32_t value = 0U;
                if (!next32(value)) {
                    return false;
                }
                write_u32(value);
            }
        }
        return true;
    };

    bool ok = true;
    switch (original_token) {
    case ExprToken::LocalVariable:
    case ExprToken::InstanceVariable:
    case ExprToken::DefaultVariable:
    case ExprToken::PropertyConst:
    case ExprToken::LocalOutVariable:
    case ExprToken::ClassSparseDataVariable:
        ok = write_field_ref();
        break;
    case ExprToken::Return:
    case ExprToken::InterfaceContext:
    case ExprToken::ComputedJump:
    case ExprToken::PopExecutionFlowIfNot:
    case ExprToken::ClearMulticastDelegate:
    case ExprToken::FieldPathConst:
    case ExprToken::SoftObjectConst:
    case ExprToken::AutoRtfmAbortIfNot:
        ok = write_child(false);
        break;
    case ExprToken::Jump:
    case ExprToken::PushExecutionFlow:
    case ExprToken::SkipOffsetConst:
        ok = write_code();
        break;
    case ExprToken::JumpIfNot:
    case ExprToken::Skip:
        ok = write_code() && write_child(false);
        break;
    case ExprToken::Assert: {
        std::uint32_t line = 0U;
        ok = next32(line);
        if (ok) {
            write_assert_u16(line);
            write_assert_u8(node.byte_value);
            ok = write_child(false);
        }
        break;
    }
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
        break;
    case ExprToken::NothingInt32: {
        std::uint32_t value = 0U;
        ok = next32(value);
        if (ok) {
            write_u32(value);
        }
        break;
    }
    case ExprToken::Let:
        ok = write_field_ref() && write_child(false) && write_child(false);
        break;
    case ExprToken::BitFieldConst:
        ok = write_field_ref();
        if (ok) {
            write_u8(node.byte_value);
        }
        break;
    case ExprToken::ClassContext:
    case ExprToken::Context:
    case ExprToken::Context_FailSilent:
        ok = write_child(false) && write_code() && write_field_ref() && write_child(false);
        break;
    case ExprToken::MetaCast:
    case ExprToken::DynamicCast:
    case ExprToken::ObjToInterfaceCast:
    case ExprToken::CrossInterfaceCast:
    case ExprToken::InterfaceToObjCast:
        ok = write_object() && write_child(false);
        break;
    case ExprToken::LetBool:
    case ExprToken::LetMulticastDelegate:
    case ExprToken::LetDelegate:
    case ExprToken::LetObj:
    case ExprToken::LetWeakObjPtr:
    case ExprToken::AddMulticastDelegate:
    case ExprToken::RemoveMulticastDelegate:
    case ExprToken::ArrayGetByRef:
        ok = write_child(false) && write_child(false);
        break;
    case ExprToken::VirtualFunction:
    case ExprToken::LocalVirtualFunction:
        ok = write_name() && write_sequence(ExprToken::EndFunctionParms);
        break;
    case ExprToken::FinalFunction:
    case ExprToken::LocalFinalFunction:
    case ExprToken::CallMath:
    case ExprToken::CallMulticastDelegate:
        ok = write_object() && write_sequence(ExprToken::EndFunctionParms);
        break;
    case ExprToken::IntConst:
    case ExprToken::FloatConst: {
        std::uint32_t value = 0U;
        ok = next32(value);
        if (ok) {
            write_u32(value);
        }
        break;
    }
    case ExprToken::StringConst:
    case ExprToken::UnicodeStringConst:
        archive.write_bytes(node.string_bytes);
        script.write_bytes(node.string_bytes);
        archive_cursor += static_cast<std::uint32_t>(node.string_bytes.size());
        script_cursor += static_cast<std::uint32_t>(node.string_bytes.size());
        break;
    case ExprToken::ObjectConst:
        ok = write_object();
        break;
    case ExprToken::NameConst:
        ok = write_name();
        break;
    case ExprToken::RotationConst:
    case ExprToken::VectorConst:
    case ExprToken::TransformConst: {
        const std::uint32_t count = node.token == ExprToken::TransformConst
                                        ? GTransformComponentCount
                                        : GVectorComponentCount;
        ok = write_geometry(count, node.token == ExprToken::RotationConst);
        break;
    }
    case ExprToken::ByteConst:
    case ExprToken::IntConstByte:
        write_u8(node.byte_value);
        break;
    case ExprToken::TextConst:
        write_u8(node.text_kind);
        switch (node.text_kind) {
        case 0U:
            break;
        case 1U:
            ok = write_child(false) && write_child(false) && write_child(false);
            break;
        case 2U:
            ok = write_child(false) && write_child(false) && write_child(false) &&
                 write_child(false);
            break;
        case 3U:
        case 4U:
            ok = write_child(false);
            break;
        case 5U:
            ok = write_object() && write_child(false) && write_child(false);
            break;
        default:
            out = fail(BytecodeErrorClass::malformed, "Unknown TextConst literal kind");
            ok = false;
            break;
        }
        break;
    case ExprToken::StructConst: {
        std::uint32_t serialized_size = 0U;
        ok = write_object() && next32(serialized_size);
        if (ok) {
            write_u32(serialized_size);
            ok = write_sequence(ExprToken::EndStructConst);
        }
        break;
    }
    case ExprToken::SetArray:
        if (uses_legacy_set_array(options)) {
            ok = write_field_ref();
        } else {
            ok = write_child(false);
        }
        if (ok) {
            ok = write_sequence(ExprToken::EndArray);
        }
        break;
    case ExprToken::Int64Const:
    case ExprToken::UInt64Const:
    case ExprToken::DoubleConst: {
        std::uint64_t value = 0U;
        ok = next64(value);
        if (ok) {
            write_u64(value);
        }
        break;
    }
    case ExprToken::Cast:
        write_u8(node.cast_kind);
        ok = write_child(false);
        break;
    case ExprToken::SetSet:
    case ExprToken::SetMap: {
        std::uint32_t count = 0U;
        ok = write_child(false) && next32(count);
        if (ok) {
            write_u32(count);
            ok = write_counted_sequence(node.token == ExprToken::SetSet ? ExprToken::EndSet
                                                                        : ExprToken::EndMap,
                                        count, node.token == ExprToken::SetSet ? 1U : 2U);
        }
        break;
    }
    case ExprToken::SetConst:
    case ExprToken::ArrayConst: {
        std::uint32_t count = 0U;
        ok = write_field_ref() && next32(count);
        if (ok) {
            write_u32(count);
            ok =
                write_counted_sequence(node.token == ExprToken::SetConst ? ExprToken::EndSetConst
                                                                         : ExprToken::EndArrayConst,
                                       count, 1U);
        }
        break;
    }
    case ExprToken::MapConst: {
        std::uint32_t count = 0U;
        ok = write_field_ref() && write_field_ref() && next32(count);
        if (ok) {
            write_u32(count);
            ok = write_counted_sequence(ExprToken::EndMapConst, count, 2U);
        }
        break;
    }
    case ExprToken::Vector3fConst:
        for (std::uint32_t index = 0U; ok && index < GVectorComponentCount; ++index) {
            std::uint32_t value = 0U;
            ok = next32(value);
            if (ok) {
                write_u32(value);
            }
        }
        break;
    case ExprToken::StructMemberContext:
        ok = write_field_ref() && write_child(false);
        break;
    case ExprToken::InstanceDelegate:
        ok = write_name();
        break;
    case ExprToken::BindDelegate:
        ok = write_name() && write_child(false) && write_child(false);
        break;
    case ExprToken::LetValueOnPersistentFrame:
        ok = write_field_ref() && write_child(false);
        break;
    case ExprToken::SwitchValue: {
        std::uint32_t cases = 0U;
        ok = next32(cases);
        if (ok) {
            write_switch_u16(cases);
            ok = write_code() && write_child(false);
        }
        for (std::uint32_t index = 0U; ok && index < cases; ++index) {
            ok = write_child(false) && write_code() && write_child(false);
        }
        if (ok) {
            ok = write_child(false);
        }
        break;
    }
    case ExprToken::InstrumentationEvent:
        if (options.script_buffer_image) {
            write_instrumentation_byte(node.second_byte);
            if (node.second_byte == GInstrumentationInlineEvent) {
                write_instrumentation_slot(GScriptNameSlotBytes);
            }
            if (node.second_byte == GInstrumentationSuspendState) {
                ok = write_instrumentation_code();
            }
        } else {
            script_advance(1U);
        }
        break;
    case ExprToken::AutoRtfmTransact: {
        std::uint32_t transaction = 0U;
        ok = next32(transaction);
        if (ok) {
            write_u32(transaction);
            ok = write_code() && write_sequence(ExprToken::AutoRtfmStopTransact);
        }
        break;
    }
    case ExprToken::AutoRtfmStopTransact: {
        std::uint32_t transaction = 0U;
        ok = next32(transaction);
        if (ok) {
            write_u32(transaction);
            write_u8(node.byte_value);
        }
        break;
    }
    }
    if (!ok) {
        return false;
    }
    if (child_index != node.children.size() || field_index != node.field_paths.size() ||
        object_index != node.object_refs.size() || name_index != node.name_refs.size() ||
        code_index != node.code_offsets.size() || scalar32_index != node.scalar32.size() ||
        scalar64_index != node.scalar64.size()) {
        out = fail(BytecodeErrorClass::malformed, "Unconsumed decoded operands");
        return false;
    }
    if (archive_cursor - node.archive_offset != node.archive_size ||
        script_cursor - node.script_offset != node.script_size) {
        out = fail(BytecodeErrorClass::archive_size_mismatch,
                   "Encoded expression width disagrees with decoded widths");
        return false;
    }
    return true;
}

} // namespace

std::vector<std::uint8_t> encode_script(const DecodedScript& script,
                                        const ScriptCodecOptions& options, CodecResult& result) {
    result = CodecResult{};
    BinaryWriter archive(options.byte_swapped);
    BinaryWriter script_buffer(options.byte_swapped);
    archive.reserve(script.archive_bytes);
    script_buffer.reserve(script.script_bytes);
    std::uint32_t archive_cursor = 0U;
    std::uint32_t script_cursor = 0U;
    for (const ExprNode& root : script.roots) {
        if (!write_expr(root, archive, script_buffer, options, archive_cursor, script_cursor,
                        result)) {
            return {};
        }
    }
    if (archive_cursor != script.archive_bytes || script_cursor != script.script_bytes) {
        result = fail(BytecodeErrorClass::archive_size_mismatch,
                      "Encoded widths disagree with decoded totals");
        return {};
    }
    if (script_buffer.size() != script.script_bytes) {
        result = fail(BytecodeErrorClass::script_size_mismatch,
                      "Encoded script-buffer width disagrees with decoded total");
        return {};
    }
    const std::uint64_t span = archive.size();
    const std::uint32_t script_total = static_cast<std::uint32_t>(script_buffer.size());
    if (span > std::numeric_limits<std::uint32_t>::max() ||
        script_total != options.script_bytecode_size) {
        result = fail(BytecodeErrorClass::script_size_mismatch,
                      "Encoded script-buffer size disagrees with ScriptBytecodeSize");
        return {};
    }
    const std::uint32_t serialized_total = static_cast<std::uint32_t>(span);
    if (serialized_total != options.serialized_script_size) {
        // Recompute the archive span when the caller requested regeneration.
        if (!options.recompute_serialized_size) {
            result = fail(BytecodeErrorClass::archive_size_mismatch,
                          "Encoded archive span disagrees with SerializedScriptSize");
            return {};
        }
    }
    result.ok = true;
    result.encoded_serialized_size = serialized_total;
    return archive.take_bytes();
}

std::vector<std::uint8_t> encode_script_block(const DecodedScript& script,
                                              const ScriptCodecOptions& options,
                                              CodecResult& result) {
    std::vector<std::uint8_t> expressions = encode_script(script, options, result);
    if (!result.ok) {
        return {};
    }
    if (expressions.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        result =
            fail(BytecodeErrorClass::archive_size_mismatch, "SerializedScriptSize exceeds int32");
        return {};
    }
    if (options.script_bytecode_size >
        static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        result = fail(BytecodeErrorClass::script_size_mismatch, "ScriptBytecodeSize exceeds int32");
        return {};
    }
    BinaryWriter block(options.byte_swapped);
    block.reserve(8U + expressions.size());
    block.write_i32(static_cast<std::int32_t>(options.script_bytecode_size));
    block.write_i32(0); /* zero placeholder back-patched below */
    const std::uint64_t span_offset = block.size();
    block.write_bytes(expressions);
    const Status patch = block.patch_i32(4U, static_cast<std::int32_t>(expressions.size()));
    if (!patch) {
        result = fail(BytecodeErrorClass::archive_size_mismatch,
                      "Failed to back-patch SerializedScriptSize");
        return {};
    }
    result.encoded_serialized_size = static_cast<std::uint32_t>(block.size() - span_offset);
    return block.take_bytes();
}

} // namespace libuasset::blueprint_kismet

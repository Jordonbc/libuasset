// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset::blueprint_kismet {

/**
 * Expression tokens assigned by Specifications/19-Blueprints/Bytecode.md §4.
 *
 * Values 0x00..0x73 are the assigned tokens; gaps in that range are not
 * reserved operand forms and are rejected as unknown.
 */
enum class ExprToken : std::uint8_t {
    LocalVariable = 0x00,
    InstanceVariable = 0x01,
    DefaultVariable = 0x02,
    Return = 0x04,
    Jump = 0x06,
    JumpIfNot = 0x07,
    Assert = 0x09,
    Nothing = 0x0B,
    NothingInt32 = 0x0C,
    Let = 0x0F,
    BitFieldConst = 0x11,
    ClassContext = 0x12,
    MetaCast = 0x13,
    LetBool = 0x14,
    EndParmValue = 0x15,
    EndFunctionParms = 0x16,
    Self = 0x17,
    Skip = 0x18,
    Context = 0x19,
    Context_FailSilent = 0x1A,
    VirtualFunction = 0x1B,
    FinalFunction = 0x1C,
    IntConst = 0x1D,
    FloatConst = 0x1E,
    StringConst = 0x1F,
    ObjectConst = 0x20,
    NameConst = 0x21,
    RotationConst = 0x22,
    VectorConst = 0x23,
    ByteConst = 0x24,
    IntZero = 0x25,
    IntOne = 0x26,
    True = 0x27,
    False = 0x28,
    TextConst = 0x29,
    NoObject = 0x2A,
    TransformConst = 0x2B,
    IntConstByte = 0x2C,
    NoInterface = 0x2D,
    DynamicCast = 0x2E,
    StructConst = 0x2F,
    EndStructConst = 0x30,
    SetArray = 0x31,
    EndArray = 0x32,
    PropertyConst = 0x33,
    UnicodeStringConst = 0x34,
    Int64Const = 0x35,
    UInt64Const = 0x36,
    DoubleConst = 0x37,
    Cast = 0x38,
    SetSet = 0x39,
    EndSet = 0x3A,
    SetMap = 0x3B,
    EndMap = 0x3C,
    SetConst = 0x3D,
    EndSetConst = 0x3E,
    MapConst = 0x3F,
    EndMapConst = 0x40,
    Vector3fConst = 0x41,
    StructMemberContext = 0x42,
    LetMulticastDelegate = 0x43,
    LetDelegate = 0x44,
    LocalVirtualFunction = 0x45,
    LocalFinalFunction = 0x46,
    LocalOutVariable = 0x48,
    DeprecatedOp4A = 0x4A,
    InstanceDelegate = 0x4B,
    PushExecutionFlow = 0x4C,
    PopExecutionFlow = 0x4D,
    ComputedJump = 0x4E,
    PopExecutionFlowIfNot = 0x4F,
    Breakpoint = 0x50,
    InterfaceContext = 0x51,
    ObjToInterfaceCast = 0x52,
    EndOfScript = 0x53,
    CrossInterfaceCast = 0x54,
    InterfaceToObjCast = 0x55,
    WireTracepoint = 0x5A,
    SkipOffsetConst = 0x5B,
    AddMulticastDelegate = 0x5C,
    ClearMulticastDelegate = 0x5D,
    Tracepoint = 0x5E,
    LetObj = 0x5F,
    LetWeakObjPtr = 0x60,
    BindDelegate = 0x61,
    RemoveMulticastDelegate = 0x62,
    CallMulticastDelegate = 0x63,
    LetValueOnPersistentFrame = 0x64,
    ArrayConst = 0x65,
    EndArrayConst = 0x66,
    SoftObjectConst = 0x67,
    CallMath = 0x68,
    SwitchValue = 0x69,
    InstrumentationEvent = 0x6A,
    ArrayGetByRef = 0x6B,
    ClassSparseDataVariable = 0x6C,
    FieldPathConst = 0x6D,
    AutoRtfmTransact = 0x70,
    AutoRtfmStopTransact = 0x71,
    AutoRtfmAbortIfNot = 0x72,
    AutoRtfmAbort = 0x73,
};

/** EX_Max sentinel; never an emitted expression. */
inline constexpr std::uint8_t GExprMaxSentinel = 0xFFU;
/** Largest assigned token value. */
inline constexpr std::uint8_t GLastAssignedToken = 0x73U;
/** Number of assigned token values 0x00..0x73. */
inline constexpr std::uint32_t GAssignedTokenCount = 101U;

/** Version gates used by the bytecode grammar. */
inline constexpr std::int32_t GLargeWorldCoordinatesUe5 = 1004;
inline constexpr std::int32_t GChangeSetArrayBytecodeUe4 = 302;
inline constexpr std::int32_t GMinScriptVmUe4 = 400;
inline constexpr std::int32_t GMinScriptVmLicensee = 0;

/** Archive width of CodeSkipSizeType in this build (SCRIPT_LIMIT_BYTECODE_TO_64KB is 0). */
inline constexpr std::uint32_t GCodeSkipSizeBytes = 4U;
/** Archive width of an FName reference. */
inline constexpr std::uint32_t GNameRefBytes = 8U;
/** Archive width of an object package index. */
inline constexpr std::uint32_t GPackageIndexBytes = 4U;
/** In-memory size of one FScriptName slot used by InstrumentationEvent. */
inline constexpr std::uint32_t GScriptNameSlotBytes = 8U;
/** EScriptInstrumentation::InlineEvent value. */
inline constexpr std::uint8_t GInstrumentationInlineEvent = 4U;
/** EScriptInstrumentation::SuspendState writer-form value; spec omits the numeric value, pending
 * fixture confirmation. */
inline constexpr std::uint8_t GInstrumentationSuspendState = 5U;
/** Unresolved compiler label placeholder (CodeSkipSizeType all-ones); rejected as a semantic
 * target. */
inline constexpr std::uint32_t GUnresolvedCodeOffset = 0xFFFFFFFFU;

/** Distinguishes the semantic error classes required by the bytecode spec. */
enum class BytecodeErrorClass : std::uint8_t {
    /** No error. */
    none = 0,
    /** Caller-supplied argument is invalid. */
    invalid_argument,
    /** Version/configuration gate does not permit semantic decoding. */
    unsupported,
    /** Truncated or malformed operand, nesting, count or unknown token. */
    malformed,
    /** Expression walk did not reach the declared ScriptBytecodeSize. */
    script_size_mismatch,
    /** Expression walk did not end exactly at SerializedScriptSize. */
    archive_size_mismatch,
    /** A control-flow target is outside the script buffer or not on an expression boundary. */
    boundary_mismatch,
};

/** Semantic options for decoding and encoding one script block. */
struct ScriptCodecOptions {
    /** Package file versions (used for LWC and SetArray gates). */
    PackageFileVersion versions;
    /** Resolved FFieldPath owner gate (FortniteMain >= 33 or Release >= 30). */
    bool owner_gate_override = false;
    /** Package endianness. */
    bool byte_swapped = false;
    /** Script buffer bound (ScriptBytecodeSize). */
    std::uint32_t script_bytecode_size = 0U;
    /** Archived span bound (SerializedScriptSize). */
    std::uint32_t serialized_script_size = 0U;
    /** Parsing limits for nesting, container counts and string lengths. */
    ParseLimits limits{};
    /** Load with a linker from a pre-302 package: SetArray uses the legacy FieldRef form. */
    bool legacy_set_array_field_ref = false;
    /** True when decoding a script-buffer image (InstrumentationEvent inline slot). */
    bool script_buffer_image = false;
    /** Preserve Breakpoint tokens instead of the load-time Tracepoint conversion. */
    bool preserve_breakpoint = true;
    /** Recompute SerializedScriptSize from the actual encoded archive span. */
    bool recompute_serialized_size = false;
};

/** One decoded expression tree node. */
struct ExprNode {
    /** Token byte. */
    ExprToken token = ExprToken::Nothing;
    /** Script-buffer byte offset of the token. */
    std::uint32_t script_offset = 0U;
    /** Archived byte offset of the token. */
    std::uint32_t archive_offset = 0U;
    /** Script-buffer width of the expression including nested children. */
    std::uint32_t script_size = 0U;
    /** Archived width of the expression including nested children. */
    std::uint32_t archive_size = 0U;
    /** FieldRef operand markers: true for FieldRef, false for Expr. */
    std::vector<bool> operand_is_field_ref;
    /** Context relative skip operands (script offset of body start, stored length). */
    std::vector<std::pair<std::uint32_t, std::uint32_t>> context_skips;
    /** Nested expression children in serialized order. */
    std::vector<ExprNode> children;
    /** FieldRef path segments (one per FieldRef operand). */
    std::vector<std::vector<NameRef>> field_paths;
    /** FieldRef owner package indices, parallel to field_paths. */
    std::vector<std::int32_t> field_owners;
    /** Package object indices for ObjRef/ClassRef/FuncRef/StructRef operands. */
    std::vector<std::int32_t> object_refs;
    /** FName references for FName operands. */
    std::vector<NameRef> name_refs;
    /** CodeSkipSizeType operands (absolute except context skip length). */
    std::vector<std::uint32_t> code_offsets;
    /** 32-bit scalar operands (counts, ints, floats, cast kind, switch NumCases). */
    std::vector<std::uint32_t> scalar32;
    /** 64-bit scalar operands (ints, doubles, raw geometry slots). */
    std::vector<std::uint64_t> scalar64;
    /** Raw inline string bytes including NUL terminator(s). */
    std::vector<std::uint8_t> string_bytes;
    /** True when string_bytes is UTF-16 code units. */
    bool string_is_wide = false;
    /** TextConst literal-kind byte. */
    std::uint8_t text_kind = 0U;
    /** Cast kind byte. */
    std::uint8_t cast_kind = 0U;
    /** Assert line number / bitfield value / byte const / int8 stop mode. */
    std::uint8_t byte_value = 0U;
    /** Assert debug mode / instrumentation event-type byte. */
    std::uint8_t second_byte = 0U;
    /** True when an inline FScriptName slot was present in a script-buffer image. */
    bool has_inline_script_name = false;
    /** True when a SuspendState skip placeholder followed in a script-buffer image. */
    bool has_suspend_skip = false;
};

/** Complete decoded script expression stream. */
struct DecodedScript {
    /** Expression roots in serialized order. */
    std::vector<ExprNode> roots;
    /** Script-buffer byte count walked. */
    std::uint32_t script_bytes = 0U;
    /** Archived byte count walked. */
    std::uint32_t archive_bytes = 0U;
    /** Stored SerializedScriptSize from framing. */
    std::uint32_t serialized_script_size = 0U;
};

/** Structured codec result with a distinguished error class. */
struct CodecResult {
    /** True when decoding/validation succeeded. */
    bool ok = false;
    /** Distinguished error class. */
    BytecodeErrorClass error_class = BytecodeErrorClass::none;
    /** Human-readable failure description. */
    std::string message;
    /** Script-buffer byte offset associated with the failure. */
    std::uint32_t script_offset = 0U;
    /** Archived byte offset associated with the failure. */
    std::uint32_t archive_offset = 0U;
    /** Actual encoded archive span after a successful encode. */
    std::uint32_t encoded_serialized_size = 0U;
};

/** Decodes one expression stream under the supplied options. */
DecodedScript decode_script(std::span<const std::uint8_t> archive,
                            const ScriptCodecOptions& options, CodecResult& result);

/** Encodes a decoded expression stream back to archived bytes. */
std::vector<std::uint8_t> encode_script(const DecodedScript& script,
                                        const ScriptCodecOptions& options, CodecResult& result);

/** Encodes the ScriptBytecodeSize + SerializedScriptSize + expression block framing. */
std::vector<std::uint8_t> encode_script_block(const DecodedScript& script,
                                              const ScriptCodecOptions& options,
                                              CodecResult& result);

/** Returns the token name for diagnostics. */
std::string_view token_name(ExprToken token) noexcept;

/** Returns true when the byte value is an assigned token. */
bool is_assigned_token(std::uint8_t token) noexcept;

/** Returns the stable error-class name for diagnostics. */
std::string_view error_class_name(BytecodeErrorClass error_class) noexcept;

/** Returns true when the options select large-world coordinate operands. */
bool uses_lwc(const ScriptCodecOptions& options) noexcept;

/** Returns true when the options serialize FFieldPath owners. */
bool uses_field_path_owner(const ScriptCodecOptions& options) noexcept;

/** Returns true when the options use the legacy SetArray FieldRef form. */
bool uses_legacy_set_array(const ScriptCodecOptions& options) noexcept;

/** Returns true when the options permit script semantic decoding (skip rules §2.3). */
bool script_semantics_enabled(const PackageFileVersion& versions) noexcept;

/** Maps a codec error class to the library ErrorCategory. */
ErrorCategory error_category(BytecodeErrorClass error_class) noexcept;

} // namespace libuasset::blueprint_kismet

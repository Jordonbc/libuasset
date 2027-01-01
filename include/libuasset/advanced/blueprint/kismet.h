// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H
#define LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque decoded UStruct-family bytecode framing snapshot. */
typedef struct uasset_kismet_bytecode uasset_kismet_bytecode;

/** Summary of documented Blueprint/Kismet bytecode framing fields. */
typedef struct uasset_kismet_bytecode_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export table index. */
    uint32_t export_index;
    /** Native object kind (uasset_native_object_kind values). */
    uint32_t native_kind;
    /** Stored ScriptBytecodeSize (bytecode buffer size). */
    uint32_t script_bytecode_size;
    /** Stored SerializedScriptSize (stored bytecode byte count). */
    uint32_t serialized_script_size;
    /** Actual stored bytecode byte count copied from the native decoder. */
    uint64_t stored_bytecode_size;
    /** Nonzero when payload-relative script size/blob offsets were derived and verified. */
    uint8_t bytecode_offset_known;
    /** Export-payload-relative offset of ScriptBytecodeSize when known. */
    uint64_t script_sizes_offset;
    /** Export-payload-relative bytecode blob start when known. */
    uint64_t bytecode_offset;
    /** Export-payload-relative bytecode blob end when known. */
    uint64_t bytecode_end_offset;
    /** Nonzero when a script bytecode section was present. */
    uint8_t has_script_bytecode;
    /** Nonzero when the stored blob length equals SerializedScriptSize. */
    uint8_t serialized_size_matches_blob;
    /** Nonzero when ScriptBytecodeSize equals SerializedScriptSize. */
    uint8_t size_fields_equal;
    /** Nonzero when the archived blob length matches SerializedScriptSize. */
    uint8_t size_fields_consistent;
    /**
     * Nonzero when exact opcode/operand decoding is supported. U-010 is
     * resolved statically in Specifications/19-Blueprints/Bytecode.md, so the
     * 101 assigned tokens, operand encodings and version gates are supported;
     * compiler regeneration from source graphs remains outside this library.
     */
    uint8_t opcode_decode_supported;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_kismet_bytecode_info;

/** Independent framing validation result for one bytecode section. */
typedef struct uasset_kismet_framing_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored ScriptBytecodeSize. */
    uint32_t script_bytecode_size;
    /** Stored SerializedScriptSize. */
    uint32_t serialized_script_size;
    /** Provided stored blob length. */
    uint64_t stored_bytecode_size;
    /** Nonzero when the stored blob length equals SerializedScriptSize. */
    uint8_t serialized_size_matches_blob;
    /** Nonzero when ScriptBytecodeSize equals SerializedScriptSize. */
    uint8_t size_fields_equal;
    /** Nonzero when the archived blob length matches SerializedScriptSize. */
    uint8_t size_fields_consistent;
    /** Reserved padding; zero. */
    uint8_t reserved[1];
} uasset_kismet_framing_validation;

/**
 * Decodes and extracts the framed script bytecode of a UStruct-family export.
 *
 * Uses the public native-object decoder for UStruct/UClass/UFunction and
 * BlueprintGeneratedClass class objects, then validates the two stored int32
 * sizes against the stored blob length. Bytes remain available exactly for
 * preservation/validation; semantic opcode walking is available through
 * uasset_kismet_parse_bytecode and uasset_kismet_validate_bytecode. On failure
 * *out is unchanged.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index of the UStruct-family object.
 * @param out Required output receiving the owned snapshot on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode/validation failure status.
 */
UASSET_API uasset_status uasset_kismet_decode_bytecode(uasset_package* package,
                                                       uint32_t export_index,
                                                       uasset_kismet_bytecode** out,
                                                       uasset_error* error);

/**
 * Copies bytecode framing information.
 *
 * The library sets struct_size on the filled record.
 *
 * @param bytecode Non-NULL snapshot handle.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_kismet_bytecode_get_info(const uasset_kismet_bytecode* bytecode,
                                                         uasset_kismet_bytecode_info* out,
                                                         uasset_error* error);

/**
 * Borrows exact stored bytecode bytes until the snapshot is released.
 *
 * @param bytecode Non-NULL snapshot handle.
 * @param out_data Required output receiving the borrowed byte pointer.
 * @param out_size Required output receiving the byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_kismet_bytecode_get_bytes(const uasset_kismet_bytecode* bytecode,
                                                          const uint8_t** out_data,
                                                          size_t* out_size, uasset_error* error);

/**
 * Validates bytecode size fields against an independently supplied blob.
 *
 * A consistent framing has non-negative sizes (represented as uint32) and a
 * SerializedScriptSize equal to size. ScriptBytecodeSize and
 * SerializedScriptSize are independent script-buffer and archived-span bounds;
 * either may be larger. On inconsistency out still receives the computed flags
 * and sizes.
 *
 * @param data Input byte pointer; may be NULL only when size is zero.
 * @param size Supplied stored blob byte count.
 * @param script_bytecode_size Stored ScriptBytecodeSize value.
 * @param serialized_script_size Stored SerializedScriptSize value.
 * @param out Non-NULL destination receiving the validation result.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null arguments, or
 *         UASSET_ERROR_MALFORMED_PROPERTY when the framing is inconsistent.
 */
UASSET_API uasset_status uasset_kismet_validate_bytecode_framing(
    const uint8_t* data, size_t size, uint32_t script_bytecode_size,
    uint32_t serialized_script_size, uasset_kismet_framing_validation* out, uasset_error* error);

/**
 * Releases a Kismet bytecode snapshot.
 *
 * @param bytecode Snapshot to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_kismet_bytecode_release(uasset_kismet_bytecode* bytecode);

/** Distinguished semantic validation failure classes for Kismet bytecode. */
typedef enum uasset_kismet_error_class {
    /** No error. */
    UASSET_KISMET_ERROR_NONE = 0,
    /** Caller argument is invalid. */
    UASSET_KISMET_ERROR_INVALID_ARGUMENT = 1,
    /** Version or script policy gate prevents semantic decoding. */
    UASSET_KISMET_ERROR_UNSUPPORTED = 2,
    /** Truncated, unknown token, invalid operand or malformed count. */
    UASSET_KISMET_ERROR_MALFORMED = 3,
    /** Expression walk does not end at ScriptBytecodeSize. */
    UASSET_KISMET_ERROR_SCRIPT_SIZE_MISMATCH = 4,
    /** Expression walk does not end at SerializedScriptSize. */
    UASSET_KISMET_ERROR_ARCHIVE_SIZE_MISMATCH = 5,
    /** Control-flow target is outside the buffer or not an expression boundary. */
    UASSET_KISMET_ERROR_BOUNDARY_MISMATCH = 6
} uasset_kismet_error_class;

/** Script load policy representing §2.3 skip and deferred-load modes. */
typedef enum uasset_kismet_load_mode {
    /** Decode and validate the expression stream. */
    UASSET_KISMET_LOAD_DECODE = 0,
    /** Skip the stored body without semantic decoding (editor policy/reinstancing). */
    UASSET_KISMET_LOAD_SKIP = 1,
    /** Defer semantic decoding of the stored body until dependencies resolve. */
    UASSET_KISMET_LOAD_DEFER = 2
} uasset_kismet_load_mode;

/**
 * Version and operand options for Kismet bytecode semantic decoding/encoding.
 *
 * Initialize with zeroes and set struct_size to sizeof(this). Zero versions
 * are taken from the supplied package when decoding a package export; with no
 * package they default to current UE 5.9 versions. field_path_owner_serialized
 * selects the FFieldPath owner gate: 0 uses the package custom versions (for
 * standalone scripts without a package, owners are not serialized), 1 forces
 * owners on, and 2 forces owners off.
 */
typedef struct uasset_kismet_codec_options {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Nonzero for byte-swapped (big-endian) multi-byte fields. */
    uint8_t byte_swapped;
    /** Nonzero for legacy pre-302 linker SetArray FieldRef form. */
    uint8_t legacy_set_array_field_ref;
    /** Nonzero to parse/encode a script-buffer image with InstrumentationEvent slots. */
    uint8_t script_buffer_image;
    /** Nonzero to preserve Breakpoint tokens; zero converts them to Tracepoint on encode. */
    uint8_t preserve_breakpoint;
    /** Nonzero to recompute SerializedScriptSize from the encoded archive span. */
    uint8_t recompute_serialized_size;
    /** uasset_kismet_load_mode value. */
    uint32_t load_mode;
    /** Stored FileVersionUE4 value. */
    int32_t file_version_ue4;
    /** Stored FileVersionUE5 value. */
    int32_t file_version_ue5;
    /** Stored licensee version value. */
    int32_t file_version_licensee;
    /** FFieldPath owner gate: 0 package-derived/auto, 1 forced on, 2 forced off. */
    uint8_t field_path_owner_serialized;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
} uasset_kismet_codec_options;

/** Result of validating one Kismet script expression stream. */
typedef struct uasset_kismet_script_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_kismet_error_class of the first failure. */
    uint32_t error_class;
    /** Stored ScriptBytecodeSize from options. */
    uint32_t script_bytecode_size;
    /** Stored SerializedScriptSize from options. */
    uint32_t serialized_script_size;
    /** Script-buffer byte count reached by the expression walk. */
    uint32_t script_bytes_walked;
    /** Archived byte count reached by the expression walk. */
    uint32_t archive_bytes_walked;
    /** Number of expression roots walked. */
    uint32_t root_count;
    /** Script-buffer offset of the first failure. */
    uint32_t error_script_offset;
    /** Archived offset of the first failure. */
    uint32_t error_archive_offset;
    /** Nonzero when the expression stream validated successfully. */
    uint8_t valid;
    /** Nonzero when the body was not semantically decoded (skip/defer or version gate). */
    uint8_t skipped;
    /** Nonzero when the body was deferred under load policy. */
    uint8_t deferred;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_kismet_script_validation;

/** One decoded instruction (expression node) in pre-order. */
typedef struct uasset_kismet_instruction_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** EExprToken byte value (0x00..0x73). */
    uint8_t token;
    /** Tree depth (0 for roots). */
    uint8_t depth;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Script-buffer byte offset of the token. */
    uint32_t script_offset;
    /** Archived byte offset of the token. */
    uint32_t archive_offset;
    /** Script-buffer width of the expression including nested expressions. */
    uint32_t script_size;
    /** Archived width of the expression including nested expressions. */
    uint32_t archive_size;
    /** Number of nested expression children. */
    uint32_t child_count;
    /** Number of addressable operands for this instruction. */
    uint32_t operand_count;
    /** Number of FieldRef operands. */
    uint32_t field_ref_count;
    /** Number of FName operands. */
    uint32_t name_ref_count;
    /** Number of object/class/function/struct package index operands. */
    uint32_t object_ref_count;
    /** Number of code offset operands. */
    uint32_t code_offset_count;
    /** TextConst literal-kind byte. */
    uint8_t text_kind;
    /** Cast kind byte. */
    uint8_t cast_kind;
    /** Byte operand (assert debug mode, byte constant, bit value, stop mode). */
    uint8_t byte_value;
    /** Second byte operand (assert line low byte or instrumentation event type). */
    uint8_t second_byte;
    /** Reserved padding; zero. */
    uint8_t reserved2[4];
} uasset_kismet_instruction_info;

/** Operand kinds addressable through uasset_kismet_script_get_operand. */
typedef enum uasset_kismet_operand_kind {
    /** FieldRef FFieldPath (segments plus owner package index). */
    UASSET_KISMET_OPERAND_FIELD_PATH = 1,
    /** Archive FName reference (index/number). */
    UASSET_KISMET_OPERAND_NAME_REF = 2,
    /** Signed int32 package object reference. */
    UASSET_KISMET_OPERAND_OBJECT_REF = 3,
    /** CodeSkipSizeType offset (absolute, or relative length for context tokens). */
    UASSET_KISMET_OPERAND_CODE_OFFSET = 4,
    /** 32-bit scalar (count, integer, float bits, NumCases, transaction id). */
    UASSET_KISMET_OPERAND_SCALAR32 = 5,
    /** 64-bit scalar (integer, double bits, raw geometry component). */
    UASSET_KISMET_OPERAND_SCALAR64 = 6,
    /** Inline NUL-terminated StringConst/UnicodeStringConst bytes. */
    UASSET_KISMET_OPERAND_STRING_BYTES = 7
} uasset_kismet_operand_kind;

/** One operand of a decoded instruction. */
typedef struct uasset_kismet_operand_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_kismet_operand_kind value. */
    uint32_t kind;
    /** Operand index within the instruction. */
    uint32_t index;
    /** Scalar value, bit pattern or code offset. */
    uint64_t value;
    /** FName index for NAME_REF; -1 for other kinds. */
    int32_t name_index;
    /** FName number for NAME_REF; -1 for other kinds. */
    int32_t name_number;
    /** Owner package index for FIELD_PATH; raw index for OBJECT_REF; 0 otherwise. */
    int32_t package_index;
    /** Number of FName segments for FIELD_PATH or bytes for STRING_BYTES. */
    uint32_t count;
    /** Nonzero for the relative context skip length. */
    uint8_t is_relative;
    /** Nonzero when STRING_BYTES uses uint16 code units. */
    uint8_t is_wide;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_kismet_operand_info;

/** Opaque owned decoded Kismet expression script. */
typedef struct uasset_kismet_script uasset_kismet_script;

/**
 * Decodes one framed script block:
 * int32 ScriptBytecodeSize + int32 SerializedScriptSize + expression bytes.
 *
 * The expression walk must consume both ScriptBytecodeSize and
 * SerializedScriptSize exactly. On failure *out is unchanged and the failure
 * class is reported through error.
 *
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param options Optional codec options; NULL uses the decoded defaults.
 * @param out Required output receiving the owned script on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode/validation failure status.
 */
UASSET_API uasset_status uasset_kismet_decode_script(const uint8_t* data, size_t size,
                                                     const uasset_kismet_codec_options* options,
                                                     uasset_kismet_script** out,
                                                     uasset_error* error);

/**
 * Validates one framed script block plus options.
 *
 * On failure out still receives the computed flags, walk positions and
 * distinguished error_class.
 *
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param options Optional codec options; NULL uses the decoded defaults.
 * @param out Non-NULL destination receiving the validation result.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured validation failure status.
 */
UASSET_API uasset_status uasset_kismet_validate_script(const uint8_t* data, size_t size,
                                                       const uasset_kismet_codec_options* options,
                                                       uasset_kismet_script_validation* out,
                                                       uasset_error* error);

/**
 * Decodes and validates the script expression stream of one package export.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index of the UStruct-family object.
 * @param options Optional codec options; zero versions are taken from package.
 * @param out Required output receiving the owned script on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode/validation failure status.
 */
UASSET_API uasset_status uasset_kismet_parse_bytecode(uasset_package* package,
                                                      uint32_t export_index,
                                                      const uasset_kismet_codec_options* options,
                                                      uasset_kismet_script** out,
                                                      uasset_error* error);

/**
 * Validates the script expression stream of one package export.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index of the UStruct-family object.
 * @param options Optional codec options; zero versions are taken from package.
 * @param out Non-NULL destination receiving the validation result.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured validation failure status.
 */
UASSET_API uasset_status uasset_kismet_validate_bytecode(uasset_package* package,
                                                         uint32_t export_index,
                                                         const uasset_kismet_codec_options* options,
                                                         uasset_kismet_script_validation* out,
                                                         uasset_error* error);

/**
 * Returns the number of instructions in pre-order.
 *
 * @param script Script handle; NULL returns 0.
 * @return Instruction count, or 0 for NULL.
 */
UASSET_API uint32_t uasset_kismet_script_instruction_count(const uasset_kismet_script* script);

/**
 * Copies one instruction in pre-order.
 *
 * The library sets struct_size on the filled record.
 *
 * @param script Non-NULL script handle.
 * @param index Zero-based pre-order instruction index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_kismet_script_get_instruction(const uasset_kismet_script* script,
                                                              uint32_t index,
                                                              uasset_kismet_instruction_info* out,
                                                              uasset_error* error);

/**
 * Copies one operand of one instruction.
 *
 * The library sets struct_size on the filled record.
 *
 * @param script Non-NULL script handle.
 * @param instruction_index Zero-based instruction index.
 * @param operand_index Zero-based operand index within the instruction.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_kismet_script_get_operand(const uasset_kismet_script* script,
                                                          uint32_t instruction_index,
                                                          uint32_t operand_index,
                                                          uasset_kismet_operand_info* out,
                                                          uasset_error* error);

/**
 * Copies one FName segment of a FIELD_PATH operand.
 *
 * @param script Non-NULL script handle.
 * @param instruction_index Zero-based instruction index.
 * @param operand_index Zero-based operand index within the instruction.
 * @param segment_index Zero-based FName segment index within the operand.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_kismet_script_get_operand_segment(
    const uasset_kismet_script* script, uint32_t instruction_index, uint32_t operand_index,
    uint32_t segment_index, uasset_name_ref* out, uasset_error* error);

/**
 * Encodes a decoded script back to its framed block:
 * int32 ScriptBytecodeSize + int32 SerializedScriptSize + expression bytes.
 *
 * The SerializedScriptSize placeholder is back-patched with the actual archive
 * span after encoding. When options is NULL the original decoded options are
 * used; otherwise framing sizes from the decoded script are preserved and
 * recompute_serialized_size controls span recomputation. Outputs remain
 * unchanged on failure.
 *
 * @param script Non-NULL decoded script handle.
 * @param options Optional codec options; NULL keeps the decoded options.
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_kismet_encode_script(const uasset_kismet_script* script,
                                                     const uasset_kismet_codec_options* options,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error);

/**
 * Releases a decoded Kismet script.
 *
 * @param script Script to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_kismet_script_release(uasset_kismet_script* script);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H */

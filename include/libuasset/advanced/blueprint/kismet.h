// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H
#define LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H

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
    /** Nonzero when ScriptBytecodeSize >= SerializedScriptSize. */
    uint8_t size_fields_consistent;
    /**
     * Nonzero when exact opcode/operand decoding is supported. Always zero:
     * U-010 opcode stream semantics and compiler regeneration are open, so
     * bytes are preserved and extracted without interpretation.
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
    /** Nonzero when ScriptBytecodeSize >= SerializedScriptSize. */
    uint8_t size_fields_consistent;
    /** Reserved padding; zero. */
    uint8_t reserved[1];
} uasset_kismet_framing_validation;

/**
 * Decodes and extracts the framed script bytecode of a UStruct-family export.
 *
 * Uses the public native-object decoder for UStruct/UClass/UFunction and
 * BlueprintGeneratedClass class objects, then validates the two stored int32
 * sizes against the stored blob length. It does not decode opcode semantics:
 * U-010 is open, so opcode_decode_supported is always zero and bytes remain
 * available exactly for preservation/validation. On failure *out is unchanged.
 */
UASSET_API uasset_status uasset_kismet_decode_bytecode(uasset_package* package,
                                                       uint32_t export_index,
                                                       uasset_kismet_bytecode** out,
                                                       uasset_error* error);

/** Copies bytecode framing information. */
UASSET_API uasset_status uasset_kismet_bytecode_get_info(const uasset_kismet_bytecode* bytecode,
                                                         uasset_kismet_bytecode_info* out,
                                                         uasset_error* error);

/** Borrows exact stored bytecode bytes until the snapshot is released. */
UASSET_API uasset_status uasset_kismet_bytecode_get_bytes(const uasset_kismet_bytecode* bytecode,
                                                          const uint8_t** out_data,
                                                          size_t* out_size, uasset_error* error);

/**
 * Validates bytecode size fields against an independently supplied blob.
 *
 * A consistent framing has non-negative sizes (represented as uint32), a
 * SerializedScriptSize equal to size, and ScriptBytecodeSize greater than or
 * equal to SerializedScriptSize (the buffer may be larger than the serialized
 * content). Returns UASSET_ERROR_MALFORMED_PROPERTY when inconsistent; on that
 * failure out still receives the computed flags and sizes.
 */
UASSET_API uasset_status uasset_kismet_validate_bytecode_framing(
    const uint8_t* data, size_t size, uint32_t script_bytecode_size,
    uint32_t serialized_script_size, uasset_kismet_framing_validation* out, uasset_error* error);

/** Releases a Kismet bytecode snapshot. NULL is accepted. */
UASSET_API void uasset_kismet_bytecode_release(uasset_kismet_bytecode* bytecode);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_KISMET_H */

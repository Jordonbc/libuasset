// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_PLUGIN_ASSETS_H
#define LIBUASSET_ADVANCED_ASSETS_PLUGIN_ASSETS_H

#include <libuasset/libuasset.h>

/*
 * Structures with a `uint32_t struct_size` field are extensible records:
 * initialize them with struct_size = sizeof(struct), or 0 where the function
 * documents defaults; the library sets struct_size on structures it fills.
 * Structures without struct_size are fixed ABI layout and are not extensible.
 */

#ifdef __cplusplus
extern "C" {
#endif

/** Capability kind of a plugin asset class or struct serializer (21.3). */
typedef enum uasset_plugin_asset_capability {
    /** Class identity is not in the plugin serializer table. */
    UASSET_PLUGIN_CAPABILITY_UNKNOWN = 0,
    /** Custom native payload serializer; see has_payload_layout for a typed codec. */
    UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD = 1,
    /** Struct with statically specified record fields; see has_payload_layout for a typed codec. */
    UASSET_PLUGIN_CAPABILITY_STRUCTURED = 2,
    /** Migration, fixup, version-stamp or registry-only serializer. */
    UASSET_PLUGIN_CAPABILITY_MIGRATION_ONLY = 3,
    /** Serializer writes no payload bytes of its own. */
    UASSET_PLUGIN_CAPABILITY_NO_PAYLOAD = 4,
    /** Payload or fixup is externally or historically blocked. */
    UASSET_PLUGIN_CAPABILITY_EXTERNAL_BLOCKED = 5
} uasset_plugin_asset_capability;

/** Version-gate context for one decode/encode/validate request. */
typedef struct uasset_plugin_asset_context {
    /** Size of this structure in bytes; 0 is accepted as defaults. */
    uint32_t struct_size;
    /** Nonzero selects byte-swapped multi-byte fields. */
    uint8_t swapped;
    /** Nonzero requests the cooking/save variant where the contract branches on it. */
    uint8_t cooking;
    /** Nonzero selects the family's legacy, filtered or editor alternate branch. */
    uint8_t legacy;
    /** Reserved padding; zero. */
    uint8_t reserved[5];
    /** Optional custom-version value for the family gate (max 2 gates). */
    int32_t gate_version[2];
    /** Nonzero when the matching gate_version entry is meaningful. */
    uint8_t has_gate_version[2];
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
} uasset_plugin_asset_context;

/** Classification of one plugin asset class or struct identity. */
typedef struct uasset_plugin_asset_class_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_plugin_asset_capability value. */
    uint32_t capability;
    /** Nonzero when the class is a struct serializer rather than a U/A object. */
    uint8_t is_struct;
    /** Nonzero when the class calls Super::Serialize before its own payload. */
    uint8_t calls_super;
    /** Nonzero when the class stamps at least one custom version. */
    uint8_t stamps_custom_version;
    /** Nonzero when a typed payload codec is available for this identity. */
    uint8_t has_payload_layout;
    /** Nonzero when the typed wrapper coverage applies in Part A. */
    uint8_t is_part_a;
    /** Nonzero when codec bitstream/GPU/audio/video data stays opaque. */
    uint8_t has_opaque_data;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Number of statically specified family gate versions, up to 2. */
    uint32_t gate_count;
} uasset_plugin_asset_class_info;

/** Opaque decoded plugin payload handle. */
typedef struct uasset_plugin_asset_payload uasset_plugin_asset_payload;

/** Bounds and disposition of the bytes following the decoded payload. */
typedef struct uasset_plugin_asset_tail_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Offset relative to the input start where the tail begins. */
    uint64_t offset;
    /** Tail byte length. */
    uint64_t size;
    /** Nonzero when the tail is a required opaque block the caller must preserve. */
    uint8_t opaque_required;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_plugin_asset_tail_info;

/** Stateless inspection summary for one plugin identity and payload. */
typedef struct uasset_plugin_asset_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_plugin_asset_capability value for the identity. */
    uint32_t capability;
    /** Number of statically decoded fields (0 without a typed codec). */
    uint32_t field_count;
    /** Nonzero when a typed payload codec decoded the supplied bytes. */
    uint8_t has_typed_payload;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_plugin_asset_inspection;

/**
 * Classifies and, when a typed codec exists, decodes one payload read-only.
 *
 * Classes without a typed codec still succeed with has_typed_payload clear;
 * trailing bytes are then reported as the whole input tail. Malformed typed
 * payloads fail. Outputs are unchanged on failure.
 *
 * @param class_path Canonical dotted or bare plugin asset class path.
 * @param context Optional branch/gate context; NULL selects defaults.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives the inspection summary.
 * @param out_tail Optional receives trailing byte bounds.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_asset_inspect(const char* class_path,
                                                     const uasset_plugin_asset_context* context,
                                                     const uint8_t* data, size_t size,
                                                     uasset_plugin_asset_inspection* out,
                                                     uasset_plugin_asset_tail_info* out_tail,
                                                     uasset_error* error);

/**
 * Classifies a plugin asset class or struct path.
 *
 * Accepts the canonical dotted path (for example
 * `/Script/Paper2D.PaperSprite`) or the bare class name (`PaperSprite`).
 * Unknown identities succeed with capability UASSET_PLUGIN_CAPABILITY_UNKNOWN
 * and has_payload_layout zero. capability describes the class contract;
 * has_payload_layout reports whether an executable typed codec exists. No
 * allocation is performed.
 *
 * @param class_path Canonical dotted or bare plugin asset class path.
 * @param out Receives the classification summary.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_plugin_asset_classify(const char* class_path,
                                                      uasset_plugin_asset_class_info* out,
                                                      uasset_error* error);

/**
 * Decodes one statically specified Part A plugin payload.
 *
 * The context selects direction-independent branch variants; out_tail receives
 * the exact bounds of unconsumed trailing bytes (required opaque tails are
 * reported with opaque_required nonzero). Bytes after the decoded fields are
 * never interpreted and round-trip unchanged. On success release the handle
 * with uasset_plugin_asset_payload_release. Outputs are unchanged on failure.
 *
 * @param class_path Canonical dotted or bare plugin asset class path.
 * @param context Optional branch/gate context; NULL selects defaults.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_payload Receives the newly owned decoded payload handle.
 * @param out_tail Optional receives trailing byte bounds.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported/allocation error.
 */
UASSET_API uasset_status uasset_plugin_asset_decode(const char* class_path,
                                                    const uasset_plugin_asset_context* context,
                                                    const uint8_t* data, size_t size,
                                                    uasset_plugin_asset_payload** out_payload,
                                                    uasset_plugin_asset_tail_info* out_tail,
                                                    uasset_error* error);

/**
 * Encodes one statically specified Part A plugin payload.
 *
 * Caller-supplied opaque tail bytes are appended verbatim after the encoded
 * fields. On success out_data owns malloc-compatible storage released with
 * uasset_buffer_release. Outputs are unchanged on failure.
 *
 * @param class_path Canonical dotted or bare plugin asset class path.
 * @param context Optional branch/gate context; NULL selects defaults.
 * @param payload Decoded payload handle supplying field values.
 * @param opaque_tail Opaque trailing bytes; may be NULL when size is zero.
 * @param opaque_tail_size Opaque trailing byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/unsupported/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_asset_encode(const char* class_path,
                                                    const uasset_plugin_asset_context* context,
                                                    const uasset_plugin_asset_payload* payload,
                                                    const uint8_t* opaque_tail,
                                                    size_t opaque_tail_size, uint8_t** out_data,
                                                    size_t* out_size, uasset_error* error);

/**
 * Re-decodes and validates a payload against the class contract.
 *
 * Fails with UASSET_ERROR_UNSUPPORTED_OPERATION when the class has no typed
 * payload contract or a codec-blocked field is requested.
 *
 * @param class_path Canonical dotted or bare plugin asset class path.
 * @param context Optional branch/gate context; NULL selects defaults.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_tail Optional receives trailing byte bounds.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_asset_validate(const char* class_path,
                                                      const uasset_plugin_asset_context* context,
                                                      const uint8_t* data, size_t size,
                                                      uasset_plugin_asset_tail_info* out_tail,
                                                      uasset_error* error);

/**
 * Releases a decoded payload handle.
 *
 * @param payload Handle to release; NULL is accepted.
 */
UASSET_API void uasset_plugin_asset_payload_release(uasset_plugin_asset_payload* payload);

/**
 * Copies the canonical class path of a decoded payload into out_path.
 *
 * @param payload Decoded payload handle.
 * @param out_path Caller buffer receiving the NUL-terminated class path.
 * @param out_path_size Caller buffer capacity in bytes.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_plugin_asset_payload_get_class_path(
    const uasset_plugin_asset_payload* payload, char* out_path, size_t out_path_size,
    uasset_error* error);

/** Typed scalar field kind exposed by a decoded payload. */
typedef enum uasset_plugin_asset_field_kind {
    UASSET_PLUGIN_FIELD_INTEGER = 0,
    UASSET_PLUGIN_FIELD_REAL = 1,
    UASSET_PLUGIN_FIELD_TEXT = 2,
    UASSET_PLUGIN_FIELD_BOOLEAN = 3
} uasset_plugin_asset_field_kind;

/** One decoded field: name, kind and value in caller storage. */
typedef struct uasset_plugin_asset_field_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_plugin_asset_field_kind value. */
    uint32_t kind;
    /** Integer/boolean value when kind is integer or boolean. */
    int64_t integer;
    /** Real value when kind is real. */
    double real;
    /** Field name, NUL-terminated and truncated when needed. */
    char name[64];
    /** Text field value, NUL-terminated and truncated when needed. */
    char text[256];
} uasset_plugin_asset_field_info;

/**
 * Returns the decoded field count of a payload.
 *
 * @param payload Payload handle; NULL returns 0.
 * @return Decoded field count, or 0 for NULL.
 */
UASSET_API uint32_t
uasset_plugin_asset_payload_field_count(const uasset_plugin_asset_payload* payload);

/**
 * Copies one decoded field in contract order. Out is unchanged on error.
 *
 * @param payload Decoded payload handle.
 * @param index Zero-based field index.
 * @param out Receives the copied field metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status
uasset_plugin_asset_payload_get_field(const uasset_plugin_asset_payload* payload, uint32_t index,
                                      uasset_plugin_asset_field_info* out, uasset_error* error);

/**
 * Replaces one decoded field before encoding.
 *
 * The field name must exist in the decoded payload; kind selects integer (or
 * boolean) versus text. Re-encoding validates the mutated field set.
 *
 * @param payload Decoded payload handle to mutate.
 * @param name Existing field name.
 * @param value New integer value.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT when the field is absent.
 */
UASSET_API uasset_status uasset_plugin_asset_payload_set_integer_field(
    uasset_plugin_asset_payload* payload, const char* name, int64_t value, uasset_error* error);

/**
 * Replaces one decoded text field before encoding. NULL value clears text.
 *
 * @param payload Decoded payload handle to mutate.
 * @param name Existing field name.
 * @param value New UTF-8 text value; NULL clears the text.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT when the field is absent.
 */
UASSET_API uasset_status uasset_plugin_asset_payload_set_text_field(
    uasset_plugin_asset_payload* payload, const char* name, const char* value, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif

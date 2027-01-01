// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_NATIVE_STRUCTS_H
#define LIBUASSET_ADVANCED_PROPERTY_NATIVE_STRUCTS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 13.3/13.4 native struct payload contracts with fully specified wire grammars. */
typedef enum uasset_native_struct_kind {
    /** Not a native struct value. */
    UASSET_NATIVE_STRUCT_NONE = 0,
    /** FInstancedStruct. */
    UASSET_NATIVE_STRUCT_INSTANCED_STRUCT = 1,
    /** FInstancedStructContainer. */
    UASSET_NATIVE_STRUCT_INSTANCED_STRUCT_CONTAINER = 2,
    /** FPerPlatformInt. */
    UASSET_NATIVE_STRUCT_PER_PLATFORM_INT = 3,
    /** FPerPlatformFloat. */
    UASSET_NATIVE_STRUCT_PER_PLATFORM_FLOAT = 4,
    /** FPerPlatformBool. */
    UASSET_NATIVE_STRUCT_PER_PLATFORM_BOOL = 5,
    /** FPerQualityLevelInt. */
    UASSET_NATIVE_STRUCT_PER_QUALITY_LEVEL_INT = 6,
    /** FPerQualityLevelFloat. */
    UASSET_NATIVE_STRUCT_PER_QUALITY_LEVEL_FLOAT = 7,
    /** FCompressedRichCurve. */
    UASSET_NATIVE_STRUCT_COMPRESSED_RICH_CURVE = 8,
    /** FNavAgentSelector. */
    UASSET_NATIVE_STRUCT_NAV_AGENT_SELECTOR = 9,
    /** FDataflowImage. */
    UASSET_NATIVE_STRUCT_DATAFLOW_IMAGE = 10,
    /** FExpressionInput. */
    UASSET_NATIVE_STRUCT_EXPRESSION_INPUT = 11,
    /** FColorMaterialInput. */
    UASSET_NATIVE_STRUCT_COLOR_MATERIAL_INPUT = 12,
    /** FScalarMaterialInput. */
    UASSET_NATIVE_STRUCT_SCALAR_MATERIAL_INPUT = 13,
    /** FShadingModelMaterialInput. */
    UASSET_NATIVE_STRUCT_SHADING_MODEL_MATERIAL_INPUT = 14,
    /** FSubstrateMaterialInput. */
    UASSET_NATIVE_STRUCT_SUBSTRATE_MATERIAL_INPUT = 15,
    /** FVectorMaterialInput. */
    UASSET_NATIVE_STRUCT_VECTOR_MATERIAL_INPUT = 16,
    /** FVector2MaterialInput. */
    UASSET_NATIVE_STRUCT_VECTOR2_MATERIAL_INPUT = 17,
    /** FMaterialAttributesInput. */
    UASSET_NATIVE_STRUCT_MATERIAL_ATTRIBUTES_INPUT = 18,
    /** FFontData. */
    UASSET_NATIVE_STRUCT_FONT_DATA = 19,
    /** FMovieSceneSegmentIdentifier. */
    UASSET_NATIVE_STRUCT_MOVIE_SCENE_SEGMENT_IDENTIFIER = 20,
    /** FMovieSceneSequenceID. */
    UASSET_NATIVE_STRUCT_MOVIE_SCENE_SEQUENCE_ID = 21,
    /** FMovieSceneNumericVariant. */
    UASSET_NATIVE_STRUCT_MOVIE_SCENE_NUMERIC_VARIANT = 22,
    /* 13.4 plugin native serializer contracts with specified wire grammars. */
    /** FPCGDataPtrWrapper. */
    UASSET_NATIVE_STRUCT_PCG_DATA_PTR_WRAPPER = 23,
    /** FPCGSourceDataContainer. */
    UASSET_NATIVE_STRUCT_PCG_SOURCE_DATA_CONTAINER = 24,
    /** FActorSnapshotHash. */
    UASSET_NATIVE_STRUCT_ACTOR_SNAPSHOT_HASH = 25,
    /** FToolsetJsonSchemaProperty. */
    UASSET_NATIVE_STRUCT_TOOLSET_JSON_SCHEMA_PROPERTY = 26,
    /** FScribbleNode. */
    UASSET_NATIVE_STRUCT_SCRIBBLE_NODE = 27,
    /** FUAFNodeId. */
    UASSET_NATIVE_STRUCT_UAF_NODE_ID = 28,
    /** FUAF_LatentPropertyMetadata. */
    UASSET_NATIVE_STRUCT_UAF_LATENT_PROPERTY_METADATA = 29,
    /** FUAF_LatentPropertyHandle. */
    UASSET_NATIVE_STRUCT_UAF_LATENT_PROPERTY_HANDLE = 30,
    /** FUAF_AnimNextTraitHandle. */
    UASSET_NATIVE_STRUCT_UAF_ANIM_NEXT_TRAIT_HANDLE = 31,
    /** FNiagaraVariableCommonReference. */
    UASSET_NATIVE_STRUCT_NIAGARA_VARIABLE_COMMON_REFERENCE = 32,
    /** FDMXOptionalBool. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_BOOL = 33,
    /** FDMXOptionalInt32. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_INT32 = 34,
    /** FDMXOptionalFloat. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_FLOAT = 35,
    /** FDMXOptionalGuid. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_GUID = 36,
    /** FDMXOptionalVector2D. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_VECTOR2D = 37,
    /** FDMXOptionalString. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_STRING = 38,
    /** FDMXMVRFixtureGobo. */
    UASSET_NATIVE_STRUCT_DMX_MVR_FIXTURE_GOBO = 39,
    /** FDMXOptionalMVRFixtureGobo. */
    UASSET_NATIVE_STRUCT_DMX_OPTIONAL_MVR_FIXTURE_GOBO = 40,
    /** FDataCacheDuplicatedObjectData. */
    UASSET_NATIVE_STRUCT_DATA_CACHE_DUPLICATED_OBJECT_DATA = 41,
    /** FOverriddenPropertyNode. */
    UASSET_NATIVE_STRUCT_OVERRIDDEN_PROPERTY_NODE = 42,
    /** FInstancedPropertyBag. */
    UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG = 43,
    /** FStateTreeTasksCompletionStatus. */
    UASSET_NATIVE_STRUCT_STATE_TREE_TASKS_COMPLETION_STATUS = 44,
    /** FFieldPath. */
    UASSET_NATIVE_STRUCT_FIELD_PATH = 45,
    /** FPerPlatformFrameRate. */
    UASSET_NATIVE_STRUCT_PER_PLATFORM_FRAME_RATE = 46,
    /** FSoftObjectPath. */
    UASSET_NATIVE_STRUCT_SOFT_OBJECT_PATH = 47,
    /** FSoftClassPath. */
    UASSET_NATIVE_STRUCT_SOFT_CLASS_PATH = 48
} uasset_native_struct_kind;

/** Static CppStructOps serializer selection category (13.3 §1.1 / 13.4 §1). */
typedef enum uasset_native_struct_form {
    /** No special form; not a supported native struct. */
    UASSET_NATIVE_STRUCT_FORM_NONE = 0,
    /** Structured-serializer form. */
    UASSET_NATIVE_STRUCT_FORM_STRUCTURED_SERIALIZER = 1,
    /** Archive-serializer form. */
    UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER = 2,
    /** Archive serializer that writes zero bytes / returns false; tagged path. */
    UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH = 3,
    /** Trait-only or post-serialize-only struct; ordinary tagged/binary path. */
    UASSET_NATIVE_STRUCT_FORM_TAGGED_ONLY = 4
} uasset_native_struct_form;

/** Static serializer selection facts for exact stock struct short names. */
typedef struct uasset_native_struct_selection_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_native_struct_kind value. */
    uint32_t kind;
    /** uasset_native_struct_form value. */
    uint32_t form;
    /** Nonzero when the struct has a post-serialize step. */
    uint8_t has_post_serialize;
    /** Nonzero when this library has a wire codec for the struct. */
    uint8_t has_wire_codec;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_native_struct_selection_info;

/** Archive flags controlling optional size words and legacy branches. */
enum {
    UASSET_NATIVE_STRUCT_FLAG_COUNTING_OR_REF_COLLECTOR = 1U << 0,
    UASSET_NATIVE_STRUCT_FLAG_NON_SEEKABLE = 1U << 1,
    UASSET_NATIVE_STRUCT_FLAG_LEGACY_COLOR_MATERIAL_INPUT = 1U << 2,
    /** Select the inline-buffer two-mask form for StateTreeTasksCompletionStatus. */
    UASSET_NATIVE_STRUCT_FLAG_STATE_TREE_TASKS_INLINE = 1U << 3,
    /** Caller has resolved the FieldPath owner version gate and expects the
     * trailing Owner package index word. */
    UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER = 1U << 4,
    /** Material input path is below CoreObjectVersion MaterialInputNativeSerialize. */
    UASSET_NATIVE_STRUCT_FLAG_MATERIAL_INPUT_CORE_GATE_OFF = 1U << 5,
    /** Material input InputName uses legacy FString (Framework < PinsStoreFName). */
    UASSET_NATIVE_STRUCT_FLAG_LEGACY_INPUT_NAME_FSTRING = 1U << 6,
    /** Explicit historical ownerless FFieldPath byte preservation (no Owner word). */
    UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS = 1U << 7,
    /** FInstancedStruct uses the pre-custom-version legacy header form. */
    UASSET_NATIVE_STRUCT_FLAG_LEGACY_INSTANCED_STRUCT = 1U << 8,
    /** FontData is below EditorObjectVersion AddedFontFaceAssets (tagged fall-through). */
    UASSET_NATIVE_STRUCT_FLAG_FONT_DATA_GATE_OFF = 1U << 9,
    /** Soft path value is a 4-byte package soft-object-path table index. */
    UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_INDEXED = 1U << 10,
    /** Modern soft path uses the pre-Utf8SubPaths subpath form (FortniteMain < 192). */
    UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_LEGACY_SUBPATH = 1U << 11,
    /** Modern soft path is FortniteMain 192 (trailing NULs not maintained). */
    UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_UNMAINTAINED_TRAILING_NULS = 1U << 12
};

/** Option flag bits for uasset_native_struct_options::flags. */
enum {
    UASSET_NATIVE_STRUCT_OPTION_MATERIAL_INPUT_CORE_GATE_OFF = 1U << 0,
    UASSET_NATIVE_STRUCT_OPTION_LEGACY_INPUT_NAME_FSTRING = 1U << 1,
    UASSET_NATIVE_STRUCT_OPTION_FIELD_PATH_HISTORICAL_OWNERLESS = 1U << 2,
    UASSET_NATIVE_STRUCT_OPTION_LEGACY_INSTANCED_STRUCT = 1U << 3,
    UASSET_NATIVE_STRUCT_OPTION_FONT_DATA_GATE_OFF = 1U << 4,
    UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_INDEXED = 1U << 5,
    UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_LEGACY_SUBPATH = 1U << 6,
    UASSET_NATIVE_STRUCT_OPTION_SOFT_PATH_UNMAINTAINED_TRAILING_NULS = 1U << 7
};

/** Extra options for caller-schema dependent 13.3/13.4 native serializers. */
typedef struct uasset_native_struct_options {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** UASSET_NATIVE_STRUCT_OPTION_* bitmask (zero for defaults). */
    uint32_t flags;
    /**
     * Highest accepted FDataCacheDuplicatedObjectData Version byte. Zero means
     * version 0 only; callers supply the package implementation's Latest value.
     */
    int32_t data_cache_latest_version;
    /**
     * Opaque node identifier wire byte count for FOverriddenPropertyNode.
     * Zero leaves the recursive node layout fail-closed.
     */
    int32_t overridden_node_id_size;
    /** Opaque caller-schema FPropertyBagPropertyDesc element byte size. */
    int32_t property_bag_desc_size;
    /**
     * FPropertyBagCustomVersion EVersion: -1 for current ContainerTypes
     * packages (no leading version byte), 0 (InitialVersion) or 1
     * (SerializeStructSize). When 0/1 is selected the decoded/written leading
     * byte must match; 0 has no SerialSize and 1 does.
     */
    int32_t property_bag_version;
    /** Nonzero to select the inspector FName + payload form of FInstancedPropertyBag. */
    uint32_t property_bag_inspector;
} uasset_native_struct_options;

/** Object versions, byte order and archive flags for one native struct value. */
typedef struct uasset_native_struct_format {
    /** Size of this structure in bytes; zero or at least sizeof(uasset_native_struct_format). */
    uint32_t struct_size;
    /** uasset_native_struct_kind value. */
    uint32_t kind;
    /** UE4 object version (or legacy file version when required by the kind). */
    int32_t file_version_ue4;
    /** UE5 object version. */
    int32_t file_version_ue5;
    /** Nonzero when multi-byte fields use byte-swapped encoding. */
    uint32_t swapped;
    /** UASSET_NATIVE_STRUCT_FLAG_* bitmask. */
    uint32_t flags;
} uasset_native_struct_format;

/** One map entry or instanced container item.
 *
 * In a contiguous entries array each element's normalized struct_size
 * (0 meaning sizeof(uasset_native_struct_entry)) defines the array stride;
 * every element must declare the same normalized size. */
typedef struct uasset_native_struct_entry {
    /** Size of this structure in bytes; zero or at least sizeof(uasset_native_struct_entry). */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Map key FName reference for name-keyed kinds. */
    uasset_name_ref name_key;
    /** Integer key or ScriptStruct package index for int-keyed kinds. */
    int32_t int_key;
    /** Raw 64-bit value bits for the kind. */
    uint64_t value_bits;
    /** Serialized payload or carrier size declared by the entry. */
    int32_t serial_size;
    /** Borrowed payload bytes; required when payload_size is nonzero. */
    const uint8_t* payload;
    /** Borrowed payload byte count. */
    size_t payload_size;
} uasset_native_struct_entry;

/**
 * Lossless native struct value. Payload bytes, FString wire bytes and entries
 * are borrowed; decoded views borrow from the decoded handle, encode inputs
 * borrow from the caller for the duration of the call.
 *
 * Field meaning by kind:
 * - InstancedStruct: object_ref=ScriptStruct package index, serial_size,
 *   payload; legacy_header/legacy_version preserve the optional legacy magic
 *   header. Size word is omitted under counting/ref-collector or non-seekable.
 * - InstancedStructContainer: byte_values[0]=version, entries carry int_key=
 *   ScriptStruct ref and per-item serial_size/payload.
 * - PerPlatformInt/Float/Bool: cooked, default_bits (raw low 32 bits or bool),
 *   entries carry name_key + value_bits when not cooked.
 * - PerQualityLevelInt/Float: cooked, default_bits, entries carry int_key +
 *   value_bits.
 * - CompressedRichCurve: byte_values[0..3] compression/key-time/pre/post
 *   enums, int_values[0]=NumKeysOrConstant, payload=compressed bytes.
 * - NavAgentSelector: default_bits=PackedBits.
 * - DataflowImage: int_values[0..2]=SizeX/Y/NumSlices, byte_values[0..1]=
 *   format/gamma, payload=RawData.
 * - ExpressionInput and derived inputs: object_ref=Expression, int_values[0]=
 *   OutputIndex, name_value=InputName (FName; or flags bit1 set with
 *   payload=legacy FString wire when Framework < PinsStoreFName),
 *   int_values[1..5]=Mask..MaskA, byte_values[0]=UseConstant,
 *   float_bits=constant scalar/vector or linear-color lanes (always present
 *   when conditional constant tail applies; UseConstant only gates semantics),
 *   default_bits=legacy FColor or enum word.
 * - FontData: cooked, object_ref=FontFaceAsset, text_wire=FontFilename wire,
 *   byte_values[1]=Hinting, byte_values[2]=LoadingPolicy,
 *   int_values[0]=SubFaceIndex. Pre-AddedFontFaceAssets fall-through is
 *   selected by the caller's package version, not this codec.
 * - MovieSceneSegmentIdentifier: int_values[0]=IdentifierIndex.
 * - MovieSceneSequenceID: default_bits=Value.
 * - MovieSceneNumericVariant: byte_values[0]=Type; type 0 uses object_ref
 *   getter reference, else byte_values[1..6] carry six payload bytes.
 * - PcgDataPtrWrapper: object_ref=Data UObject package index.
 * - PcgSourceDataContainer: default_bits=DirtyGeneration, entries carry
 *   name_key=Label, value_bits=Hash, int_key=carrier ScriptStruct ref,
 *   serial_size/payload=carrier FInstancedStruct.
 * - ActorSnapshotHash: default_bits=MicroSecondsForCrc double bits,
 *   int_values[0..1]=MicroSecondsForMD5 double low/high 32-bit words,
 *   int_values[2]=Crc32DataLength, int_values[3]=MD5DataLength,
 *   int_values[4]=Crc32 bits, payload=16-byte MD5 digest.
 * - ToolsetJsonSchemaProperty: text_wire=exact FString wire bytes.
 * - ScribbleNode: int_values[0..3]=Guid A..D words, name_value=Anchor,
 *   float_bits[0..3]=Position.X/Y and RelativePosition.X/Y bits,
 *   int_values[4..5]=Size.X/Y bits.
 * - UafNodeId: int_values[0]=uint16 ID.
 * - UafLatentPropertyMetadata: name_value=Name, int_values[0]=RigVMIndex
 *   uint16, byte_values[0..2]=bCanFreeze, bUsesVariableCopy,
 *   bOnBecomeRelevant.
 * - UafLatentPropertyHandle: int_values[0]=PackedIndexCanFreezeValue uint16,
 *   int_values[1]=OffsetValue uint16.
 * - UafAnimNextTraitHandle: default_bits=uint32 PackedTraitIndexAndNodeHandle.
 * - NiagaraVariableCommonReference: name_value=Name,
 *   object_ref=UnderlyingType package index.
 * - DmxOptional*: byte_values[0]=IsSet; when set default_bits holds the
 *   bool/int32/float bits; Guid uses int_values[0..3]; Vector2D uses payload
 *   raw native bytes (16 current LWC, 8 pre-LWC); String uses text_wire.
 * - DmxMVRFixtureGobo: text_wire=Value FString, byte_values[0]=Rotation
 *   IsSet, default_bits=Rotation float bits.
 * - DmxOptionalMVRFixtureGobo: byte_values[0]=outer IsSet,
 *   byte_values[1]=Rotation IsSet, text_wire=Value, default_bits=Rotation.
 * - DataCacheDuplicatedObjectData: byte_values[0]=Version, text_wire=
 *   ObjectClassPath, entries[0].payload=ObjectOuterPath FString wire,
 *   entries[1].payload=ObjectData bytes, name_value=ObjectName,
 *   default_bits=ObjectPersistentFlags.
 * - OverriddenPropertyNode: entries are preorder nodes; each entry payload is
 *   the caller-schema identifier bytes, int_key=Operation (0..6), value_bits=
 *   direct child count.
 * - InstancedPropertyBag: byte_values[0]=bHasData, byte_values[1]=leading
 *   EVersion or 0, byte_values[2]=inspector mode, entries hold raw
 *   caller-schema descriptor bytes, payload holds the bag payload,
 *   int_values[0]=SerialSize, name_value=BagStructName for inspector mode.
 * - StateTreeTasksCompletionStatus: byte_values[0]=BufferNum int8 bits,
 *   flags bit0=inline mode, entries hold uint32 mask values.
 * - FieldPath: entries carry NameRef path segments in serialized order;
 *   int_values[0]=Owner package index. The load gate is represented by two
 *   mutually exclusive selectors: FIELD_PATH_OWNER (owner-present layout) or
 *   HISTORICAL_OWNERLESS (pre-gate path-only layout); neither defaults to the
 *   owner-present layout. Encode always emits Owner (empty Path + null owner
 *   when owner is zero) except under HISTORICAL_OWNERLESS. On load a null
 *   Owner resolves to an empty Path.
 * - PerPlatformFrameRate: cooked, default_bits packs Numerator in the low 32
 *   bits and Denominator in the high 32 bits; entries carry name_key +
 *   value_bits with the same packing when not cooked.
 * - SoftObjectPath / SoftClassPath: flags bit0=indexed (int_values[0]=table
 *   index); otherwise flags bit1=modern pre-Utf8SubPaths raw subpath wire in
 *   payload, bit2=legacy FName+FString form (entries[0] is the legacy asset
 *   FName, text_wire is the raw subpath FString), bit3=legacy FString-only
 *   form (text_wire is the raw full-path FString), and entries[0]/entries[1]
 *   are the modern PackageName/AssetName with payload=UTF-8 subpath bytes.
 * - FontData: gate off is selected by FORMAT/OPTION; decode/encode report
 *   unsupported_version instead of writing/reading the current layout.
 * - InstancedStruct: legacy pre-custom-version header is selected by
 *   FORMAT/OPTION; value.legacy_header records the magic form, value.flags
 *   bit0 records the version-byte-only form, and legacy_version holds the
 *   version byte for both. Default non-legacy decode still accepts the magic
 *   form for byte-preserving round trips.
 */
typedef struct uasset_native_struct_value {
    /** Size of this structure in bytes; zero or at least sizeof(uasset_native_struct_value). */
    uint32_t struct_size;
    /** uasset_native_struct_kind value. */
    uint32_t kind;
    /** UASSET_NATIVE_STRUCT_FLAG_* bitmask. */
    uint32_t flags;
    /** ScriptStruct/expression object reference package index. */
    int32_t object_ref;
    /** Serialized payload-size word recorded by the kind. */
    int32_t serial_size;
    /** Raw 64-bit default/value bits for the kind. */
    uint64_t default_bits;
    /** Fixed integer fields in documented per-kind order. */
    int32_t int_values[8];
    /** Fixed float bit patterns in documented per-kind order. */
    uint32_t float_bits[4];
    /** Fixed byte fields in documented per-kind order. */
    uint8_t byte_values[8];
    /** Nonzero when the kind stores a cooked form. */
    uint8_t cooked;
    /** Nonzero when the InstancedStruct legacy header magic was present. */
    uint8_t legacy_header;
    /** Legacy header version byte when legacy_header is nonzero. */
    uint8_t legacy_version;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Primary FName value reference. */
    uasset_name_ref name_value;
    /** Number of entry records in entries. */
    uint32_t entry_count;
    /** Borrowed entry array; required when entry_count is nonzero. */
    const uasset_native_struct_entry* entries;
    /** Borrowed payload bytes; required when payload_size is nonzero. */
    const uint8_t* payload;
    /** Borrowed payload byte count. */
    size_t payload_size;
    /** Borrowed FString wire bytes; required when text_wire_size is nonzero. */
    const uint8_t* text_wire;
    /** Borrowed FString wire byte count. */
    size_t text_wire_size;
} uasset_native_struct_value;

/** Opaque decoded native struct value; release with uasset_native_struct_release. */
typedef struct uasset_native_struct uasset_native_struct;

/**
 * Classifies one exact stock struct short name.
 *
 * Leading 'F' is accepted. Unrecognized names succeed with
 * UASSET_NATIVE_STRUCT_FORM_NONE and UASSET_NATIVE_STRUCT_NONE. The library
 * sets struct_size on the filled record.
 *
 * @param struct_name Non-NULL NUL-terminated UTF-8 struct short name.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_native_struct_select(const char* struct_name,
                                                     uasset_native_struct_selection_info* out,
                                                     uasset_error* error);

/**
 * Decodes one exact bounded native struct value region into an owned snapshot.
 *
 * The entire input region must be consumed; trailing bytes are rejected.
 *
 * @param format Non-NULL format record; struct_size must be zero or at least
 *               sizeof(uasset_native_struct_format).
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required output receiving the owned handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_native_struct_decode(const uasset_native_struct_format* format,
                                                     const uint8_t* data, size_t size,
                                                     uasset_native_struct** out,
                                                     uasset_error* error);

/**
 * Decodes one native struct value with optional caller-schema data.
 *
 * @param format Non-NULL format record.
 * @param options Optional options record; NULL uses defaults. When non-NULL,
 *                struct_size must be zero or at least
 *                sizeof(uasset_native_struct_options).
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required output receiving the owned handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_native_struct_decode_with_options(
    const uasset_native_struct_format* format, const uasset_native_struct_options* options,
    const uint8_t* data, size_t size, uasset_native_struct** out, uasset_error* error);

/**
 * Copies the decoded value record from an owned handle.
 *
 * The library sets struct_size on the filled record. Entries and payload views
 * borrow from the handle and remain valid until it is released.
 *
 * @param decoded Non-NULL decoded handle.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_native_struct_get_value(const uasset_native_struct* decoded,
                                                        uasset_native_struct_value* out,
                                                        uasset_error* error);

/**
 * Encodes one native struct value into exact wire bytes.
 *
 * Output is malloc-compatible and released with uasset_buffer_release; empty
 * wire is reported as NULL with size zero.
 *
 * @param format Non-NULL format record.
 * @param value Non-NULL value record; struct_size must be zero or a supported
 *              size and kind must match format.
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_native_struct_encode(const uasset_native_struct_format* format,
                                                     const uasset_native_struct_value* value,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error);

/**
 * Encodes one native struct value with optional caller-schema data.
 *
 * @param format Non-NULL format record.
 * @param options Optional options record; NULL uses defaults.
 * @param value Non-NULL value record.
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_native_struct_encode_with_options(
    const uasset_native_struct_format* format, const uasset_native_struct_options* options,
    const uasset_native_struct_value* value, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Computes exact wire size for one value without producing bytes.
 *
 * @param format Non-NULL format record.
 * @param value Non-NULL value record.
 * @param out_size Required output receiving the exact size; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured failure status.
 */
UASSET_API uasset_status uasset_native_struct_wire_size(const uasset_native_struct_format* format,
                                                        const uasset_native_struct_value* value,
                                                        size_t* out_size, uasset_error* error);

/**
 * Computes exact wire size with optional caller-schema data.
 *
 * @param format Non-NULL format record.
 * @param options Optional options record; NULL uses defaults.
 * @param value Non-NULL value record.
 * @param out_size Required output receiving the exact size; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured failure status.
 */
UASSET_API uasset_status uasset_native_struct_wire_size_with_options(
    const uasset_native_struct_format* format, const uasset_native_struct_options* options,
    const uasset_native_struct_value* value, size_t* out_size, uasset_error* error);

/**
 * Releases a decoded native struct handle.
 *
 * @param decoded Handle to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_native_struct_release(uasset_native_struct* decoded);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_NATIVE_STRUCTS_H */

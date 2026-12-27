// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

/**
 * Explicit description of one non-terminator property tag to encode.
 *
 * The descriptor can carry both tag generations: modern output uses the
 * complete type-name tree and modern flag bits; legacy output uses legacy_type
 * and the flat type-specific extras. Encoding never upgrades or downgrades a
 * generation; select_tag_generation derives it from stored package versions.
 * Version-specific fields that cannot be represented by the selected
 * generation are refused instead of silently dropped.
 */
struct PropertyTagDescriptor {
    /** Property name reference; must resolve in the target name table. */
    NameRef name;
    /** Modern complete type-name root node and recursive children. */
    TypeNameNode type_tree;

    /** Legacy flat Type name reference. */
    NameRef legacy_type;
    /** Legacy InnerType (Array/Set/Optional/Map inner type). */
    NameRef legacy_inner_type;
    /** Legacy Map ValueType. */
    NameRef legacy_value_type;
    /** Legacy StructProperty StructName. */
    NameRef legacy_struct_name;
    /** Legacy StructProperty StructGuid (emitted when UE4 >= 441). */
    Guid legacy_struct_guid;
    /** Legacy ByteProperty/EnumProperty EnumName. */
    NameRef legacy_enum_name;

    /** Explicit modern flag bits; zero derives them from the presence fields. */
    std::uint8_t flags = 0U;
    /** Modern HasArrayIndex flag and stored index value. */
    bool has_array_index = false;
    /** Stored ArrayIndex (modern when flagged, always in legacy). */
    std::int32_t array_index = 0;
    /** Property GUID presence (modern flag bit or legacy HasPropertyGuid). */
    bool has_property_guid = false;
    /** Stored PropertyGuid when has_property_guid is true. */
    Guid property_guid;
    /** Extension block presence (modern flag bit or UE5 >= 1011 mask). */
    bool has_extensions = false;
    /** Extension mask byte when has_extensions is true. */
    std::uint8_t extension_mask = 0U;
    /** OverriddenPropertyOperation when the overridable extension is present. */
    std::uint8_t overridden_property_operation = 0U;
    /** ExperimentalOverridableLogic generic bool32 when overridable is present. */
    bool experimental_overridable_logic = false;
    /** ExperimentalExternalObjects generic bool32 when external objects present. */
    bool experimental_external_objects = false;
    /** Modern HasBinaryOrNativeSerialize flag. */
    bool binary_or_native_serialize = false;
    /** Modern BoolTrue flag or legacy inline BoolProperty BoolVal. */
    bool bool_true = false;
    /** Modern SkippedSerialize flag. */
    bool skipped_serialize = false;
};

/** Target package supplying stored versions, names and byte order. */
struct PropertyTagEncodingContext {
    /** Package whose stored versions, name table and byte order supply gates. */
    const Package* package = nullptr;
    /** Optional name table override; defaults to package->names when null. */
    const NameTable* names = nullptr;
};

/**
 * Selects the tag generation from stored package versions only.
 *
 * Complete modern type-name tags are selected when UE5 >= 1012; older
 * versions use the legacy flat layout with the documented UE4/UE5 gates.
 *
 * @param versions Stored package versions.
 * @return True for modern complete-type-name tag encoding.
 */
bool select_tag_generation(const PackageFileVersion& versions) noexcept;

/** Computed layout and diagnostic offsets for one encoded tag. */
struct PropertyTagLayout {
    /** True when the tag uses modern complete-type-name encoding. */
    bool modern = false;
    /** Offset of the Size field from the tag start. */
    std::uint64_t size_field_offset = 0U;
    /** Total tag byte length (excluding the value bytes). */
    std::uint64_t tag_size = 0U;
    /** True when a value region follows the tag. */
    bool has_value_bytes = true;
    /** Offset of the inline bool flag/byte when the tag stores one. */
    std::uint64_t bool_wire_offset = 0U;
    /** Bit mask for an inline modern BoolTrue flag; zero when absent. */
    std::uint8_t bool_wire_mask = 0U;
};

/**
 * Validates a descriptor against the target context and computes its layout.
 *
 * Rejects missing/mismatched generations, unknown flag bits, inconsistent
 * extension masks, out-of-gate legacy fields, negative inner counts, invalid
 * name references and unsupported combinations.
 */
ValueResult<PropertyTagLayout> plan_property_tag(const PropertyTagDescriptor& descriptor,
                                                 const PropertyTagEncodingContext& context);

/**
 * Encodes one property tag with an explicit value byte length.
 *
 * Size is written as the supplied value byte length; it must fit a signed
 * 32-bit integer. Bool/skipped tags require a zero length.
 */
ValueResult<PropertyTagLayout> encode_property_tag(const PropertyTagDescriptor& descriptor,
                                                   std::uint64_t value_size,
                                                   const PropertyTagEncodingContext& context,
                                                   std::vector<std::uint8_t>& out);

/** Encodes one complete property entry (tag plus bare value bytes). */
ValueResult<PropertyTagLayout> encode_property_entry(const PropertyTagDescriptor& descriptor,
                                                     std::span<const std::uint8_t> value,
                                                     const PropertyTagEncodingContext& context,
                                                     std::vector<std::uint8_t>& out);

/** Encodes one complete modern or legacy property type-name tree. */
ValueResult<std::vector<std::uint8_t>> encode_property_type_tree(const TypeNameNode& root,
                                                                 const Package& package);

/**
 * Writes the serialized Size field into an already emitted tag.
 *
 * Supports deterministic size backpatching after a value is serialized; the
 * patch is byte-order aware and bounds-checked against the tag buffer.
 */
Status backpatch_property_tag_size(std::vector<std::uint8_t>& tag, std::uint64_t tag_offset,
                                   std::uint64_t size_field_offset, std::uint64_t value_size,
                                   bool byte_swapped);

/** Root class-control metadata for one class tagged stream. */
struct TaggedStreamRootControl {
    /** Root overridden operation byte follows the non-zero mask when set. */
    bool has_overridden_operation = false;
    /** Stored OverriddenPropertyOperation value when present. */
    std::uint8_t overridden_property_operation = 0U;
};

/** One encoded property entry supplied for whole-stream construction. */
struct PropertyEntryInput {
    /** Tag descriptor to encode. */
    PropertyTagDescriptor tag;
    /** Bare value bytes matching the descriptor contract. */
    std::vector<std::uint8_t> value;
};

/** Complete tagged stream descriptor for standalone reconstruction. */
struct TaggedStreamInput {
    /** True for a UClass stream that may carry root class control. */
    bool class_stream = false;
    /** Root class-control metadata; ignored for non-class streams. */
    TaggedStreamRootControl root_control;
    /** Ordered property entries; the None terminator is appended explicitly. */
    std::vector<PropertyEntryInput> entries;
};

/**
 * Rebuilds a complete tagged stream from entries with an exact None terminator.
 *
 * Emits root class-control only for class streams at UE5 >= 1011, selects the
 * tag generation from stored versions, validates every tag/value pair and
 * sizes all entries deterministically with checked arithmetic.
 */
ValueResult<std::vector<std::uint8_t>>
encode_tagged_stream(const TaggedStreamInput& input, const PropertyTagEncodingContext& context);

/** Ordered reconstruction steps over a parsed source stream. */
enum class StreamEditKind : std::uint8_t {
    /** Copy a source property ordinal range verbatim. */
    copy_source = 0U,
    /** Replace a source property ordinal range with encoded bytes. */
    replace = 1U,
    /** Insert encoded bytes without consuming source entries. */
    insert = 2U,
    /** Refuse a source ordinal range (validation guard). */
    skip = 3U,
};

/** One explicit step of source-stream reconstruction, applied in order. */
struct PropertyStreamStep {
    /** Step operation. */
    StreamEditKind kind = StreamEditKind::copy_source;
    /** Inclusive start of the source non-terminator ordinal range. */
    std::size_t first_ordinal = 0U;
    /** Exclusive end of the source ordinal range; equal to first for insert. */
    std::size_t end_ordinal = 0U;
    /** Bytes emitted for replace/insert steps. */
    std::span<const std::uint8_t> bytes;
};

/**
 * Reconstructs a complete tagged stream from ordered steps.
 *
 * Copies untouched slices byte-for-byte, preserves the source root class-
 * control prefix and source None terminator bytes, rejects gaps/overlaps and
 * appends an exact terminator. Supplies deterministic overflow-checked sizing.
 *
 * @param stream Parsed source stream whose raw bytes cover the stream.
 * @param steps Ordered reconstruction steps.
 * @param out Receives reconstructed bytes; unchanged on failure.
 */
Status rebuild_tagged_property_stream(const TaggedPropertyStream& stream,
                                      std::span<const PropertyStreamStep> steps,
                                      std::vector<std::uint8_t>& out);

/** Replaces one whole property tag and value, preserving all other raw slices. */
ValueResult<std::vector<std::uint8_t>>
replace_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal,
                              const PropertyTagDescriptor& descriptor,
                              std::span<const std::uint8_t> value,
                              const PropertyTagEncodingContext& context);

/** Inserts one property entry at an ordinal (0..count); preserves all other slices. */
ValueResult<std::vector<std::uint8_t>>
insert_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal,
                             const PropertyTagDescriptor& descriptor,
                             std::span<const std::uint8_t> value,
                             const PropertyTagEncodingContext& context);

/** Removes one property entry, preserving root control, terminator and siblings. */
ValueResult<std::vector<std::uint8_t>>
remove_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal);

/** Checks whether a scalar property value width matches its root type. */
bool is_standard_scalar_width(const std::string& root_type_name, std::size_t value_size) noexcept;

/**
 * Validates a bare value against a descriptor's root type using shared framing
 * and shape rules (scalar widths, tagged bool/skipped rule, exact string/name
 * consumption). Type-specific value codecs extend this shared framing contract.
 */
Status validate_tagged_entry_value(const Package& package, const PropertyTagDescriptor& descriptor,
                                   std::span<const std::uint8_t> value);

/** Validates a bare value against a concrete source tag using the same bounded
 * canonical decoder and exact-consumption rules as stream editing; opaque or
 * unrecognized values are refused rather than accepted as arbitrary bytes. */
Status validate_tagged_source_value(const Package& package, const TaggedPropertyTag& tag,
                                    std::span<const std::uint8_t> value);

/** Built-in encoding limits for property stream reconstruction. */
inline constexpr std::size_t GMaximumTaggedStreamEntries = 1U << 20;
/** Maximum encoded entry bytes accepted by stream replacement helpers. */
inline constexpr std::uint64_t GMaximumTaggedEntryBytes = 1ULL << 30;

} // namespace libuasset

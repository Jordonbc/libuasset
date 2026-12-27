// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "objects/object_payload.h"
#include "package/package.h"

namespace libuasset {

/** Private semantic kind of one declarative native field. */
enum class ClassFieldKind : std::uint32_t {
    /** Unset/invalid kind. */
    unknown = 0U,
    /** 1-byte unsigned integer. */
    uint8 = 1U,
    /** 1-byte signed integer. */
    int8 = 2U,
    /** 2-byte unsigned integer. */
    uint16 = 3U,
    /** 2-byte signed integer. */
    int16 = 4U,
    /** 4-byte unsigned integer. */
    uint32 = 5U,
    /** 4-byte signed integer. */
    int32 = 6U,
    /** 8-byte unsigned integer. */
    uint64 = 7U,
    /** 8-byte signed integer. */
    int64 = 8U,
    /** IEEE binary32 value. */
    float32 = 9U,
    /** IEEE binary64 value. */
    float64 = 10U,
    /** Strict 32-bit archive boolean. */
    bool32 = 11U,
    /** Validated 8-byte FName reference. */
    fname = 12U,
    /** Length-prefixed FString. */
    fstring = 13U,
    /** Validated 4-byte signed package index. */
    package_ref = 14U,
    /** Script/marker boundary marker. */
    tagged_stream_boundary = 15U,
    /** Recursive named layout. */
    nested_layout = 16U,
};

/** One declarative native field descriptor stored in a registry layout. */
struct ClassFieldSpec {
    /** UTF-8 descriptor field name. */
    std::string name;
    /** Field kind. */
    ClassFieldKind kind = ClassFieldKind::unknown;
    /** Fixed repetition count. */
    std::uint32_t repeat_count = 0U;
    /** Nested layout name for nested_layout. */
    std::string nested_layout_name;
};

/** Named declarative layout. */
struct ClassLayoutSpec {
    /** Layout name. */
    std::string name;
    /** Field sequence. */
    std::vector<ClassFieldSpec> fields;
};

/** Class-path/version range dispatch entry. */
struct ClassRegistrationSpec {
    /** Exact resolved class path. */
    std::string class_path;
    /** Layout name. */
    std::string layout_name;
    /** Inclusive minimum UE5 (0 = unbounded). */
    std::int32_t min_ue5 = 0;
    /** Inclusive maximum UE5 (0 = unbounded). */
    std::int32_t max_ue5 = 0;
    /** Allow unknown prefix bytes at boundary. */
    bool allow_opaque_prefix = false;
    /** Allow unknown tail bytes. */
    bool allow_opaque_tail = false;
};

/** Registry state behind uasset_class_schema_registry. */
struct ClassSchemaRegistry {
    /** Registered layouts. */
    std::vector<ClassLayoutSpec> layouts;
    /** Registered class dispatch entries. */
    std::vector<ClassRegistrationSpec> classes;

    /** Finds a layout by exact name, or nullptr. */
    const ClassLayoutSpec* find_layout(const std::string& name) const noexcept;
};

/** Private semantic storage for one decoded native field occurrence. */
struct ClassFieldRecord {
    /** Field kind. */
    ClassFieldKind kind = ClassFieldKind::unknown;
    /** Field descriptor ordinal within its containing layout. */
    std::uint32_t field_index = 0U;
    /** Parent field node index (nested_layout node) or UINT32_MAX. */
    std::uint32_t parent_field = UINT32_MAX;
    /** Recursion depth (0 for top-level layout fields). */
    std::uint32_t depth = 0U;
    /** Repetition ordinal of this descriptor (0-based). */
    std::uint32_t repeat_index = 0U;
    /** Validated package index for package_ref; zero otherwise. */
    std::int32_t package_ref = 0;
    /** Field start offset relative to export payload. */
    std::uint64_t offset = 0U;
    /** Field consumed byte length. */
    std::uint64_t size = 0U;
    /** Unsigned integer/bool value for unsigned kinds. */
    std::uint64_t unsigned_value = 0U;
    /** Signed integer value for signed kinds and package_ref. */
    std::int64_t signed_value = 0;
    /** Floating-point value for float32/float64. */
    double floating_value = 0.0;
    /** FName value for fname. */
    NameRef name_ref{};
    /** Boolean value for bool32. */
    bool bool_value = false;
    /** True when name_ref is populated. */
    bool has_name_ref = false;
    /** True when package_ref is populated. */
    bool has_package_ref = false;
    /** True when a decoded FString value is available. */
    bool has_string = false;
    /** UTF-8 descriptor name of the occurrence. */
    std::string name;
    /** Decoded FString value, empty when has_string is false. */
    std::string string_value;
};

/** C-neutral private decode summary backing the public C ABI. */
struct ClassDecodeInfo {
    /** Export table index. */
    std::uint32_t export_index = 0U;
    /** Export class package index. */
    std::int32_t class_ref = 0;
    /** Raw stored export object flags. */
    std::uint32_t object_flags = 0U;
    /** Generic payload family. */
    ObjectPayloadFamily family = ObjectPayloadFamily::unknown;
    /** Number of decoded field nodes (including nested nodes). */
    std::uint32_t field_count = 0U;
    /** FileVersionUE5 used for version dispatch. */
    std::uint32_t version_ue5 = 0U;
    /** Matched registration minimum UE5 (0 = unbounded). */
    std::int32_t min_ue5 = 0;
    /** Matched registration maximum UE5 (0 = unbounded). */
    std::int32_t max_ue5 = 0;
    /** Export payload byte length. */
    std::uint64_t payload_size = 0U;
    /** Tagged script stream offset relative to payload. */
    std::uint64_t script_offset = 0U;
    /** Tagged script stream byte length. */
    std::uint64_t script_size = 0U;
    /** Frame native tail offset (after script+marker). */
    std::uint64_t native_tail_offset = 0U;
    /** Frame native tail byte length. */
    std::uint64_t native_tail_size = 0U;
    /** Opaque prefix offset relative to payload. */
    std::uint64_t opaque_prefix_offset = 0U;
    /** Opaque prefix byte length. */
    std::uint64_t opaque_prefix_size = 0U;
    /** Opaque trailing offset relative to payload. */
    std::uint64_t opaque_tail_offset = 0U;
    /** Opaque trailing byte length. */
    std::uint64_t opaque_tail_size = 0U;
    /** Lazy GUID words in native byte order. */
    std::array<std::uint32_t, 4> lazy_guid_words{};
    /** True when the frame has a validated script block. */
    bool has_script_block = false;
    /** True when the frame has a validated lazy marker. */
    bool has_lazy_marker = false;
    /** True when the lazy marker carried a GUID. */
    bool has_lazy_guid = false;
    /** True for a class default object frame. */
    bool is_class_default_object = false;
    /** True when the matched registration allows opaque tail bytes. */
    bool allow_opaque_tail = false;
    /** True when the matched registration allows opaque prefix bytes. */
    bool allow_opaque_prefix = false;
};

/** Owned decoded result backing uasset_class_object_decode. */
struct ClassDecodeSnapshot {
    /** Private decode summary. */
    ClassDecodeInfo info{};
    /** Resolved class path text. */
    std::string class_path;
    /** Matched layout name. */
    std::string layout_name;
    /** Decoded field records in decode order. */
    std::vector<ClassFieldRecord> fields;
};

/** Bounds constants shared by registration validation and decode. */
inline constexpr std::uint32_t GClassMaxLayoutFields = 128U;
inline constexpr std::uint32_t GClassMaxLayoutNameBytes = 256U;
inline constexpr std::uint32_t GClassMaxRepeatCount = 1024U;
inline constexpr std::uint32_t GClassMaxDecodedNodes = 4096U;
inline constexpr std::uint32_t GClassMaxNestedDepth = 16U;

/**
 * Decodes one export using a registered class layout.
 *
 * @param package Package supplying payload, versions and tables.
 * @param registry Registered class/layout declarations.
 * @param export_index Export table index.
 * @return Decoded snapshot or Error.
 */
ValueResult<ClassDecodeSnapshot> decode_class_layout(const Package& package,
                                                     const ClassSchemaRegistry& registry,
                                                     std::uint32_t export_index);

} // namespace libuasset

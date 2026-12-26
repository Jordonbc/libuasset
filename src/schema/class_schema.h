#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/schema/class_schema.h>

namespace libuasset {

/** One declarative native field descriptor stored in a registry layout. */
struct ClassFieldSpec {
    /** UTF-8 descriptor field name. */
    std::string name;
    /** Field kind. */
    uasset_class_field_kind kind = UASSET_CLASS_FIELD_UNKNOWN;
    /** Fixed repetition count. */
    std::uint32_t repeat_count = 0U;
    /** Nested layout name for NESTED_LAYOUT. */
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

/** Owned decoded result backing uasset_class_object_decode. */
struct ClassDecodeSnapshot {
    /** Public summary. */
    uasset_class_object_decode_info info{};
    /** Resolved class path text. */
    std::string class_path;
    /** Matched layout name. */
    std::string layout_name;
    /** Decoded field nodes in decode order. */
    std::vector<uasset_class_decoded_field_info> fields;
    /** Descriptor names matching fields order. */
    std::vector<std::string> field_names;
    /** Decoded FString values (empty when has_string is zero). */
    std::vector<std::string> field_strings;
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

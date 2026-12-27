// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/numeric_types.h"
#include "format/binary_types.h"
#include "property/container_value_encode.h"
#include "property/properties.h"

namespace libuasset::tagged_struct_detail {

/** Absolute authoring caps for one modern tagged struct value stream. */
inline constexpr std::size_t GMaxTaggedStructDepth = 64U;
inline constexpr std::size_t GMaxTaggedStructFields = 1U << 16;
inline constexpr std::size_t GMaxTaggedStructBytes = 16U << 20;

/** Returns true for an existing numbered or unnumbered FName. */
bool name_exists(const Package& package, NameRef name) noexcept;

/** Returns true for an existing unnumbered UTF-8 FName without NUL bytes. */
bool metadata_name(const Package& package, NameRef name);

/** Returns true when an unnumbered FName resolves to exact UTF-8 text. */
bool matches(const Package& package, NameRef name, std::string_view text);

/** Returns true for an unnumbered FName holding a nonzero 32-hex-digit GUID. */
bool type_guid_name(const Package& package, NameRef name);

/** Folds ASCII upper-case letters in UTF-8 field spelling for duplicate checks. */
void ascii_lower(std::string& text) noexcept;

/** Kinds of one deliberately emitted modern tagged struct field. */
enum class FieldKind : std::uint8_t {
    numeric,
    boolean,
    name,
    structure,
    container,
    byte,
    enum_name,
    object_ref,
    soft_path,
    string,
    compact_string,
    text,
    delegate,
    field_path,
    static_array,
    unsupported,
};

struct ValueField;

/** Caller-proved modern struct identity and ordered selected children. */
struct ValueChildren {
    NameRef struct_name{};
    std::vector<NameRef> outers;
    std::optional<NameRef> type_guid;
    std::vector<ValueField> fields;
};

/** Typed Array/Optional field input translated at the C boundary. */
struct ValueContainer {
    std::vector<container_detail::UnaryContainerSchemaStep> schema;
    std::vector<NameRef> type_names;
    std::vector<container_detail::UnaryContainerValueNode> nodes;
};

/** Caller-supplied variable-length field bytes. */
struct ValueBytes {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    std::uint8_t wide = 0U;
};

/** EnumProperty or enum-backed ByteProperty FName descriptor. */
struct ValueEnum {
    NameRef entry_value{};
    NameRef enum_path{};
    NameRef underlying_type{};
};

/** Fixed-size array occurrences emitted with consecutive array indices. */
struct ValueStaticArray {
    std::vector<ValueField> elements;
    std::int32_t first_array_index = 0;
    bool valid = false;
};

/** One field translated from the public tagged struct writer input. */
struct ValueField {
    NameRef name{};
    NameRef type_name{};
    FieldKind kind = FieldKind::numeric;
    std::int32_t array_index = 0;
    const std::uint32_t* property_guid_words = nullptr;
    /** Original caller field address, used only for recursive cycle detection. */
    const void* identity = nullptr;
    NumericValue numeric{};
    std::uint8_t boolean = 0U;
    NameRef name_value{};
    ValueChildren children;
    std::optional<ValueContainer> container;
    ValueBytes bytes;
    std::optional<ValueEnum> enum_value;
    ValueStaticArray static_array;
};

/**
 * Encodes an ordinary modern tagged struct value stream from translated fields.
 *
 * The caller supplies the exact None terminator and already bounded translated
 * field tree; validation of caller data, tag emission, size backpatching and
 * byte/depth/field budgets all stay in this private seam.
 */
ValueResult<std::vector<std::uint8_t>>
encode_tagged_struct_value(const Package& package, NameRef terminator,
                           std::span<const ValueField> fields);

} // namespace libuasset::tagged_struct_detail

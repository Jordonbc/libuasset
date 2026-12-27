// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <libuasset/advanced/property/values.h>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace property_value_semantics {

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kLegacyUe5Version = 1011;
constexpr std::int32_t kModernUe5Version = 1018;
constexpr std::uint8_t kFlagBinaryOrNative = 0x08U;
constexpr std::uint32_t kWordCount = 4U;
constexpr std::uint32_t kDoubleWordCount = 8U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kLegacyGuidBytes = 16U;
constexpr std::uint32_t kZeroWord = 0U;
constexpr std::uint32_t kOneWord = 1U;
constexpr std::uint32_t kTwoWord = 2U;
constexpr std::uint32_t kThreeWord = 3U;
constexpr std::uint64_t kDoubleOneBits = 0x3FF0000000000000ULL;
constexpr std::uint64_t kDoubleTwoBits = 0x4000000000000000ULL;
constexpr std::uint64_t kDoubleThreeBits = 0x4008000000000000ULL;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_FIELD,
    N_VALUE,
    N_INT,
    N_BOOL,
    N_ARRAY,
    N_SET,
    N_MAP,
    N_OPTIONAL,
    N_STRUCT,
    N_VECTOR,
    N_MYSTRUCT,
    N_UNKNOWN_STRUCT,
    N_MYGAME,
    N_UNKNOWN_PROPERTY,
    N_COUNT
};

inline const char* const GNames[N_COUNT] = {"None",           "/Script/CoreUObject",
                                            "Package",        "Class",
                                            "Object",         "Asset",
                                            "Field",          "Value",
                                            "IntProperty",    "BoolProperty",
                                            "ArrayProperty",  "SetProperty",
                                            "MapProperty",    "OptionalProperty",
                                            "StructProperty", "Vector",
                                            "MyStruct",       "UnknownStruct",
                                            "MyGame",         "UnknownFutureProperty"};

struct TypeNode {
    std::uint32_t name = N_NONE;
    std::vector<TypeNode> children;
};

inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordCount; ++index) {
        const std::uint32_t shift =
            (swapped ? kWordCount - kOneWord - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

inline void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

inline void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kDoubleWordCount; ++index) {
        const std::uint32_t shift =
            (swapped ? kDoubleWordCount - kOneWord - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

inline void append_name_ref(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    append_u32(out, index, swapped);
    append_u32(out, kZeroWord, swapped);
}

inline void append_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    append_name_ref(out, N_NONE, swapped);
}

inline void append_type_node(std::vector<std::uint8_t>& out, const TypeNode& node, bool swapped) {
    append_name_ref(out, node.name, swapped);
    append_i32(out, static_cast<std::int32_t>(node.children.size()), swapped);
    for (const TypeNode& child : node.children) {
        append_type_node(out, child, swapped);
    }
}

inline void append_modern_tag_bytes(std::vector<std::uint8_t>& out, bool swapped,
                                    std::uint32_t name, const TypeNode& type, std::uint8_t flags,
                                    const std::vector<std::uint8_t>& value) {
    append_name_ref(out, name, swapped);
    append_type_node(out, type, swapped);
    append_i32(out, static_cast<std::int32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

inline void append_legacy_struct_tag(std::vector<std::uint8_t>& out, bool swapped,
                                     std::uint32_t name, std::uint32_t value_size,
                                     std::uint32_t struct_name,
                                     const std::vector<std::uint8_t>& value) {
    append_name_ref(out, name, swapped);
    append_name_ref(out, N_STRUCT, swapped);
    append_i32(out, static_cast<std::int32_t>(value_size), swapped);
    append_i32(out, 0, swapped);
    append_name_ref(out, struct_name, swapped);
    for (std::uint32_t index = 0U; index < kLegacyGuidBytes; ++index) {
        out.push_back(0U);
    }
    out.push_back(0U);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

inline libuasset::NameTable make_names() {
    libuasset::NameTable names;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(GNames[index]);
        names.entries().push_back(std::move(entry));
    }
    return names;
}

inline libuasset::Package make_package(const libuasset::NameTable& names, bool swapped,
                                       std::int32_t ue5) {
    libuasset::Package package;
    package.names = names;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.legacy_ue3_version = 864;
    package.summary.versions.ue4 = kUe4Version;
    package.summary.versions.ue5 = ue5;
    package.summary.versions.licensee = 0;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    return package;
}

inline TypeNode leaf_type(std::uint32_t name) {
    TypeNode node;
    node.name = name;
    return node;
}

inline TypeNode unary_type(std::uint32_t name, std::uint32_t child) {
    TypeNode node;
    node.name = name;
    node.children.push_back(leaf_type(child));
    return node;
}

inline TypeNode map_type(std::uint32_t key, std::uint32_t value) {
    TypeNode node;
    node.name = N_MAP;
    node.children.push_back(leaf_type(key));
    node.children.push_back(leaf_type(value));
    return node;
}

inline TypeNode struct_type(std::uint32_t struct_name, std::uint32_t owner_name) {
    TypeNode node;
    node.name = N_STRUCT;
    TypeNode identity;
    identity.name = struct_name;
    identity.children.push_back(leaf_type(owner_name));
    node.children.push_back(std::move(identity));
    return node;
}

inline libuasset::TypeNameNode make_type_name_node(const TypeNode& source) {
    libuasset::TypeNameNode node;
    node.name = libuasset::NameRef{static_cast<std::int32_t>(source.name), 0};
    node.inner_count = static_cast<std::int32_t>(source.children.size());
    node.name_text = GNames[source.name];
    for (const TypeNode& child : source.children) {
        node.children.push_back(make_type_name_node(child));
    }
    return node;
}

inline libuasset::TaggedPropertyTag make_modern_tag(std::uint32_t name, const TypeNode& type,
                                                    std::uint32_t size, std::uint8_t flags = 0U) {
    libuasset::TaggedPropertyTag tag;
    tag.name = libuasset::NameRef{static_cast<std::int32_t>(name), 0};
    tag.name_text = GNames[name];
    tag.modern = true;
    tag.root_type_name = GNames[type.name];
    tag.type_tree.push_back(make_type_name_node(type));
    tag.size = static_cast<std::int32_t>(size);
    tag.flags = flags;
    tag.has_value_bytes = true;
    tag.value_size = size;
    if ((flags & kFlagBinaryOrNative) != 0U) {
        tag.has_binary_or_native_serialize = true;
    }
    return tag;
}

inline libuasset::TaggedPropertyTag make_legacy_tag(std::uint32_t name, std::uint32_t root_type,
                                                    std::uint32_t inner_type, std::uint32_t size) {
    libuasset::TaggedPropertyTag tag;
    tag.name = libuasset::NameRef{static_cast<std::int32_t>(name), 0};
    tag.name_text = GNames[name];
    tag.modern = false;
    tag.root_type_name = GNames[root_type];
    tag.has_legacy_inner_type = true;
    tag.legacy_inner_type = libuasset::NameRef{static_cast<std::int32_t>(inner_type), 0};
    tag.size = static_cast<std::int32_t>(size);
    tag.has_value_bytes = true;
    tag.value_size = size;
    return tag;
}

inline libuasset::TaggedPropertyTag enable_override(libuasset::TaggedPropertyTag tag) {
    tag.has_extensions = true;
    tag.extension_mask = 0x02U;
    tag.has_overridable_information = true;
    tag.experimental_overridable_logic = true;
    return tag;
}

inline libuasset::ValueResult<libuasset::DecodedPropertyValue>
decode(const libuasset::Package& package, const libuasset::TaggedPropertyTag& tag,
       const std::vector<std::uint8_t>& value) {
    return libuasset::decode_tagged_property_value(package, tag, value, libuasset::ParseLimits{});
}

inline std::string node_text(const libuasset::DecodedPropertyValue& document,
                             const libuasset::ValueTextSpan& span) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return {};
    }
    return std::string(document.text_pool.data() + span.offset, span.length);
}

inline const libuasset::Diagnostic* find_diagnostic(const libuasset::DecodedPropertyValue& document,
                                                    const char* fragment) {
    for (const libuasset::Diagnostic& diagnostic : document.diagnostics) {
        if (diagnostic.message.find(fragment) != std::string::npos) {
            return &diagnostic;
        }
    }
    return nullptr;
}

} // namespace property_value_semantics

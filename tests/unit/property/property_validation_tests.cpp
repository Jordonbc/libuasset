// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include <libuasset/advanced/property/values.h>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kLegacyUe5Version = 1010U;
constexpr std::uint32_t kModernUe5Version = 1018U;
constexpr std::uint8_t kFlagHasArrayIndex = 0x01U;
constexpr std::uint8_t kFlagHasExtensions = 0x04U;
constexpr std::uint8_t kFlagBinaryOrNative = 0x08U;
constexpr std::uint8_t kFlagBoolTrue = 0x10U;
constexpr std::uint8_t kFlagSkippedSerialize = 0x20U;
constexpr std::uint8_t kExtensionOverridable = 0x02U;
constexpr std::uint8_t kExtensionExternal = 0x04U;
constexpr std::uint8_t kExtensionReserved = 0x01U;
constexpr std::uint8_t kExtensionUnknown = 0x08U;
constexpr std::uint32_t kUnknownFlagMask = 0x40U;
constexpr std::uint32_t kInvalidBool32 = 2U;
constexpr std::uint32_t kInvalidOverride = 7U;
constexpr std::int32_t kArrayIndexValue = 2;
constexpr std::int32_t kIntValue = 42;
constexpr std::int32_t kMapReplaceSentinel = -1;
constexpr std::int32_t kMapInvalidRemovalCount = -2;
constexpr std::uint32_t kInvalidOptionalPresence = 2U;
constexpr std::uint32_t kGuidWords = 4U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_COUNT,
    N_VALUE,
    N_INT,
    N_BOOL,
    N_ARRAY,
    N_MAP,
    N_OPTIONAL,
    N_STRUCT,
    N_UNKNOWN_STRUCT,
    N_UNKNOWN_PROPERTY,
    N_OUTER,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "Count",
                                          "Value",
                                          "IntProperty",
                                          "BoolProperty",
                                          "ArrayProperty",
                                          "MapProperty",
                                          "OptionalProperty",
                                          "StructProperty",
                                          "UnknownStruct",
                                          "UnknownFutureProperty",
                                          "MyGame"};

libuasset::NameTable make_names() {
    libuasset::NameTable names;
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(GNames[index]);
        names.entries().push_back(std::move(entry));
    }
    return names;
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = (swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_name_ref(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    append_u32(out, index, swapped);
    append_u32(out, 0U, swapped);
}

void append_guid(std::vector<std::uint8_t>& out, std::uint32_t seed, bool swapped) {
    for (std::uint32_t word = 0U; word < kGuidWords; ++word) {
        append_u32(out, seed + word, swapped);
    }
}

void append_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    append_name_ref(out, N_NONE, swapped);
}

struct TypeNode {
    std::uint32_t name = 0U;
    std::vector<TypeNode> children;
};

void append_type_node(std::vector<std::uint8_t>& out, const TypeNode& node, bool swapped) {
    append_name_ref(out, node.name, swapped);
    append_i32(out, static_cast<std::int32_t>(node.children.size()), swapped);
    for (const TypeNode& child : node.children) {
        append_type_node(out, child, swapped);
    }
}

struct ModernTagSpec {
    std::uint32_t name = N_COUNT;
    TypeNode root;
    std::int32_t size = 0;
    std::uint8_t flags = 0U;
    std::int32_t array_index = 0;
    std::uint8_t extension_mask = 0U;
    std::uint8_t override_operation = 0U;
    std::uint32_t experimental_override = 0U;
    std::uint32_t experimental_external = 0U;
};

void append_modern_tag_header(std::vector<std::uint8_t>& out, const ModernTagSpec& spec,
                              bool swapped) {
    append_name_ref(out, spec.name, swapped);
    append_type_node(out, spec.root, swapped);
    append_i32(out, spec.size, swapped);
    out.push_back(spec.flags);
    if ((spec.flags & kFlagHasArrayIndex) != 0U) {
        append_i32(out, spec.array_index, swapped);
    }
    if ((spec.flags & 0x02U) != 0U) {
        append_guid(out, 0x10203040U, swapped);
    }
    if ((spec.flags & kFlagHasExtensions) != 0U) {
        out.push_back(spec.extension_mask);
        if ((spec.extension_mask & kExtensionOverridable) != 0U) {
            out.push_back(spec.override_operation);
            append_u32(out, spec.experimental_override, swapped);
        }
        if ((spec.extension_mask & kExtensionExternal) != 0U) {
            append_u32(out, spec.experimental_external, swapped);
        }
    }
}

libuasset::PackageFileVersion make_versions(std::uint32_t ue5) {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.legacy_ue3_version = 864;
    versions.ue4 = static_cast<std::int32_t>(kUe4Version);
    versions.ue5 = static_cast<std::int32_t>(ue5);
    versions.licensee = 0;
    return versions;
}

libuasset::ValueResult<libuasset::TaggedPropertyStream>
parse_stream(const std::vector<std::uint8_t>& bytes, bool swapped, std::uint32_t ue5,
             const libuasset::NameTable& names, libuasset::Diagnostics& diagnostics,
             bool class_stream = false) {
    libuasset::PackageFileVersion files = make_versions(ue5);
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    return libuasset::parse_tagged_property_stream(bytes, class_stream, versions, names, limits,
                                                   diagnostics, swapped, true);
}

libuasset::Package make_package(const libuasset::NameTable& names, bool swapped,
                                std::uint32_t ue5) {
    libuasset::Package package;
    package.names = names;
    package.summary.versions = make_versions(ue5);
    package.byte_swapped = swapped;
    return package;
}

libuasset::ValueResult<libuasset::DecodedPropertyValue>
decode_tag(const libuasset::Package& package, const libuasset::TaggedPropertyTag& tag,
           const std::vector<std::uint8_t>& value) {
    return libuasset::decode_tagged_property_value(package, tag, value, libuasset::ParseLimits{});
}

void test_negative_array_index_rejected() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 4;
        spec.flags = kFlagHasArrayIndex;
        spec.array_index = -1;
        std::vector<std::uint8_t> int_value;
        append_i32(int_value, kIntValue, swapped);
        std::vector<std::uint8_t> modern;
        append_modern_tag_header(modern, spec, swapped);
        modern.insert(modern.end(), int_value.begin(), int_value.end());
        append_terminator(modern, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_stream(modern, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->properties.size() == 2U);
            const libuasset::TaggedPropertyTag& tag = parsed->properties.front();
            CHECK(tag.has_array_index && tag.array_index == -1 && tag.value_size == 4U);
            const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode_tag(package, tag, int_value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
            }
        }

        std::vector<std::uint8_t> legacy;
        append_name_ref(legacy, N_COUNT, swapped);
        append_name_ref(legacy, N_INT, swapped);
        append_i32(legacy, 4, swapped);
        append_i32(legacy, -1, swapped);
        legacy.push_back(0U); // HasPropertyGuid = 0.
        legacy.insert(legacy.end(), int_value.begin(), int_value.end());
        append_terminator(legacy, swapped);
        diagnostics = {};
        parsed = parse_stream(legacy, swapped, kLegacyUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->properties.size() == 2U);
            const libuasset::TaggedPropertyTag& tag = parsed->properties.front();
            CHECK(tag.has_array_index && tag.array_index == -1 && tag.value_size == 4U);
            const libuasset::Package package = make_package(names, swapped, kLegacyUe5Version);
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode_tag(package, tag, int_value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
            }
        }
    }
}

void test_array_index_and_bool_skip_rules() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 4;
        spec.flags = kFlagHasArrayIndex;
        spec.array_index = kArrayIndexValue;
        std::vector<std::uint8_t> bytes;
        append_modern_tag_header(bytes, spec, swapped);
        append_i32(bytes, kIntValue, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (!parsed) {
            continue;
        }
        CHECK(parsed->properties.size() == 2U);
        if (parsed->properties.size() != 2U) {
            continue;
        }
        const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
        CHECK(tag.has_array_index && tag.array_index == kArrayIndexValue);
        std::vector<std::uint8_t> value;
        const std::uint64_t value_offset = tag.value_offset;
        const std::uint64_t value_size = tag.value_size;
        CHECK(value_size == sizeof(std::int32_t));
        if (value_offset + value_size > bytes.size()) {
            continue;
        }
        value.assign(bytes.begin() + static_cast<std::ptrdiff_t>(value_offset),
                     bytes.begin() + static_cast<std::ptrdiff_t>(value_offset + value_size));
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            decode_tag(package, tag, value);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(!decoded->nodes.empty());
            if (!decoded->nodes.empty()) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_INT32);
                CHECK(decoded->nodes[0].numeric.value.i32 == kIntValue);
                CHECK(decoded->nodes[0].has_array_index);
                CHECK(decoded->nodes[0].array_index == kArrayIndexValue);
            }
        }

        // BoolTrue metadata on a non-bool tag does not suppress its value bytes.
        ModernTagSpec non_bool;
        non_bool.name = N_VALUE;
        non_bool.root.name = N_INT;
        non_bool.size = 4;
        non_bool.flags = kFlagBoolTrue;
        bytes.clear();
        append_modern_tag_header(bytes, non_bool, swapped);
        append_i32(bytes, kIntValue, swapped);
        append_terminator(bytes, swapped);
        diagnostics = {};
        parsed = parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed && parsed->properties.size() == 2U) {
            const libuasset::TaggedPropertyTag& non_bool_tag = parsed->properties[0];
            CHECK(non_bool_tag.bool_true && non_bool_tag.has_value_bytes &&
                  non_bool_tag.value_size == 4U);
            value.assign(bytes.begin() + static_cast<std::ptrdiff_t>(non_bool_tag.value_offset),
                         bytes.begin() +
                             static_cast<std::ptrdiff_t>(non_bool_tag.value_offset + 4U));
            decoded = decode_tag(package, non_bool_tag, value);
            CHECK(decoded.has_value());
            if (decoded && !decoded->nodes.empty()) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_INT32 &&
                      decoded->nodes[0].numeric.value.i32 == kIntValue);
            }
        }

        // SkippedSerialize takes precedence over BoolTrue and consumes no value bytes.
        ModernTagSpec skipped_bool;
        skipped_bool.name = N_VALUE;
        skipped_bool.root.name = N_BOOL;
        skipped_bool.size = 0;
        skipped_bool.flags = static_cast<std::uint8_t>(kFlagBoolTrue | kFlagSkippedSerialize);
        bytes.clear();
        append_modern_tag_header(bytes, skipped_bool, swapped);
        append_terminator(bytes, swapped);
        diagnostics = {};
        parsed = parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed && parsed->properties.size() == 2U) {
            const libuasset::TaggedPropertyTag& skipped = parsed->properties[0];
            CHECK(skipped.skipped_serialize && skipped.bool_true && !skipped.has_value_bytes);
            const std::vector<std::uint8_t> empty;
            decoded = decode_tag(package, skipped, empty);
            CHECK(decoded.has_value());
            if (decoded && !decoded->nodes.empty()) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_NONE);
                CHECK((decoded->nodes[0].flags & UASSET_VALUE_FLAG_SKIPPED) != 0U);
            }
        }
    }
}

void test_tag_flags_and_extensions() {
    const libuasset::NameTable names = make_names();
    const bool swapped = false;
    {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 0;
        spec.flags = static_cast<std::uint8_t>(kUnknownFlagMask | kFlagSkippedSerialize);
        std::vector<std::uint8_t> bytes;
        append_modern_tag_header(bytes, spec, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed && parsed->properties.size() == 2U) {
            CHECK(parsed->properties[0].has_unknown_flags);
            CHECK(parsed->properties[0].flags == spec.flags);
        }
        CHECK(diagnostics.has_warnings());
    }
    const std::uint8_t invalid_masks[] = {kExtensionReserved, kExtensionUnknown};
    for (const std::uint8_t mask : invalid_masks) {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 0;
        spec.flags = kFlagHasExtensions;
        spec.extension_mask = mask;
        std::vector<std::uint8_t> bytes;
        append_modern_tag_header(bytes, spec, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        CHECK(!parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics).has_value());
    }
    {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 0;
        spec.flags = kFlagHasExtensions;
        spec.extension_mask = kExtensionOverridable;
        spec.override_operation = static_cast<std::uint8_t>(kInvalidOverride);
        std::vector<std::uint8_t> bytes;
        append_modern_tag_header(bytes, spec, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        CHECK(!parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics).has_value());
    }
    {
        ModernTagSpec spec;
        spec.name = N_COUNT;
        spec.root.name = N_INT;
        spec.size = 0;
        spec.flags = kFlagHasExtensions;
        spec.extension_mask = kExtensionOverridable;
        spec.override_operation = 1U;
        spec.experimental_override = kInvalidBool32;
        std::vector<std::uint8_t> bytes;
        append_modern_tag_header(bytes, spec, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        std::vector<std::uint8_t> bytes = {0x04U};
        libuasset::Diagnostics diagnostics;
        CHECK(
            !parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics, true).has_value());
        bytes = {0x02U, static_cast<std::uint8_t>(kInvalidOverride)};
        diagnostics = {};
        CHECK(
            !parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics, true).has_value());
    }
    {
        std::vector<std::uint8_t> legacy;
        append_name_ref(legacy, N_VALUE, swapped);
        append_name_ref(legacy, N_BOOL, swapped);
        append_i32(legacy, 0, swapped);
        append_i32(legacy, 0, swapped);
        legacy.push_back(2U); // Invalid BoolVal.
        legacy.push_back(0U); // HasPropertyGuid.
        append_terminator(legacy, swapped);
        libuasset::Diagnostics diagnostics;
        CHECK(!parse_stream(legacy, swapped, kLegacyUe5Version, names, diagnostics).has_value());
        legacy.clear();
        append_name_ref(legacy, N_VALUE, swapped);
        append_name_ref(legacy, N_BOOL, swapped);
        append_i32(legacy, 1, swapped); // Nonzero tagged Bool Size.
        append_i32(legacy, 0, swapped);
        legacy.push_back(1U);
        legacy.push_back(0U);
        append_terminator(legacy, swapped);
        diagnostics = {};
        CHECK(!parse_stream(legacy, swapped, kLegacyUe5Version, names, diagnostics).has_value());
    }
}

void test_skipped_tag_consumes_no_bytes() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> bytes;
        ModernTagSpec skipped;
        skipped.name = N_COUNT;
        skipped.root.name = N_INT;
        skipped.size = 4;
        skipped.flags = kFlagSkippedSerialize;
        append_modern_tag_header(bytes, skipped, swapped);
        ModernTagSpec next;
        next.name = N_VALUE;
        next.root.name = N_INT;
        next.size = 0;
        append_modern_tag_header(bytes, next, swapped);
        append_terminator(bytes, swapped);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->properties.size() == 3U);
            if (parsed->properties.size() == 3U) {
                CHECK(parsed->properties[0].skipped_serialize &&
                      !parsed->properties[0].has_value_bytes);
                CHECK(parsed->properties[1].name == (libuasset::NameRef{N_VALUE, 0}));
                CHECK(parsed->properties[2].terminator);
            }
        }
        CHECK(diagnostics.has_warnings());
    }
}

void test_container_and_native_struct_validation() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            TypeNode invalid_leaf;
            invalid_leaf.name = N_INT;
            TypeNode bool_child;
            bool_child.name = N_BOOL;
            invalid_leaf.children.push_back(bool_child);
            ModernTagSpec spec;
            spec.name = N_VALUE;
            spec.root.name = N_ARRAY;
            spec.root.children.push_back(invalid_leaf);
            spec.size = 4;
            std::vector<std::uint8_t> bytes;
            append_modern_tag_header(bytes, spec, swapped);
            append_i32(bytes, 0, swapped);
            append_terminator(bytes, swapped);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
            CHECK(parsed.has_value());
            if (parsed && parsed->properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
                const std::vector<std::uint8_t> value = {0U, 0U, 0U, 0U};
                const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                    decode_tag(package, tag, value);
                CHECK(!decoded.has_value());
                if (!decoded) {
                    CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                }
            }
        }
        {
            TypeNode key;
            key.name = N_INT;
            TypeNode map_value;
            map_value.name = N_INT;
            ModernTagSpec spec;
            spec.name = N_VALUE;
            spec.root.name = N_MAP;
            spec.root.children.push_back(key);
            spec.root.children.push_back(map_value);
            spec.size = 8;
            std::vector<std::uint8_t> bytes;
            append_modern_tag_header(bytes, spec, swapped);
            append_i32(bytes, kMapReplaceSentinel, swapped);
            append_i32(bytes, 0, swapped);
            append_terminator(bytes, swapped);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
            CHECK(parsed.has_value());
            if (parsed && parsed->properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
                const std::vector<std::uint8_t> value(bytes.begin() + tag.value_offset,
                                                      bytes.begin() + tag.value_offset +
                                                          tag.value_size);
                const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                    decode_tag(package, tag, value);
                CHECK(decoded.has_value());
                if (decoded && !decoded->nodes.empty()) {
                    CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP);
                    CHECK((decoded->nodes[0].flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) !=
                          0U);
                }
            }
        }
        {
            TypeNode key;
            key.name = N_INT;
            TypeNode map_value;
            map_value.name = N_INT;
            ModernTagSpec spec;
            spec.name = N_VALUE;
            spec.root.name = N_MAP;
            spec.root.children.push_back(key);
            spec.root.children.push_back(map_value);
            spec.size = 8;
            std::vector<std::uint8_t> bytes;
            append_modern_tag_header(bytes, spec, swapped);
            append_i32(bytes, kMapInvalidRemovalCount, swapped);
            append_i32(bytes, 0, swapped);
            append_terminator(bytes, swapped);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
            CHECK(parsed.has_value());
            if (parsed && parsed->properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
                const std::vector<std::uint8_t> value(bytes.begin() + tag.value_offset,
                                                      bytes.begin() + tag.value_offset +
                                                          tag.value_size);
                const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                    decode_tag(package, tag, value);
                CHECK(!decoded.has_value());
                if (!decoded) {
                    CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                }
            }
        }
        {
            TypeNode inner;
            inner.name = N_INT;
            ModernTagSpec spec;
            spec.name = N_VALUE;
            spec.root.name = N_OPTIONAL;
            spec.root.children.push_back(inner);
            spec.size = 4;
            std::vector<std::uint8_t> bytes;
            append_modern_tag_header(bytes, spec, swapped);
            append_u32(bytes, kInvalidOptionalPresence, swapped);
            append_terminator(bytes, swapped);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
            CHECK(parsed.has_value());
            if (parsed && parsed->properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
                const std::vector<std::uint8_t> value(bytes.begin() + tag.value_offset,
                                                      bytes.begin() + tag.value_offset +
                                                          tag.value_size);
                const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                    decode_tag(package, tag, value);
                CHECK(!decoded.has_value());
                if (!decoded) {
                    CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                }
            }
        }
        {
            TypeNode struct_name;
            struct_name.name = N_UNKNOWN_STRUCT;
            ModernTagSpec spec;
            spec.name = N_VALUE;
            spec.root.name = N_STRUCT;
            spec.root.children.push_back(struct_name);
            spec.size = 4;
            spec.flags = kFlagBinaryOrNative;
            std::vector<std::uint8_t> bytes;
            append_modern_tag_header(bytes, spec, swapped);
            append_i32(bytes, kIntValue, swapped);
            append_terminator(bytes, swapped);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                parse_stream(bytes, swapped, kModernUe5Version, names, diagnostics);
            CHECK(parsed.has_value());
            if (parsed && parsed->properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
                const std::vector<std::uint8_t> value(bytes.begin() + tag.value_offset,
                                                      bytes.begin() + tag.value_offset +
                                                          tag.value_size);
                const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                    decode_tag(package, tag, value);
                CHECK(decoded.has_value());
                if (decoded && !decoded->nodes.empty()) {
                    CHECK(decoded->nodes[0].kind == UASSET_VALUE_UNKNOWN);
                    CHECK(decoded->nodes[0].value_size == value.size());
                }
            }
        }
    }
}

} // namespace

int main() {
    test_negative_array_index_rejected();
    test_array_index_and_bool_skip_rules();
    test_tag_flags_and_extensions();
    test_skipped_tag_consumes_no_bytes();
    test_container_and_native_struct_validation();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d property validation check(s) failed\n", GFailures);
    return 1;
}

// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/properties.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_ARRAY,
    N_MAP,
    N_NAME,
    N_INT,
    N_STRUCT,
    N_MYSTRUCT,
    N_MYGAME,
    N_GUID,
    N_FIELD,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",           "/Script/CoreUObject",
                                          "Package",        "Class",
                                          "Object",         "Asset",
                                          "ArrayProperty",  "MapProperty",
                                          "NameProperty",   "IntProperty",
                                          "StructProperty", "MyStruct",
                                          "MyGame",         "TypeGuid",
                                          "Field"};

constexpr std::uint32_t kModernUe4Version = 522U;
constexpr std::uint32_t kModernUe5Version = 1018U;
constexpr std::uint32_t kLegacyUe5Version = 1011U;

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
              bool swapped) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t inner_count,
                   bool swapped) {
    put_name(out, name, 0U, swapped);
    put_u32(out, inner_count, swapped);
}

PackageOwner make_package(const std::vector<std::uint8_t>& payload, bool swapped, bool legacy) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    if (!owner) {
        return owner;
    }
    owner->package.summary.versions.ue4 = static_cast<std::int32_t>(kModernUe4Version);
    owner->package.summary.versions.ue5 =
        static_cast<std::int32_t>(legacy ? kLegacyUe5Version : kModernUe5Version);
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(owner.get(), GNames[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            owner.reset();
            return owner;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(owner.get(), &entry, payload.data(), payload.size(), &index,
                                  nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    owner->package.byte_swapped = swapped;
    return owner;
}

std::vector<std::uint8_t> modern_stream(bool swapped) {
    std::vector<std::uint8_t> stream;
    put_name(stream, N_FIELD, 0U, swapped);
    put_type_node(stream, N_ARRAY, 1U, swapped);
    put_type_node(stream, N_MAP, 2U, swapped);
    put_type_node(stream, N_NAME, 0U, swapped);
    put_type_node(stream, N_INT, 0U, swapped);
    put_u32(stream, 0U, swapped); // Size
    stream.push_back(0U);         // Flags
    put_name(stream, N_NONE, 0U, swapped);
    return stream;
}

std::vector<std::uint8_t> legacy_stream(bool swapped) {
    std::vector<std::uint8_t> stream;
    put_name(stream, N_FIELD, 0U, swapped);
    put_name(stream, N_INT, 0U, swapped);
    put_u32(stream, 0U, swapped); // Size
    put_u32(stream, 0U, swapped); // ArrayIndex
    stream.push_back(0U);         // HasPropertyGuid
    stream.push_back(0U);         // Extension mask
    put_name(stream, N_NONE, 0U, swapped);
    return stream;
}

bool test_modern_type_tree(bool swapped) {
    const std::vector<std::uint8_t> stream = modern_stream(swapped);
    PackageOwner package = make_package(stream, swapped, false);
    CHECK(package != nullptr);
    const uasset_tagged_stream_range range = {0U, stream.size(), 0U, 0U};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_tagged_properties(package.get(), &range, &list, nullptr) ==
          UASSET_OK);
    CHECK(list != nullptr && uasset_tagged_property_list_count(list) == 1U);
    if (list == nullptr) {
        return false;
    }
    uasset_tagged_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.modern == 1U && info.root_type.index == static_cast<std::int32_t>(N_ARRAY));
    CHECK(uasset_tagged_property_list_type_node_count(list, 0U) == 4U);
    CHECK(uasset_tagged_property_list_type_node_count(list, 1U) == 0U);
    CHECK(uasset_tagged_property_list_type_node_count(nullptr, 0U) == 0U);

    struct ExpectedNode {
        std::uint32_t name;
        std::int32_t inner_count;
        std::uint32_t parent;
        std::uint32_t first_child;
        std::uint32_t next_sibling;
        std::uint32_t depth;
    };
    const ExpectedNode expected[4] = {
        {N_ARRAY, 1, UASSET_TAGGED_TYPE_NO_INDEX, 1U, UASSET_TAGGED_TYPE_NO_INDEX, 0U},
        {N_MAP, 2, 0U, 2U, UASSET_TAGGED_TYPE_NO_INDEX, 1U},
        {N_NAME, 0, 1U, UASSET_TAGGED_TYPE_NO_INDEX, 3U, 2U},
        {N_INT, 0, 1U, UASSET_TAGGED_TYPE_NO_INDEX, UASSET_TAGGED_TYPE_NO_INDEX, 2U}};
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        uasset_tagged_type_node_info node;
        std::memset(&node, 0, sizeof(node));
        CHECK(uasset_tagged_property_list_get_type_node(list, 0U, index, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.struct_size == sizeof(node) &&
              node.name.index == static_cast<std::int32_t>(expected[index].name) &&
              node.inner_count == expected[index].inner_count &&
              node.parent_index == expected[index].parent &&
              node.first_child == expected[index].first_child &&
              node.next_sibling == expected[index].next_sibling &&
              node.depth == expected[index].depth);
    }

    uasset_tagged_type_node_info sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_tagged_type_node_info before = sentinel;
    CHECK(uasset_tagged_property_list_get_type_node(list, 0U, 4U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_tagged_property_list_get_type_node(list, 1U, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_tagged_property_list_get_type_node(NULL, 0U, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_tagged_property_list_get_type_node(list, 0U, 0U, NULL, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_property_list_release(list);
    return true;
}

bool test_legacy_type_tree(bool swapped) {
    const std::vector<std::uint8_t> stream = legacy_stream(swapped);
    PackageOwner package = make_package(stream, swapped, true);
    CHECK(package != nullptr);
    const uasset_tagged_stream_range range = {0U, stream.size(), 0U, 0U};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_tagged_properties(package.get(), &range, &list, nullptr) ==
          UASSET_OK);
    CHECK(list != nullptr && uasset_tagged_property_list_count(list) == 1U);
    if (list == nullptr) {
        return false;
    }
    uasset_tagged_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.modern == 0U && info.root_type.index == static_cast<std::int32_t>(N_INT));
    CHECK(uasset_tagged_property_list_type_node_count(list, 0U) == 0U);
    uasset_tagged_type_node_info sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_tagged_type_node_info before = sentinel;
    CHECK(uasset_tagged_property_list_get_type_node(list, 0U, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    uasset_tagged_property_list_release(list);
    return true;
}

std::vector<std::uint8_t> make_tree_stream(const std::vector<std::uint8_t>& tree, bool swapped) {
    std::vector<std::uint8_t> stream;
    put_name(stream, N_FIELD, 0U, swapped);
    stream.insert(stream.end(), tree.begin(), tree.end());
    put_u32(stream, 0U, swapped); // Size
    stream.push_back(0U);         // Flags
    put_name(stream, N_NONE, 0U, swapped);
    return stream;
}

bool parse_fails_with_category(const std::vector<std::uint8_t>& stream, bool swapped,
                               const libuasset::ParseLimits& limits, bool exact_category,
                               libuasset::ErrorCategory category) {
    libuasset::PackageFileVersion versions;
    versions.ue4 = static_cast<std::int32_t>(kModernUe4Version);
    versions.ue5 = static_cast<std::int32_t>(kModernUe5Version);
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView view(versions, custom);
    libuasset::NameTable names;
    names.entries().resize(N_NAME_COUNT);
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        names.entries()[name].name = libuasset::FString::from_ascii(GNames[name]);
    }
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(stream, false, view, names, limits, diagnostics,
                                                swapped);
    if (parsed.has_value()) {
        return false;
    }
    return !exact_category || parsed.error().category == category;
}

bool test_limits_and_malformed() {
    using libuasset::ErrorCategory;
    // Negative InnerCount.
    std::vector<std::uint8_t> tree;
    put_name(tree, N_ARRAY, 0U, false);
    put_u32(tree, 0xFFFFFFFFU, false);
    CHECK(parse_fails_with_category(make_tree_stream(tree, false), false, libuasset::ParseLimits{},
                                    true, ErrorCategory::malformed_property));
    // Excessive InnerCount (overflow/bounded allocation protection).
    tree.clear();
    put_type_node(tree, N_ARRAY, 0x7FFFFFFFU, false);
    CHECK(parse_fails_with_category(make_tree_stream(tree, false), false, libuasset::ParseLimits{},
                                    true, ErrorCategory::malformed_property));
    // Node count limit: root + two children exceeds two-node limit.
    libuasset::ParseLimits node_limits;
    node_limits.max_type_tree_nodes = 2U;
    tree.clear();
    put_type_node(tree, N_ARRAY, 2U, false);
    put_type_node(tree, N_NAME, 0U, false);
    put_type_node(tree, N_INT, 0U, false);
    CHECK(parse_fails_with_category(make_tree_stream(tree, false), false, node_limits, true,
                                    ErrorCategory::malformed_property));
    // Depth limit: root at depth 0, child depth 1, grandchild depth 2, great-grandchild depth 3.
    libuasset::ParseLimits depth_limits;
    depth_limits.max_nesting_depth = 2U;
    tree.clear();
    put_type_node(tree, N_ARRAY, 1U, false);
    put_type_node(tree, N_MAP, 1U, false);
    put_type_node(tree, N_NAME, 1U, false);
    put_type_node(tree, N_INT, 0U, false);
    CHECK(parse_fails_with_category(make_tree_stream(tree, false), false, depth_limits, true,
                                    ErrorCategory::malformed_property));
    // Truncated tree: root declares a child that is absent.
    std::vector<std::uint8_t> truncated;
    put_name(truncated, N_FIELD, 0U, false);
    put_type_node(truncated, N_ARRAY, 1U, false);
    CHECK(parse_fails_with_category(truncated, false, libuasset::ParseLimits{}, false,
                                    ErrorCategory::malformed_property));
    // Negative InnerCount with byte swapping enabled.
    tree.clear();
    put_name(tree, N_ARRAY, 0U, true);
    put_u32(tree, 0xFFFFFFFFU, true);
    CHECK(parse_fails_with_category(make_tree_stream(tree, true), true, libuasset::ParseLimits{},
                                    true, ErrorCategory::malformed_property));
    return true;
}

} // namespace

int main() {
    if (!test_modern_type_tree(false) || !test_modern_type_tree(true)) {
        return 1;
    }
    if (!test_legacy_type_tree(false) || !test_legacy_type_tree(true)) {
        return 1;
    }
    if (!test_limits_and_malformed()) {
        return 1;
    }
    return 0;
}

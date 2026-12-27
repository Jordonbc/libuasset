// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/umg.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_UMG,
    N_WIDGET_TREE,
    N_WIDGET_BP,
    N_WIDGET_BGC,
    N_USER_WIDGET,
    N_WIDGET,
    N_EXPORT,
    N_TARGET,
    N_ROOT_WIDGET,
    N_ALL_WIDGETS,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_INT_PROPERTY,
    N_FUTURE,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "/Script/UMG",
                                     "WidgetTree",
                                     "WidgetBlueprint",
                                     "WidgetBlueprintGeneratedClass",
                                     "UserWidget",
                                     "Widget",
                                     "UMGAsset",
                                     "Target",
                                     "RootWidget",
                                     "AllWidgets",
                                     "ObjectProperty",
                                     "ArrayProperty",
                                     "IntProperty",
                                     "Future"};

constexpr std::uint8_t GSkippedFlag = 0x20U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
    uasset_tagged_stream_range stream{};
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_modern_object_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                std::int32_t ref, bool swapped, bool skipped = false) {
    put_name(out, field, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, skipped ? 0U : 4U, swapped);
    out.push_back(skipped ? GSkippedFlag : 0U);
    if (!skipped)
        put_word(out, static_cast<std::uint32_t>(ref), swapped);
}

void put_modern_object_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                      const std::int32_t* refs, std::size_t count, bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(4U + count * 4U), swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(count), swapped);
    for (std::size_t index = 0U; index < count; ++index)
        put_word(out, static_cast<std::uint32_t>(refs[index]), swapped);
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

Fixture make_fixture(std::uint32_t primary_class_name, std::vector<std::uint8_t> stream,
                     bool swapped) {
    Fixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (fixture.package == nullptr)
        return fixture;
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(fixture.package.get(), GNames[name], &index, nullptr) !=
            UASSET_OK)
            return Fixture{};
    }
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(primary_class_name);
    imported.package_name.index = static_cast<std::int32_t>(N_UMG);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK)
        return Fixture{};
    imported.object_name.index = static_cast<std::int32_t>(N_WIDGET_TREE);
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK)
        return Fixture{};

    fixture.package->package.summary.versions.ue4 = 522;
    fixture.package->package.summary.versions.ue5 = 1018;
    fixture.package->package.byte_swapped = swapped;

    const std::size_t stream_length = stream.size();
    fixture.stream.offset = 0U;
    fixture.stream.length = stream_length;
    fixture.stream.export_index = 0U;
    fixture.stream.class_stream = 1U;
    stream.insert(stream.end(), 4U, 0U); /* absent lazy GUID marker */

    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_EXPORT);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.package.get(), &entry, stream.data(), stream.size(),
                                  &index, nullptr) != UASSET_OK)
        return Fixture{};

    std::vector<std::uint8_t> target_payload(1U, 0U);
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_TARGET);
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(fixture.package.get(), &entry, target_payload.data(),
                                  target_payload.size(), &index, nullptr) != UASSET_OK)
        return Fixture{};
    return fixture;
}

void test_widget_tree_ref_for_class(std::uint32_t class_name, std::uint32_t holder_kind,
                                    bool swapped) {
    std::vector<std::uint8_t> stream;
    stream.push_back(0U); /* class stream root control byte */
    put_modern_object_property(stream, N_WIDGET_TREE, 1, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(class_name, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_umg_widget_tree_ref_info info;
    std::memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_package_decode_umg_widget_tree_ref(fixture.package.get(), 0U, &info, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.holder_kind == holder_kind &&
          info.has_widget_tree == 1U && info.widget_tree_ref == 1);
}

void test_widget_tree_ref_missing_and_skipped(bool skipped, bool swapped) {
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    if (skipped)
        put_modern_object_property(stream, N_WIDGET_TREE, 0, swapped, true);
    /* Unrelated tag remains opaque to UMG readers. */
    put_name(stream, N_FUTURE, swapped);
    put_type_node(stream, N_INT_PROPERTY, 0U, swapped);
    put_word(stream, 4U, swapped);
    stream.push_back(0U);
    put_word(stream, 0x12345678U, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_WIDGET_BP, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_umg_widget_tree_ref_info info;
    std::memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_package_decode_umg_widget_tree_ref(fixture.package.get(), 0U, &info, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.holder_kind == UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT &&
          info.has_widget_tree == 0U && info.widget_tree_ref == 0);
}

void test_widget_tree_ref_errors(bool swapped) {
    std::vector<std::uint8_t> empty_stream;
    empty_stream.push_back(0U);
    put_none(empty_stream, swapped);
    Fixture wrong_class = make_fixture(N_WIDGET_BP, std::move(empty_stream), swapped);
    CHECK(wrong_class.package != nullptr);
    if (wrong_class.package != nullptr) {
        uasset_umg_widget_tree_ref_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_umg_widget_tree_ref(wrong_class.package.get(), 0U, &info,
                                                        nullptr) == UASSET_OK);
        CHECK(info.has_widget_tree == 0U);
        CHECK(uasset_package_decode_umg_widget_tree_ref(NULL, 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_umg_widget_tree_ref(wrong_class.package.get(), 9U, &info,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_umg_widget_tree_ref(wrong_class.package.get(), 0U, NULL,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }

    std::vector<std::uint8_t> duplicate;
    duplicate.push_back(0U);
    put_modern_object_property(duplicate, N_WIDGET_TREE, 1, swapped);
    put_modern_object_property(duplicate, N_WIDGET_TREE, 1, swapped);
    put_none(duplicate, swapped);
    Fixture dup_fixture = make_fixture(N_WIDGET_BP, std::move(duplicate), swapped);
    if (dup_fixture.package != nullptr) {
        uasset_umg_widget_tree_ref_info info;
        std::memset(&info, 0x5A, sizeof(info));
        const uasset_umg_widget_tree_ref_info sentinel = info;
        CHECK(uasset_package_decode_umg_widget_tree_ref(dup_fixture.package.get(), 0U, &info,
                                                        nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    }

    std::vector<std::uint8_t> wrong_type;
    wrong_type.push_back(0U);
    put_name(wrong_type, N_WIDGET_TREE, swapped);
    put_type_node(wrong_type, N_INT_PROPERTY, 0U, swapped);
    put_word(wrong_type, 4U, swapped);
    wrong_type.push_back(0U);
    put_word(wrong_type, 0U, swapped);
    put_none(wrong_type, swapped);
    Fixture type_fixture = make_fixture(N_WIDGET_BGC, std::move(wrong_type), swapped);
    if (type_fixture.package != nullptr) {
        uasset_umg_widget_tree_ref_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_umg_widget_tree_ref(type_fixture.package.get(), 0U, &info,
                                                        nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    std::vector<std::uint8_t> bad_ref;
    bad_ref.push_back(0U);
    put_modern_object_property(bad_ref, N_WIDGET_TREE, 99, swapped);
    put_none(bad_ref, swapped);
    Fixture ref_fixture = make_fixture(N_USER_WIDGET, std::move(bad_ref), swapped);
    if (ref_fixture.package != nullptr) {
        uasset_umg_widget_tree_ref_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_umg_widget_tree_ref(ref_fixture.package.get(), 0U, &info,
                                                        nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

void test_widget_tree_decode(bool swapped) {
    const std::int32_t widgets[] = {1, 0, 1};
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_modern_object_property(stream, N_ROOT_WIDGET, 1, swapped);
    put_modern_object_array_property(stream, N_ALL_WIDGETS, widgets, 3U, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_WIDGET_TREE, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_umg_widget_tree* tree = nullptr;
    CHECK(uasset_package_decode_umg_widget_tree(fixture.package.get(), 0U, &tree, nullptr) ==
          UASSET_OK);
    CHECK(tree != nullptr);
    if (tree != nullptr) {
        uasset_umg_widget_tree_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_umg_widget_tree_get_info(tree, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_root_widget == 1U &&
              info.root_widget_ref == 1 && info.has_all_widgets == 1U &&
              info.all_widgets_count == 3U);
        for (std::uint32_t index = 0U; index < 3U; ++index) {
            std::int32_t ref = -99;
            CHECK(uasset_umg_widget_tree_get_all_widget(tree, index, &ref, nullptr) == UASSET_OK);
            CHECK(ref == widgets[index]);
        }
        std::int32_t ref = -99;
        CHECK(uasset_umg_widget_tree_get_all_widget(tree, 3U, &ref, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_umg_widget_tree_get_all_widget(NULL, 0U, &ref, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_umg_widget_tree_get_info(tree, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_umg_widget_tree_release(tree);
    }
    uasset_umg_widget_tree_release(NULL);

    /* Empty/absent fields succeed with presence flags clear. */
    std::vector<std::uint8_t> empty_stream;
    empty_stream.push_back(0U);
    put_none(empty_stream, swapped);
    Fixture empty = make_fixture(N_WIDGET_TREE, std::move(empty_stream), swapped);
    CHECK(empty.package != nullptr);
    if (empty.package != nullptr) {
        tree = nullptr;
        CHECK(uasset_package_decode_umg_widget_tree(empty.package.get(), 0U, &tree, nullptr) ==
              UASSET_OK);
        CHECK(tree != nullptr);
        if (tree != nullptr) {
            uasset_umg_widget_tree_info info;
            CHECK(uasset_umg_widget_tree_get_info(tree, &info, nullptr) == UASSET_OK);
            CHECK(info.has_root_widget == 0U && info.has_all_widgets == 0U &&
                  info.all_widgets_count == 0U && info.root_widget_ref == 0);
            uasset_umg_widget_tree_release(tree);
        }
    }
}

void test_widget_tree_errors(bool swapped) {
    Fixture holder = make_fixture(N_WIDGET_BP, std::vector<std::uint8_t>{0U}, swapped);
    if (holder.package != nullptr) {
        uasset_umg_widget_tree* tree = nullptr;
        CHECK(uasset_package_decode_umg_widget_tree(holder.package.get(), 0U, &tree, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              tree == nullptr);

        CHECK(uasset_package_decode_umg_widget_tree(NULL, 0U, &tree, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_umg_widget_tree(holder.package.get(), 9U, &tree, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_umg_widget_tree(holder.package.get(), 0U, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    /* Wrong RootWidget type and invalid AllWidgets element reference. */
    std::vector<std::uint8_t> wrong_root;
    wrong_root.push_back(0U);
    put_modern_object_array_property(wrong_root, N_ROOT_WIDGET, NULL, 0U, swapped);
    put_none(wrong_root, swapped);
    Fixture wrong_root_fixture = make_fixture(N_WIDGET_TREE, std::move(wrong_root), swapped);
    if (wrong_root_fixture.package != nullptr) {
        uasset_umg_widget_tree* tree = nullptr;
        CHECK(uasset_package_decode_umg_widget_tree(wrong_root_fixture.package.get(), 0U, &tree,
                                                    nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              tree == nullptr);
    }

    const std::int32_t invalid_widgets[] = {1, 99};
    std::vector<std::uint8_t> bad_all;
    bad_all.push_back(0U);
    put_modern_object_array_property(bad_all, N_ALL_WIDGETS, invalid_widgets, 2U, swapped);
    put_none(bad_all, swapped);
    Fixture bad_all_fixture = make_fixture(N_WIDGET_TREE, std::move(bad_all), swapped);
    if (bad_all_fixture.package != nullptr) {
        uasset_umg_widget_tree* tree = nullptr;
        CHECK(uasset_package_decode_umg_widget_tree(bad_all_fixture.package.get(), 0U, &tree,
                                                    nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              tree == nullptr);
    }

    std::vector<std::uint8_t> wrong_all;
    wrong_all.push_back(0U);
    put_modern_object_property(wrong_all, N_ALL_WIDGETS, 1, swapped);
    put_none(wrong_all, swapped);
    Fixture wrong_all_fixture = make_fixture(N_WIDGET_TREE, std::move(wrong_all), swapped);
    if (wrong_all_fixture.package != nullptr) {
        uasset_umg_widget_tree* tree = nullptr;
        CHECK(uasset_package_decode_umg_widget_tree(wrong_all_fixture.package.get(), 0U, &tree,
                                                    nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              tree == nullptr);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_widget_tree_ref_for_class(N_WIDGET_BP, UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT,
                                       is_swapped);
        test_widget_tree_ref_for_class(
            N_WIDGET_BGC, UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT_GENERATED_CLASS, is_swapped);
        test_widget_tree_ref_for_class(N_USER_WIDGET, UASSET_UMG_WIDGET_HOLDER_USER_WIDGET,
                                       is_swapped);
        test_widget_tree_ref_missing_and_skipped(false, is_swapped);
        test_widget_tree_ref_missing_and_skipped(true, is_swapped);
        test_widget_tree_ref_errors(is_swapped);
        test_widget_tree_decode(is_swapped);
        test_widget_tree_errors(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}

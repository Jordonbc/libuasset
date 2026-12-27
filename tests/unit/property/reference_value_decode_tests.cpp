// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/reference_values.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/property/values.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GFortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
constexpr int32_t GScriptSerializationOffsetVersion = 1010;

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped = false) {
    for (size_t i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3 - i : i) * 8)));
}

void name(std::vector<uint8_t>& out, uint32_t index, uint32_t number = 0, bool swapped = false) {
    word(out, index, swapped);
    word(out, number, swapped);
}

void fstring_ansi(std::vector<uint8_t>& out, const char* text) {
    const size_t length = std::strlen(text);
    word(out, static_cast<uint32_t>(length + 1U));
    out.insert(out.end(), text, text + length + 1U);
}

enum NameIndex : uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_REF,
    N_TARGET,
    N_ASSET,
    N_SOFT,
    N_OBJECT_PROP,
    N_INTERFACE_PROP,
    N_CLASS_PROP,
    N_LEGACY_PATH,
    N_DEFERRED,
    N_TEXT_PROP
};

const char* const GNames[] = {"None",
                              "/Script/CoreUObject",
                              "Package",
                              "Class",
                              "Object",
                              "Holder",
                              "Ref",
                              "Target",
                              "Asset",
                              "SoftObjectProperty",
                              "ObjectProperty",
                              "InterfaceProperty",
                              "ClassProperty",
                              "/Game/Old/Asset",
                              "Deferred",
                              "TextProperty"};

Owner make_package(int32_t ue4 = 522, int32_t ue5 = 1018, bool swapped = false) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = ue4;
    p->package.summary.versions.ue5 = ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    uint32_t index = 0;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    return p;
}

uint32_t add_stream_export(Owner& p, const std::vector<uint8_t>& export_bytes, size_t script_begin,
                           size_t script_end) {
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    if (p->package.summary.versions.ue5 >= GScriptSerializationOffsetVersion) {
        entry.script_serialization_start_offset = static_cast<int64_t>(script_begin);
        entry.script_serialization_end_offset = static_cast<int64_t>(script_end);
    }
    uint32_t index = 0;
    CHECK(uasset_package_add_export(p.get(), &entry, export_bytes.data(), export_bytes.size(),
                                    &index, nullptr) == UASSET_OK);
    return index;
}

void legacy_tag(std::vector<uint8_t>& out, uint32_t prop, uint32_t type, uint32_t size,
                bool swapped = false, bool extension = true) {
    name(out, prop, 0, swapped);
    name(out, type, 0, swapped);
    word(out, size, swapped);
    word(out, 0, swapped); /* array index word */
    out.push_back(0);      /* has property GUID = 0 */
    if (extension)
        out.push_back(0); /* extension mask = 0 */
}

uasset_tagged_stream_range
add_legacy_soft_value_export(Owner& p, const std::vector<uint8_t>& value_bytes, bool swapped) {
    std::vector<uint8_t> stream{0xd1};
    const size_t script_begin = stream.size();
    legacy_tag(stream, N_REF, N_SOFT, static_cast<uint32_t>(value_bytes.size()), swapped, false);
    stream.insert(stream.end(), value_bytes.begin(), value_bytes.end());
    name(stream, N_NONE, 0, swapped);
    const size_t script_end = stream.size();
    word(stream, 0, swapped); /* lazy annotation absent */
    stream.push_back(0xdf);
    const uint32_t export_index = add_stream_export(p, stream, script_begin, script_end);
    return uasset_tagged_stream_range{script_begin, script_end - script_begin, export_index, 0};
}

void test_generalized_reference_legacy() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(522, 1011, swapped);
        if (!p)
            continue;
        std::vector<uint8_t> stream{0xa7};
        const size_t script_begin = stream.size();
        stream.push_back(0); /* class control */
        legacy_tag(stream, N_REF, N_OBJECT_PROP, 4, swapped);
        word(stream, 0xfffffffeU, swapped); /* import index 1 */
        legacy_tag(stream, N_REF, N_INTERFACE_PROP, 4, swapped);
        word(stream, 0U, swapped); /* null */
        legacy_tag(stream, N_REF, N_CLASS_PROP, 4, swapped);
        word(stream, 1U, swapped); /* export index 0 */
        name(stream, N_NONE, 0, swapped);
        const size_t script_end = stream.size();
        word(stream, 0, swapped); /* lazy annotation absent */
        stream.push_back(0xbe);
        add_stream_export(p, stream, script_begin, script_end);
        const uasset_tagged_stream_range range{script_begin, script_end - script_begin, 0, 1};

        uasset_reference_property_value value{};
        CHECK(uasset_package_get_reference_property_value(p.get(), &range, 0, &value, nullptr) ==
              UASSET_OK);
        CHECK(value.property_kind == UASSET_REFERENCE_PROPERTY_OBJECT &&
              value.tag_generation == UASSET_REFERENCE_TAG_LEGACY && value.package_index == -2 &&
              value.reference_kind == UASSET_REFERENCE_IMPORT && value.table_index == 1);
        CHECK(uasset_package_get_reference_property_value(p.get(), &range, 1, &value, nullptr) ==
              UASSET_OK);
        CHECK(value.property_kind == UASSET_REFERENCE_PROPERTY_INTERFACE &&
              value.reference_kind == UASSET_REFERENCE_NULL && value.table_index == -1);
        CHECK(uasset_package_get_reference_property_value(p.get(), &range, 2, &value, nullptr) ==
              UASSET_OK);
        CHECK(value.property_kind == UASSET_REFERENCE_PROPERTY_CLASS && value.package_index == 1 &&
              value.reference_kind == UASSET_REFERENCE_EXPORT && value.table_index == 0);

        /* Out-of-range stored index is corrupt, not dangling. */
        std::vector<uint8_t> bad{0xa7};
        const size_t bad_begin = bad.size();
        bad.push_back(0);
        legacy_tag(bad, N_REF, N_OBJECT_PROP, 4, swapped);
        word(bad, 9U, swapped);
        name(bad, N_NONE, 0, swapped);
        const size_t bad_end = bad.size();
        word(bad, 0, swapped);
        (void)bad_begin;
        // Add a second export with the bad stream.
        uasset_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = N_HOLDER;
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = static_cast<int64_t>(bad_begin);
        entry.script_serialization_end_offset = static_cast<int64_t>(bad_end);
        uint32_t index = 0;
        CHECK(uasset_package_add_export(p.get(), &entry, bad.data(), bad.size(), &index, nullptr) ==
              UASSET_OK);
        const uasset_tagged_stream_range bad_range{bad_begin, bad_end - bad_begin, index, 1};
        CHECK(uasset_package_get_reference_property_value(
                  p.get(), &bad_range, 0, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

void test_numbered_legacy_reference_type() {
    /* A numbered legacy type is not the exact stored root type. */
    Owner numbered = make_package(522, 1011, false);
    if (!numbered)
        return;
    std::vector<uint8_t> stream{0xb1};
    const size_t script_begin = stream.size();
    stream.push_back(0);
    name(stream, N_REF, 0, false);
    name(stream, N_OBJECT_PROP, 1, false);
    word(stream, 4U, false);
    word(stream, 0U, false);
    stream.push_back(0);
    stream.push_back(0);
    word(stream, 0U, false);
    name(stream, N_NONE, 0, false);
    const size_t script_end = stream.size();
    word(stream, 0U, false);
    add_stream_export(numbered, stream, script_begin, script_end);
    const uasset_tagged_stream_range range{script_begin, script_end - script_begin, 0, 1};
    uasset_reference_property_value value{};
    CHECK(uasset_package_get_reference_property_value(numbered.get(), &range, 0, &value, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
}

void test_soft_path_historical() {
    /* Legacy FName + FString path (UE4 >= 514, UE5 < 1007). */
    {
        Owner p = make_package(522, 1006);
        if (!p)
            return;
        std::vector<uint8_t> wire;
        name(wire, N_LEGACY_PATH);
        fstring_ansi(wire, "Sub/Obj");
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), wire.data(), wire.size(), &out,
                                                     nullptr) == UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING &&
              out.table_index == -1 && out.legacy_asset_path.index == N_LEGACY_PATH &&
              out.sub_path.data != nullptr && std::string(out.sub_path.data) == "Sub/Obj" &&
              std::string(out.rendered_path.data) == "/Game/Old/Asset:Sub/Obj");
        uasset_soft_path_decoded_release(&out);
    }
    /* Legacy FString-only path (UE4 < 514). */
    {
        Owner p = make_package(513, 1006);
        if (!p)
            return;
        std::vector<uint8_t> wire;
        fstring_ansi(wire, "/Game/Old/Asset.Asset");
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), wire.data(), wire.size(), &out,
                                                     nullptr) == UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_LEGACY_FSTRING_ONLY &&
              out.full_path.data != nullptr &&
              std::string(out.full_path.data) == "/Game/Old/Asset.Asset" &&
              std::string(out.rendered_path.data) == "/Game/Old/Asset.Asset");
        uasset_soft_path_decoded_release(&out);
        /* A modern value must not be guessed for this version. */
        const uint8_t bad[] = {1, 2, 3, 4};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), bad, sizeof(bad), &out, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }
    /* Modern pre-192 compatibility subpath with trailing NUL trimming. */
    {
        Owner p = make_package(522, 1010);
        if (!p)
            return;
        p->package.summary.custom_versions.set(GFortnite, 191);
        std::vector<uint8_t> wire;
        name(wire, N_LEGACY_PATH);
        name(wire, N_ASSET);
        word(wire, 5U); /* bytes incl. trailing NUL */
        wire.push_back('P');
        wire.push_back('a');
        wire.push_back('t');
        wire.push_back('h');
        wire.push_back(0);
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), wire.data(), wire.size(), &out,
                                                     nullptr) == UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_MODERN &&
              (out.flags & UASSET_SOFT_PATH_FLAG_HISTORICAL_SUBPATH) != 0U &&
              (out.flags & UASSET_SOFT_PATH_FLAG_RAW_SUBPATH_WIRE) != 0U &&
              (out.flags & UASSET_SOFT_PATH_FLAG_TRAILING_NUL_COMPAT) != 0U &&
              out.sub_path.data != nullptr && std::string(out.sub_path.data) == "Path" &&
              out.raw_sub_path_wire.data != nullptr && out.raw_sub_path_wire.length == 9U &&
              std::memcmp(out.raw_sub_path_wire.data, wire.data() + 16U, 9U) == 0 &&
              std::string(out.rendered_path.data) == "/Game/Old/Asset.Asset:Path");
        uasset_soft_path_decoded_release(&out);
        const std::vector<uint8_t> trailing_inline = [&]() {
            std::vector<uint8_t> bytes = wire;
            bytes.push_back(0U);
            return bytes;
        }();
        CHECK(uasset_package_decode_soft_path_compat(p.get(), trailing_inline.data(),
                                                     trailing_inline.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    }
    /* Modern direct UTF-8 path and indexed table selection. */
    {
        Owner p = make_package(522, 1018);
        if (!p)
            return;
        p->package.summary.custom_versions.set(GFortnite, 193);
        std::vector<uint8_t> wire;
        name(wire, N_LEGACY_PATH);
        name(wire, N_ASSET);
        word(wire, 3U);
        wire.push_back('s');
        wire.push_back('u');
        wire.push_back('b');
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), wire.data(), wire.size(), &out,
                                                     nullptr) == UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_MODERN && out.table_index == -1 &&
              out.sub_path.data != nullptr && std::string(out.sub_path.data) == "sub");
        uasset_soft_path_decoded_release(&out);

        libuasset::SoftObjectPath entry_path;
        entry_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        entry_path.package_name = {N_LEGACY_PATH, 0};
        entry_path.asset_name = {N_ASSET, 2};
        entry_path.sub_path.bytes = "indexed";
        p->package.soft_object_paths.entries.push_back(entry_path);
        p->package.summary.soft_object_paths_count = 1;
        const uint8_t indexed[] = {0, 0, 0, 0};
        uasset_soft_path_decoded indexed_out{};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), indexed, sizeof(indexed),
                                                     &indexed_out, nullptr) == UASSET_OK);
        CHECK(indexed_out.table_index == 0 && indexed_out.asset_name.index == N_ASSET &&
              indexed_out.asset_name.number == 2 && indexed_out.sub_path.data != nullptr &&
              std::string(indexed_out.sub_path.data) == "indexed");
        uasset_soft_path_decoded_release(&indexed_out);
        const uint8_t out_of_range[] = {1, 0, 0, 0};
        CHECK(uasset_package_decode_soft_path_compat(p.get(), out_of_range, sizeof(out_of_range),
                                                     &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(uasset_package_decode_soft_path_compat(p.get(), wire.data(), wire.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    }
    /* Tagged legacy soft path property selection. */
    {
        Owner p = make_package(522, 1006);
        if (!p)
            return;
        std::vector<uint8_t> stream{0xd1};
        const size_t script_begin = stream.size();
        legacy_tag(stream, N_REF, N_SOFT, 8U + 4U + 8U, false, false);
        name(stream, N_LEGACY_PATH);
        fstring_ansi(stream, "Sub/Obj");
        name(stream, N_NONE);
        const size_t script_end = stream.size();
        word(stream, 0);
        stream.push_back(0xdf);
        add_stream_export(p, stream, script_begin, script_end);
        const uasset_tagged_stream_range range{script_begin, script_end - script_begin, 0, 0};
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_get_soft_path_property_compat(p.get(), &range, 0, &out, nullptr) ==
              UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING &&
              out.sub_path.data != nullptr && std::string(out.sub_path.data) == "Sub/Obj");
        uasset_soft_path_decoded_release(&out);
    }
}

void test_soft_path_compat_indexed_pre_list_and_malformed() {
    constexpr int32_t kPreSoftPathListUe5 = 1007;
    for (const bool swapped : {false, true}) {
        Owner p = make_package(522, kPreSoftPathListUe5, swapped);
        if (!p)
            continue;
        p->package.summary.custom_versions.set(GFortnite, 193);
        libuasset::SoftObjectPath entry;
        entry.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        entry.package_name = {N_LEGACY_PATH, 1};
        entry.asset_name = {N_ASSET, 2};
        entry.sub_path.bytes = "indexed";
        p->package.soft_object_paths.entries.push_back(entry);
        p->package.summary.soft_object_paths_count = 1;

        std::vector<uint8_t> index_bytes;
        word(index_bytes, 0U, swapped);
        uasset_soft_path_decoded out{};
        CHECK(uasset_package_decode_soft_path_compat(
                  p.get(), index_bytes.data(), index_bytes.size(), &out, nullptr) == UASSET_OK);
        CHECK(out.encoding == UASSET_SOFT_PATH_ENCODING_MODERN && out.table_index == 0 &&
              out.package_name.index == N_LEGACY_PATH && out.package_name.number == 1 &&
              out.asset_name.index == N_ASSET && out.asset_name.number == 2 &&
              out.sub_path.data != nullptr && std::string(out.sub_path.data) == "indexed");
        uasset_soft_path_decoded_release(&out);

        const uasset_tagged_stream_range range =
            add_legacy_soft_value_export(p, index_bytes, swapped);
        uasset_soft_path_decoded property_out{};
        CHECK(uasset_package_get_soft_path_property_compat(p.get(), &range, 0, &property_out,
                                                           nullptr) == UASSET_OK);
        CHECK(property_out.table_index == 0 && property_out.asset_name.number == 2 &&
              property_out.sub_path.data != nullptr &&
              std::string(property_out.sub_path.data) == "indexed");
        uasset_soft_path_decoded_release(&property_out);

        std::vector<uint8_t> out_of_range;
        word(out_of_range, 1U, swapped);
        CHECK(uasset_package_decode_soft_path_compat(p.get(), out_of_range.data(),
                                                     out_of_range.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        std::vector<uint8_t> negative_index;
        word(negative_index, 0xffffffffU, swapped);
        CHECK(uasset_package_decode_soft_path_compat(p.get(), negative_index.data(),
                                                     negative_index.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(uasset_package_decode_soft_path_compat(p.get(), index_bytes.data(), 3U, &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        std::vector<uint8_t> trailing = index_bytes;
        trailing.push_back(0U);
        CHECK(uasset_package_decode_soft_path_compat(p.get(), trailing.data(), trailing.size(),
                                                     &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

        p->package.summary.soft_object_paths_count = 2;
        CHECK(uasset_package_decode_soft_path_compat(p.get(), index_bytes.data(),
                                                     index_bytes.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = -1;
        CHECK(uasset_package_decode_soft_path_compat(p.get(), index_bytes.data(),
                                                     index_bytes.size(), &out,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = 1;
    }
}

void test_soft_path_table_before_summary_version_gate() {
    constexpr int32_t kPreSoftPathListUe5 = 1007;
    for (const bool swapped : {false, true}) {
        Owner p = make_package(522, kPreSoftPathListUe5, swapped);
        if (!p)
            continue;
        libuasset::SoftObjectPath entry_path;
        entry_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        entry_path.package_name = {N_LEGACY_PATH, 0};
        entry_path.asset_name = {N_ASSET, 2};
        entry_path.sub_path.bytes = "indexed";
        p->package.soft_object_paths.entries.push_back(entry_path);
        p->package.summary.soft_object_paths_count = 1;

        std::vector<uint8_t> index_bytes;
        word(index_bytes, 0U, swapped);
        const uasset_tagged_stream_range range =
            add_legacy_soft_value_export(p, index_bytes, swapped);
        uasset_error error{};
        uasset_property_value* decoded = nullptr;
        CHECK(uasset_package_decode_property_value(p.get(), &range, 0, &decoded, &error) ==
                  UASSET_OK &&
              decoded != nullptr);
        if (decoded != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(decoded, 0, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_SOFT_OBJECT_REF && info.table_index == 0 &&
                  info.has_soft_path_names != 0U &&
                  info.soft_package_name.index == static_cast<int32_t>(N_LEGACY_PATH) &&
                  info.soft_asset_name.index == static_cast<int32_t>(N_ASSET) &&
                  info.soft_asset_name.number == 2);
            uasset_property_value_release(decoded);
        }

        std::vector<uint8_t> out_of_range_bytes;
        word(out_of_range_bytes, 1U, swapped);
        const uasset_tagged_stream_range out_of_range =
            add_legacy_soft_value_export(p, out_of_range_bytes, swapped);
        CHECK(uasset_package_decode_property_value(p.get(), &out_of_range, 0, &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);

        std::vector<uint8_t> negative_index_bytes;
        word(negative_index_bytes, 0xffffffffU, swapped);
        const uasset_tagged_stream_range negative_index =
            add_legacy_soft_value_export(p, negative_index_bytes, swapped);
        CHECK(uasset_package_decode_property_value(p.get(), &negative_index, 0, &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);

        const uasset_tagged_stream_range truncated =
            add_legacy_soft_value_export(p, std::vector<uint8_t>{0U, 0U, 0U}, swapped);
        CHECK(uasset_package_decode_property_value(p.get(), &truncated, 0, &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);

        p->package.summary.soft_object_paths_count = 2;
        CHECK(uasset_package_decode_property_value(p.get(), &range, 0, &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = -1;
        CHECK(uasset_package_decode_property_value(p.get(), &range, 0, &decoded, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = 1;
    }
}

void test_number_options_and_lazy_annotation_swapped() {
    Owner p = make_package(522, 1018, true);
    if (!p)
        return;
    /* Big-endian: AlwaysSign=1, UseGrouping=1, Rounding=2, ints 5,6,7,8. */
    std::vector<uint8_t> bytes;
    word(bytes, 1U, true);
    word(bytes, 1U, true);
    bytes.push_back(2U);
    word(bytes, 5U, true);
    word(bytes, 6U, true);
    word(bytes, 7U, true);
    word(bytes, 8U, true);
    uasset_number_formatting_options options{};
    size_t consumed = 0;
    CHECK(uasset_ftext_decode_number_formatting_options(p.get(), bytes.data(), bytes.size(), 1,
                                                        &options, &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == bytes.size() && options.always_sign == 1 && options.use_grouping == 1 &&
          options.rounding_mode == 2 && options.minimum_integral_digits == 5 &&
          options.maximum_integral_digits == 6 && options.minimum_fractional_digits == 7 &&
          options.maximum_fractional_digits == 8);
    const std::vector<uint8_t> without_always{bytes.begin() + 4, bytes.end()};
    CHECK(uasset_ftext_decode_number_formatting_options(p.get(), without_always.data(),
                                                        without_always.size(), 0, &options,
                                                        &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == without_always.size() && options.always_sign_serialized == 0 &&
          options.use_grouping == 1 && options.rounding_mode == 2 &&
          options.minimum_integral_digits == 5);

    /* Big-endian lazy GUID annotation with nonzero GUID. */
    std::vector<uint8_t> annotation;
    word(annotation, 1U, true);
    word(annotation, 0x11223344U, true);
    word(annotation, 0x55667788U, true);
    word(annotation, 0x99aabbccU, true);
    word(annotation, 0xddeeff00U, true);
    annotation.push_back(0x6f); /* trailing native bytes */
    uasset_lazy_guid_annotation guid{};
    CHECK(uasset_package_decode_lazy_guid_annotation(p.get(), annotation.data(), annotation.size(),
                                                     &guid, nullptr) == UASSET_OK);
    CHECK(guid.has_guid == 1 && guid.consumed == 20 && guid.guid_words[0] == 0x11223344U &&
          guid.guid_words[3] == 0xddeeff00U);
    std::vector<uint8_t> bad_marker;
    word(bad_marker, 2U, true);
    CHECK(uasset_package_decode_lazy_guid_annotation(p.get(), bad_marker.data(), bad_marker.size(),
                                                     &guid,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> truncated_guid;
    word(truncated_guid, 1U, true);
    for (int index = 0; index < 8; ++index)
        truncated_guid.push_back(0U);
    CHECK(uasset_package_decode_lazy_guid_annotation(p.get(), truncated_guid.data(),
                                                     truncated_guid.size(), &guid,
                                                     nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
}

void test_ftext_options_without_always_sign() {
    Owner p = make_package(522, 1018);
    if (!p)
        return;
    std::vector<uint8_t> value;
    word(value, 0U);     /* flags */
    value.push_back(4U); /* AsNumber */
    value.push_back(3U); /* FFormatArgumentValue::Double */
    word(value, 0x54442d18U);
    word(value, 0x400921fbU);
    word(value, 1U);     /* bHasFormatOptions */
    word(value, 1U);     /* UseGrouping */
    value.push_back(4U); /* RoundingMode */
    word(value, 1U);
    word(value, 1U);
    word(value, 4U);
    word(value, 6U);
    fstring_ansi(value, "en-US");

    /* Auto gate fails closed; generic property decode preserves opaque bytes. */
    std::vector<uint8_t> stream{0xc3};
    const size_t begin = stream.size();
    stream.push_back(0); /* root control */
    name(stream, N_REF);
    name(stream, N_TEXT_PROP);
    word(stream, 0); /* no type children */
    word(stream, static_cast<uint32_t>(value.size()));
    stream.push_back(0);
    stream.insert(stream.end(), value.begin(), value.end());
    name(stream, N_NONE);
    const size_t end = stream.size();
    word(stream, 0); /* lazy annotation */
    stream.push_back(0xcf);
    add_stream_export(p, stream, begin, end);
    const uasset_tagged_stream_range range{begin, end - begin, 0, 1};
    uasset_property_value* decoded = nullptr;
    uasset_error error{};
    const uasset_status status =
        uasset_package_decode_property_value(p.get(), &range, 0, &decoded, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "ftext options decode failed: %s (%s)\n", error.message,
                     error.section);
        ++Failures;
        return;
    }
    uasset_value_node_info root_info{};
    CHECK(decoded != nullptr);
    if (decoded == nullptr)
        return;
    CHECK(uasset_property_value_get_node(decoded, 0, &root_info, nullptr) == UASSET_OK &&
          root_info.kind == UASSET_VALUE_UNKNOWN &&
          uasset_property_value_diagnostic_count(decoded) > 0U);
    uasset_property_value_release(decoded);
    decoded = nullptr;

    /* Explicit absent gate selects the AlwaysSign-less options layout. */
    uasset_ftext_decode_gates gates{};
    gates.struct_size = sizeof(gates);
    size_t consumed = 0;
    CHECK(uasset_package_decode_ftext_value(p.get(), value.data(), value.size(), &gates, &decoded,
                                            &consumed, nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          decoded == nullptr);
    gates.options_always_sign = UASSET_FTEXT_GATE_ABSENT;
    CHECK(uasset_package_decode_ftext_value(p.get(), value.data(), value.size(), &gates, &decoded,
                                            &consumed, nullptr) == UASSET_OK &&
          decoded != nullptr && consumed == value.size());
    if (decoded == nullptr)
        return;
    CHECK(uasset_property_value_get_node(decoded, 0, &root_info, nullptr) == UASSET_OK &&
          root_info.kind == UASSET_VALUE_TEXT && root_info.text_history == 4);
    uasset_value_node_info info{};
    bool saw_options = false;
    bool saw_rounding = false;
    for (uint32_t index = 0; index < uasset_property_value_node_count(decoded); ++index) {
        CHECK(uasset_property_value_get_node(decoded, index, &info, nullptr) == UASSET_OK);
        uasset_string label{};
        if (uasset_property_value_get_property_name(decoded, index, &label, nullptr) == UASSET_OK) {
            if (label.length == 7 && std::memcmp(label.data, "Options", 7) == 0 &&
                info.kind == UASSET_VALUE_STRUCT && info.child_count == 6U)
                saw_options = true;
            if (label.length == 12 && std::memcmp(label.data, "RoundingMode", 12) == 0 &&
                info.kind == UASSET_VALUE_INT8 && info.numeric.value.i8 == 4)
                saw_rounding = true;
            uasset_string_release(&label);
        }
    }
    CHECK(saw_options);
    CHECK(saw_rounding);
    uasset_property_value_release(decoded);
}
} // namespace

int main() {
    test_generalized_reference_legacy();
    test_numbered_legacy_reference_type();
    test_soft_path_historical();
    test_soft_path_compat_indexed_pre_list_and_malformed();
    test_soft_path_table_before_summary_version_gate();
    test_number_options_and_lazy_annotation_swapped();
    test_ftext_options_without_always_sign();
    return Failures == 0 ? 0 : 1;
}

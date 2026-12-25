#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/soft_path_property.h>

namespace {

int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

constexpr lu_custom_version_key GFortniteMain{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
constexpr int32_t GSubpathsMaintainNuls = 193;
constexpr int32_t GFirstModernPath = 1007;
constexpr int32_t GPathIndex = 2;
constexpr char GIndexedUtf8[] = "\xc3\xa9\x00";
constexpr std::array<uint8_t, 4> GIndexBytes{2, 0, 0, 0};
constexpr std::array<uint8_t, 4> GNegativeIndex{0xff, 0xff, 0xff, 0xff};
constexpr std::array<uint8_t, 4> GOutOfRangeIndex{3, 0, 0, 0};
constexpr std::array<uint8_t, 20> GInlineNull{};
constexpr uint8_t GPrefix = 0xb1;
constexpr uint8_t GNativeTail = 0xa4;

enum NameIndex : uint32_t {
    NNone,
    NCore,
    NPackage,
    NClass,
    NObject,
    NExport,
    NValue,
    NSoftProperty,
    NTargetPackage,
    NTargetAsset
};
constexpr const char* GNames[] = {
    "None",   "/Script/CoreUObject", "Package",       "Class",  "Object", "IndexedSoftAsset",
    "Target", "SoftObjectProperty",  "/Game/Example", "Example"};

using PackageHandle = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using BytesHandle = std::unique_ptr<uint8_t, decltype(&lu_buffer_release)>;

/** Generate the tag header independently of libuasset's codecs. */
void word(std::vector<uint8_t>& out, uint32_t n) {
    for (unsigned int i = 0; i < sizeof(uint32_t); ++i)
        out.push_back(static_cast<uint8_t>(n >> (i * 8U)));
}

std::array<uint8_t, 4> wire_word(uint32_t value, bool swapped) {
    std::array<uint8_t, 4> bytes{};
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<uint8_t>(value >> ((swapped ? 3U - i : i) * 8U));
    return bytes;
}

void name(std::vector<uint8_t>& out, NameIndex n) {
    word(out, n);
    word(out, 0);
}

PackageHandle fixture_context() {
    PackageHandle package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    if (!package)
        return package;
    CHECK(lu_package_declare_custom_version(package.get(), GFortniteMain, GSubpathsMaintainNuls,
                                            nullptr) == LU_OK);
    for (size_t i = 0; i < std::size(GNames); ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(lu_package_add_name(package.get(), GNames[i], &index, nullptr) == LU_OK &&
              index == i);
    }
    return package;
}

/** Seed the soft-path table in producer state, since callers intentionally
 * cannot edit the archive's dependency-sensitive table via the public API. */
PackageHandle indexed_fixture(std::vector<uint8_t>& payload) {
    PackageHandle source = fixture_context();
    if (!source)
        return source;

    libuasset::SoftObjectPath null;
    source->package.soft_object_paths.entries.push_back(null);
    libuasset::SoftObjectPath other;
    other.package_name = {NTargetPackage, 0};
    other.asset_name = {NTargetAsset, 1};
    other.sub_path.bytes = "Other";
    source->package.soft_object_paths.entries.push_back(other);
    libuasset::SoftObjectPath chosen = other;
    chosen.asset_name.number = 2;
    chosen.sub_path.bytes.assign(GIndexedUtf8, sizeof(GIndexedUtf8) - 1);
    source->package.soft_object_paths.entries.push_back(chosen);

    payload.push_back(GPrefix);
    const size_t script_start = payload.size();
    payload.push_back(0);
    name(payload, NValue);
    name(payload, NSoftProperty);
    word(payload, 0); /* type node, no children */
    word(payload, sizeof(int32_t));
    payload.push_back(0);
    payload.insert(payload.end(), GIndexBytes.begin(), GIndexBytes.end());
    name(payload, NNone);
    const size_t script_end = payload.size();
    word(payload, 0); /* UObject lazy GUID marker, outside tagged stream */
    payload.push_back(GNativeTail);

    lu_import_info imp{};
    uint32_t index = 0;
    imp.class_package.index = NCore;
    imp.class_name.index = NPackage;
    imp.object_name.index = NCore;
    CHECK(lu_package_add_import(source.get(), &imp, &index, nullptr) == LU_OK && index == 0);
    imp.class_name.index = NClass;
    imp.outer_index = -1;
    imp.object_name.index = NObject;
    CHECK(lu_package_add_import(source.get(), &imp, &index, nullptr) == LU_OK && index == 1);
    lu_export_info exp{};
    exp.class_index = -2;
    exp.object_name.index = NExport;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = static_cast<int64_t>(script_start);
    exp.script_serialization_end_offset = static_cast<int64_t>(script_end);
    CHECK(lu_package_add_export(source.get(), &exp, payload.data(), payload.size(), &index,
                                nullptr) == LU_OK &&
          index == 0);

    uint8_t* raw = nullptr;
    size_t size = 0;
    lu_error error;
    const lu_status status = lu_package_write_memory(source.get(), nullptr, &raw, &size, &error);
    BytesHandle saved(raw, lu_buffer_release);
    if (status != LU_OK) {
        std::fprintf(stderr, "Indexed fixture save: %s\n", error.message);
        ++GFailures;
        return PackageHandle(nullptr, lu_package_release);
    }
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    PackageHandle reopened(lu_package_open_memory(saved.get(), size, &options, &error),
                           lu_package_release);
    if (!reopened) {
        std::fprintf(stderr, "Indexed fixture open: %s\n", error.message);
        ++GFailures;
    }
    return reopened;
}

void indexed_roundtrip() {
    std::vector<uint8_t> golden;
    PackageHandle p = indexed_fixture(golden);
    if (!p)
        return;
    CHECK(lu_package_soft_object_path_count(p.get()) == 3);
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw_list = nullptr;
    CHECK(lu_package_read_export_properties(p.get(), 0, &frame, &raw_list, nullptr) == LU_OK &&
          lu_tagged_property_list_count(raw_list) == 1);
    lu_tagged_property_list_release(raw_list);

    lu_soft_path_value path{};
    CHECK(lu_package_get_soft_path_property(p.get(), &frame.stream, 0, &path, nullptr) == LU_OK);
    CHECK(path.table_index == GPathIndex && path.package_name.index == NTargetPackage &&
          path.asset_name.index == NTargetAsset && path.asset_name.number == 2 &&
          path.sub_path.length == sizeof(GIndexedUtf8) - 1 && path.sub_path.data &&
          std::memcmp(path.sub_path.data, GIndexedUtf8, sizeof(GIndexedUtf8) - 1) == 0);
    lu_string_release(&path.sub_path);

    std::array<unsigned char, sizeof(path)> sentinel{};
    std::memcpy(sentinel.data(), &path, sizeof(path));
    CHECK(lu_package_decode_soft_path_value(p.get(), GNegativeIndex.data(), GNegativeIndex.size(),
                                            &path, nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(lu_package_decode_soft_path_value(p.get(), GOutOfRangeIndex.data(),
                                            GOutOfRangeIndex.size(), &path,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(lu_package_decode_soft_path_value(p.get(), GInlineNull.data(), GInlineNull.size(), &path,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(sentinel.data(), &path, sizeof(path)) == 0);
    const uint8_t* bytes = nullptr;
    size_t size = 0;
    CHECK(lu_package_get_export_payload(p.get(), 0, &bytes, &size, nullptr) == LU_OK && bytes &&
          size == golden.size() && std::memcmp(bytes, golden.data(), size) == 0);

    /* Synthetic context validation after the real roundtrip, never writing
     * this deliberately inconsistent header/table back to a package. */
    --p->package.summary.soft_object_paths_count;
    CHECK(lu_package_decode_soft_path_value(p.get(), GIndexBytes.data(), GIndexBytes.size(), &path,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(sentinel.data(), &path, sizeof(path)) == 0);
}

void pre_list_indexed_table_and_malformed() {
    constexpr uint32_t GOutOfRangeIndexValue = 2;
    for (const bool swapped : {false, true}) {
        PackageHandle p = fixture_context();
        if (!p)
            continue;
        p->package.summary.versions.ue5 = GFirstModernPath;
        p->package.summary.byte_swapped = swapped;
        p->package.byte_swapped = swapped;
        libuasset::SoftObjectPath first;
        first.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        first.package_name = {NTargetPackage, 0};
        first.asset_name = {NTargetAsset, 0};
        first.sub_path.bytes = "first";
        p->package.soft_object_paths.entries.push_back(first);
        libuasset::SoftObjectPath second;
        second.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        second.package_name = {NTargetPackage, 1};
        second.asset_name = {NTargetAsset, 2};
        second.sub_path.bytes = "second";
        p->package.soft_object_paths.entries.push_back(second);
        p->package.summary.soft_object_paths_count = 2;

        const std::array<uint8_t, 4> selected = wire_word(1U, swapped);
        lu_soft_path_value path{};
        CHECK(lu_package_decode_soft_path_value(p.get(), selected.data(), selected.size(), &path,
                                                nullptr) == LU_OK);
        CHECK(path.table_index == 1 && path.package_name.index == NTargetPackage &&
              path.package_name.number == 1 && path.asset_name.index == NTargetAsset &&
              path.asset_name.number == 2 && path.sub_path.length == 6 && path.sub_path.data &&
              std::memcmp(path.sub_path.data, "second", 6) == 0);
        lu_string_release(&path.sub_path);

        const std::array<uint8_t, 4> out_of_range = wire_word(GOutOfRangeIndexValue, swapped);
        CHECK(lu_package_decode_soft_path_value(p.get(), out_of_range.data(), out_of_range.size(),
                                                &path, nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        const std::array<uint8_t, 4> negative = wire_word(UINT32_MAX, swapped);
        CHECK(lu_package_decode_soft_path_value(p.get(), negative.data(), negative.size(), &path,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        CHECK(lu_package_decode_soft_path_value(p.get(), selected.data(), 3U, &path, nullptr) ==
              LU_ERROR_MALFORMED_PROPERTY);
        std::array<uint8_t, 5> trailing{};
        std::memcpy(trailing.data(), selected.data(), selected.size());
        CHECK(lu_package_decode_soft_path_value(p.get(), trailing.data(), trailing.size(), &path,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = 1;
        CHECK(lu_package_decode_soft_path_value(p.get(), selected.data(), selected.size(), &path,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = -1;
        CHECK(lu_package_decode_soft_path_value(p.get(), selected.data(), selected.size(), &path,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        p->package.summary.soft_object_paths_count = 2;
    }
}

void raw_layout_boundary() {
    PackageHandle p = fixture_context();
    if (!p)
        return;
    lu_soft_path_value path{};
    p->package.summary.versions.ue5 = GFirstModernPath - 1;
    CHECK(lu_package_decode_soft_path_value(p.get(), GInlineNull.data(), GInlineNull.size(), &path,
                                            nullptr) == LU_ERROR_UNSUPPORTED_VERSION);
    p->package.summary.versions.ue5 = GFirstModernPath;
    CHECK(lu_package_decode_soft_path_value(p.get(), GInlineNull.data(), GInlineNull.size(), &path,
                                            nullptr) == LU_OK);
    CHECK(path.table_index == -1 && path.sub_path.length == 0);
    lu_string_release(&path.sub_path);
}

} // namespace

int main() {
    indexed_roundtrip();
    pre_list_indexed_table_and_malformed();
    raw_layout_boundary();
    return GFailures ? 1 : 0;
}

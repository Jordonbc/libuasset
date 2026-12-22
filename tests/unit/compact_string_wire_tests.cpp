#include "c_api_internal.h"
#include "libuasset/libuasset_compact_string.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
constexpr int32_t GModern = 1012;
constexpr int32_t GLegacy = 1011;
constexpr int32_t GCompatibility = 522;
constexpr size_t GWordWidth = sizeof(uint32_t);
enum NameIndex { None, Script, PackageClass, Class, Object, Asset, Label, Utf8, Ansi };
unsigned GFailures;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Assemble words independently of the library's binary writer. */
void word(std::vector<uint8_t>& wire, uint32_t n, bool swapped) {
    for (size_t i = 0; i < GWordWidth; ++i)
        wire.push_back(static_cast<uint8_t>(n >> ((swapped ? GWordWidth - 1 - i : i) * 8)));
}

/** Build a minimal uncooked package with a single opaque export and exact wire
 * bytes. */
Owner fixture(const std::vector<uint8_t>& wire, bool swapped, bool modern) {
    Owner pkg(lu_package_create(nullptr), lu_package_release);
    CHECK(pkg);
    if (!pkg)
        return pkg;
    pkg->package.summary.versions.ue4 = GCompatibility;
    pkg->package.summary.versions.ue5 = modern ? GModern : GLegacy;
    pkg->package.summary.byte_swapped = swapped;
    pkg->package.byte_swapped = swapped;
    const char* names[]{
        "None",  "/Script/CoreUObject", "Package",        "Class", "Object", "Asset",
        "Label", "Utf8StrProperty",     "AnsiStrProperty"};
    uint32_t index = 0;
    for (const char* name : names)
        CHECK(lu_package_add_name(pkg.get(), name, &index, nullptr) == LU_OK);
    lu_import_info importer{};
    importer.class_package.index = Script;
    importer.class_name.index = PackageClass;
    importer.object_name.index = Script;
    CHECK(lu_package_add_import(pkg.get(), &importer, &index, nullptr) == LU_OK);
    importer.class_name.index = Class;
    importer.outer_index = -1;
    importer.object_name.index = Object;
    CHECK(lu_package_add_import(pkg.get(), &importer, &index, nullptr) == LU_OK);
    lu_export_info item{};
    item.class_index = -2;
    item.object_name.index = Asset;
    item.first_export_dependency = -1;
    CHECK(lu_package_add_export(pkg.get(), &item, wire.data(), wire.size(), &index, nullptr) ==
          LU_OK);
    return pkg;
}

/** Check the exact encoded export after save and reload. */
void verify(uint32_t encoding, bool swapped, bool modern) {
    const bool utf8 = encoding == LU_COMPACT_STRING_UTF8;
    constexpr uint8_t GUtf8From[]{0xc3, 0x89}, GUtf8To[]{0xc3, 0xa9};
    constexpr uint8_t GAnsiFrom[]{0x81, 0x00}, GAnsiTo[]{0xff, 0x00};
    constexpr size_t GLength = sizeof(GUtf8From);
    const uint8_t* from = utf8 ? GUtf8From : GAnsiFrom;
    const uint8_t* to = utf8 ? GUtf8To : GAnsiTo;
    std::vector<uint8_t> wire{0x5a};
    word(wire, Label, swapped);
    word(wire, 0, swapped);
    word(wire, utf8 ? Utf8 : Ansi, swapped);
    word(wire, 0, swapped);
    if (modern)
        word(wire, 0, swapped);
    word(wire, GWordWidth + GLength, swapped);
    if (!modern)
        word(wire, 0, swapped);
    wire.push_back(0);
    if (!modern)
        wire.push_back(0);
    word(wire, GLength, swapped);
    const size_t edit = wire.size();
    wire.insert(wire.end(), from, from + GLength);
    word(wire, None, swapped);
    word(wire, 0, swapped);
    const lu_tagged_stream_range range{1, wire.size() - 1, 0, 0};
    wire.push_back(0xa5);
    Owner pkg = fixture(wire, swapped, modern);
    if (!pkg)
        return;
    uint32_t found = 0;
    size_t count = 0;
    uint8_t* bytes = nullptr;
    const lu_status read = lu_package_get_compact_string_property(pkg.get(), &range, 0, &found,
                                                                  &bytes, &count, nullptr);
    if (modern) {
        CHECK(read == LU_OK && found == encoding && bytes && count == GLength &&
              std::equal(from, from + GLength, bytes));
        CHECK(lu_package_set_compact_string_property(pkg.get(), &range, 0, encoding, to, GLength,
                                                     nullptr) == LU_OK);
        std::copy(to, to + GLength, wire.begin() + static_cast<ptrdiff_t>(edit));
    } else {
        CHECK(read == LU_ERROR_UNSUPPORTED_OPERATION && !bytes);
        CHECK(lu_package_set_compact_string_property(pkg.get(), &range, 0, encoding, to, GLength,
                                                     nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
    }
    lu_buffer_release(bytes);
    bytes = nullptr;
    CHECK(lu_package_write_memory(pkg.get(), nullptr, &bytes, &count, nullptr) == LU_OK);
    Owner loaded(lu_package_open_memory(bytes, count, nullptr, nullptr), lu_package_release);
    lu_buffer_release(bytes);
    CHECK(loaded);
    if (!loaded)
        return;
    const uint8_t* actual = nullptr;
    CHECK(lu_package_get_export_payload(loaded.get(), 0, &actual, &count, nullptr) == LU_OK &&
          actual && count == wire.size() && std::equal(wire.begin(), wire.end(), actual));
    if (modern) {
        bytes = nullptr;
        CHECK(lu_package_get_compact_string_property(loaded.get(), &range, 0, &found, &bytes,
                                                     &count, nullptr) == LU_OK &&
              found == encoding && bytes && count == GLength &&
              std::equal(to, to + GLength, bytes));
        lu_buffer_release(bytes);
    }
}
} // namespace

int main() {
    for (const uint32_t encoding : {LU_COMPACT_STRING_UTF8, LU_COMPACT_STRING_ANSI}) {
        for (const bool swapped : {false, true}) {
            verify(encoding, swapped, true);
            verify(encoding, swapped, false);
        }
    }
    return GFailures != 0;
}

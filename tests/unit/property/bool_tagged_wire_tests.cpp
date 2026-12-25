#include "api/common/c_api_internal.h"
#include <libuasset/advanced/property/bool.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

void put32(std::vector<uint8_t>& bytes, uint32_t n, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        bytes.push_back(static_cast<uint8_t>(n >> ((swapped ? 3 - i : i) * 8)));
}

Owner setup(int32_t version, bool swapped, const std::vector<uint8_t>& wire) {
    Owner p(lu_package_create(nullptr), lu_package_release);
    CHECK(p);
    if (!p)
        return p;
    // The public constructor has a fixed version, so seed this fixture's stored
    // version/byte order here. The accesses and writes use only public calls.
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None",   "/Script/CoreUObject", "Package",  "Class",
                        "Object", "BoolAsset",           "bEnabled", "BoolProperty"};
    uint32_t index = 0;
    for (const char* name : names)
        CHECK(lu_package_add_name(p.get(), name, &index, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    lu_export_info exp{};
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    CHECK(lu_package_add_export(p.get(), &exp, wire.data(), wire.size(), &index, nullptr) == LU_OK);
    return p;
}

void roundtrip(int32_t version, bool swapped, bool malformed) {
    const bool modern = version >= 1012;
    std::vector<uint8_t> wire{0xde, 0xad};
    const auto word = [&](uint32_t n) { put32(wire, n, swapped); };
    word(6);
    word(0);
    word(7);
    word(0);
    if (modern)
        word(0); // Plain Bool type, no children.
    word(0);     // Size, no separate payload.
    if (!modern)
        word(0); // Legacy ArrayIndex.
    const size_t field = wire.size();
    wire.push_back(modern ? 0x10U : (malformed ? 2U : 1U));
    if (!modern) {
        wire.push_back(0); // Legacy no GUID.
        wire.push_back(0); // Legacy no extension.
    }
    word(0);
    word(0);
    const lu_tagged_stream_range range{2, wire.size() - 2, 0, 0};
    wire.push_back(0x80);
    Owner p = setup(version, swapped, wire);
    if (!p)
        return;
    uint8_t v = 89;
    if (malformed) {
        CHECK(lu_package_get_bool_property(p.get(), &range, 0, &v, nullptr) ==
                  LU_ERROR_MALFORMED_PROPERTY &&
              v == 89);
        CHECK(lu_package_set_bool_property(p.get(), &range, 0, 0, nullptr) ==
              LU_ERROR_MALFORMED_PROPERTY);
        const uint8_t* after = nullptr;
        size_t actual_n = 0;
        CHECK(lu_package_get_export_payload(p.get(), 0, &after, &actual_n, nullptr) == LU_OK &&
              after && actual_n == wire.size() && std::equal(wire.begin(), wire.end(), after));
        return;
    }
    CHECK(lu_package_get_bool_property(p.get(), &range, 0, &v, nullptr) == LU_OK && v == 1);
    CHECK(lu_package_set_bool_property(p.get(), &range, 0, 0, nullptr) == LU_OK);
    size_t n = 0;
    uint8_t* saved = nullptr;
    CHECK(lu_package_write_memory(p.get(), nullptr, &saved, &n, nullptr) == LU_OK);
    Owner loaded(lu_package_open_memory(saved, n, nullptr, nullptr), lu_package_release);
    lu_buffer_release(saved);
    CHECK(loaded);
    if (!loaded)
        return;
    CHECK(lu_package_get_bool_property(loaded.get(), &range, 0, &v, nullptr) == LU_OK && v == 0);
    const uint8_t* after = nullptr;
    size_t actual_n = 0;
    wire[field] = 0;
    CHECK(lu_package_get_export_payload(loaded.get(), 0, &after, &actual_n, nullptr) == LU_OK &&
          after && actual_n == wire.size() && std::equal(wire.begin(), wire.end(), after));
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        roundtrip(1011, swapped, false);
        roundtrip(1012, swapped, false);
        roundtrip(1011, swapped, true);
    }
    return Failures ? 1 : 0;
}

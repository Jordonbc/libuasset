// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_reference_property.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr int32_t GStockUE5 = 1018;
constexpr int32_t GPreviousUE5 = 1017;
constexpr int32_t GLegacyTagUE5 = 1011;
constexpr uint32_t GSlotName = 7;
constexpr uint32_t GHardType = 8;
constexpr uint32_t GWeakType = 9;
constexpr uint32_t GLazyType = 10;
constexpr uint32_t GIndexWidth = 4;
unsigned GFailures;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Encode tag/identity words without using the program under test. */
void word(std::vector<uint8_t>& out, uint32_t n, bool swapped) {
    for (size_t i = 0; i < sizeof(n); ++i)
        out.push_back(static_cast<uint8_t>(n >> ((swapped ? sizeof(n) - 1 - i : i) * 8)));
}

/** Synthesize a package with a holder, one local annotation target and two imports. */
Owner fixture(int32_t version, bool swapped, const std::vector<uint8_t>& wire) {
    Owner result(uasset_package_create(nullptr), uasset_package_release);
    CHECK(result);
    if (!result)
        return result;
    result->package.summary.versions.ue5 = version;
    result->package.summary.byte_swapped = swapped;
    result->package.byte_swapped = swapped;
    const char* names[]{"None",
                        "/Script/CoreUObject",
                        "Package",
                        "Class",
                        "Object",
                        "Holder",
                        "Target",
                        "Ref",
                        "ObjectProperty",
                        "WeakObjectProperty",
                        "LazyObjectProperty"};
    uint32_t index = 0;
    for (const char* name : names)
        CHECK(uasset_package_add_name(result.get(), name, &index, nullptr) == UASSET_OK);
    uasset_import_info i{};
    i.class_package.index = 1;
    i.class_name.index = 2;
    i.object_name.index = 1;
    CHECK(uasset_package_add_import(result.get(), &i, &index, nullptr) == UASSET_OK);
    i.class_name.index = 3;
    i.object_name.index = 4;
    i.outer_index = -1;
    CHECK(uasset_package_add_import(result.get(), &i, &index, nullptr) == UASSET_OK);
    uasset_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(uasset_package_add_export(result.get(), &e, wire.data(), wire.size(), &index, nullptr) ==
          UASSET_OK);
    e.object_name.index = 6;
    // A holder can refer to an entirely opaque export; its runtime class and
    // annotation cannot be guessed by the index codec.
    constexpr uint8_t target[]{0x37, 0x97, 0x30};
    CHECK(uasset_package_add_export(result.get(), &e, target, sizeof(target), &index, nullptr) ==
              UASSET_OK &&
          index == 1);
    return result;
}

struct ReferenceCase {
    uint32_t tag;
    uint32_t kind;
    int32_t before;
    uasset_reference_kind before_kind;
    int32_t before_index;
    int32_t after;
    uasset_reference_kind after_kind;
    int32_t after_index;
};

constexpr ReferenceCase GSamples[]{
    {GHardType, UASSET_OBJECT_REF_PROPERTY_HARD, 0, UASSET_REFERENCE_NULL, -1, -2,
     UASSET_REFERENCE_IMPORT, 1},
    {GHardType, UASSET_OBJECT_REF_PROPERTY_HARD, 2, UASSET_REFERENCE_EXPORT, 1, 0,
     UASSET_REFERENCE_NULL, -1},
    {GWeakType, UASSET_OBJECT_REF_PROPERTY_WEAK, -2, UASSET_REFERENCE_IMPORT, 1, 2,
     UASSET_REFERENCE_EXPORT, 1},
    {GWeakType, UASSET_OBJECT_REF_PROPERTY_WEAK, 0, UASSET_REFERENCE_NULL, -1, -2,
     UASSET_REFERENCE_IMPORT, 1},
    {GLazyType, UASSET_OBJECT_REF_PROPERTY_LAZY, 2, UASSET_REFERENCE_EXPORT, 1, 0,
     UASSET_REFERENCE_NULL, -1},
};

/** Confirm writer boundary and unchanged other bytes for each declared package version. */
void verify(const ReferenceCase& t, int32_t version, bool swapped, bool modern, bool accepted) {
    std::vector<uint8_t> bytes{0x2d};
    word(bytes, GSlotName, swapped);
    word(bytes, 0, swapped);
    word(bytes, t.tag, swapped);
    word(bytes, 0, swapped);
    if (modern)
        word(bytes, 0, swapped);
    word(bytes, GIndexWidth, swapped);
    if (!modern)
        word(bytes, 0, swapped);
    bytes.push_back(0);
    if (!modern)
        bytes.push_back(0);
    const size_t value_start = bytes.size();
    word(bytes, static_cast<uint32_t>(t.before), swapped);
    word(bytes, 0, swapped);
    word(bytes, 0, swapped);
    const uasset_tagged_stream_range range{1, bytes.size() - 1, 0, 0};
    bytes.push_back(0xbe);

    Owner p = fixture(version, swapped, bytes);
    if (!p)
        return;
    uasset_object_ref_property_value value{999, -999, UASSET_REFERENCE_INVALID, -888};
    const uasset_status actual =
        uasset_package_get_object_ref_property(p.get(), &range, 0, &value, nullptr);
    if (accepted) {
        CHECK(actual == UASSET_OK && value.property_kind == t.kind &&
              value.package_index == t.before && value.reference_kind == t.before_kind &&
              value.table_index == t.before_index);
        uasset_tagged_stream_range truncated = range;
        --truncated.length;
        CHECK(uasset_package_get_object_ref_property(p.get(), &truncated, 0, &value, nullptr) !=
                  UASSET_OK &&
              value.package_index == t.before);
        CHECK(uasset_package_set_object_ref_property(p.get(), &truncated, 0, t.kind, t.after,
                                                     nullptr) != UASSET_OK);
        CHECK(uasset_package_set_object_ref_property(p.get(), &range, 0, t.kind, t.after,
                                                     nullptr) == UASSET_OK);
        std::vector<uint8_t> raw;
        word(raw, static_cast<uint32_t>(t.after), swapped);
        std::copy(raw.begin(), raw.end(), bytes.begin() + static_cast<ptrdiff_t>(value_start));
    } else {
        CHECK(actual == UASSET_ERROR_UNSUPPORTED_VERSION && value.property_kind == 999 &&
              value.package_index == -999 && value.table_index == -888);
        CHECK(uasset_package_set_object_ref_property(p.get(), &range, 0, t.kind, t.after,
                                                     nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    }

    uint8_t* file = nullptr;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &file, &size, nullptr) == UASSET_OK);
    Owner reopened(uasset_package_open_memory(file, size, nullptr, nullptr),
                   uasset_package_release);
    uasset_buffer_release(file);
    CHECK(reopened);
    if (!reopened)
        return;
    const uint8_t* payload = nullptr;
    CHECK(uasset_package_get_export_payload(reopened.get(), 0, &payload, &size, nullptr) ==
              UASSET_OK &&
          payload && size == bytes.size() && std::equal(bytes.begin(), bytes.end(), payload));
    if (accepted) {
        value = {};
        CHECK(uasset_package_get_object_ref_property(reopened.get(), &range, 0, &value, nullptr) ==
                  UASSET_OK &&
              value.property_kind == t.kind && value.package_index == t.after &&
              value.reference_kind == t.after_kind && value.table_index == t.after_index);
    }
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        for (const ReferenceCase& t : GSamples)
            verify(t, GStockUE5, swapped, true, true);
        verify(GSamples[0], GPreviousUE5, swapped, true, false);
        verify(GSamples[0], GLegacyTagUE5, swapped, false, false);
    }
    return GFailures != 0;
}

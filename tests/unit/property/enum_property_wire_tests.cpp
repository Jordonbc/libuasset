// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/enum_property.h>

#include <algorithm>
#include <cstdio>
#include <memory>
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

const uasset_enum_member GEnumMembers[] = {{"EStatus::First", 3}, {"EStatus::Second", 5}};

void put32(std::vector<uint8_t>& payload, uint32_t n, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        payload.push_back(static_cast<uint8_t>(n >> ((swapped ? 3 - i : i) * 8)));
}

Owner fixture(int32_t version, bool swapped, const std::vector<uint8_t>& payload) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return p;
    p->package.summary.versions.ue5 = version;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    constexpr const char* names[]{"None",           "/Script/CoreUObject",
                                  "Package",        "Class",
                                  "Object",         "Asset",
                                  "Mode",           "ByteProperty",
                                  "EnumProperty",   "EStatus",
                                  "IntProperty",    "EStatus::First",
                                  "EStatus::Second"};
    uint32_t index = 0;
    for (const auto* name : names)
        CHECK(uasset_package_add_name(p.get(), name, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    uasset_export_info e{};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    CHECK(uasset_package_add_export(p.get(), &e, payload.data(), payload.size(), &index, nullptr) ==
          UASSET_OK);
    return p;
}

enum class Form { plain, attached, strong };

void verify(int32_t version, bool swapped, Form form) {
    const bool modern = version >= 1012;
    const bool plain = form == Form::plain;
    const bool strong = form == Form::strong;
    std::vector<uint8_t> payload{0xbb};
    const auto word = [&](uint32_t n) { put32(payload, n, swapped); };
    word(6);
    word(0);
    word(strong ? 8 : 7);
    word(0);
    if (modern) {
        word(plain ? 0 : (strong ? 2 : 1));
        if (!plain) {
            word(9);
            word(0);
            word(0);
        }
        if (strong) {
            word(10);
            word(0);
            word(0);
        }
        word(plain ? 1 : 8);
        payload.push_back(0);
    } else {
        word(plain ? 1 : 8);
        word(0);
        word(plain ? 0 : 9); // EnumName; None is plain ByteProperty.
        word(0);
        payload.push_back(0); // GUID.
        payload.push_back(0); // Extension.
    }
    const size_t offset = payload.size();
    if (plain) {
        payload.push_back(0xff);
    } else {
        word(11);
        word(0);
    }
    word(0);
    word(0); // None.
    const uasset_tagged_stream_range range{1, payload.size() - 1, 0, 0};
    payload.push_back(0xcc);
    auto p = fixture(version, swapped, payload);
    if (!p)
        return;
    const uint32_t kind = strong ? UASSET_ENUM_STRONG : UASSET_ENUM_BYTE_BACKED;
    const bool expect_underlying = strong && modern;
    if (plain) {
        uint8_t byte = 0;
        CHECK(uasset_package_get_byte_property(p.get(), &range, 0, &byte, nullptr) == UASSET_OK &&
              byte == 0xff);
        CHECK(uasset_package_set_byte_property(p.get(), &range, 0, 0xa0, nullptr) == UASSET_OK);
        payload[offset] = 0xa0;
    } else {
        uasset_stored_enum_value stored{};
        CHECK(uasset_package_get_enum_property(p.get(), &range, 0, &stored, nullptr) == UASSET_OK &&
              stored.kind == kind && stored.entry.index == 11 && stored.entry.number == 0 &&
              stored.has_enum_path == 1U && stored.enum_path.index == 9 &&
              stored.enum_path.number == 0 &&
              stored.has_underlying_type == (expect_underlying ? 1U : 0U) &&
              (!expect_underlying ||
               (stored.underlying_type.index == 10 && stored.underlying_type.number == 0)));
        uasset_enum_schema schema{};
        schema.struct_size = sizeof(schema);
        schema.members = GEnumMembers;
        schema.member_count = 2U;
        uasset_stored_enum_value resolved_raw{};
        uasset_enum_resolved_value resolved{};
        CHECK(uasset_package_get_enum_property_resolved(p.get(), &range, 0, &schema, &resolved_raw,
                                                        &resolved, nullptr) == UASSET_OK &&
              resolved_raw.kind == kind && resolved_raw.entry.index == 11 &&
              resolved_raw.entry.number == 0 && resolved_raw.has_enum_path == 1U &&
              resolved_raw.enum_path.index == 9 &&
              resolved_raw.has_underlying_type == (expect_underlying ? 1U : 0U) &&
              resolved.struct_size == sizeof(resolved) &&
              resolved.resolution == UASSET_ENUM_RESOLUTION_MEMBER && resolved.value == 3);
        uasset_stored_enum_value replacement{};
        replacement.kind = kind;
        replacement.entry = {12, 0x12345678};
        CHECK(uasset_package_set_enum_property(p.get(), &range, 0, replacement, nullptr) ==
              UASSET_OK);
        const std::vector<uint8_t> bytes =
            swapped ? std::vector<uint8_t>{0, 0, 0, 12, 0x12, 0x34, 0x56, 0x78}
                    : std::vector<uint8_t>{12, 0, 0, 0, 0x78, 0x56, 0x34, 0x12};
        std::copy(bytes.begin(), bytes.end(), payload.begin() + static_cast<ptrdiff_t>(offset));
    }
    uint8_t* package = nullptr;
    size_t n = 0;
    CHECK(uasset_package_write_memory(p.get(), nullptr, &package, &n, nullptr) == UASSET_OK);
    Owner loaded(uasset_package_open_memory(package, n, nullptr, nullptr), uasset_package_release);
    uasset_buffer_release(package);
    CHECK(loaded);
    if (!loaded)
        return;
    const uint8_t* actual = nullptr;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(loaded.get(), 0, &actual, &size, nullptr) ==
              UASSET_OK &&
          actual && size == payload.size() && std::equal(payload.begin(), payload.end(), actual));
    if (plain) {
        uint8_t byte = 0;
        CHECK(uasset_package_get_byte_property(loaded.get(), &range, 0, &byte, nullptr) ==
                  UASSET_OK &&
              byte == 0xa0);
    } else {
        uasset_stored_enum_value stored{};
        CHECK(uasset_package_get_enum_property(loaded.get(), &range, 0, &stored, nullptr) ==
                  UASSET_OK &&
              stored.kind == kind && stored.entry.index == 12 &&
              stored.entry.number == 0x12345678 && stored.has_enum_path == 1U &&
              stored.enum_path.index == 9 &&
              stored.has_underlying_type == (expect_underlying ? 1U : 0U) &&
              (!expect_underlying || stored.underlying_type.index == 10));
    }
}
} // namespace

int main() {
    for (const int32_t version : {1011, 1012})
        for (const bool swapped : {false, true})
            for (const auto mode : {Form::plain, Form::attached, Form::strong})
                verify(version, swapped, mode);
    return Failures != 0;
}

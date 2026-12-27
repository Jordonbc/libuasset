// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/field_path.h>
#include <libuasset/advanced/property/soft_path.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/versioning.h"

namespace {
using libuasset::SoftObjectPath;
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)>;

unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : uint32_t {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE_CLASS = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_PACKAGE_NAME = 5,
    N_ASSET = 6,
    N_FUNC = 7,
    N_FUNC_SUFFIX = 8,
    N_SEG_ONE = 9,
    N_SEG_TWO = 10
};

const char* const GNames[] = {
    "None", "/Script/CoreUObject", "Package", "Class", "Object", "PackageName", "Asset",
    "Func", "Func[bHasPayload]",   "SegOne",  "SegTwo"};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < sizeof(value); ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? sizeof(value) - 1 - i : i) * 8)));
}

void name(std::vector<uint8_t>& out, uint32_t index, uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

Owner base_package(bool swapped) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    uint32_t index = 0;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE_CLASS;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    return p;
}

void set_custom(Owner& p, const libuasset::Guid& key, int32_t value) {
    p->package.summary.custom_versions.set(key, value);
}

void test_delegate_encode() {
    for (const bool swapped : {false, true}) {
        for (const int32_t version : {261, 262, 263}) {
            Owner p = base_package(swapped);
            if (!p)
                continue;
            set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, version);
            const uasset_script_delegate_spec unbound{
                sizeof(uasset_script_delegate_spec), 0, {N_NONE, 0}, 0, 0, {0, 0}, nullptr, 0};
            uint8_t* raw = nullptr;
            size_t size = 0;
            CHECK(uasset_package_encode_script_delegate(p.get(), &unbound, &raw, &size, nullptr) ==
                  UASSET_OK);
            Buffer owned(raw, uasset_buffer_release);
            std::vector<uint8_t> expected;
            word(expected, 0U, swapped);
            name(expected, N_NONE, 0, swapped);
            if (version == 262)
                word(expected, 0U, swapped);
            CHECK(size == expected.size() &&
                  (size == 0 || std::memcmp(raw, expected.data(), size) == 0));

            const uasset_script_delegate_spec bound{
                sizeof(uasset_script_delegate_spec), -1, {N_FUNC, 3}, 1, 0, {0, 0}, nullptr, 0};
            raw = nullptr;
            size = 0;
            CHECK(uasset_package_encode_script_delegate(p.get(), &bound, &raw, &size, nullptr) ==
                  UASSET_OK);
            Buffer bound_owner(raw, uasset_buffer_release);
            expected.clear();
            word(expected, static_cast<uint32_t>(-1), swapped);
            name(expected, N_FUNC, 3, swapped);
            if (version == 262)
                word(expected, 0U, swapped);
            CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
        }
    }

    // Version 262 payload marker and bytes.
    Owner p = base_package(false);
    if (p) {
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 262);
        const uint8_t payload[3]{1U, 2U, 3U};
        const uasset_script_delegate_spec bound{sizeof(uasset_script_delegate_spec),
                                                -1,
                                                {N_FUNC, 0},
                                                1,
                                                1,
                                                {0, 0},
                                                payload,
                                                sizeof(payload)};
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_script_delegate(p.get(), &bound, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer owner(raw, uasset_buffer_release);
        std::vector<uint8_t> expected;
        word(expected, static_cast<uint32_t>(-1), false);
        name(expected, N_FUNC, 0, false);
        word(expected, 1U, false);
        expected.insert(expected.end(), payload, payload + sizeof(payload));
        CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
    }
    // Version 263 compact suffix and payload bytes; mismatch refused.
    if (p) {
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 263);
        const uint8_t payload[2]{9U, 8U};
        const uasset_script_delegate_spec bound{sizeof(uasset_script_delegate_spec),
                                                -1,
                                                {N_FUNC_SUFFIX, 0},
                                                1,
                                                1,
                                                {0, 0},
                                                payload,
                                                sizeof(payload)};
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_script_delegate(p.get(), &bound, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer owner(raw, uasset_buffer_release);
        std::vector<uint8_t> expected;
        word(expected, static_cast<uint32_t>(-1), false);
        name(expected, N_FUNC_SUFFIX, 0, false);
        expected.insert(expected.end(), payload, payload + sizeof(payload));
        CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
        const uasset_script_delegate_spec wrong_suffix{sizeof(uasset_script_delegate_spec),
                                                       -1,
                                                       {N_FUNC, 0},
                                                       1,
                                                       1,
                                                       {0, 0},
                                                       payload,
                                                       sizeof(payload)};
        uasset_error error{};
        raw = reinterpret_cast<uint8_t*>(0x1);
        size = 77U;
        CHECK(uasset_package_encode_script_delegate(p.get(), &wrong_suffix, &raw, &size, &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    }
    // Pre-262 payload refused.
    if (p) {
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 261);
        const uint8_t payload[1]{7U};
        const uasset_script_delegate_spec bound{
            sizeof(uasset_script_delegate_spec), -1, {N_FUNC, 0}, 1, 1, {0, 0}, payload, 1};
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_script_delegate(p.get(), &bound, &raw, &size, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
    }
}

void test_multicast_encode() {
    Owner p = base_package(false);
    if (!p)
        return;
    set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 263);
    const uasset_script_delegate_spec entries[] = {
        {sizeof(uasset_script_delegate_spec), -1, {N_FUNC, 0}, 1, 0, {0, 0}, nullptr, 0},
        {sizeof(uasset_script_delegate_spec), 0, {N_FUNC, 0}, 1, 0, {0, 0}, nullptr, 0},
        {sizeof(uasset_script_delegate_spec), -1, {N_FUNC, 1}, 1, 0, {0, 0}, nullptr, 0},
    };
    const uasset_multicast_delegate_spec list{
        sizeof(uasset_multicast_delegate_spec), entries, 3U, {0U}};
    uint8_t* raw = nullptr;
    size_t size = 0;
    CHECK(uasset_package_encode_multicast_delegate(p.get(), &list, &raw, &size, nullptr) ==
          UASSET_OK);
    Buffer owner(raw, uasset_buffer_release);
    std::vector<uint8_t> expected;
    word(expected, 2U, false);
    word(expected, static_cast<uint32_t>(-1), false);
    name(expected, N_FUNC, 0, false);
    word(expected, static_cast<uint32_t>(-1), false);
    name(expected, N_FUNC, 1, false);
    CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
    // Zero entries produces only the count prefix.
    const uasset_multicast_delegate_spec empty{
        sizeof(uasset_multicast_delegate_spec), nullptr, 0U, {0U}};
    raw = nullptr;
    size = 0;
    CHECK(uasset_package_encode_multicast_delegate(p.get(), &empty, &raw, &size, nullptr) ==
          UASSET_OK);
    Buffer empty_owner(raw, uasset_buffer_release);
    CHECK(size == 4U && raw[0] == 0U && raw[1] == 0U && raw[2] == 0U && raw[3] == 0U);
    // Null entries with nonzero count refused.
    const uasset_multicast_delegate_spec bad{
        sizeof(uasset_multicast_delegate_spec), nullptr, 1U, {0U}};
    uasset_error error{};
    CHECK(uasset_package_encode_multicast_delegate(p.get(), &bad, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_field_path_encode() {
    for (const bool swapped : {false, true}) {
        // Gate open through FortniteMain >= 33.
        Owner p = base_package(swapped);
        if (!p)
            continue;
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 33);
        const uasset_name_ref segments[]{{N_SEG_ONE, 0}, {N_SEG_TWO, 0}};
        const uasset_field_path_spec spec{sizeof(uasset_field_path_spec), -1, 2U, segments};
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_field_path_value(p.get(), &spec, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer owner(raw, uasset_buffer_release);
        std::vector<uint8_t> expected;
        word(expected, 2U, swapped);
        name(expected, N_SEG_ONE, 0, swapped);
        name(expected, N_SEG_TWO, 0, swapped);
        word(expected, static_cast<uint32_t>(-1), swapped);
        CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
        // Null owner with zero segments encodes an empty path and null owner.
        const uasset_field_path_spec empty_owner{sizeof(uasset_field_path_spec), 0, 0U, nullptr};
        raw = nullptr;
        size = 0;
        CHECK(uasset_package_encode_field_path_value(p.get(), &empty_owner, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer empty_owner_buffer(raw, uasset_buffer_release);
        expected.clear();
        word(expected, 0U, swapped);
        word(expected, 0U, swapped);
        CHECK(size == 8U && std::memcmp(raw, expected.data(), size) == 0);
        // A null owner with segments is rejected rather than silently dropping them.
        const uasset_field_path_spec ownerless_segments{sizeof(uasset_field_path_spec), 0, 2U,
                                                        segments};
        uasset_error error{};
        raw = reinterpret_cast<uint8_t*>(0x1);
        size = 77U;
        CHECK(uasset_package_encode_field_path_value(p.get(), &ownerless_segments, &raw, &size,
                                                     &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
        // Invalid segment name refused.
        const uasset_name_ref bad_segment[]{uasset_name_ref{999, 0}};
        const uasset_field_path_spec bad_seg{sizeof(uasset_field_path_spec), -1, 1U, bad_segment};
        CHECK(uasset_package_encode_field_path_value(p.get(), &bad_seg, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        // Nonzero segment count requires a segment pointer.
        const uasset_field_path_spec missing_segments{sizeof(uasset_field_path_spec), -1, 1U,
                                                      nullptr};
        CHECK(uasset_package_encode_field_path_value(p.get(), &missing_segments, &raw, &size,
                                                     &error) == UASSET_ERROR_INVALID_ARGUMENT);
        // Unknown version gate refuses a nonzero owner but still emits empty paths.
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 32);
        CHECK(uasset_package_encode_field_path_value(p.get(), &spec, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        raw = nullptr;
        size = 0;
        CHECK(uasset_package_encode_field_path_value(p.get(), &empty_owner, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer no_gate(raw, uasset_buffer_release);
        expected.clear();
        word(expected, 0U, swapped);
        CHECK(size == 4U && std::memcmp(raw, expected.data(), size) == 0);
    }
}

void test_soft_path_encode() {
    for (const bool swapped : {false, true}) {
        Owner p = base_package(swapped);
        if (!p)
            continue;
        p->package.summary.versions.ue5 = 1007;
        set_custom(p, libuasset::kFortniteMainBranchObjectVersionKey, 193);
        p->package.summary.soft_object_paths_count = 0;
        uasset_soft_path_value path{};
        path.table_index = -1;
        path.package_name = {N_PACKAGE_NAME, 0};
        path.asset_name = {N_ASSET, 0};
        char ok_text[] = "ok";
        path.sub_path.data = ok_text;
        path.sub_path.length = 2U;
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &path, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer owner(raw, uasset_buffer_release);
        std::vector<uint8_t> expected;
        name(expected, N_PACKAGE_NAME, 0, swapped);
        name(expected, N_ASSET, 0, swapped);
        word(expected, 2U, swapped);
        expected.push_back('o');
        expected.push_back('k');
        CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
        // Null path uses None names and an empty sub-path.
        uasset_soft_path_value null_path{};
        null_path.table_index = -1;
        null_path.package_name = {N_NONE, 0};
        null_path.asset_name = {N_NONE, 0};
        raw = nullptr;
        size = 0;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &null_path, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer null_owner(raw, uasset_buffer_release);
        expected.clear();
        name(expected, N_NONE, 0, swapped);
        name(expected, N_NONE, 0, swapped);
        word(expected, 0U, swapped);
        CHECK(size == expected.size() && std::memcmp(raw, expected.data(), size) == 0);
        // Invalid UTF-8 refused.
        char invalid_text[] = {static_cast<char>(0xff), '\0'};
        path.sub_path.data = invalid_text;
        path.sub_path.length = 1U;
        uasset_error error{};
        CHECK(uasset_package_encode_soft_path_value(p.get(), &path, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        // Indexed form.
        p->package.summary.soft_object_paths_count = 2;
        p->package.soft_object_paths.entries.clear();
        p->package.soft_object_paths.entries.resize(2U);
        for (SoftObjectPath& entry : p->package.soft_object_paths.entries) {
            entry.variant = SoftObjectPath::Variant::modern_direct;
            entry.package_name = {N_PACKAGE_NAME, 0};
            entry.asset_name = {N_ASSET, 0};
        }
        uasset_soft_path_value indexed{};
        indexed.table_index = 1;
        raw = nullptr;
        size = 0;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &indexed, &raw, &size, nullptr) ==
              UASSET_OK);
        Buffer indexed_owner(raw, uasset_buffer_release);
        expected.clear();
        word(expected, 1U, swapped);
        CHECK(size == 4U && std::memcmp(raw, expected.data(), size) == 0);
        indexed.table_index = 2;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &indexed, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        indexed.table_index = -1;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &indexed, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        // Version gate refused.
        p->package.summary.versions.ue5 = 1006;
        CHECK(uasset_package_encode_soft_path_value(p.get(), &indexed, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
    }
}
} // namespace

int main() {
    test_delegate_encode();
    test_multicast_encode();
    test_field_path_encode();
    test_soft_path_encode();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}

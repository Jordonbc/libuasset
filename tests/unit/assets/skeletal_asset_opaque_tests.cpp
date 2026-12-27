// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/raw.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

using world_asset_fixture::PackageOwner;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kCountNameIndex = 5U;
constexpr std::uint32_t kIntTypeIndex = 6U;
constexpr std::uint32_t kIntValue = 1234U;
constexpr std::uint32_t kWordBytes = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::size_t kOpaqueTailSize = 5U;

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordBytes; ++index) {
        const std::uint32_t byte = swapped ? kWordBytes - 1U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (kBitsPerByte * byte)) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

std::vector<std::uint8_t> build_payload(bool swapped, std::size_t& script_end,
                                        std::size_t& native_tail_offset) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, kCountNameIndex, swapped);
    put_name(payload, kIntTypeIndex, swapped);
    put_word(payload, 0U, swapped);
    put_word(payload, kWordBytes, swapped);
    payload.push_back(0U);
    put_word(payload, kIntValue, swapped);
    put_name(payload, 0U, swapped);
    script_end = payload.size();
    put_word(payload, 0U, swapped);
    native_tail_offset = payload.size();
    payload.insert(payload.end(), {0x91U, 0x82U, 0x73U, 0x64U, 0x55U});
    return payload;
}

void test_skeletal_asset_opaque_preservation_both_endian() {
    const char* const classes[] = {"Skeleton", "SkeletalMesh"};
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool swap = swapped != 0;
        for (const char* class_name : classes) {
            std::size_t script_end = 0U;
            std::size_t native_tail_offset = 0U;
            const std::vector<std::uint8_t> payload =
                build_payload(swap, script_end, native_tail_offset);
            PackageOwner package = world_asset_fixture::make_class_package(
                "/Script/Engine", class_name, payload, static_cast<int64_t>(script_end),
                {"Count", "IntProperty"});
            CHECK(package != nullptr);
            if (package == nullptr) {
                continue;
            }
            package->package.byte_swapped = swap;
            package->package.summary.byte_swapped = swap;
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            std::string class_path = std::string("/Script/Engine.") + class_name;
            CHECK(uasset_asset_classify_class_path(class_path.c_str(), &classification, nullptr) ==
                  UASSET_OK);
            const std::uint32_t expected_family = std::strcmp(class_name, "Skeleton") == 0
                                                      ? UASSET_ASSET_FAMILY_SKELETON
                                                      : UASSET_ASSET_FAMILY_SKELETAL_MESH;
            CHECK(classification.family == expected_family &&
                  classification.has_native_prefix == 1U &&
                  classification.has_opaque_native_block == 1U);

            uasset_asset_export_inspection info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.family == expected_family && info.has_property_frame == 1U);
            CHECK(info.native_tail_offset == native_tail_offset);
            CHECK(info.has_opaque_native_block == 1U &&
                  info.opaque_native_offset == native_tail_offset &&
                  info.opaque_native_size == kOpaqueTailSize);
            CHECK(uasset_asset_export_validate_layout(&info, nullptr) == UASSET_OK);
            if (expected_family == UASSET_ASSET_FAMILY_SKELETAL_MESH) {
                CHECK(info.opaque_is_cooked_only == 1U);
                CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) ==
                      UASSET_ERROR_UNSUPPORTED_COOKED);
            } else {
                CHECK(info.opaque_is_cooked_only == 0U);
                CHECK(uasset_asset_export_validate_uncooked(&info, nullptr) == UASSET_OK);
            }
            const std::uint8_t* raw = nullptr;
            std::size_t raw_size = 0U;
            CHECK(uasset_package_get_export_payload(package.get(), 0U, &raw, &raw_size, nullptr) ==
                  UASSET_OK);
            CHECK(raw_size == payload.size() &&
                  (raw_size == 0U || std::memcmp(raw, payload.data(), raw_size) == 0));
        }
    }
}

} // namespace

int main() {
    test_skeletal_asset_opaque_preservation_both_endian();
    if (GFailures == 0) {
        std::printf("[PASS] unit.skeletal_asset_opaque\n");
        return 0;
    }
    std::fprintf(stderr, "%d skeletal opaque check(s) failed\n", GFailures);
    return 1;
}

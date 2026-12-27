// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/static_mesh_reader.h>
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

constexpr std::uint8_t kGlobalStrip = 0x0FU;
constexpr std::uint8_t kClassStrip = 0xA5U;
constexpr std::uint8_t kUnknownBits = 0x08U;
constexpr std::int32_t kBodySetupRef = -3;
constexpr std::int32_t kNavCollisionRef = -7;
constexpr std::uint32_t kGuidA = 0x11223344U;
constexpr std::uint32_t kGuidB = 0x55667788U;
constexpr std::uint32_t kGuidC = 0x99AABBCCU;
constexpr std::uint32_t kGuidD = 0xDDEEFF00U;
constexpr std::uint32_t kIntPropertyValue = 42U;
constexpr std::uint32_t kIntValueSize = 4U;
constexpr std::uint32_t kTailOpaqueBytes = 3U;
constexpr std::uint32_t kWordBytes = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kNameCountIndex = 5U;
constexpr std::uint32_t kIntTypeIndex = 6U;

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

std::vector<std::uint8_t> build_payload(bool swapped, bool has_nav, bool cooked,
                                        std::size_t& script_end, std::size_t& native_tail_offset) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, kNameCountIndex, swapped);
    put_name(payload, kIntTypeIndex, swapped);
    put_word(payload, 0U, swapped); /* Modern child count. */
    put_word(payload, kIntValueSize, swapped);
    payload.push_back(0U); /* Flags. */
    put_word(payload, kIntPropertyValue, swapped);
    put_name(payload, 0U, swapped); /* None terminator. */
    script_end = payload.size();
    put_word(payload, 0U, swapped); /* Lazy GUID marker false. */
    native_tail_offset = payload.size();
    payload.push_back(kGlobalStrip);
    payload.push_back(kClassStrip);
    put_word(payload, cooked ? 1U : 0U, swapped);
    put_word(payload, static_cast<std::uint32_t>(kBodySetupRef), swapped);
    if (has_nav) {
        put_word(payload, static_cast<std::uint32_t>(kNavCollisionRef), swapped);
    }
    put_word(payload, kGuidA, swapped);
    put_word(payload, kGuidB, swapped);
    put_word(payload, kGuidC, swapped);
    put_word(payload, kGuidD, swapped);
    payload.push_back(0x11U);
    payload.push_back(0x22U);
    payload.push_back(0x33U);
    return payload;
}

void test_package_static_mesh_inspection_both_endian() {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool swap = swapped != 0;
        for (int has_nav = 0; has_nav <= 1; ++has_nav) {
            for (int cooked = 0; cooked <= 1; ++cooked) {
                std::size_t script_end = 0U;
                std::size_t native_tail_offset = 0U;
                const std::vector<std::uint8_t> payload =
                    build_payload(swap, has_nav != 0, cooked != 0, script_end, native_tail_offset);
                PackageOwner package = world_asset_fixture::make_class_package(
                    "/Script/Engine", "StaticMesh", payload, static_cast<int64_t>(script_end),
                    {"Count", "IntProperty"});
                CHECK(package != nullptr);
                if (package == nullptr) {
                    continue;
                }
                package->package.byte_swapped = swap;
                package->package.summary.byte_swapped = swap;
                std::vector<std::uint8_t> before;
                const std::uint8_t* raw = nullptr;
                std::size_t raw_size = 0U;
                CHECK(uasset_package_get_export_payload(package.get(), 0U, &raw, &raw_size,
                                                        nullptr) == UASSET_OK);
                if (raw != nullptr && raw_size != 0U) {
                    before.assign(raw, raw + raw_size);
                }
                uasset_static_mesh_export_inspection info;
                std::memset(&info, 0, sizeof(info));
                CHECK(uasset_package_inspect_static_mesh_export(package.get(), 0U,
                                                                static_cast<uint8_t>(has_nav),
                                                                &info, nullptr) == UASSET_OK);
                CHECK(info.struct_size == sizeof(info) &&
                      info.family == UASSET_ASSET_FAMILY_STATIC_MESH);
                CHECK(info.has_property_frame == 1U && info.has_static_mesh_prefix == 1U);
                CHECK(info.global_strip_flags == kGlobalStrip &&
                      info.class_strip_flags == kClassStrip);
                CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 1U &&
                      info.needed_for_cooking_strip_flag == 1U &&
                      info.unknown_global_bits == kUnknownBits &&
                      info.has_unknown_global_bits == 1U);
                CHECK(info.b_cooked == (uint8_t)(cooked != 0 ? 1U : 0U));
                CHECK(info.has_nav_collision_ref == (uint8_t)(has_nav != 0 ? 1U : 0U));
                CHECK(info.body_setup_ref == kBodySetupRef);
                CHECK(info.nav_collision_ref == (has_nav != 0 ? kNavCollisionRef : 0));
                CHECK(info.lighting_guid_words[0] == kGuidA &&
                      info.lighting_guid_words[1] == kGuidB &&
                      info.lighting_guid_words[2] == kGuidC &&
                      info.lighting_guid_words[3] == kGuidD);
                CHECK(info.tagged_property_count == 1U);
                CHECK(info.payload_size == payload.size());
                CHECK(info.native_tail_offset == native_tail_offset);
                CHECK(info.native_tail_size == payload.size() - native_tail_offset);
                CHECK(info.opaque_tail_offset == native_tail_offset + info.prefix_consumed_size);
                CHECK(info.opaque_tail_size == kTailOpaqueBytes);
                CHECK(info.has_opaque_native_tail == 1U);
                const std::uint8_t* after = nullptr;
                std::size_t after_size = 0U;
                CHECK(uasset_package_get_export_payload(package.get(), 0U, &after, &after_size,
                                                        nullptr) == UASSET_OK);
                CHECK(after_size == before.size() &&
                      (after_size == 0U || std::memcmp(after, before.data(), after_size) == 0));
                uasset_static_mesh_native_info native;
                std::memset(&native, 0, sizeof(native));
                CHECK(uasset_static_mesh_native_decode(
                          static_cast<uint8_t>(swapped), payload.data() + native_tail_offset,
                          payload.size() - native_tail_offset, static_cast<uint8_t>(has_nav),
                          &native, nullptr) == UASSET_OK);
                CHECK(native.editor_only_strip_flag == 1U &&
                      native.unknown_global_bits == kUnknownBits &&
                      native.has_unknown_global_bits == 1U);
            }
        }
    }
}

void test_export_inspection_errors() {
    std::size_t script_end = 0U;
    std::size_t native_tail_offset = 0U;
    const std::vector<std::uint8_t> payload =
        build_payload(false, true, false, script_end, native_tail_offset);
    PackageOwner material = world_asset_fixture::make_class_package(
        "/Script/Engine", "Material", payload, static_cast<int64_t>(script_end),
        {"Count", "IntProperty"});
    CHECK(material != nullptr);
    if (material != nullptr) {
        uasset_static_mesh_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_static_mesh_export(material.get(), 0U, 1U, &info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    uasset_static_mesh_export_inspection info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_inspect_static_mesh_export(nullptr, 0U, 0U, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspect_static_mesh_export(nullptr, 0U, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_package_static_mesh_inspection_both_endian();
    test_export_inspection_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.static_mesh_export\n");
        return 0;
    }
    std::fprintf(stderr, "%d static mesh export check(s) failed\n", GFailures);
    return 1;
}

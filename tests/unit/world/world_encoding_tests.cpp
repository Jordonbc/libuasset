// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;
/** Reduced limits proving generated-name count is bounded before traversal. */
constexpr std::size_t kTightContainerElementLimit = 1U;
constexpr std::size_t kTightSectionEntryLimit = 1U;
constexpr std::size_t kOversizedNameCount = kTightContainerElementLimit + 1U;
constexpr std::size_t kTightStringCharacterLimit = 1U;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void append_ascii(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text) + 1U);
    append_u32(out, length, swapped);
    out.insert(out.end(), text, text + length);
}

PackageOwner make_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package)
        return package;
    uint32_t index = 0U;
    CHECK(uasset_package_add_name(package.get(), "None", &index, nullptr) == UASSET_OK);
    for (uint32_t i = 0U; i < 2U; ++i) {
        uasset_import_info import{};
        import.class_package.index = 0;
        import.class_name.index = 0;
        import.object_name.index = 0;
        import.outer_index = 0;
        CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.byte_swapped = swapped;
    return package;
}

struct FStringOwner {
    uasset_fstring_value* value = nullptr;
    ~FStringOwner() {
        uasset_fstring_release(value);
    }
};

FStringOwner make_ascii_string(const char* text) {
    FStringOwner owner;
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_ANSI;
    view.units = std::strlen(text);
    view.ansi = reinterpret_cast<const std::uint8_t*>(text);
    CHECK(uasset_fstring_create(&view, &owner.value, nullptr) == UASSET_OK);
    return owner;
}

void test_world_native(bool swapped) {
    PackageOwner package = make_package(swapped);
    uint8_t* out = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    /* Loading/saving: PersistentLevel plus empty ExtraReferencedObjects/StreamingLevels. */
    CHECK(uasset_package_encode_world_native(package.get(), 0U, -2, nullptr, 0U, 0, nullptr, &out,
                                             &size, &error) == UASSET_OK);
    std::vector<std::uint8_t> expected;
    append_u32(expected, static_cast<std::uint32_t>(-2), swapped);
    append_u32(expected, 0U, swapped);
    append_u32(expected, 0U, swapped);
    CHECK(out != nullptr && size == expected.size() &&
          std::memcmp(out, expected.data(), size) == 0);
    uasset_buffer_release(out);
    out = nullptr;
    size = 0U;

    /* Non-loading: FURL has no verified codec, so nonempty URL input fails closed. */
    const int32_t levels[2] = {-1, -2};
    const FStringOwner url = make_ascii_string("Map");
    out = nullptr;
    size = 0U;
    CHECK(uasset_package_encode_world_native(package.get(), 1U, -1, levels, 2U, -2, url.value, &out,
                                             &size, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(out == nullptr && size == 0U);
    CHECK(uasset_package_encode_world_native(package.get(), 1U, -1, levels, 2U, -2, nullptr, &out,
                                             &size, &error) == UASSET_OK);
    expected.clear();
    append_u32(expected, static_cast<std::uint32_t>(-1), swapped);
    append_u32(expected, 2U, swapped);
    append_u32(expected, static_cast<std::uint32_t>(-1), swapped);
    append_u32(expected, static_cast<std::uint32_t>(-2), swapped);
    append_u32(expected, static_cast<std::uint32_t>(-2), swapped);
    CHECK(out != nullptr && size == expected.size() &&
          std::memcmp(out, expected.data(), size) == 0);
    uasset_buffer_release(out);

    /* Atomic failures and gates. */
    uint8_t sentinel = 0xAAU;
    uint8_t* unchanged = &sentinel;
    std::size_t unchanged_size = 77U;
    CHECK(uasset_package_encode_world_native(package.get(), 2U, 0, nullptr, 0U, 0, nullptr,
                                             &unchanged, &unchanged_size,
                                             &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
    CHECK(uasset_package_encode_world_native(package.get(), 0U, 0, levels, 1U, 0, nullptr,
                                             &unchanged, &unchanged_size,
                                             &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
    const int32_t bad_ref = 99;
    CHECK(uasset_package_encode_world_native(package.get(), 1U, 0, &bad_ref, 1U, 0, nullptr,
                                             &unchanged, &unchanged_size,
                                             &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
}

void test_wp_native(bool swapped) {
    PackageOwner package = make_package(swapped);
    uint8_t* out = nullptr;
    std::size_t size = 0U;
    uasset_error error{};

    /* Normal cooked with gated streaming policy. */
    uasset_wp_native_info info{};
    info.struct_size = sizeof(info);
    info.archive_mode = UASSET_WP_NATIVE_ARCHIVE_NORMAL;
    info.has_cooked = 1U;
    info.is_cooked = 1U;
    info.has_cooked_streaming_policy = 1U;
    info.streaming_policy_ref = -1;
    CHECK(uasset_package_encode_world_partition_native(package.get(), &info, 1U, nullptr, 0U, &out,
                                                       &size, &error) == UASSET_OK);
    std::vector<std::uint8_t> expected;
    append_u32(expected, 1U, swapped);
    append_u32(expected, static_cast<std::uint32_t>(-1), swapped);
    CHECK(out != nullptr && size == expected.size() &&
          std::memcmp(out, expected.data(), size) == 0);
    uasset_buffer_release(out);
    out = nullptr;

    /* Un-cooked emits only bCooked. */
    info.is_cooked = 0U;
    info.has_cooked_streaming_policy = 0U;
    info.streaming_policy_ref = 0;
    CHECK(uasset_package_encode_world_partition_native(package.get(), &info, 1U, nullptr, 0U, &out,
                                                       &size, &error) == UASSET_OK);
    expected.clear();
    append_u32(expected, 0U, swapped);
    CHECK(out != nullptr && size == expected.size() &&
          std::memcmp(out, expected.data(), size) == 0);
    uasset_buffer_release(out);
    out = nullptr;

    /* PIE duplicate branch. */
    const FStringOwner cell_a = make_ascii_string("CellA");
    const FStringOwner cell_b = make_ascii_string("CellB");
    const uasset_fstring_value* names[2] = {cell_a.value, cell_b.value};
    uasset_wp_native_info pie{};
    pie.struct_size = sizeof(pie);
    pie.archive_mode = UASSET_WP_NATIVE_ARCHIVE_PIE_DUPLICATE;
    pie.has_external_data_layer_manager = 1U;
    pie.external_data_layer_manager_ref = -1;
    pie.has_streaming_policy = 1U;
    pie.streaming_policy_ref = -2;
    pie.has_generated_package_names = 1U;
    pie.generated_package_name_count = 2U;
    pie.has_is_pie = 1U;
    pie.is_pie = 1U;
    CHECK(uasset_package_encode_world_partition_native(package.get(), &pie, 0U, names, 2U, &out,
                                                       &size, &error) == UASSET_OK);
    expected.clear();
    append_u32(expected, static_cast<std::uint32_t>(-1), swapped);
    append_u32(expected, static_cast<std::uint32_t>(-2), swapped);
    append_u32(expected, 2U, swapped);
    append_ascii(expected, "CellA", swapped);
    append_ascii(expected, "CellB", swapped);
    append_u32(expected, 1U, swapped);
    CHECK(out != nullptr && size == expected.size() &&
          std::memcmp(out, expected.data(), size) == 0);
    uasset_buffer_release(out);

    uint8_t sentinel = 0xAAU;
    uint8_t* unchanged = &sentinel;
    std::size_t unchanged_size = 77U;
    uasset_wp_native_info bad = pie;
    /** Low limits make the second entry invalid only if array validation runs. */
    package->package.limits.max_container_elements = kTightContainerElementLimit;
    package->package.limits.max_section_entries = kTightSectionEntryLimit;
    package->package.limits.max_string_characters = kTightStringCharacterLimit;
    uasset_wp_native_info limited = pie;
    limited.generated_package_name_count = static_cast<std::uint32_t>(kOversizedNameCount);
    unchanged = &sentinel;
    unchanged_size = 77U;
    uasset_error limited_error{};
    CHECK(uasset_package_encode_world_partition_native(
              package.get(), &limited, 0U, names, kOversizedNameCount, &unchanged, &unchanged_size,
              &limited_error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
    CHECK(limited_error.code == UASSET_ERROR_INVALID_ARGUMENT &&
          std::string(limited_error.path) == "WorldPartition.GeneratedNames");
    package->package.limits = libuasset::ParseLimits{};

    bad.generated_package_name_count = 1U;
    CHECK(uasset_package_encode_world_partition_native(package.get(), &bad, 0U, names, 2U,
                                                       &unchanged, &unchanged_size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
    bad = pie;
    bad.external_data_layer_manager_ref = 99;
    CHECK(uasset_package_encode_world_partition_native(package.get(), &bad, 0U, names, 2U,
                                                       &unchanged, &unchanged_size,
                                                       &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
}

void test_actor_metadata_encode() {
    const uint8_t descriptor[1] = {0xAAU};
    uasset_actor_metadata_version version{};
    version.struct_size = sizeof(version);
    version.key_words[0] = 1U;
    version.key_words[1] = 2U;
    version.key_words[2] = 3U;
    version.key_words[3] = 4U;
    version.version = 5;
    uasset_string encoded{};
    uasset_error error{};
    CHECK(uasset_actor_metadata_encode(descriptor, 1U, &version, 1U, &encoded, &error) ==
          UASSET_OK);
    const std::string expected = "AQAAAAEAAAACAAAAAwAAAAQAAAAFAAAAqg==";
    CHECK(encoded.data != nullptr && encoded.length == expected.size() &&
          std::memcmp(encoded.data, expected.data(), expected.size()) == 0);
    uasset_string_release(&encoded);

    uasset_string untouched{};
    untouched.data = const_cast<char*>("keep");
    untouched.length = 4U;
    version.version = -1;
    CHECK(uasset_actor_metadata_encode(descriptor, 1U, &version, 1U, &untouched, &error) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(untouched.length == 4U && std::strcmp(untouched.data, "keep") == 0);
    version.version = 5;
    uasset_actor_metadata_version duplicate[2] = {version, version};
    CHECK(uasset_actor_metadata_encode(descriptor, 1U, duplicate, 2U, &untouched, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    version.struct_size = 1U;
    CHECK(uasset_actor_metadata_encode(descriptor, 1U, &version, 1U, &untouched, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool sw = swapped != 0;
        test_world_native(sw);
        test_wp_native(sw);
    }
    test_actor_metadata_encode();
    return GFailures != 0 ? 1 : 0;
}

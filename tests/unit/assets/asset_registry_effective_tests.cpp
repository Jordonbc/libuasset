// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/asset_registry.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint32_t kPackageFileTag = 0x9E2A83C1U;
constexpr std::uint32_t kEmptyPayloadSize = 13U;
constexpr std::uint32_t kExportEntrySize = 112U;
constexpr std::uint32_t kCoreGuid[4] = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::uint32_t kEditorGuid[4] = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};

struct Writer {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    Writer() = default;
    explicit Writer(bool byte_swapped) : swapped(byte_swapped) {}

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }

    void u16(std::uint16_t value) {
        if (swapped) {
            bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
            bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        } else {
            bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
            bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
        }
    }

    void u32(std::uint32_t value) {
        for (unsigned int index = 0U; index < 4U; ++index) {
            const unsigned int shift = swapped ? 8U * (3U - index) : 8U * index;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }

    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }

    void u64(std::uint64_t value) {
        for (unsigned int index = 0U; index < 8U; ++index) {
            const unsigned int shift = swapped ? 8U * (7U - index) : 8U * index;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }

    void i64(std::int64_t value) {
        u64(static_cast<std::uint64_t>(value));
    }

    void zeros(std::size_t count) {
        for (std::size_t index = 0U; index < count; ++index) {
            bytes.push_back(0U);
        }
    }

    void guid(const std::uint32_t words[4]) {
        for (std::size_t index = 0U; index < 4U; ++index) {
            u32(words[index]);
        }
    }

    void fstring(const char* text) {
        const std::size_t length = std::strlen(text);
        u32(static_cast<std::uint32_t>(length + 1U));
        for (std::size_t index = 0U; index < length; ++index) {
            bytes.push_back(static_cast<std::uint8_t>(text[index]));
        }
        bytes.push_back(0U);
    }

    void name_ref(std::uint32_t index, std::uint32_t number = 0U) {
        u32(index);
        u32(number);
    }

    void name_entry(const char* text) {
        fstring(text);
        u16(0U);
        u16(0U);
    }
};

/** Dependency record selection for the synthetic package. */
enum class DependencyMode {
    pre_521_field_absent,
    present_offset_negative_one,
    present_offset_zero,
    present_offset_out_of_bounds,
    present_record,
    short_import_bits,
    short_soft_bits,
    truncated_import_words
};

struct SectionOffsets {
    std::uint32_t name = 0U;
    std::uint32_t metadata = 0U;
    std::uint32_t imports = 0U;
    std::uint32_t exports = 0U;
    std::uint32_t depends = 0U;
    std::uint32_t soft_refs = 0U;
    std::uint32_t searchable = 0U;
    std::uint32_t ith = 0U;
    std::uint32_t registry = 0U;
    std::uint32_t total_header = 0U;
};

Writer build_summary(std::int32_t ue4, bool swapped, const SectionOffsets& offsets) {
    Writer out(swapped);
    out.u32(kPackageFileTag);
    out.i32(-9);
    out.u32(864U);
    out.i32(ue4);
    out.i32(1018);
    out.u32(0U);
    out.zeros(20U);
    out.u32(offsets.total_header);
    out.u32(2U);
    out.guid(kCoreGuid);
    out.i32(4);
    out.guid(kEditorGuid);
    out.i32(3);
    out.u32(0U); /* PackageName empty FString. */
    out.u32(0U); /* PackageFlags. */
    out.u32(6U);
    out.u32(offsets.name);
    out.u32(0U);
    out.u32(offsets.metadata);
    out.u32(0U); /* LocalizationId empty FString. */
    out.u32(0U);
    out.u32(offsets.metadata);
    out.u32(1U);
    out.u32(offsets.exports);
    out.u32(2U);
    out.u32(offsets.imports);
    out.u32(0U);
    out.u32(offsets.depends);
    out.u32(0U);
    out.u32(offsets.depends);
    out.u32(offsets.metadata);
    out.u32(offsets.depends);
    out.u32(1U);
    out.u32(offsets.soft_refs);
    out.u32(offsets.searchable);
    out.u32(0U); /* ThumbnailTableOffset. */
    out.u32(0U); /* ImportTypeHierarchiesCount. */
    out.u32(offsets.ith);
    out.zeros(16U); /* PersistentGuid. */
    out.i32(1);
    out.i32(1);
    out.i32(6);
    out.zeros(14U);
    out.zeros(14U);
    out.u32(0U);
    out.u32(0U);
    out.u32(0U);
    out.u32(0U);
    out.u32(offsets.registry);
    out.u64(offsets.total_header + kEmptyPayloadSize);
    out.u32(0U);
    out.u32(0U);
    out.i32(-1);
    out.u32(offsets.total_header);
    out.u32(1U);
    out.u64(0xFFFFFFFFFFFFFFFFULL);
    out.u32(0xFFFFFFFFU);
    return out;
}

std::vector<std::uint8_t> build_package(std::int32_t ue4, bool swapped, DependencyMode mode,
                                        bool registry_missing = false) {
    Writer names(swapped);
    names.name_entry("None");
    names.name_entry("/Script/CoreUObject");
    names.name_entry("Class");
    names.name_entry("Object");
    names.name_entry("Package");
    names.name_entry("TV01");

    Writer metadata(swapped);
    metadata.u32(0U);
    metadata.u32(0U);

    Writer imports(swapped);
    imports.name_ref(1U);
    imports.name_ref(4U);
    imports.i32(0);
    imports.name_ref(1U);
    imports.name_ref(0U);
    imports.u32(0U);
    imports.name_ref(1U);
    imports.name_ref(2U);
    imports.i32(-1);
    imports.name_ref(3U);
    imports.name_ref(0U);
    imports.u32(0U);

    const std::size_t summary_size = build_summary(ue4, swapped, SectionOffsets{}).bytes.size();
    SectionOffsets offsets;
    std::size_t cursor = summary_size;
    offsets.name = static_cast<std::uint32_t>(cursor);
    cursor += names.bytes.size();
    offsets.metadata = static_cast<std::uint32_t>(cursor);
    cursor += metadata.bytes.size();
    offsets.imports = static_cast<std::uint32_t>(cursor);
    cursor += imports.bytes.size();
    offsets.exports = static_cast<std::uint32_t>(cursor);
    cursor += kExportEntrySize;
    offsets.depends = static_cast<std::uint32_t>(cursor);
    cursor += 4U;
    offsets.soft_refs = static_cast<std::uint32_t>(cursor);
    cursor += 8U;
    offsets.searchable = static_cast<std::uint32_t>(cursor);
    cursor += 4U;
    offsets.ith = static_cast<std::uint32_t>(cursor);
    cursor += 4U;
    Writer registry_main(swapped);
    Writer registry_dep(swapped);
    if (!registry_missing) {
        offsets.registry = static_cast<std::uint32_t>(cursor);
        const bool has_offset_field = ue4 >= 521;
        const bool record_mode = mode == DependencyMode::present_record ||
                                 mode == DependencyMode::short_import_bits ||
                                 mode == DependencyMode::short_soft_bits ||
                                 mode == DependencyMode::truncated_import_words;
        if (has_offset_field) {
            if (record_mode) {
                registry_main.i64(static_cast<std::int64_t>(cursor + 12U));
            } else if (mode == DependencyMode::present_offset_zero) {
                registry_main.i64(0);
            } else if (mode == DependencyMode::present_offset_out_of_bounds) {
                registry_main.i64(static_cast<std::int64_t>(cursor + 12U));
            } else {
                registry_main.i64(-1);
            }
        }
        registry_main.u32(0U);
        cursor += registry_main.bytes.size();
        if (record_mode) {
            if (mode == DependencyMode::short_import_bits) {
                registry_dep.i32(1); /* Import NumBits shorter than 2 imports. */
                registry_dep.u32(0x1U);
                registry_dep.i32(1);
                registry_dep.u32(0U);
                registry_dep.u32(0U);
            } else if (mode == DependencyMode::short_soft_bits) {
                registry_dep.i32(2);
                registry_dep.u32(0x2U);
                registry_dep.i32(0);  /* Soft NumBits shorter than 1 soft reference. */
                registry_dep.u32(0U); /* ExtraPackageDependencies count (UE5 >= 1013). */
            } else if (mode == DependencyMode::truncated_import_words) {
                registry_dep.i32(2); /* Missing the required word. */
            } else {
                registry_dep.i32(2);    /* ImportUsedInGame NumBits */
                registry_dep.u32(0x2U); /* bit 0 clear, bit 1 set */
                registry_dep.i32(1);    /* SoftPackageUsedInGame NumBits */
                registry_dep.u32(0U);
                registry_dep.u32(0U); /* ExtraPackageDependencies count (UE5 >= 1013). */
            }
            cursor += registry_dep.bytes.size();
        }
    } else {
        offsets.registry = 0U;
    }
    offsets.total_header = static_cast<std::uint32_t>(cursor);
    const std::uint64_t payload_offset = cursor;

    Writer exports(swapped);
    exports.i32(-2);
    exports.i32(0);
    exports.i32(0);
    exports.i32(0);
    exports.name_ref(5U);
    exports.u32(0U);
    exports.u64(kEmptyPayloadSize);
    exports.u64(payload_offset);
    for (unsigned int index = 0U; index < 8U; ++index) {
        exports.u32(0U);
    }
    exports.i32(-1);
    for (unsigned int index = 0U; index < 4U; ++index) {
        exports.u32(0U);
    }
    exports.u64(0U);
    exports.u64(9U);

    Writer depends(swapped);
    depends.u32(0U);
    Writer soft_refs(swapped);
    soft_refs.name_ref(1U);
    Writer searchable(swapped);
    searchable.u32(0U);
    Writer ith(swapped);
    ith.u32(0U);
    Writer payload(swapped);
    payload.u8(0U);
    payload.name_ref(0U);
    payload.u32(0U);
    Writer end_tag(swapped);
    end_tag.u32(kPackageFileTag);

    Writer summary = build_summary(ue4, swapped, offsets);
    std::vector<std::uint8_t> out;
    const std::vector<const std::vector<std::uint8_t>*> sections = {
        &summary.bytes, &names.bytes,         &metadata.bytes,     &imports.bytes,
        &exports.bytes, &depends.bytes,       &soft_refs.bytes,    &searchable.bytes,
        &ith.bytes,     &registry_main.bytes, &registry_dep.bytes, &payload.bytes,
        &end_tag.bytes};
    for (const std::vector<std::uint8_t>* section : sections) {
        out.insert(out.end(), section->begin(), section->end());
    }
    return out;
}

void test_package(std::int32_t ue4, bool swapped, DependencyMode mode, bool registry_missing) {
    const std::vector<std::uint8_t> bytes = build_package(ue4, swapped, mode, registry_missing);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::fprintf(stderr, "open failed ue4=%d swapped=%d missing=%d: %s\n", ue4, swapped ? 1 : 0,
                     registry_missing ? 1 : 0, error.message);
        return;
    }
    uasset_package_details details;
    std::memset(&details, 0, sizeof(details));
    CHECK(uasset_package_get_details(package, &details, &error) == UASSET_OK);
    CHECK(details.has_asset_registry == (registry_missing ? 0U : 1U));
    const bool present = !registry_missing && mode == DependencyMode::present_record;
    uint8_t used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &used, &error) ==
          UASSET_OK);
    CHECK(used == (present ? 0U : 1U));
    used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 1U, &used, &error) ==
          UASSET_OK);
    CHECK(used == 1U);
    used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 0U, &used, &error) ==
          UASSET_OK);
    CHECK(used == (present ? 0U : 1U));

    std::uint32_t word = 0U;
    if (present) {
        CHECK(uasset_package_asset_registry_bitset_word_count(
                  package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME) == 1U);
        CHECK(uasset_package_get_asset_registry_bitset_word(
                  package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &word, &error) ==
              UASSET_OK);
        CHECK(word == 0x2U);
        word = 99U;
        CHECK(uasset_package_asset_registry_bitset_word_count(
                  package, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME) == 1U);
        CHECK(uasset_package_get_asset_registry_bitset_word(
                  package, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 0U, &word,
                  &error) == UASSET_OK);
        CHECK(word == 0U);
    } else {
        CHECK(uasset_package_asset_registry_bitset_word_count(
                  package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME) == 0U);
        CHECK(uasset_package_asset_registry_bitset_word_count(
                  package, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME) == 0U);
        word = 99U;
        CHECK(uasset_package_get_asset_registry_bitset_word(
                  package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &word, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(word == 99U);
    }

    used = 77U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 2U, &used, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(used == 77U);
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 1U, &used, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(used == 77U);
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, static_cast<uasset_asset_registry_bitset>(9), 0U, &used, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(used == 77U);
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              NULL, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &used, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

void test_rejected(std::int32_t ue4, bool swapped, DependencyMode mode) {
    const std::vector<std::uint8_t> bytes = build_package(ue4, swapped, mode, false);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_package_release(package);
}

void test_programmatic_short_bitsets() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package, &import, &import_index, &error) == UASSET_OK &&
          import_index == 0U);
    uint8_t used = 77U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &used, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(used == 77U);
    uasset_package_release(package);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_package(520, swapped, DependencyMode::pre_521_field_absent, false);
        test_package(520, swapped, DependencyMode::pre_521_field_absent, true);
        test_package(521, swapped, DependencyMode::present_offset_negative_one, false);
        test_package(521, swapped, DependencyMode::present_offset_negative_one, true);
        test_package(521, swapped, DependencyMode::present_record, false);
        test_package(521, swapped, DependencyMode::present_record, true);
        test_rejected(521, swapped, DependencyMode::present_offset_zero);
        test_rejected(521, swapped, DependencyMode::present_offset_out_of_bounds);
        test_rejected(521, swapped, DependencyMode::short_import_bits);
        test_rejected(521, swapped, DependencyMode::short_soft_bits);
        test_rejected(521, swapped, DependencyMode::truncated_import_words);
    }
    test_programmatic_short_bitsets();
    return GFailures == 0 ? 0 : 1;
}

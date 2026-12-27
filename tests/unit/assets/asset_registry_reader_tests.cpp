// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_tables.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::size_t kSectionPrefix = 16U;
constexpr std::int32_t kLegacyFileVersion = -9;
constexpr std::int32_t kLegacyUe3Version = 864;
constexpr std::int32_t kGateUe4 = 521;
constexpr std::int32_t kPreGateUe4 = 520;
constexpr std::int32_t kDefaultUe5 = 1012;
constexpr std::int32_t kExtraDependencyUe5 = 1018;
constexpr std::int32_t kLicenseeVersion = 0;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kLowByteMask = 0xFFU;
constexpr std::uint64_t kInt32Size = 4U;
constexpr std::uint64_t kInt64Size = 8U;
constexpr std::uint64_t kBitWordSize = 4U;
constexpr std::uint64_t kNameRefSize = 8U;
constexpr std::int32_t kDefaultImportCount = 2;
constexpr std::int32_t kDefaultSoftCount = 1;
constexpr std::uint32_t kImportWordsTwoBits = 0x3U;
constexpr std::uint32_t kSoftWordOneBit = 0x1U;
constexpr std::int32_t kNegativeCount = -1;
constexpr std::uint64_t kSentinelSectionOffset = 17U;
constexpr std::uint64_t kSentinelSectionEnd = 34U;
constexpr std::int64_t kSentinelDependencyDataOffset = 51;
constexpr std::uint64_t kSentinelDependencyOffset = 68U;

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

struct Writer {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    explicit Writer(bool byte_swapped = false) : swapped(byte_swapped) {}

    void u32(std::uint32_t value) {
        for (std::uint32_t index = 0U; index < kInt32Size; ++index) {
            const std::uint32_t shift =
                (swapped ? (static_cast<std::uint32_t>(kInt32Size) - 1U - index) : index) *
                kBitsPerByte;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & kLowByteMask));
        }
    }

    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }

    void u64(std::uint64_t value) {
        for (std::uint32_t index = 0U; index < kInt64Size; ++index) {
            const std::uint32_t shift =
                (swapped ? (static_cast<std::uint32_t>(kInt64Size) - 1U - index) : index) *
                kBitsPerByte;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & kLowByteMask));
        }
    }

    void i64(std::int64_t value) {
        u64(static_cast<std::uint64_t>(value));
    }

    void name_ref(std::uint32_t index, std::uint32_t number = 0U) {
        u32(index);
        u32(number);
    }

    void fstring(std::string_view text) {
        if (text.empty()) {
            u32(0U);
            return;
        }
        u32(static_cast<std::uint32_t>(text.size() + 1U));
        for (char character : text) {
            bytes.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
        }
        bytes.push_back(0U);
    }

    void raw(std::initializer_list<std::uint8_t> values) {
        bytes.insert(bytes.end(), values.begin(), values.end());
    }
};

std::uint64_t fstring_size(std::string_view text) {
    return text.empty() ? kInt32Size : kInt32Size + static_cast<std::uint64_t>(text.size()) + 1U;
}

struct ReadConfig {
    bool swapped = false;
    std::int32_t ue4 = kGateUe4;
    std::int32_t ue5 = kDefaultUe5;
    bool filter_editor_only = false;
    std::int32_t import_count = kDefaultImportCount;
    std::int32_t soft_package_count = kDefaultSoftCount;
    libuasset::ParseLimits limits{};
};

libuasset::Status parse_registry(const std::vector<std::uint8_t>& content, const ReadConfig& config,
                                 libuasset::AssetRegistrySection& section,
                                 libuasset::Diagnostics& diagnostics,
                                 const libuasset::NameTable& names) {
    std::vector<std::uint8_t> buffer(kSectionPrefix, 0U);
    buffer.insert(buffer.end(), content.begin(), content.end());
    libuasset::BinaryReader reader(buffer, config.swapped);
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = kLegacyFileVersion;
    versions.legacy_ue3_version = kLegacyUe3Version;
    versions.ue4 = config.ue4;
    versions.ue5 = config.ue5;
    versions.licensee = kLicenseeVersion;
    return section.read(reader, static_cast<std::int32_t>(kSectionPrefix), versions,
                        config.import_count, config.soft_package_count, names, buffer.size(),
                        config.limits, diagnostics, config.filter_editor_only);
}

libuasset::Status parse_registry(const std::vector<std::uint8_t>& content, const ReadConfig& config,
                                 libuasset::AssetRegistrySection& section,
                                 libuasset::Diagnostics& diagnostics) {
    libuasset::NameTable names;
    return parse_registry(content, config, section, diagnostics, names);
}

void expect_error(const std::vector<std::uint8_t>& content, const ReadConfig& config,
                  const char* section_name, const char* path, const char* limit_fragment,
                  std::uint64_t offset) {
    libuasset::AssetRegistrySection section;
    section.present = true;
    section.offset = kSentinelSectionOffset;
    section.end_offset = kSentinelSectionEnd;
    section.has_dependency_offset_field = true;
    section.dependency_data_offset = kSentinelDependencyDataOffset;
    section.objects.emplace_back();
    section.objects.back().object_path = libuasset::FString::from_ascii("sentinel");
    section.dependency.present = true;
    section.dependency.offset = kSentinelDependencyOffset;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status = parse_registry(content, config, section, diagnostics);
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    const libuasset::Error& error = status.error();
    if (error.section != section_name) {
        std::fprintf(stderr, "section actual='%s' expected='%s'\n", error.section.c_str(),
                     section_name);
    }
    if (error.path != path) {
        std::fprintf(stderr, "path actual='%s' expected='%s' offset=%llu\n", error.path.c_str(),
                     path, static_cast<unsigned long long>(error.offset));
    }
    if (!contains(error.limit, limit_fragment)) {
        std::fprintf(stderr, "limit actual='%s' expected fragment='%s' path='%s'\n",
                     error.limit.c_str(), limit_fragment, error.path.c_str());
    }
    if (error.has_offset && error.offset != offset) {
        std::fprintf(stderr, "offset actual=%llu expected=%llu path='%s'\n",
                     static_cast<unsigned long long>(error.offset),
                     static_cast<unsigned long long>(offset), error.path.c_str());
    }
    CHECK(error.category == libuasset::ErrorCategory::malformed_structure);
    CHECK(error.section == section_name);
    CHECK(error.path == path);
    CHECK(contains(error.limit, limit_fragment));
    CHECK(error.has_offset);
    CHECK(error.offset == offset);
    CHECK(error.no_output);
    CHECK(!error.message.empty());
    CHECK(section.present);
    CHECK(section.offset == kSentinelSectionOffset);
    CHECK(section.end_offset == kSentinelSectionEnd);
    CHECK(section.has_dependency_offset_field);
    CHECK(section.dependency_data_offset == kSentinelDependencyDataOffset);
    CHECK(section.objects.size() == 1U);
    if (section.objects.size() == 1U) {
        CHECK(section.objects[0].object_path.to_utf8() == "sentinel");
    }
    CHECK(section.dependency.present);
    CHECK(section.dependency.offset == kSentinelDependencyOffset);
}

void test_main_record_bounds() {
    for (const bool swapped : {false, true}) {
        ReadConfig config;
        config.swapped = swapped;

        expect_error({0U, 0U, 0U}, config, "asset-registry", "asset-registry", "minimum_size=4",
                     kSectionPrefix);

        {
            Writer writer(swapped);
            writer.i32(0);
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.DependencyDataOffset", "minimum=8", kSectionPrefix);
        }
        {
            ReadConfig pre = config;
            pre.ue4 = kPreGateUe4;
            Writer writer(swapped);
            writer.i32(kNegativeCount);
            expect_error(writer.bytes, pre, "asset-registry", "asset-registry.ObjectCount",
                         "minimum=0", kSectionPrefix);
        }
        {
            ReadConfig filtered = config;
            filtered.filter_editor_only = true;
            Writer writer(swapped);
            writer.i32(kNegativeCount);
            expect_error(writer.bytes, filtered, "asset-registry", "asset-registry.ObjectCount",
                         "minimum=0", kSectionPrefix);
        }
        {
            Writer writer(swapped);
            writer.i64(-2);
            writer.i32(0);
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.DependencyDataOffset", "absent-sentinel=-1",
                         kSectionPrefix);
        }
        {
            Writer writer(swapped);
            writer.i64(0);
            writer.i32(0);
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.DependencyDataOffset", "minimum=1", kSectionPrefix);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(kNegativeCount);
            expect_error(writer.bytes, config, "asset-registry", "asset-registry.ObjectCount",
                         "minimum=0", kSectionPrefix + kInt64Size);
        }
        {
            ReadConfig limited = config;
            limited.limits.max_section_entries = 1U;
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(2);
            expect_error(writer.bytes, limited, "asset-registry", "asset-registry.ObjectCount",
                         "max_entries=1", kSectionPrefix + kInt64Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(3);
            writer.raw({0U});
            expect_error(writer.bytes, config, "asset-registry", "asset-registry.ObjectCount",
                         "min_element_bytes=1", kSectionPrefix + kInt64Size + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.raw({0U});
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].ObjectPath", "remaining=1",
                         kSectionPrefix + kInt64Size + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.i32(4);
            writer.raw({0x41U, 0x42U});
            expect_error(
                writer.bytes, config, "asset-registry", "asset-registry.objects[0].ObjectPath",
                "max_string_characters=", kSectionPrefix + kInt64Size + kInt32Size + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.i32(2);
            writer.raw({0x41U, 0x42U});
            expect_error(
                writer.bytes, config, "asset-registry", "asset-registry.objects[0].ObjectPath",
                "max_string_characters=", kSectionPrefix + kInt64Size + kInt32Size + kInt32Size);
        }
        {
            ReadConfig small = config;
            small.limits.max_string_characters = 2U;
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/Test/TestAsset");
            expect_error(writer.bytes, small, "asset-registry",
                         "asset-registry.objects[0].ObjectPath", "max_string_characters=2",
                         kSectionPrefix + kInt64Size + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/A");
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].ObjectClassName", "remaining=0",
                         kSectionPrefix + kInt64Size + kInt32Size + fstring_size("/Game/A"));
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/A");
            writer.fstring("Asset");
            writer.i32(kNegativeCount);
            const std::uint64_t tag_offset = kSectionPrefix + kInt64Size + kInt32Size +
                                             fstring_size("/Game/A") + fstring_size("Asset");
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].TagCount", "minimum=0", tag_offset);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/A");
            writer.fstring("Asset");
            writer.i32(2);
            const std::uint64_t tag_offset = kSectionPrefix + kInt64Size + kInt32Size +
                                             fstring_size("/Game/A") + fstring_size("Asset") +
                                             kInt32Size;
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].TagCount", "min_element_bytes=8", tag_offset);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/A");
            writer.fstring("Asset");
            writer.i32(1);
            writer.i32(8);
            writer.raw({0U, 0U, 0U, 0U});
            const std::uint64_t key_offset = kSectionPrefix + kInt64Size + kInt32Size +
                                             fstring_size("/Game/A") + fstring_size("Asset") +
                                             kInt32Size;
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].tags[0].Key",
                         "max_string_characters=", key_offset + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(-1);
            writer.i32(1);
            writer.fstring("/Game/A");
            writer.fstring("Asset");
            writer.i32(1);
            writer.fstring("");
            writer.i32(4);
            const std::uint64_t tag_offset = kSectionPrefix + kInt64Size + kInt32Size +
                                             fstring_size("/Game/A") + fstring_size("Asset") +
                                             kInt32Size;
            expect_error(writer.bytes, config, "asset-registry",
                         "asset-registry.objects[0].tags[0].Value",
                         "max_string_characters=", tag_offset + fstring_size("") + kInt32Size);
        }
    }
}

void test_dependency_bounds() {
    for (const bool swapped : {false, true}) {
        ReadConfig config;
        config.swapped = swapped;
        const std::uint64_t dependency_start = kSectionPrefix + kInt64Size + kInt32Size;

        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry.DependencyDataOffset", "minimum=1", dependency_start);
        }
        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.raw({0U, 0U, 0U});
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry.DependencyDataOffset", "minimum_size=4|remaining=3",
                         dependency_start);
        }
        {
            ReadConfig zero_import = config;
            zero_import.import_count = 0;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(0);
            expect_error(writer.bytes, zero_import, "asset-registry-dependencies",
                         "asset-registry-dependencies.SoftPackageUsedInGame", "expected=1",
                         dependency_start + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(kNegativeCount);
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry-dependencies.ImportUsedInGame", "minimum=0",
                         dependency_start);
        }
        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(1);
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry-dependencies.ImportUsedInGame", "expected=2",
                         dependency_start);
        }
        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.raw({0U, 0U});
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry-dependencies.ImportUsedInGame",
                         "max_container_elements=", dependency_start + kInt32Size);
        }
        {
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(0);
            expect_error(writer.bytes, config, "asset-registry-dependencies",
                         "asset-registry-dependencies.SoftPackageUsedInGame", "expected=1",
                         dependency_start + kInt32Size + kBitWordSize);
        }
        {
            ReadConfig slack = config;
            slack.import_count = 1;
            slack.soft_package_count = 1;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(1);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            libuasset::AssetRegistrySection section;
            libuasset::Diagnostics diagnostics;
            const libuasset::Status status =
                parse_registry(writer.bytes, slack, section, diagnostics);
            CHECK(status.has_value());
            if (status) {
                CHECK(section.present);
                CHECK(section.dependency.present);
                CHECK(section.dependency.offset == dependency_start);
                CHECK(section.dependency.import_used_in_game.num_bits == 1);
                CHECK(section.dependency.import_used_in_game.words.size() == 1U);
                CHECK(section.dependency.import_used_in_game.words[0] == kImportWordsTwoBits);
                CHECK(section.dependency.soft_package_used_in_game.words.size() == 1U);
                CHECK(section.dependency.soft_package_used_in_game.words[0] == kSoftWordOneBit);
                CHECK(section.dependency.end_offset ==
                      dependency_start + 2U * (kInt32Size + kBitWordSize));
                CHECK(diagnostics.items().size() == 1U);
                if (diagnostics.items().size() == 1U) {
                    const libuasset::Diagnostic& diagnostic = diagnostics.items()[0];
                    CHECK(diagnostic.severity == libuasset::Severity::warning);
                    CHECK(diagnostic.category == libuasset::ErrorCategory::none);
                    CHECK(diagnostic.section == "registry-import-used-in-game");
                    CHECK(diagnostic.path == "asset-registry-dependencies.ImportUsedInGame");
                    CHECK(diagnostic.limit == "slack-bits=0");
                    CHECK(diagnostic.has_offset &&
                          diagnostic.offset == dependency_start + kInt32Size);
                    CHECK(!diagnostic.no_output);
                }
            }
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(kNegativeCount);
            expect_error(writer.bytes, extra, "asset-registry-dependencies",
                         "asset-registry-dependencies.ExtraPackageDependencies.Count", "minimum=0",
                         dependency_start + 2U * (kInt32Size + kBitWordSize));
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(1);
            expect_error(writer.bytes, extra, "asset-registry-dependencies",
                         "asset-registry-dependencies.ExtraPackageDependencies.Count",
                         "min_element_bytes=12",
                         dependency_start + 2U * (kInt32Size + kBitWordSize) + kInt32Size);
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(1);
            writer.u32(0U);
            expect_error(writer.bytes, extra, "asset-registry-dependencies",
                         "asset-registry-dependencies.ExtraPackageDependencies.Count",
                         "min_element_bytes=12",
                         dependency_start + 2U * (kInt32Size + kBitWordSize) + kInt32Size);
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(1);
            writer.name_ref(0U);
            expect_error(writer.bytes, extra, "asset-registry-dependencies",
                         "asset-registry-dependencies.ExtraPackageDependencies.Count",
                         "min_element_bytes=12",
                         dependency_start + 2U * (kInt32Size + kBitWordSize) + kInt32Size);
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(1);
            writer.name_ref(5U);
            writer.u32(0U);
            expect_error(writer.bytes, extra, "asset-registry-dependencies",
                         "asset-registry-dependencies.ExtraPackageDependencies[0].Name",
                         "name_count=0",
                         dependency_start + 2U * (kInt32Size + kBitWordSize) + kInt32Size);
        }
        {
            ReadConfig extra = config;
            extra.ue5 = kExtraDependencyUe5;
            libuasset::NameTable names;
            libuasset::NameEntry name_entry;
            name_entry.name = libuasset::FString::from_ascii("DepPkg");
            names.entries().push_back(name_entry);
            Writer writer(swapped);
            writer.i64(static_cast<std::int64_t>(dependency_start));
            writer.i32(0);
            writer.i32(2);
            writer.u32(kImportWordsTwoBits);
            writer.i32(1);
            writer.u32(kSoftWordOneBit);
            writer.i32(1);
            writer.name_ref(0U);
            writer.u32(3U);
            libuasset::AssetRegistrySection section;
            libuasset::Diagnostics diagnostics;
            const libuasset::Status status =
                parse_registry(writer.bytes, extra, section, diagnostics, names);
            CHECK(status.has_value());
            if (status) {
                CHECK(section.dependency.present);
                CHECK(section.dependency.extra_package_dependencies.size() == 1U);
                if (section.dependency.extra_package_dependencies.size() == 1U) {
                    const libuasset::ExtraPackageDependency& dependency =
                        section.dependency.extra_package_dependencies[0];
                    CHECK(dependency.name.index == 0);
                    CHECK(dependency.name.number == 0);
                    CHECK(dependency.flags == 3U);
                }
                CHECK(section.dependency.end_offset == dependency_start +
                                                           2U * (kInt32Size + kBitWordSize) +
                                                           kInt32Size + kNameRefSize + kInt32Size);
            }
        }
    }
}

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < kInt32Size; ++index) {
        const std::uint32_t shift = index * kBitsPerByte;
        bytes[offset + index] = static_cast<std::uint8_t>((value >> shift) & kLowByteMask);
    }
}

void patch_u64_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint64_t value) {
    for (std::uint32_t index = 0U; index < kInt64Size; ++index) {
        const std::uint32_t shift = index * kBitsPerByte;
        bytes[offset + index] = static_cast<std::uint8_t>((value >> shift) & kLowByteMask);
    }
}

void test_zero_offset_resets_section_state() {
    libuasset::AssetRegistrySection section;
    section.present = true;
    section.offset = kSentinelSectionOffset;
    section.end_offset = kSentinelSectionEnd;
    section.objects.emplace_back();
    section.dependency.present = true;
    libuasset::Diagnostics diagnostics;
    libuasset::ParseLimits limits;
    libuasset::PackageFileVersion versions;
    libuasset::NameTable names;
    const std::vector<std::uint8_t> bytes(kSectionPrefix, 0U);
    libuasset::BinaryReader reader(bytes);
    const libuasset::Status status =
        section.read(reader, 0, versions, 0, 0, names, bytes.size(), limits, diagnostics, false);
    CHECK(status.has_value());
    if (status) {
        CHECK(!section.present);
        CHECK(section.offset == 0U);
        CHECK(section.end_offset == 0U);
        CHECK(!section.has_dependency_offset_field);
        CHECK(section.dependency_data_offset == -1);
        CHECK(section.objects.empty());
        CHECK(!section.dependency.present);
        CHECK(section.dependency.offset == 0U);
    }
}

void test_public_open_diagnostics() {
    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    libuasset::OpenOptions options;
    const libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(fixture, options);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const std::uint64_t registry_offset =
        static_cast<std::uint64_t>(parsed->summary.asset_registry_data_offset);
    {
        std::vector<std::uint8_t> mutated = fixture;
        patch_u32_le(mutated, static_cast<std::size_t>(registry_offset + kInt64Size),
                     static_cast<std::uint32_t>(kNegativeCount));
        uasset_error error{};
        uasset_package* package =
            uasset_package_open_memory(mutated.data(), mutated.size(), nullptr, &error);
        CHECK(package == nullptr);
        if (package != nullptr) {
            uasset_package_release(package);
        }
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(std::string(error.section) == "asset-registry");
        CHECK(std::string(error.path) == "asset-registry.ObjectCount");
        CHECK(contains(std::string(error.limit), "minimum=0"));
        CHECK(error.has_offset == 1U);
        CHECK(error.offset == registry_offset + kInt64Size);
        CHECK(error.no_output == 1U);
    }
    {
        std::vector<std::uint8_t> mutated = fixture;
        patch_u64_le(mutated, static_cast<std::size_t>(registry_offset),
                     static_cast<std::uint64_t>(-2));
        uasset_error error{};
        uasset_package* package =
            uasset_package_open_memory(mutated.data(), mutated.size(), nullptr, &error);
        CHECK(package == nullptr);
        if (package != nullptr) {
            uasset_package_release(package);
        }
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(std::string(error.section) == "asset-registry");
        CHECK(std::string(error.path) == "asset-registry.DependencyDataOffset");
        CHECK(contains(std::string(error.limit), "absent-sentinel=-1"));
        CHECK(error.has_offset == 1U);
        CHECK(error.offset == registry_offset);
        CHECK(error.no_output == 1U);
    }
}

} // namespace

int main() {
    test_main_record_bounds();
    test_dependency_bounds();
    test_zero_offset_resets_section_state();
    test_public_open_diagnostics();
    if (GFailures == 0) {
        std::printf("[PASS] unit.asset_registry_reader\n");
        return 0;
    }
    std::fprintf(stderr, "%d asset registry reader check(s) failed\n", GFailures);
    return 1;
}

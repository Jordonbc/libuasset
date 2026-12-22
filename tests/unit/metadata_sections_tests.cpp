#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "binary_io.h"
#include "error.h"
#include "package.h"
#include "package_sections.h"
#include "package_summary.h"
#include "package_writer.h"
#include "versioning.h"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t kNameNone = 0;
constexpr std::int32_t kNameCorePackage = 1;
constexpr std::int32_t kNameClass = 2;
constexpr std::int32_t kNameObject = 3;
constexpr std::int32_t kNamePackage = 4;
constexpr std::int32_t kNameAsset = 5;
constexpr std::int32_t kNameRootKey = 6;
constexpr std::int32_t kNameTagKey = 7;
constexpr std::int32_t kNameDependencyPackage = 8;
constexpr std::int32_t kNameSearchable = 9;
constexpr std::size_t kNameCount = 10;
constexpr std::size_t kExportPayloadSize = 13;
constexpr std::size_t kSavedHashOffset = 24;

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void append_f32(std::vector<std::uint8_t>& out, float value) {
    append_u32(out, std::bit_cast<std::uint32_t>(value));
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

void append_fstring(std::vector<std::uint8_t>& out, std::string_view text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0U);
}

void append_utf8_string(std::vector<std::uint8_t>& out, std::string_view text) {
    append_i32(out, static_cast<std::int32_t>(text.size()));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
}

void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index,
                     std::int32_t number = 0) {
    append_i32(out, index);
    append_i32(out, number);
}

void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}

void write_u32_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > bytes.size()) {
        return;
    }
    for (unsigned int index = 0; index < 4U; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void write_i32_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value) {
    write_u32_at(bytes, offset, static_cast<std::uint32_t>(value));
}

void write_i64_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int64_t value) {
    if (offset + 8U > bytes.size()) {
        return;
    }
    const std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (unsigned int index = 0; index < 8U; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((bits >> (index * 8U)) & 0xFFU);
    }
}

std::vector<std::uint8_t> zero_hash(std::vector<std::uint8_t> bytes) {
    for (std::size_t index = kSavedHashOffset;
         index < kSavedHashOffset + 20U && index < bytes.size(); ++index) {
        bytes[index] = 0U;
    }
    return bytes;
}

std::vector<std::uint8_t> build_names() {
    const std::array<const char*, kNameCount> names = {
        "None",
        "/Script/CoreUObject",
        "Class",
        "Object",
        "Package",
        "TV01",
        "RootKey",
        "TagKey",
        "DepPkg",
        "SearchName",
    };
    std::vector<std::uint8_t> out;
    for (const char* name : names) {
        append_fstring(out, name);
        append_u32(out, 0U);
    }
    return out;
}

std::vector<std::uint8_t> build_empty_metadata() {
    std::vector<std::uint8_t> out;
    append_i32(out, 0);
    append_i32(out, 0);
    return out;
}

std::vector<std::uint8_t> build_metadata_blob() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // NumObjectMetaDataMap
    append_i32(out, 1); // NumRootMetaDataMap
    // Object entry: modern direct soft object path plus two string tags.
    append_name_ref(out, kNamePackage);
    append_name_ref(out, kNameAsset);
    append_utf8_string(out, "Sub/Meta");
    append_i32(out, 2);
    append_name_ref(out, kNameTagKey);
    append_fstring(out, "TagValue");
    append_name_ref(out, kNameRootKey);
    append_fstring(out, "SecondValue");
    // Root entry: FName plus FString value.
    append_name_ref(out, kNameRootKey);
    append_fstring(out, "RootValue");
    return out;
}

void append_import(std::vector<std::uint8_t>& out, std::int32_t class_package_index,
                   std::int32_t class_name_index, std::int32_t outer_index,
                   std::int32_t object_name_index, std::int32_t package_name_index) {
    append_name_ref(out, class_package_index);
    append_name_ref(out, class_name_index);
    append_i32(out, outer_index);
    append_name_ref(out, object_name_index);
    append_name_ref(out, package_name_index);
    append_u32(out, 0U);
}

std::vector<std::uint8_t> build_imports() {
    std::vector<std::uint8_t> out;
    append_import(out, kNameCorePackage, kNamePackage, 0, kNameCorePackage, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -1, kNameObject, kNameNone);
    return out;
}

std::vector<std::uint8_t> build_exports(std::int64_t serial_offset) {
    std::vector<std::uint8_t> out;
    append_i32(out, -2); // ClassIndex import 1
    append_i32(out, 0);  // SuperIndex
    append_i32(out, 0);  // TemplateIndex
    append_i32(out, 0);  // OuterIndex
    append_name_ref(out, kNameAsset);
    append_u32(out, 0U); // ObjectFlags
    append_u64(out, kExportPayloadSize);
    append_u64(out, static_cast<std::uint64_t>(serial_offset));
    append_u32(out, 0U); // bForcedExport
    append_u32(out, 0U); // bNotForClient
    append_u32(out, 0U); // bNotForServer
    append_u32(out, 0U); // bIsInheritedInstance
    append_u32(out, 0U); // PackageFlags
    append_u32(out, 0U); // bNotAlwaysLoadedForEditorGame
    append_u32(out, 0U); // bIsAsset
    append_u32(out, 0U); // bGeneratePublicHash
    append_i32(out, -1); // FirstExportDependency
    append_u32(out, 0U);
    append_u32(out, 0U);
    append_u32(out, 0U);
    append_u32(out, 0U);
    append_u64(out, 0U); // ScriptSerializationStartOffset
    append_u64(out, 9U); // ScriptSerializationEndOffset
    return out;
}

std::vector<std::uint8_t> build_depends_map() {
    std::vector<std::uint8_t> out;
    append_i32(out, 0); // Export 0 dependency count
    return out;
}

std::vector<std::uint8_t> build_soft_references() {
    std::vector<std::uint8_t> out;
    append_name_ref(out, kNameDependencyPackage);
    return out;
}

std::vector<std::uint8_t> build_searchable_names() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1);  // MapCount
    append_i32(out, -1); // PackageIndex import 0
    append_i32(out, 1);  // NameCount
    append_name_ref(out, kNameSearchable);
    return out;
}

std::vector<std::uint8_t> build_import_type_hierarchies() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1);  // EntryCount
    append_i32(out, -1); // PackageIndex import 0
    append_i32(out, 1);  // SuperTypeCount
    append_name_ref(out, kNamePackage);
    append_name_ref(out, kNameCorePackage);
    append_name_ref(out, kNameClass);
    append_name_ref(out, kNameCorePackage);
    return out;
}

std::vector<std::uint8_t> build_registry_main(std::int64_t dependency_offset) {
    std::vector<std::uint8_t> out;
    append_i64(out, dependency_offset);
    append_i32(out, 1); // ObjectCount
    append_fstring(out, "/Game/A");
    append_fstring(out, "Asset");
    append_i32(out, 2); // TagCount
    append_fstring(out, "TagA");
    append_fstring(out, "ValA");
    append_fstring(out, "UnknownTag");
    append_fstring(out, "ValB");
    return out;
}

std::vector<std::uint8_t> build_registry_dependency() {
    std::vector<std::uint8_t> out;
    append_i32(out, 2);  // ImportUsedInGame NumBits
    append_u32(out, 2U); // bit 0 clear, bit 1 set
    append_i32(out, 1);  // SoftPackageUsedInGame NumBits
    append_u32(out, 1U); // bit 0 set
    append_i32(out, 1);  // ExtraPackageDependencies count
    append_name_ref(out, kNameDependencyPackage);
    append_u32(out, 3U); // Build | PropagateManage
    return out;
}

std::vector<std::uint8_t> build_world_tile() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1);
    append_i32(out, 2);
    append_i32(out, 3);
    const std::array<float, 6> bounds = {-1.0F, -2.0F, -3.5F, 4.5F, 5.5F, 6.5F};
    for (float value : bounds) {
        append_f32(out, value);
    }
    append_fstring(out, "LayerA");
    append_i32(out, 11);
    append_i32(out, 22);
    append_i32(out, 33);
    append_i32(out, 44);
    append_u32(out, 1U); // DistanceStreamingEnabled
    append_u32(out, 1U); // bHideInTileView
    append_fstring(out, "ParentTile");
    append_i32(out, 1); // LODInfoCount
    append_i32(out, 55);
    append_f32(out, 0.5F);
    append_f32(out, -0.25F);
    append_i32(out, 66);
    append_i32(out, 77);
    append_i32(out, 88);
    return out;
}

std::vector<std::uint8_t> build_export_payload() {
    std::vector<std::uint8_t> out;
    append_u8(out, 0U);
    append_name_ref(out, kNameNone);
    append_u32(out, 0U);
    return out;
}

struct SummaryInputs {
    std::int32_t ue4 = 522;
    std::int32_t total_header_size = 0;
    std::int32_t name_offset = 0;
    std::int32_t soft_paths_offset = 0;
    std::int32_t gatherable_offset = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_offset = 0;
    std::int32_t cell_offset = 0;
    std::int32_t metadata_offset = 0;
    std::int32_t depends_offset = 0;
    std::int32_t soft_ref_offset = 0;
    std::int32_t searchable_offset = 0;
    std::int32_t ith_offset = 0;
    std::int32_t registry_offset = 0;
    std::uint64_t bulk_start = 0;
    std::int32_t world_tile_offset = 0;
    std::int32_t preload_offset = 0;
};

std::vector<std::uint8_t> build_summary(const SummaryInputs& fields) {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, -9); // LegacyFileVersion
    append_u32(out, 864U);
    append_i32(out, fields.ue4);
    append_i32(out, 1018); // FileVersionUE5
    append_i32(out, 0);    // FileVersionLicenseeUE
    append_zeros(out, 20U); // SavedHash placeholder
    append_i32(out, fields.total_header_size);
    append_i32(out, 3); // CustomVersions.Count
    append_guid(out, libuasset::kCoreObjectVersionKey);
    append_i32(out, libuasset::custom_version::kCoreFProperties);
    append_guid(out, libuasset::kEditorObjectVersionKey);
    append_i32(out, 3);
    append_guid(out, libuasset::kFortniteMainBranchObjectVersionKey);
    append_i32(out, libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    append_fstring(out, ""); // PackageName
    append_u32(out, 0U);     // PackageFlags
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_i32(out, fields.name_offset);
    append_i32(out, 0); // SoftObjectPathsCount
    append_i32(out, fields.soft_paths_offset);
    append_fstring(out, ""); // LocalizationId
    append_i32(out, 0); // GatherableTextDataCount
    append_i32(out, fields.gatherable_offset);
    append_i32(out, 1); // ExportCount
    append_i32(out, fields.export_offset);
    append_i32(out, 2); // ImportCount
    append_i32(out, fields.import_offset);
    append_i32(out, 0); // CellExportCount
    append_i32(out, fields.cell_offset);
    append_i32(out, 0); // CellImportCount
    append_i32(out, fields.cell_offset);
    append_i32(out, fields.metadata_offset);
    append_i32(out, fields.depends_offset);
    append_i32(out, 1); // SoftPackageReferencesCount
    append_i32(out, fields.soft_ref_offset);
    append_i32(out, fields.searchable_offset);
    append_i32(out, 0); // ThumbnailTableOffset
    append_i32(out, 1); // ImportTypeHierarchiesCount
    append_i32(out, fields.ith_offset);
    append_zeros(out, 16U); // PersistentGuid
    append_i32(out, 1);     // GenerationCount
    append_i32(out, 1);     // Generations[0].ExportCount
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_zeros(out, 14U); // SavedByEngineVersion
    append_zeros(out, 14U); // CompatibleWithEngineVersion
    append_u32(out, 0U);    // CompressionFlags
    append_u32(out, 0U);    // CompressedChunks count
    append_u32(out, 0U);    // PackageSource
    append_u32(out, 0U);    // AdditionalPackagesToCook count
    append_i32(out, fields.registry_offset);
    append_u64(out, fields.bulk_start);
    append_i32(out, fields.world_tile_offset);
    append_i32(out, 0);  // ChunkIDs count
    append_i32(out, -1); // PreloadDependencyCount
    append_i32(out, fields.preload_offset);
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_i64(out, -1); // PayloadTocOffset
    append_i32(out, -1); // DataResourceOffset
    return out;
}

struct FixtureLayout {
    std::size_t summary_size = 0;
    std::size_t name_offset = 0;
    std::size_t metadata_offset = 0;
    std::size_t metadata_size = 0;
    std::size_t import_offset = 0;
    std::size_t export_offset = 0;
    std::size_t depends_offset = 0;
    std::size_t soft_ref_offset = 0;
    std::size_t searchable_offset = 0;
    std::size_t ith_offset = 0;
    std::size_t registry_offset = 0;
    std::size_t registry_main_size = 0;
    std::size_t dep_offset = 0;
    std::size_t dep_size = 0;
    std::size_t world_tile_offset = 0;
    std::size_t world_tile_size = 0;
    std::size_t preload_offset = 0;
    std::size_t total_header_size = 0;
    std::size_t payload_offset = 0;
    std::size_t end_tag_offset = 0;
};

struct FixtureOptions {
    std::int32_t ue4 = 522;
    bool include_metadata = false;
    bool include_world_tile = false;
};

struct BuiltFixture {
    std::vector<std::uint8_t> bytes;
    FixtureLayout layout;
};

BuiltFixture build_fixture(const FixtureOptions& options) {
    const std::vector<std::uint8_t> names = build_names();
    const std::vector<std::uint8_t> metadata =
        options.include_metadata ? build_metadata_blob() : build_empty_metadata();
    const std::vector<std::uint8_t> imports = build_imports();
    const std::vector<std::uint8_t> depends = build_depends_map();
    const std::vector<std::uint8_t> soft_refs = build_soft_references();
    const std::vector<std::uint8_t> searchable = build_searchable_names();
    const std::vector<std::uint8_t> ith = build_import_type_hierarchies();
    const std::vector<std::uint8_t> registry_main_placeholder = build_registry_main(0);
    const std::vector<std::uint8_t> registry_dep = build_registry_dependency();
    const std::vector<std::uint8_t> exports_placeholder = build_exports(0);
    const std::vector<std::uint8_t> world_tile =
        options.include_world_tile ? build_world_tile() : std::vector<std::uint8_t>{};
    const std::vector<std::uint8_t> payload = build_export_payload();

    SummaryInputs size_inputs;
    size_inputs.ue4 = options.ue4;
    const std::size_t summary_size = build_summary(size_inputs).size();

    FixtureLayout layout;
    layout.summary_size = summary_size;
    std::size_t cursor = summary_size;
    layout.name_offset = cursor;
    cursor += names.size();
    layout.metadata_offset = cursor;
    layout.metadata_size = metadata.size();
    cursor += metadata.size();
    layout.import_offset = cursor;
    cursor += imports.size();
    layout.export_offset = cursor;
    cursor += exports_placeholder.size();
    layout.depends_offset = cursor;
    cursor += depends.size();
    layout.soft_ref_offset = cursor;
    cursor += soft_refs.size();
    layout.searchable_offset = cursor;
    cursor += searchable.size();
    layout.ith_offset = cursor;
    cursor += ith.size();
    layout.registry_offset = cursor;
    layout.registry_main_size = registry_main_placeholder.size();
    layout.dep_offset = layout.registry_offset + layout.registry_main_size;
    layout.dep_size = registry_dep.size();
    cursor += registry_main_placeholder.size() + registry_dep.size();
    if (options.include_world_tile) {
        layout.world_tile_offset = cursor;
        layout.world_tile_size = world_tile.size();
        cursor += world_tile.size();
    }
    layout.preload_offset = cursor;
    layout.total_header_size = cursor;
    layout.payload_offset = cursor;
    layout.end_tag_offset = cursor + payload.size();

    SummaryInputs inputs;
    inputs.ue4 = options.ue4;
    inputs.total_header_size = static_cast<std::int32_t>(layout.total_header_size);
    inputs.name_offset = static_cast<std::int32_t>(layout.name_offset);
    inputs.soft_paths_offset = static_cast<std::int32_t>(layout.metadata_offset);
    inputs.gatherable_offset = static_cast<std::int32_t>(layout.metadata_offset);
    inputs.export_offset = static_cast<std::int32_t>(layout.export_offset);
    inputs.import_offset = static_cast<std::int32_t>(layout.import_offset);
    inputs.cell_offset = static_cast<std::int32_t>(layout.metadata_offset);
    inputs.metadata_offset = static_cast<std::int32_t>(layout.metadata_offset);
    inputs.depends_offset = static_cast<std::int32_t>(layout.depends_offset);
    inputs.soft_ref_offset = static_cast<std::int32_t>(layout.soft_ref_offset);
    inputs.searchable_offset = static_cast<std::int32_t>(layout.searchable_offset);
    inputs.ith_offset = static_cast<std::int32_t>(layout.ith_offset);
    inputs.registry_offset = static_cast<std::int32_t>(layout.registry_offset);
    inputs.bulk_start = layout.end_tag_offset;
    inputs.world_tile_offset = static_cast<std::int32_t>(layout.world_tile_offset);
    inputs.preload_offset = static_cast<std::int32_t>(layout.preload_offset);

    const std::vector<std::uint8_t> summary = build_summary(inputs);
    const std::vector<std::uint8_t> exports =
        build_exports(static_cast<std::int64_t>(layout.payload_offset));
    const std::vector<std::uint8_t> registry_main =
        build_registry_main(static_cast<std::int64_t>(layout.dep_offset));

    BuiltFixture built;
    built.layout = layout;
    built.bytes.reserve(layout.end_tag_offset + 4U);
    built.bytes.insert(built.bytes.end(), summary.begin(), summary.end());
    built.bytes.insert(built.bytes.end(), names.begin(), names.end());
    built.bytes.insert(built.bytes.end(), metadata.begin(), metadata.end());
    built.bytes.insert(built.bytes.end(), imports.begin(), imports.end());
    built.bytes.insert(built.bytes.end(), exports.begin(), exports.end());
    built.bytes.insert(built.bytes.end(), depends.begin(), depends.end());
    built.bytes.insert(built.bytes.end(), soft_refs.begin(), soft_refs.end());
    built.bytes.insert(built.bytes.end(), searchable.begin(), searchable.end());
    built.bytes.insert(built.bytes.end(), ith.begin(), ith.end());
    built.bytes.insert(built.bytes.end(), registry_main.begin(), registry_main.end());
    built.bytes.insert(built.bytes.end(), registry_dep.begin(), registry_dep.end());
    if (options.include_world_tile) {
        built.bytes.insert(built.bytes.end(), world_tile.begin(), world_tile.end());
    }
    built.bytes.insert(built.bytes.end(), payload.begin(), payload.end());
    append_u32(built.bytes, libuasset::kPackageFileTag);
    return built;
}

libuasset::ValueResult<libuasset::Package> load_package(const std::vector<std::uint8_t>& bytes,
                                                       bool verify_saved_hash) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = verify_saved_hash;
    return libuasset::load_package_from_memory(bytes, options);
}

bool roundtrip_package(const libuasset::Package& package,
                       const std::vector<std::uint8_t>& fixture,
                       libuasset::Package& reloaded) {
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(written.has_value());
    if (!written) {
        std::cerr << "write failed: " << written.error().message << "\n";
        return false;
    }
    const std::vector<std::uint8_t> actual = zero_hash(written->bytes);
    const std::vector<std::uint8_t> expected = zero_hash(fixture);
    CHECK(actual == expected);
    if (actual != expected) {
        std::cerr << "roundtrip diff sizes actual=" << actual.size()
                  << " expected=" << expected.size() << "\n";
        const std::size_t limit = actual.size() < expected.size() ? actual.size() : expected.size();
        for (std::size_t index = 0; index < limit; ++index) {
            if (actual[index] != expected[index]) {
                std::cerr << "first diff at " << index << " actual="
                          << static_cast<unsigned>(actual[index]) << " expected="
                          << static_cast<unsigned>(expected[index]) << "\n";
                break;
            }
        }
    }
    libuasset::ValueResult<libuasset::Package> reopened = load_package(written->bytes, true);
    CHECK(reopened.has_value());
    if (!reopened) {
        std::cerr << "reload failed: " << reopened.error().message << "\n";
        return false;
    }
    reloaded = std::move(*reopened);
    return true;
}

void expect_load_failure(const std::vector<std::uint8_t>& bytes,
                         libuasset::ErrorCategory expected, const char* label) {
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
    if (loaded.has_value()) {
        std::cerr << "FAIL expected load failure: " << label << "\n";
        ++g_failures;
        return;
    }
    if (loaded.error().category != expected) {
        std::cerr << "FAIL wrong error category for: " << label << "\n";
        ++g_failures;
    }
}

void check_auxiliary_sections(const libuasset::Package& package) {
    CHECK(package.soft_package_references.references.size() == 1U);
    if (package.soft_package_references.references.size() == 1U) {
        CHECK(package.soft_package_references.references[0].index == kNameDependencyPackage);
    }
    CHECK(package.searchable_names.present);
    CHECK(package.searchable_names.entries.size() == 1U);
    if (package.searchable_names.entries.size() == 1U) {
        CHECK(package.searchable_names.entries[0].package_index == -1);
        CHECK(package.searchable_names.entries[0].names.size() == 1U);
        if (package.searchable_names.entries[0].names.size() == 1U) {
            CHECK(package.searchable_names.entries[0].names[0].index == kNameSearchable);
        }
    }
    CHECK(package.import_type_hierarchies.present);
    CHECK(package.import_type_hierarchies.entries.size() == 1U);
    if (package.import_type_hierarchies.entries.size() == 1U) {
        const libuasset::ImportTypeHierarchyEntry& entry =
            package.import_type_hierarchies.entries[0];
        CHECK(entry.package_index == -1);
        CHECK(entry.super_types.size() == 1U);
        if (entry.super_types.size() == 1U) {
            CHECK(entry.super_types[0].type_name.index == kNamePackage);
            CHECK(entry.super_types[0].package_name.index == kNameCorePackage);
            CHECK(entry.super_types[0].class_name.index == kNameClass);
            CHECK(entry.super_types[0].class_package_name.index == kNameCorePackage);
        }
    }
}

void check_metadata_fields(const libuasset::Package& package, const FixtureLayout& layout) {
    CHECK(package.metadata.present);
    CHECK(package.metadata.offset == layout.metadata_offset);
    CHECK(package.metadata.end_offset == layout.metadata_offset + layout.metadata_size);
    CHECK(package.metadata_range.present);
    CHECK(package.metadata_range.offset == layout.metadata_offset);
    CHECK(package.metadata_range.end == layout.metadata_offset + layout.metadata_size);
    CHECK(package.metadata.object_entries.size() == 1U);
    if (package.metadata.object_entries.size() == 1U) {
        const libuasset::MetadataObjectEntry& object = package.metadata.object_entries[0];
        CHECK(object.object_path.variant == libuasset::SoftObjectPath::Variant::modern_direct);
        CHECK(object.object_path.package_name.index == kNamePackage);
        CHECK(object.object_path.package_name.number == 0);
        CHECK(object.object_path.asset_name.index == kNameAsset);
        CHECK(object.object_path.asset_name.number == 0);
        CHECK(object.object_path.sub_path.bytes == "Sub/Meta");
        CHECK(object.tags.size() == 2U);
        if (object.tags.size() == 2U) {
            CHECK(object.tags[0].key.index == kNameTagKey);
            CHECK(object.tags[0].value.to_utf8() == "TagValue");
            CHECK(object.tags[1].key.index == kNameRootKey);
            CHECK(object.tags[1].value.to_utf8() == "SecondValue");
        }
    }
    CHECK(package.metadata.root_entries.size() == 1U);
    if (package.metadata.root_entries.size() == 1U) {
        CHECK(package.metadata.root_entries[0].key.index == kNameRootKey);
        CHECK(package.metadata.root_entries[0].value.to_utf8() == "RootValue");
    }
}

void check_registry_fields(const libuasset::Package& package, const FixtureLayout& layout) {
    CHECK(package.asset_registry.present);
    CHECK(package.asset_registry.offset == layout.registry_offset);
    CHECK(package.asset_registry.end_offset ==
          layout.registry_offset + layout.registry_main_size);
    CHECK(package.asset_registry.has_dependency_offset_field);
    CHECK(package.asset_registry.dependency_data_offset ==
          static_cast<std::int64_t>(layout.dep_offset));
    CHECK(package.registry_main_range.present);
    CHECK(package.registry_main_range.offset == layout.registry_offset);
    CHECK(package.registry_main_range.end == layout.registry_offset + layout.registry_main_size);
    CHECK(package.asset_registry.objects.size() == 1U);
    if (package.asset_registry.objects.size() == 1U) {
        const libuasset::RegistryObjectEntry& object = package.asset_registry.objects[0];
        CHECK(object.object_path.to_utf8() == "/Game/A");
        CHECK(object.object_class_name.to_utf8() == "Asset");
        CHECK(object.tags.size() == 2U);
        if (object.tags.size() == 2U) {
            CHECK(object.tags[0].key.to_utf8() == "TagA");
            CHECK(object.tags[0].value.to_utf8() == "ValA");
            CHECK(object.tags[1].key.to_utf8() == "UnknownTag");
            CHECK(object.tags[1].value.to_utf8() == "ValB");
        }
    }
    CHECK(package.asset_registry.dependency.present);
    CHECK(package.asset_registry.dependency.offset == layout.dep_offset);
    CHECK(package.asset_registry.dependency.end_offset == layout.dep_offset + layout.dep_size);
    CHECK(package.registry_dep_range.present);
    CHECK(package.registry_dep_range.offset == layout.dep_offset);
    CHECK(package.registry_dep_range.end == layout.dep_offset + layout.dep_size);

    const libuasset::BitArray& imports =
        package.asset_registry.dependency.import_used_in_game;
    CHECK(imports.num_bits == 2);
    CHECK(imports.words.size() == 1U);
    if (imports.words.size() == 1U) {
        CHECK(imports.words[0] == 2U);
    }
    CHECK(!imports.get(0));
    CHECK(imports.get(1));

    const libuasset::BitArray& soft =
        package.asset_registry.dependency.soft_package_used_in_game;
    CHECK(soft.num_bits == 1);
    CHECK(soft.words.size() == 1U);
    if (soft.words.size() == 1U) {
        CHECK(soft.words[0] == 1U);
    }
    CHECK(soft.get(0));

    CHECK(package.asset_registry.dependency.extra_package_dependencies.size() == 1U);
    if (package.asset_registry.dependency.extra_package_dependencies.size() == 1U) {
        const libuasset::ExtraPackageDependency& extra =
            package.asset_registry.dependency.extra_package_dependencies[0];
        CHECK(extra.name.index == kNameDependencyPackage);
        CHECK(extra.name.number == 0);
        CHECK(extra.flags == 3U);
    }
}

void check_world_tile_fields(const libuasset::WorldTileInfo& info) {
    CHECK(info.position_x == 1);
    CHECK(info.position_y == 2);
    CHECK(info.position_z == 3);
    CHECK(info.bounds[0] == -1.0F);
    CHECK(info.bounds[1] == -2.0F);
    CHECK(info.bounds[2] == -3.5F);
    CHECK(info.bounds[3] == 4.5F);
    CHECK(info.bounds[4] == 5.5F);
    CHECK(info.bounds[5] == 6.5F);
    CHECK(info.layer.name.to_utf8() == "LayerA");
    CHECK(info.layer.reserved0 == 11);
    CHECK(info.layer.reserved1_x == 22);
    CHECK(info.layer.reserved1_y == 33);
    CHECK(info.layer.streaming_distance == 44);
    CHECK(info.layer.distance_streaming_enabled);
    CHECK(info.hide_in_tile_view);
    CHECK(info.parent_tile_package_name.to_utf8() == "ParentTile");
    CHECK(info.lod_info.size() == 1U);
    if (info.lod_info.size() == 1U) {
        CHECK(info.lod_info[0].relative_streaming_distance == 55);
        CHECK(info.lod_info[0].reserved0 == 0.5F);
        CHECK(info.lod_info[0].reserved1 == -0.25F);
        CHECK(info.lod_info[0].reserved2 == 66);
        CHECK(info.lod_info[0].reserved3 == 77);
    }
    CHECK(info.z_order == 88);
}

void check_world_tile_package(const libuasset::Package& package, const FixtureLayout& layout) {
    CHECK(package.world_tile_info.present);
    CHECK(package.world_tile_info.offset == layout.world_tile_offset);
    CHECK(package.world_tile_info.end_offset ==
          layout.world_tile_offset + layout.world_tile_size);
    CHECK(package.world_tile_range.present);
    CHECK(package.world_tile_range.offset == layout.world_tile_offset);
    CHECK(package.world_tile_range.end == layout.world_tile_offset + layout.world_tile_size);
    check_world_tile_fields(package.world_tile_info.info);
}

void test_metadata_section() {
    const FixtureOptions options{522, true, false};
    const BuiltFixture fixture = build_fixture(options);
    CHECK(fixture.bytes.size() == fixture.layout.end_tag_offset + 4U);
    libuasset::ValueResult<libuasset::Package> loaded = load_package(fixture.bytes, false);
    CHECK(loaded.has_value());
    if (!loaded) {
        std::cerr << "metadata fixture load failed: " << loaded.error().message << "\n";
        return;
    }
    check_metadata_fields(*loaded, fixture.layout);
    check_auxiliary_sections(*loaded);
    check_registry_fields(*loaded, fixture.layout);

    libuasset::Package reloaded;
    CHECK(roundtrip_package(*loaded, fixture.bytes, reloaded));
    if (g_failures == 0) {
        check_metadata_fields(reloaded, fixture.layout);
        check_auxiliary_sections(reloaded);
        check_registry_fields(reloaded, fixture.layout);
    }
}

void test_asset_registry_section() {
    const FixtureOptions options{522, false, false};
    const BuiltFixture fixture = build_fixture(options);
    CHECK(fixture.bytes.size() == fixture.layout.end_tag_offset + 4U);
    libuasset::ValueResult<libuasset::Package> loaded = load_package(fixture.bytes, false);
    CHECK(loaded.has_value());
    if (!loaded) {
        std::cerr << "registry fixture load failed: " << loaded.error().message << "\n";
        return;
    }
    check_registry_fields(*loaded, fixture.layout);
    check_auxiliary_sections(*loaded);

    libuasset::Package reloaded;
    CHECK(roundtrip_package(*loaded, fixture.bytes, reloaded));
    if (g_failures == 0) {
        check_registry_fields(reloaded, fixture.layout);
        check_auxiliary_sections(reloaded);
    }
}

void test_asset_registry_rejections() {
    const BuiltFixture fixture = build_fixture(FixtureOptions{522, false, false});
    {
        std::vector<std::uint8_t> bytes = fixture.bytes;
        write_i64_at(bytes, fixture.layout.registry_offset,
                     static_cast<std::int64_t>(fixture.layout.total_header_size));
        expect_load_failure(bytes, libuasset::ErrorCategory::malformed_structure,
                            "dependency offset at header limit");
    }
    {
        std::vector<std::uint8_t> bytes = fixture.bytes;
        write_i64_at(bytes, fixture.layout.registry_offset, 0);
        expect_load_failure(bytes, libuasset::ErrorCategory::malformed_structure,
                            "dependency offset zero");
    }
    {
        std::vector<std::uint8_t> bytes = fixture.bytes;
        write_i32_at(bytes, fixture.layout.dep_offset, 3);
        expect_load_failure(bytes, libuasset::ErrorCategory::malformed_structure,
                            "import bitset NumBits mismatch");
    }
    {
        std::vector<std::uint8_t> bytes = fixture.bytes;
        write_i32_at(bytes, fixture.layout.dep_offset + 8U, 0);
        expect_load_failure(bytes, libuasset::ErrorCategory::malformed_structure,
                            "soft package bitset NumBits mismatch");
    }
    {
        std::vector<std::uint8_t> bytes = fixture.bytes;
        write_i32_at(bytes, fixture.layout.dep_offset + 16U, 4);
        expect_load_failure(bytes, libuasset::ErrorCategory::malformed_structure,
                            "truncated ExtraPackageDependencies");
    }
}

void test_world_tile_section() {
    const FixtureOptions options{522, false, true};
    const BuiltFixture fixture = build_fixture(options);
    CHECK(fixture.bytes.size() == fixture.layout.end_tag_offset + 4U);
    libuasset::ValueResult<libuasset::Package> loaded = load_package(fixture.bytes, false);
    CHECK(loaded.has_value());
    if (!loaded) {
        std::cerr << "world tile fixture load failed: " << loaded.error().message << "\n";
        return;
    }
    check_world_tile_package(*loaded, fixture.layout);

    libuasset::Package reloaded;
    CHECK(roundtrip_package(*loaded, fixture.bytes, reloaded));
    if (g_failures == 0) {
        check_world_tile_package(reloaded, fixture.layout);
    }
}

void test_world_tile_version_gates() {
    const BuiltFixture older = build_fixture(FixtureOptions{521, false, true});
    {
        libuasset::ValueResult<libuasset::Package> loaded = load_package(older.bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category ==
                  libuasset::ErrorCategory::unsupported_operation);
            CHECK(loaded.error().section == "world-tile-info");
        }
    }
    const BuiltFixture newer = build_fixture(FixtureOptions{523, false, true});
    {
        libuasset::ValueResult<libuasset::Package> loaded = load_package(newer.bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category ==
                  libuasset::ErrorCategory::unsupported_version);
        }
    }

    const std::vector<std::uint8_t> world = build_world_tile();
    std::vector<std::uint8_t> data(8U, 0U);
    data.insert(data.end(), world.begin(), world.end());

    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::PackageFileVersion versions;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    {
        libuasset::BinaryReader reader(data);
        libuasset::WorldTileInfoSection section;
        const libuasset::Status status =
            section.read(reader, 8U, versions, data.size(), limits, diagnostics);
        CHECK(status.has_value());
        CHECK(section.present);
        CHECK(section.offset == 8U);
        CHECK(section.end_offset == 8U + world.size());
        check_world_tile_fields(section.info);
    }
    versions.ue4 = 521;
    {
        libuasset::BinaryReader reader(data);
        libuasset::WorldTileInfoSection section;
        const libuasset::Status status =
            section.read(reader, 8U, versions, data.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category ==
                  libuasset::ErrorCategory::unsupported_operation);
        }
    }
    // The specification defines only the UE4=522 layout. The section reader
    // currently accepts versions newer than 522 using that layout, while the
    // package summary loader rejects FileVersionUE4 > 522, so such packages are
    // not fully loadable; this test documents the direct-reader behavior.
    versions.ue4 = 523;
    {
        libuasset::BinaryReader reader(data);
        libuasset::WorldTileInfoSection section;
        const libuasset::Status status =
            section.read(reader, 8U, versions, data.size(), limits, diagnostics);
        CHECK(status.has_value());
        if (status) {
            CHECK(section.present);
            check_world_tile_fields(section.info);
        }
    }
}

} // namespace

int main() {
    test_metadata_section();
    test_asset_registry_section();
    test_asset_registry_rejections();
    test_world_tile_section();
    test_world_tile_version_gates();

    if (g_failures == 0) {
        std::cout << "[PASS] unit.metadata_sections\n";
        return 0;
    }
    std::cerr << g_failures << " metadata section check(s) failed\n";
    return 1;
}

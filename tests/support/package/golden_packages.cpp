// SPDX-License-Identifier: MPL-2.0

#include "golden_packages.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

constexpr std::uint32_t kPackageTag = 0x9E2A83C1u;

constexpr std::uint8_t kCoreObjectVersionGuid[16] = {
    0x3C, 0xC1, 0x5E, 0x37, 0xFB, 0x48, 0xE4, 0x06, 0xF0, 0x84, 0x00, 0xB5, 0x7E, 0x71, 0x2A, 0x26,
};

constexpr std::uint8_t kEditorObjectVersionGuid[16] = {
    0xED, 0x68, 0xB0, 0xE4, 0xE9, 0x42, 0x94, 0xF4, 0x0B, 0xDA, 0x31, 0xA2, 0x41, 0xBB, 0x46, 0x2E,
};

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 24u) & 0xFFu));
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
    }
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        out.push_back(0);
    }
}

void append_bytes(std::vector<std::uint8_t>& out, const std::uint8_t* data, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        out.push_back(data[i]);
    }
}

std::size_t ascii_length(const char* text) {
    std::size_t length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

void append_ascii_string(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = ascii_length(text);
    append_u32(out, static_cast<std::uint32_t>(length + 1));
    for (std::size_t i = 0; i < length; ++i) {
        out.push_back(static_cast<std::uint8_t>(text[i]));
    }
    out.push_back(0);
}

void append_name_entry(std::vector<std::uint8_t>& out, const char* text) {
    append_ascii_string(out, text);
    append_zeros(out, 4);
}

void append_fname(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number = 0) {
    append_u32(out, index);
    append_u32(out, number);
}

struct SummaryFields {
    std::uint32_t total_header_size;
    std::uint32_t name_count;
    std::uint32_t soft_object_paths_offset;
    std::uint32_t gatherable_text_data_offset;
    std::uint32_t export_count;
    std::uint32_t export_offset;
    std::uint32_t import_offset;
    std::uint32_t cell_offset;
    std::uint32_t metadata_offset;
    std::uint32_t depends_offset;
    std::uint32_t soft_package_references_offset;
    std::uint32_t searchable_names_offset;
    std::uint32_t import_type_hierarchies_offset;
    std::uint32_t asset_registry_data_offset;
    std::uint64_t bulk_data_start_offset;
    std::uint32_t preload_dependency_offset;
    std::uint32_t names_referenced_from_export_data_count;
};

void append_summary(std::vector<std::uint8_t>& out, const SummaryFields& fields) {
    append_u32(out, kPackageTag); // Tag
    append_i32(out, -9);          // LegacyFileVersion
    append_u32(out, 864u);        // LegacyUE3Version
    append_u32(out, 522u);        // FileVersionUE4
    append_u32(out, 1018u);       // FileVersionUE5
    append_u32(out, 0u);          // FileVersionLicenseeUE
    append_zeros(out, 20);        // SavedHash placeholder
    append_u32(out, fields.total_header_size);
    append_u32(out, 2u); // CustomVersions.Count
    append_bytes(out, kCoreObjectVersionGuid, 16);
    append_u32(out, 4u); // FCoreObjectVersion = 4
    append_bytes(out, kEditorObjectVersionGuid, 16);
    append_u32(out, 3u); // FEditorObjectVersion = 3
    append_u32(out, 0u); // PackageName (empty FString)
    append_u32(out, 0u); // PackageFlags
    append_u32(out, fields.name_count);
    append_u32(out, 308u); // NameOffset
    append_u32(out, 0u);   // SoftObjectPathsCount
    append_u32(out, fields.soft_object_paths_offset);
    append_u32(out, 0u); // LocalizationId (empty FString)
    append_u32(out, 0u); // GatherableTextDataCount
    append_u32(out, fields.gatherable_text_data_offset);
    append_u32(out, fields.export_count);
    append_u32(out, fields.export_offset);
    append_u32(out, 2u); // ImportCount
    append_u32(out, fields.import_offset);
    append_u32(out, 0u); // CellExportCount
    append_u32(out, fields.cell_offset);
    append_u32(out, 0u); // CellImportCount
    append_u32(out, fields.cell_offset);
    append_u32(out, fields.metadata_offset);
    append_u32(out, fields.depends_offset);
    append_u32(out, 0u); // SoftPackageReferencesCount
    append_u32(out, fields.soft_package_references_offset);
    append_u32(out, fields.searchable_names_offset);
    append_u32(out, 0u); // ThumbnailTableOffset
    append_u32(out, 0u); // ImportTypeHierarchiesCount
    append_u32(out, fields.import_type_hierarchies_offset);
    append_zeros(out, 16);                // PersistentGuid placeholder
    append_u32(out, 1u);                  // GenerationCount
    append_u32(out, fields.export_count); // Generations[0].ExportCount
    append_u32(out, fields.name_count);   // Generations[0].NameCount
    append_zeros(out, 14);                // SavedByEngineVersion (empty)
    append_zeros(out, 14);                // CompatibleWithEngineVersion (empty)
    append_u32(out, 0u);                  // CompressionFlags
    append_u32(out, 0u);                  // CompressedChunks count
    append_u32(out, 0u);                  // PackageSource placeholder
    append_u32(out, 0u);                  // AdditionalPackagesToCook count
    append_u32(out, fields.asset_registry_data_offset);
    append_u64(out, fields.bulk_data_start_offset);
    append_u32(out, 0u); // WorldTileInfoDataOffset
    append_u32(out, 0u); // ChunkIDs count
    append_i32(out, -1); // PreloadDependencyCount
    append_u32(out, fields.preload_dependency_offset);
    append_u32(out, fields.names_referenced_from_export_data_count);
    append_u64(out, 0xFFFFFFFFFFFFFFFFull); // PayloadTocOffset (-1)
    append_u32(out, 0xFFFFFFFFu);           // DataResourceOffset (-1)
}

void append_import(std::vector<std::uint8_t>& out, std::uint32_t class_package_index,
                   std::uint32_t class_name_index, std::int32_t outer_index,
                   std::uint32_t object_name_index, std::uint32_t package_name_index) {
    append_fname(out, class_package_index);
    append_fname(out, class_name_index);
    append_i32(out, outer_index);
    append_fname(out, object_name_index);
    append_fname(out, package_name_index);
    append_u32(out, 0u); // bImportOptional
}

void append_export(std::vector<std::uint8_t>& out, std::int32_t outer_index,
                   std::uint32_t object_name_index, std::uint64_t serial_size,
                   std::uint64_t serial_offset, std::uint64_t script_end_offset) {
    append_i32(out, -2); // ClassIndex (import 1, Object class)
    append_i32(out, 0);  // SuperIndex
    append_i32(out, 0);  // TemplateIndex
    append_i32(out, outer_index);
    append_fname(out, object_name_index);
    append_u32(out, 0u); // ObjectFlags
    append_u64(out, serial_size);
    append_u64(out, serial_offset);
    append_u32(out, 0u); // bForcedExport
    append_u32(out, 0u); // bNotForClient
    append_u32(out, 0u); // bNotForServer
    append_u32(out, 0u); // bIsInheritedInstance
    append_u32(out, 0u); // PackageFlags
    append_u32(out, 0u); // bNotAlwaysLoadedForEditorGame
    append_u32(out, 0u); // bIsAsset
    append_u32(out, 0u); // bGeneratePublicHash
    append_i32(out, -1); // FirstExportDependency
    append_u32(out, 0u); // SerializationBeforeSerializationDependencies
    append_u32(out, 0u); // CreateBeforeSerializationDependencies
    append_u32(out, 0u); // SerializationBeforeCreateDependencies
    append_u32(out, 0u); // CreateBeforeCreateDependencies
    append_u64(out, 0u); // ScriptSerializationStartOffset
    append_u64(out, script_end_offset);
}

void append_empty_uobject_payload(std::vector<std::uint8_t>& out) {
    append_u8(out, 0u);    // Root class-control mask
    append_fname(out, 0u); // None terminator
    append_zeros(out, 4);  // Lazy marker bHasGuid = 0
}

void append_asset_registry(std::vector<std::uint8_t>& out, std::uint64_t dependency_data_offset) {
    append_u64(out, dependency_data_offset);
    append_u32(out, 0u); // ObjectCount
    append_u32(out, 2u); // ImportUsedInGame NumBits
    append_u32(out, 3u); // ImportUsedInGame word 0
    append_u32(out, 0u); // SoftPackageUsedInGame NumBits
    append_u32(out, 0u); // ExtraPackageDependencies count
}

void append_end_tag(std::vector<std::uint8_t>& out) {
    append_u32(out, kPackageTag);
}

std::vector<std::uint8_t> build_f6_payload(const char* text) {
    const std::size_t text_length = ascii_length(text);
    const std::uint32_t fstring_size = static_cast<std::uint32_t>(4u + text_length + 1u);
    const std::uint32_t tag_size = fstring_size;

    std::vector<std::uint8_t> payload;
    payload.reserve(38u + static_cast<std::size_t>(fstring_size));
    append_u8(payload, 0u);        // Root class-control mask
    append_fname(payload, 2u);     // Tag name Zeta
    append_fname(payload, 1u);     // Type tree StrProperty
    append_u32(payload, 0u);       // Type tree inner count
    append_u32(payload, tag_size); // Tag Size
    append_u8(payload, 0u);        // Tag flags
    append_ascii_string(payload, text);
    append_fname(payload, 0u); // None terminator
    append_zeros(payload, 4);  // Lazy marker bHasGuid = 0
    return payload;
}

void overwrite_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    if (offset + 4u > data.size()) {
        return;
    }
    data[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    data[offset + 1u] = static_cast<std::uint8_t>((value >> 8u) & 0xFFu);
    data[offset + 2u] = static_cast<std::uint8_t>((value >> 16u) & 0xFFu);
    data[offset + 3u] = static_cast<std::uint8_t>((value >> 24u) & 0xFFu);
}

} // namespace

namespace test_fixtures {

std::vector<std::uint8_t> build_f1_package() {
    std::vector<std::uint8_t> out;
    out.reserve(kF1Size);

    append_summary(out, SummaryFields{
                            647u,
                            6u,
                            407u,
                            407u,
                            1u,
                            495u,
                            415u,
                            607u,
                            407u,
                            607u,
                            611u,
                            611u,
                            615u,
                            619u,
                            660u,
                            647u,
                            1u,
                        });

    append_name_entry(out, "None");
    append_name_entry(out, "/Script/CoreUObject");
    append_name_entry(out, "Class");
    append_name_entry(out, "Object");
    append_name_entry(out, "Package");
    append_name_entry(out, "TV01");

    append_zeros(out, 8); // Package metadata (object map 0, root map 0)

    append_import(out, 1u, 4u, 0, 1u, 0u);
    append_import(out, 1u, 2u, -1, 3u, 0u);

    append_export(out, 0, 5u, 13u, 647u, 9u);

    append_u32(out, 0u); // Depends map, export 0 count
    append_u32(out, 0u); // Searchable names map count
    append_u32(out, 0u); // Import type hierarchies count
    append_asset_registry(out, 631u);
    append_empty_uobject_payload(out);
    append_end_tag(out);

    return out;
}

std::vector<std::uint8_t> build_f5_package() {
    std::vector<std::uint8_t> out;
    out.reserve(kF5Size);

    append_summary(out, SummaryFields{
                            913u,
                            8u,
                            433u,
                            433u,
                            3u,
                            521u,
                            441u,
                            857u,
                            433u,
                            857u,
                            877u,
                            877u,
                            881u,
                            885u,
                            952u,
                            913u,
                            8u,
                        });

    append_name_entry(out, "None");
    append_name_entry(out, "/Script/CoreUObject");
    append_name_entry(out, "Class");
    append_name_entry(out, "Object");
    append_name_entry(out, "Package");
    append_name_entry(out, "Root");
    append_name_entry(out, "SubA");
    append_name_entry(out, "SubB");

    append_zeros(out, 8); // Package metadata (object map 0, root map 0)

    append_import(out, 1u, 4u, 0, 1u, 0u);
    append_import(out, 1u, 2u, -1, 3u, 0u);

    append_export(out, 0, 5u, 13u, 913u, 9u);
    append_export(out, 1, 6u, 13u, 926u, 9u);
    append_export(out, 1, 7u, 13u, 939u, 9u);

    append_u32(out, 0u); // Depends map, export 0 count
    append_u32(out, 1u); // Depends map, export 1 count
    append_i32(out, 1);  // Export 1 dependency index +1
    append_u32(out, 1u); // Depends map, export 2 count
    append_i32(out, 1);  // Export 2 dependency index +1
    append_u32(out, 0u); // Searchable names map count
    append_u32(out, 0u); // Import type hierarchies count
    append_asset_registry(out, 897u);
    append_empty_uobject_payload(out);
    append_empty_uobject_payload(out);
    append_empty_uobject_payload(out);
    append_end_tag(out);

    return out;
}

std::vector<std::uint8_t> build_f6_base_package() {
    std::vector<std::uint8_t> out;
    out.reserve(kF6Size);

    append_summary(out, SummaryFields{
                            680u,
                            8u,
                            440u,
                            440u,
                            1u,
                            528u,
                            448u,
                            640u,
                            440u,
                            640u,
                            644u,
                            644u,
                            648u,
                            652u,
                            725u,
                            680u,
                            8u,
                        });

    append_name_entry(out, "None");
    append_name_entry(out, "StrProperty");
    append_name_entry(out, "Zeta");
    append_name_entry(out, "/Script/CoreUObject");
    append_name_entry(out, "Class");
    append_name_entry(out, "Object");
    append_name_entry(out, "Package");
    append_name_entry(out, "TV01");

    append_zeros(out, 8); // Package metadata (object map 0, root map 0)

    append_import(out, 3u, 6u, 0, 3u, 0u);
    append_import(out, 3u, 4u, -1, 5u, 0u);

    append_export(out, 0, 7u, 45u, 680u, 41u);

    append_u32(out, 0u); // Depends map, export 0 count
    append_u32(out, 0u); // Searchable names map count
    append_u32(out, 0u); // Import type hierarchies count
    append_asset_registry(out, 664u);

    const std::vector<std::uint8_t> payload = build_f6_payload("Hi");
    out.insert(out.end(), payload.begin(), payload.end());
    append_end_tag(out);

    return out;
}

std::vector<std::uint8_t> build_f6_payload_hi() {
    return build_f6_payload("Hi");
}

std::vector<std::uint8_t> build_f6_payload_yo() {
    return build_f6_payload("Yo");
}

std::vector<std::uint8_t> build_f6_payload_hello() {
    return build_f6_payload("Hello");
}

std::vector<std::uint8_t> build_f6_mod_a_package(const std::vector<std::uint8_t>& base) {
    std::vector<std::uint8_t> out = base;
    const std::vector<std::uint8_t> payload = build_f6_payload_yo();
    if (out.size() < kF6PayloadOffset + payload.size()) {
        return out;
    }
    for (std::size_t i = 0; i < payload.size(); ++i) {
        out[kF6PayloadOffset + i] = payload[i];
    }
    return out;
}

std::vector<std::uint8_t> build_f6_mod_b_package(const std::vector<std::uint8_t>& base) {
    if (base.size() < kF6EndTagOffset + 4u) {
        return base;
    }

    std::vector<std::uint8_t> out;
    out.reserve(base.size() + 3u);
    out.insert(out.end(), base.begin(),
               base.begin() + static_cast<std::ptrdiff_t>(kF6PayloadOffset));

    overwrite_u32(out, kF6BulkDataStartFieldOffset, 728u);
    overwrite_u32(out, kF6SerialSizeFieldOffset, 48u);
    overwrite_u32(out, kF6ScriptEndFieldOffset, 44u);

    const std::vector<std::uint8_t> payload = build_f6_payload_hello();
    out.insert(out.end(), payload.begin(), payload.end());
    out.insert(out.end(), base.begin() + static_cast<std::ptrdiff_t>(kF6EndTagOffset), base.end());

    return out;
}

} // namespace test_fixtures

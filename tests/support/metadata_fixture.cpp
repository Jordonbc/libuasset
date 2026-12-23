#include "metadata_fixture.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t kPackageTag = 0x9E2A83C1U;
constexpr std::int32_t kLegacyFileVersion = -9;
constexpr std::int32_t kLegacyUe3Version = 864;
constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::uint32_t kPackageFlags = 0x00260000U;

constexpr std::int32_t kNameNone = 0;
constexpr std::int32_t kNameCorePackage = 1;
constexpr std::int32_t kNameClass = 2;
constexpr std::int32_t kNameObject = 3;
constexpr std::int32_t kNamePackage = 4;
constexpr std::int32_t kNameGameTest = 5;
constexpr std::int32_t kNameTestAsset = 6;
constexpr std::int32_t kNameTestAssetC = 7;
constexpr std::int32_t kNameEnginePackage = 8;
constexpr std::int32_t kNameBlueprint = 9;
constexpr std::int32_t kNameActor = 10;
constexpr std::int32_t kNameBlueprintGeneratedClass = 11;
constexpr std::int32_t kNameParentClass = 12;
constexpr std::int32_t kNameGeneratedClass = 13;
constexpr std::int32_t kNameTagA = 14;
constexpr std::int32_t kNameTagB = 15;
constexpr std::int32_t kNameDepPkg = 16;
constexpr std::int32_t kNameSearchableName = 17;
constexpr std::int32_t kNameRootKey = 18;
constexpr std::int32_t kNameMetaTagKey = 19;
constexpr std::int32_t kNameLayerA = 20;
constexpr std::int32_t kNameParentTile = 21;
constexpr std::int32_t kNameClassProperty = 22;
constexpr std::int32_t kNameObjectProperty = 23;

constexpr std::size_t kNameCount = 24U;
constexpr std::size_t kImportCount = 6U;
constexpr std::size_t kExportCount = 2U;

constexpr std::uint8_t kCoreObjectVersionGuid[16] = {
    0x3C, 0xC1, 0x5E, 0x37, 0xFB, 0x48, 0xE4, 0x06, 0xF0, 0x84, 0x00, 0xB5, 0x7E, 0x71, 0x2A, 0x26,
};
constexpr std::uint8_t kEditorObjectVersionGuid[16] = {
    0xED, 0x68, 0xB0, 0xE4, 0xE9, 0x42, 0x94, 0xF4, 0x0B, 0xDA, 0x31, 0xA2, 0x41, 0xBB, 0x46, 0x2E,
};
constexpr std::uint8_t kFortniteMainBranchGuid[16] = {
    0x86, 0x18, 0x1D, 0x60, 0x84, 0x4F, 0x64, 0xAC, 0xDE, 0xD3, 0x16, 0xAA, 0xD6, 0xC7, 0xEA, 0x0D,
};

constexpr std::uint8_t kPersistentGuidBytes[16] = {
    0xDD, 0xCC, 0xBB, 0xAA, 0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55, 0xCC, 0xBB, 0xAA, 0x99,
};

constexpr std::uint32_t kTrailerHeaderTagLow = 0x80A5F697U;
constexpr std::uint32_t kTrailerHeaderTagHigh = 0xD1C43B2EU;
constexpr std::uint32_t kTrailerFooterTagLow = 0x5138DE76U;
constexpr std::uint32_t kTrailerFooterTagHigh = 0x29BFCA04U;
constexpr unsigned int kTrailerTagWordBits = 32U;
constexpr std::uint64_t kTrailerHeaderMagic =
    (static_cast<std::uint64_t>(kTrailerHeaderTagHigh) << kTrailerTagWordBits) |
    static_cast<std::uint64_t>(kTrailerHeaderTagLow);
constexpr std::uint64_t kTrailerFooterMagic =
    (static_cast<std::uint64_t>(kTrailerFooterTagHigh) << kTrailerTagWordBits) |
    static_cast<std::uint64_t>(kTrailerFooterTagLow);
constexpr std::uint32_t kTrailerVersion = 2U;
constexpr std::uint32_t kTrailerHeaderLength = 28U;
constexpr std::uint64_t kTrailerLength = 48U;

/** Global fixture byte-order switch used only while building swapped fixtures. */
bool GFixtureByteSwapped = false;

/** Temporarily selects byte-swapped numeric encoding for fixture builders. */
struct FixtureByteOrderGuard {
    /** Captures the previous fixture byte-order state. */
    explicit FixtureByteOrderGuard(bool swapped) : previous(GFixtureByteSwapped) {
        GFixtureByteSwapped = swapped;
    }
    /** Restores the previous fixture byte-order state. */
    ~FixtureByteOrderGuard() {
        GFixtureByteSwapped = previous;
    }
    FixtureByteOrderGuard(const FixtureByteOrderGuard&) = delete;
    FixtureByteOrderGuard& operator=(const FixtureByteOrderGuard&) = delete;
    /** Previous byte-order state. */
    bool previous;
};

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    const std::uint16_t encoded = GFixtureByteSwapped ? std::byteswap(value) : value;
    out.push_back(static_cast<std::uint8_t>(encoded & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((encoded >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    const std::uint32_t encoded = GFixtureByteSwapped ? std::byteswap(value) : value;
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((encoded >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    const std::uint64_t encoded = GFixtureByteSwapped ? std::byteswap(value) : value;
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((encoded >> shift) & 0xFFU));
    }
}

void append_f32(std::vector<std::uint8_t>& out, float value) {
    append_u32(out, std::bit_cast<std::uint32_t>(value));
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

void append_bytes(std::vector<std::uint8_t>& out, const std::uint8_t* data, std::size_t count) {
    out.insert(out.end(), data, data + count);
}

/** Serialized size of one GUID 32-bit word. */
constexpr std::size_t kGuidWordSizeBytes = 4U;

/** Appends a GUID as four package-byte-order 32-bit words. */
void append_guid_words(std::vector<std::uint8_t>& out, const std::uint8_t* data,
                       std::size_t count) {
    if (!GFixtureByteSwapped) {
        append_bytes(out, data, count);
        return;
    }
    for (std::size_t offset = 0U; offset < count; offset += kGuidWordSizeBytes) {
        for (std::size_t byte = 0U; byte < kGuidWordSizeBytes; ++byte) {
            out.push_back(data[offset + (kGuidWordSizeBytes - 1U - byte)]);
        }
    }
}

void append_fstring(std::vector<std::uint8_t>& out, std::string_view text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char character : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }
    out.push_back(0U);
}

void append_utf8_string(std::vector<std::uint8_t>& out, std::string_view text) {
    append_i32(out, static_cast<std::int32_t>(text.size()));
    for (char character : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }
}

void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0) {
    append_i32(out, index);
    append_i32(out, number);
}

void append_name_entry(std::vector<std::uint8_t>& out, std::string_view text) {
    append_fstring(out, text);
    append_u16(out, 0U);
    append_u16(out, 0U);
}

void append_engine_version(std::vector<std::uint8_t>& out, std::uint16_t major, std::uint16_t minor,
                           std::uint16_t patch, std::uint32_t changelist, std::string_view branch) {
    append_u16(out, major);
    append_u16(out, minor);
    append_u16(out, patch);
    append_u32(out, changelist);
    append_fstring(out, branch);
}

void append_import(std::vector<std::uint8_t>& out, std::int32_t class_package,
                   std::int32_t class_name, std::int32_t outer, std::int32_t object_name,
                   std::int32_t package_name) {
    append_name_ref(out, class_package);
    append_name_ref(out, class_name);
    append_i32(out, outer);
    append_name_ref(out, object_name);
    append_name_ref(out, package_name);
    append_i32(out, 0);
}

void append_export(std::vector<std::uint8_t>& out, std::int32_t class_index,
                   std::int32_t super_index, std::int32_t outer_index, std::int32_t object_name,
                   std::uint64_t serial_size, std::uint64_t serial_offset, std::uint32_t is_asset,
                   std::uint64_t script_end) {
    append_i32(out, class_index);
    append_i32(out, super_index);
    append_i32(out, 0); // TemplateIndex
    append_i32(out, outer_index);
    append_name_ref(out, object_name);
    append_u32(out, 0U); // ObjectFlags
    append_u64(out, serial_size);
    append_u64(out, serial_offset);
    append_u32(out, 0U); // bForcedExport
    append_u32(out, 0U); // bNotForClient
    append_u32(out, 0U); // bNotForServer
    append_u32(out, 0U); // bIsInheritedInstance
    append_u32(out, 0U); // PackageFlags
    append_u32(out, 0U); // bNotAlwaysLoadedForEditorGame
    append_u32(out, is_asset);
    append_u32(out, 0U); // bGeneratePublicHash
    append_i32(out, -1); // FirstExportDependency
    append_i32(out, 0);
    append_i32(out, 0);
    append_i32(out, 0);
    append_i32(out, 0);
    append_u64(out, 0U); // ScriptSerializationStartOffset
    append_u64(out, script_end);
}

std::vector<std::uint8_t> build_names() {
    const std::array<std::string_view, kNameCount> names = {
        "None",           "/Script/CoreUObject", "Class",         "Object",
        "Package",        "/Game/Test",          "TestAsset",     "TestAsset_C",
        "/Script/Engine", "Blueprint",           "Actor",         "BlueprintGeneratedClass",
        "ParentClass",    "GeneratedClass",      "TagA",          "TagB",
        "DepPkg",         "SearchableName",      "RootKey",       "MetaTagKey",
        "LayerA",         "ParentTile",          "ClassProperty", "ObjectProperty",
    };
    std::vector<std::uint8_t> out;
    for (std::string_view name : names) {
        append_name_entry(out, name);
    }
    return out;
}

std::vector<std::uint8_t> build_soft_object_paths() {
    std::vector<std::uint8_t> out;
    append_name_ref(out, kNameGameTest);
    append_name_ref(out, kNameTestAsset);
    append_utf8_string(out, "Sub/Path");
    return out;
}

std::vector<std::uint8_t> build_package_metadata() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // NumObjectMetaDataMap
    append_i32(out, 1); // NumRootMetaDataMap
    append_i32(out, 0); // Indexed soft object path table entry
    append_i32(out, 1); // tag count
    append_name_ref(out, kNameMetaTagKey);
    append_fstring(out, "MetaVal");
    append_name_ref(out, kNameRootKey);
    append_fstring(out, "RootVal");
    return out;
}

std::vector<std::uint8_t> build_gatherable_text() {
    std::vector<std::uint8_t> out;
    append_fstring(out, "TestNS");
    append_fstring(out, "Hello %s");
    // Source metadata: bool, string, nested array/object and nested object.
    append_i32(out, 4);
    append_fstring(out, "Flag");
    append_i32(out, 1);
    append_u32(out, 1U);
    append_fstring(out, "Name");
    append_i32(out, 2);
    append_fstring(out, "Value");
    append_fstring(out, "List");
    append_i32(out, 3);
    append_i32(out, 2);
    append_i32(out, 2);
    append_fstring(out, "Alpha");
    append_i32(out, 4);
    append_i32(out, 1);
    append_fstring(out, "Nested");
    append_i32(out, 1);
    append_u32(out, 0U);
    append_fstring(out, "Child");
    append_i32(out, 4);
    append_i32(out, 1);
    append_fstring(out, "Number");
    append_i32(out, 2);
    append_fstring(out, "42");
    // One context. FMB version 192 predates AddDevNotesToFText (260), so no
    // dev_notes string is serialized.
    append_i32(out, 1);
    append_fstring(out, "KeyA");
    append_fstring(out, "SiteA");
    append_u32(out, 0U);
    append_u32(out, 1U);
    append_i32(out, 1);
    append_fstring(out, "Info");
    append_i32(out, 2);
    append_fstring(out, "InfoVal");
    append_i32(out, 1);
    append_fstring(out, "KeyMeta");
    append_i32(out, 1);
    append_u32(out, 1U);
    return out;
}

std::vector<std::uint8_t> build_imports() {
    std::vector<std::uint8_t> out;
    append_import(out, kNameCorePackage, kNamePackage, 0, kNameCorePackage, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -1, kNameObject, kNameNone);
    append_import(out, kNameCorePackage, kNamePackage, 0, kNameEnginePackage, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -3, kNameBlueprint, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -3, kNameActor, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -3, kNameBlueprintGeneratedClass, kNameNone);
    return out;
}

std::vector<std::uint8_t> build_export0_payload() {
    std::vector<std::uint8_t> out;
    // Tagged script stream with ParentClass (-5 -> Actor) and GeneratedClass
    // (2 -> local export 1), followed by the lazy GUID marker.
    append_u8(out, 0U); // Root class-control mask
    append_name_ref(out, kNameParentClass);
    append_name_ref(out, kNameClassProperty);
    append_i32(out, 0);  // inner count
    append_i32(out, 4);  // tag Size
    append_u8(out, 0U);  // tag flags
    append_i32(out, -5); // /Script/Engine.Actor import
    append_name_ref(out, kNameGeneratedClass);
    append_name_ref(out, kNameObjectProperty);
    append_i32(out, 0);
    append_i32(out, 4);
    append_u8(out, 0U);
    append_i32(out, 2);              // local export 1
    append_name_ref(out, kNameNone); // terminator
    append_zeros(out, 4U);           // lazy marker bHasGuid = 0
    return out;
}

std::vector<std::uint8_t> build_export1_payload() {
    std::vector<std::uint8_t> out;
    append_u8(out, 0U);
    append_name_ref(out, kNameNone);
    append_zeros(out, 4U);
    return out;
}

std::vector<std::uint8_t> build_depends_map() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // export 0 dependency count
    append_i32(out, 2); // raw package index -> export 1
    append_i32(out, 0); // export 1 dependency count
    return out;
}

std::vector<std::uint8_t> build_soft_package_references() {
    std::vector<std::uint8_t> out;
    append_name_ref(out, kNameDepPkg);
    return out;
}

std::vector<std::uint8_t> build_searchable_names() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // map count
    append_i32(out, 2); // package index -> export 1
    append_i32(out, 1); // name count
    append_name_ref(out, kNameSearchableName);
    return out;
}

std::vector<std::uint8_t> build_thumbnail_payload() {
    std::vector<std::uint8_t> out;
    append_i32(out, 64);  // width
    append_i32(out, -32); // negative height -> JPEG
    append_i32(out, 4);   // data size
    out.insert(out.end(), {1U, 2U, 3U, 4U});
    return out;
}

std::vector<std::uint8_t> build_thumbnail_table(std::int32_t payload_offset) {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // thumbnail count
    append_fstring(out, "Blueprint");
    append_fstring(out, "TestAsset");
    append_i32(out, payload_offset);
    return out;
}

std::vector<std::uint8_t> build_registry_main(std::int64_t dependency_offset) {
    std::vector<std::uint8_t> out;
    append_u64(out, static_cast<std::uint64_t>(dependency_offset));
    append_i32(out, 1); // object count
    append_fstring(out, "/Game/Test/TestAsset");
    append_fstring(out, "Blueprint");
    append_i32(out, 2); // tag count
    append_fstring(out, "TagA");
    append_fstring(out, "ValA");
    append_fstring(out, "TagB");
    append_fstring(out, "ValB");
    return out;
}

std::vector<std::uint8_t> build_registry_dependency() {
    std::vector<std::uint8_t> out;
    append_i32(out, static_cast<std::int32_t>(kImportCount));
    append_u32(out, 0x2AU); // import used bits (bit pattern)
    append_i32(out, 1);     // soft package reference count
    append_u32(out, 1U);
    append_i32(out, 1); // extra package dependencies
    append_name_ref(out, kNameDepPkg);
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
    append_u32(out, 1U); // distance streaming enabled
    append_u32(out, 1U); // hide in tile view
    append_fstring(out, "ParentTile");
    append_i32(out, 1); // LOD count
    append_i32(out, 55);
    append_f32(out, 0.5F);
    append_f32(out, -0.25F);
    append_i32(out, 66);
    append_i32(out, 77);
    append_i32(out, 88); // z order
    return out;
}

std::vector<std::uint8_t> build_import_type_hierarchies() {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // EntryCount matches summary count
    append_i32(out, 2); // package index -> export 1
    append_i32(out, 1); // super type count
    append_name_ref(out, kNameTestAssetC);
    append_name_ref(out, kNameGameTest);
    append_name_ref(out, kNameBlueprint);
    append_name_ref(out, kNameEnginePackage);
    return out;
}

std::vector<std::uint8_t> build_preload_dependencies() {
    std::vector<std::uint8_t> out;
    append_i32(out, 2); // export 1 raw index
    return out;
}

std::vector<std::uint8_t> build_empty_trailer_v2() {
    std::vector<std::uint8_t> out;
    append_u64(out, kTrailerHeaderMagic);
    append_u32(out, kTrailerVersion);
    append_u32(out, kTrailerHeaderLength);
    append_u64(out, 0U); // PayloadsDataLength
    append_i32(out, 0);  // NumPayloads
    append_u64(out, kTrailerFooterMagic);
    append_u64(out, kTrailerLength);
    append_u32(out, kPackageTag);
    return out;
}

struct SummaryFields {
    std::int32_t total_header_size = 0;
    std::int32_t name_offset = 0;
    std::int32_t soft_path_offset = 0;
    std::int32_t gatherable_offset = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_offset = 0;
    std::int32_t cell_offset = 0;
    std::int32_t metadata_offset = 0;
    std::int32_t depends_offset = 0;
    std::int32_t soft_ref_offset = 0;
    std::int32_t searchable_offset = 0;
    std::int32_t thumbnail_table_offset = 0;
    std::int32_t ith_offset = 0;
    std::int32_t registry_offset = 0;
    std::uint64_t bulk_start = 0;
    std::int32_t world_tile_offset = 0;
    std::int32_t preload_offset = 0;
    std::int64_t payload_toc_offset = -1;
};

std::vector<std::uint8_t> build_summary(const SummaryFields& fields) {
    std::vector<std::uint8_t> out;
    append_u32(out, kPackageTag);
    append_i32(out, kLegacyFileVersion);
    append_i32(out, kLegacyUe3Version);
    append_i32(out, kUe4Version);
    append_i32(out, kUe5Version);
    append_i32(out, 0);
    for (std::size_t index = 0U; index < 20U; ++index) {
        append_u8(out, 0x11U);
    }
    append_i32(out, fields.total_header_size);
    append_i32(out, 3); // custom version count
    append_guid_words(out, kCoreObjectVersionGuid, 16U);
    append_i32(out, 4);
    append_guid_words(out, kEditorObjectVersionGuid, 16U);
    append_i32(out, 3);
    append_guid_words(out, kFortniteMainBranchGuid, 16U);
    append_i32(out, 192);
    append_fstring(out, "/Game/Test");
    append_u32(out, kPackageFlags);
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_i32(out, fields.name_offset);
    append_i32(out, 1); // SoftObjectPathsCount
    append_i32(out, fields.soft_path_offset);
    append_fstring(out, "TestLoc");
    append_i32(out, 1); // GatherableTextDataCount
    append_i32(out, fields.gatherable_offset);
    append_i32(out, static_cast<std::int32_t>(kExportCount));
    append_i32(out, fields.export_offset);
    append_i32(out, static_cast<std::int32_t>(kImportCount));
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
    append_i32(out, fields.thumbnail_table_offset);
    append_i32(out, 1); // ImportTypeHierarchiesCount
    append_i32(out, fields.ith_offset);
    append_guid_words(out, kPersistentGuidBytes, 16U);
    append_i32(out, 2); // GenerationCount
    append_i32(out, 1);
    append_i32(out, 12);
    append_i32(out, static_cast<std::int32_t>(kExportCount));
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_engine_version(out, 5, 9, 0, 381232U, "+++UE5+Release-5.9");
    append_engine_version(out, 5, 8, 1, 360000U, "+++UE5+Release-5.8");
    append_u32(out, 0U);          // CompressionFlags
    append_i32(out, 0);           // CompressedChunks
    append_u32(out, 0x12345678U); // PackageSource
    append_i32(out, 0);           // AdditionalPackagesToCook
    append_i32(out, fields.registry_offset);
    append_u64(out, fields.bulk_start);
    append_i32(out, fields.world_tile_offset);
    append_i32(out, 1); // ChunkIDs count
    append_i32(out, 101);
    append_i32(out, 1); // PreloadDependencyCount
    append_i32(out, fields.preload_offset);
    append_i32(out, static_cast<std::int32_t>(kNameCount));
    append_u64(out, static_cast<std::uint64_t>(fields.payload_toc_offset));
    append_i32(out, -1); // DataResourceOffset
    return out;
}

} // namespace

namespace test_fixtures {

std::vector<std::uint8_t> build_metadata_rich_package() {
    const std::vector<std::uint8_t> names = build_names();
    const std::vector<std::uint8_t> gatherable_text = build_gatherable_text();
    const std::vector<std::uint8_t> soft_paths = build_soft_object_paths();
    const std::vector<std::uint8_t> metadata = build_package_metadata();
    const std::vector<std::uint8_t> imports = build_imports();
    const std::vector<std::uint8_t> depends = build_depends_map();
    const std::vector<std::uint8_t> soft_refs = build_soft_package_references();
    const std::vector<std::uint8_t> searchable = build_searchable_names();
    const std::vector<std::uint8_t> thumbnail_payload = build_thumbnail_payload();
    const std::vector<std::uint8_t> registry_dep = build_registry_dependency();
    const std::vector<std::uint8_t> world_tile = build_world_tile();
    const std::vector<std::uint8_t> ith = build_import_type_hierarchies();
    const std::vector<std::uint8_t> preload = build_preload_dependencies();
    const std::vector<std::uint8_t> payload0 = build_export0_payload();
    const std::vector<std::uint8_t> payload1 = build_export1_payload();
    constexpr std::size_t kExportEntrySize = 112U;

    const std::size_t summary_size = build_summary(SummaryFields{}).size();
    std::size_t cursor = summary_size;
    SummaryFields fields;
    fields.name_offset = static_cast<std::int32_t>(cursor);
    cursor += names.size();
    fields.gatherable_offset = static_cast<std::int32_t>(cursor);
    cursor += gatherable_text.size();
    fields.cell_offset = static_cast<std::int32_t>(cursor);
    fields.soft_path_offset = static_cast<std::int32_t>(cursor);
    cursor += soft_paths.size();
    fields.metadata_offset = static_cast<std::int32_t>(cursor);
    cursor += metadata.size();
    fields.import_offset = static_cast<std::int32_t>(cursor);
    cursor += imports.size();
    fields.export_offset = static_cast<std::int32_t>(cursor);
    cursor += kExportCount * kExportEntrySize;
    fields.depends_offset = static_cast<std::int32_t>(cursor);
    cursor += depends.size();
    fields.soft_ref_offset = static_cast<std::int32_t>(cursor);
    cursor += soft_refs.size();
    fields.searchable_offset = static_cast<std::int32_t>(cursor);
    cursor += searchable.size();
    const std::size_t thumbnail_payload_offset = cursor;
    cursor += thumbnail_payload.size();
    const std::size_t thumbnail_table_offset = cursor;
    fields.thumbnail_table_offset = static_cast<std::int32_t>(thumbnail_table_offset);
    const std::vector<std::uint8_t> thumbnail_table =
        build_thumbnail_table(static_cast<std::int32_t>(thumbnail_payload_offset));
    cursor += thumbnail_table.size();
    fields.ith_offset = static_cast<std::int32_t>(cursor);
    cursor += ith.size();
    fields.registry_offset = static_cast<std::int32_t>(cursor);
    const std::vector<std::uint8_t> registry_main =
        build_registry_main(static_cast<std::int64_t>(cursor + build_registry_main(0).size()));
    cursor += registry_main.size();
    cursor += registry_dep.size();
    fields.world_tile_offset = static_cast<std::int32_t>(cursor);
    cursor += world_tile.size();
    fields.preload_offset = static_cast<std::int32_t>(cursor);
    cursor += preload.size();
    fields.total_header_size = static_cast<std::int32_t>(cursor);
    const std::size_t export0_offset = cursor;
    const std::size_t export1_offset = export0_offset + payload0.size();
    fields.bulk_start = export1_offset + payload1.size();
    const std::size_t end_tag_offset = static_cast<std::size_t>(fields.bulk_start);
    const std::size_t trailer_offset = end_tag_offset + 4U;
    fields.payload_toc_offset = static_cast<std::int64_t>(trailer_offset);

    std::vector<std::uint8_t> exports;
    append_export(exports, -4, 0, 0, kNameTestAsset, payload0.size(), export0_offset, 1U, 67U);
    append_export(exports, -6, -5, 0, kNameTestAssetC, payload1.size(), export1_offset, 0U, 9U);

    const std::vector<std::uint8_t> summary = build_summary(fields);
    const std::vector<std::uint8_t> trailer = build_empty_trailer_v2();

    std::vector<std::uint8_t> out;
    out.reserve(trailer_offset + trailer.size());
    const auto append = [&out](const std::vector<std::uint8_t>& bytes) {
        out.insert(out.end(), bytes.begin(), bytes.end());
    };
    append(summary);
    append(names);
    append(gatherable_text);
    append(soft_paths);
    append(metadata);
    append(imports);
    append(exports);
    append(depends);
    append(soft_refs);
    append(searchable);
    append(thumbnail_payload);
    append(thumbnail_table);
    append(ith);
    append(registry_main);
    append(registry_dep);
    append(world_tile);
    append(preload);
    append(payload0);
    append(payload1);
    append_u32(out, kPackageTag);
    append(trailer);
    return out;
}

std::vector<std::uint8_t> build_metadata_rich_package_swapped() {
    FixtureByteOrderGuard guard(true);
    return build_metadata_rich_package();
}

} // namespace test_fixtures

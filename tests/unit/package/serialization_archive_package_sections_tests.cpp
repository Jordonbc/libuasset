// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_sections.h"
#include "package/package_tables.h"
#include "support/allocation/allocation_failure_support.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#undef CHECK
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::CustomVersionContainer;
using libuasset::Diagnostics;
using libuasset::ErrorCategory;
using libuasset::FString;
using libuasset::GatherableTextData;
using libuasset::GatherableTextSection;
using libuasset::ImportTypeHierarchyEntry;
using libuasset::ImportTypeHierarchySection;
using libuasset::LocMetadataObject;
using libuasset::LocMetadataValue;
using libuasset::MetadataObjectEntry;
using libuasset::MetadataRootEntry;
using libuasset::MetadataSection;
using libuasset::MetadataTag;
using libuasset::NameEntry;
using libuasset::NameRef;
using libuasset::NameTable;
using libuasset::ObjectThumbnail;
using libuasset::PackageFileVersion;
using libuasset::ParseLimits;
using libuasset::SearchableNameEntry;
using libuasset::SearchableNamesSection;
using libuasset::SoftObjectPath;
using libuasset::SoftObjectPathTable;
using libuasset::SoftPackageReferenceList;
using libuasset::TextSourceSiteContext;
using libuasset::ThumbnailSection;
using libuasset::ThumbnailTableEntry;
using libuasset::TypeResource;
using libuasset::VersionView;
using libuasset::WorldTileInfo;
using libuasset::WorldTileInfoSection;
using libuasset::WorldTileLodInfo;

constexpr std::size_t GSectionOffset = 8U;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_fstring(std::vector<std::uint8_t>& out, std::string_view text, bool swapped) {
    if (text.empty()) {
        append_i32(out, 0, swapped);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U), swapped);
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0U);
}

void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number,
                     bool swapped) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

std::vector<std::uint8_t> embed_at_section_offset(const std::vector<std::uint8_t>& blob) {
    std::vector<std::uint8_t> bytes(GSectionOffset, 0U);
    bytes.insert(bytes.end(), blob.begin(), blob.end());
    return bytes;
}

NameTable make_names() {
    NameTable names;
    const std::array<const char*, 5> texts = {"None", "A", "B", "C", "D"};
    for (const char* text : texts) {
        NameEntry entry;
        entry.name = FString::from_ascii(text);
        names.push_back(std::move(entry));
    }
    return names;
}

PackageFileVersion make_versions(std::int32_t ue4, std::int32_t ue5) {
    PackageFileVersion versions;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    return versions;
}

long read_invalid_metadata_index(std::int32_t root_count, libuasset::Status& out_status) {
    const PackageFileVersion files = make_versions(522, 1018);
    CustomVersionContainer custom;
    const VersionView view(files, custom);
    const NameTable names = make_names();
    SoftObjectPathTable paths;
    paths.entries.push_back(SoftObjectPath{});

    std::vector<std::uint8_t> content;
    append_i32(content, 1, false);
    append_i32(content, root_count, false);
    append_i32(content, 99, false);
    const std::uint64_t required_after_counts = static_cast<std::uint64_t>(root_count) * 12U;
    if (required_after_counts > 4U) {
        content.insert(content.end(), static_cast<std::size_t>(required_after_counts - 4U), 0U);
    }
    const std::vector<std::uint8_t> bytes = embed_at_section_offset(content);
    BinaryReader reader(bytes);
    Diagnostics diagnostics;
    MetadataSection parsed;
    const allocation_test::SweepResult result =
        allocation_test::injected_call(allocation_test::kFailureDisabled, [&]() -> uasset_status {
            out_status = parsed.read(reader, static_cast<std::int32_t>(GSectionOffset), view, names,
                                     paths, bytes.size(), ParseLimits{}, diagnostics);
            return out_status.has_value() ? UASSET_OK : UASSET_ERROR_MALFORMED_STRUCTURE;
        });
    CHECK(!result.escaped_exception);
    CHECK(result.status == UASSET_ERROR_MALFORMED_STRUCTURE);
    return result.allocation_attempts;
}

void test_searchable_names_roundtrip_both_byte_orders() {
    SearchableNamesSection section;
    section.present = true;
    SearchableNameEntry first;
    first.package_index = -1;
    first.names.push_back(NameRef{1, 0});
    SearchableNameEntry second;
    second.package_index = 1;
    second.names.push_back(NameRef{2, 1});
    second.names.push_back(NameRef{3, 0});
    section.entries = {first, second};

    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        CHECK(section.write(writer).has_value());
        std::vector<std::uint8_t> expected;
        append_i32(expected, 2, swapped);
        append_i32(expected, -1, swapped);
        append_i32(expected, 1, swapped);
        append_name_ref(expected, 1, 0, swapped);
        append_i32(expected, 1, swapped);
        append_i32(expected, 2, swapped);
        append_name_ref(expected, 2, 1, swapped);
        append_name_ref(expected, 3, 0, swapped);
        CHECK(writer.bytes() == expected);

        const NameTable names = make_names();
        const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
        BinaryReader reader(bytes, swapped);
        Diagnostics diagnostics;
        SearchableNamesSection parsed;
        CHECK(
            parsed
                .read(reader, GSectionOffset, 1, 1, names, bytes.size(), ParseLimits{}, diagnostics)
                .has_value());
        CHECK(parsed.present && parsed.offset == GSectionOffset &&
              parsed.end_offset == bytes.size());
        CHECK(parsed.entries == section.entries);
    }

    // Truncation fails without replacing the previous parsed state.
    BinaryWriter writer(false);
    CHECK(section.write(writer).has_value());
    std::vector<std::uint8_t> truncated = writer.bytes();
    truncated.pop_back();
    const NameTable names = make_names();
    const std::vector<std::uint8_t> bytes = embed_at_section_offset(truncated);
    BinaryReader reader(bytes);
    Diagnostics diagnostics;
    SearchableNamesSection preserved;
    preserved.present = true;
    preserved.entries.push_back(first);
    const libuasset::Status status = preserved.read(reader, GSectionOffset, 1, 1, names,
                                                    bytes.size(), ParseLimits{}, diagnostics);
    CHECK(!status.has_value() && status.error().category == ErrorCategory::malformed_structure);
    CHECK(preserved.entries.size() == 1U && preserved.entries[0].package_index == -1);

    // Tight entry limit rejects the map count before reserving entries.
    BinaryReader limit_reader(bytes);
    ParseLimits tight;
    tight.max_section_entries = 1U;
    SearchableNamesSection limited;
    const libuasset::Status limit_status =
        limited.read(limit_reader, GSectionOffset, 1, 1, names, bytes.size(), tight, diagnostics);
    CHECK(!limit_status.has_value() &&
          limit_status.error().category == ErrorCategory::malformed_structure);
    CHECK(limit_status.error().message == "Collection count 2 exceeds limit 1 in searchable-names");
}

void test_soft_package_references_roundtrip_and_diagnostics() {
    SoftPackageReferenceList section;
    section.present = true;
    section.references = {NameRef{1, 0}, NameRef{2, 3}};
    const NameTable names = make_names();

    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        CHECK(section.write(writer).has_value());
        std::vector<std::uint8_t> expected;
        append_name_ref(expected, 1, 0, swapped);
        append_name_ref(expected, 2, 3, swapped);
        CHECK(writer.bytes() == expected);

        const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
        BinaryReader reader(bytes, swapped);
        Diagnostics diagnostics;
        SoftPackageReferenceList parsed;
        std::uint64_t end_offset = 0U;
        CHECK(parsed
                  .read(reader, 2, static_cast<std::int32_t>(GSectionOffset), names, bytes.size(),
                        ParseLimits{}, diagnostics, end_offset)
                  .has_value());
        CHECK(parsed.present && parsed.offset == GSectionOffset && end_offset == bytes.size());
        CHECK(parsed.references == section.references);
    }

    // Out-of-range name reference preserves the malformed category.
    BinaryWriter writer(false);
    CHECK(section.write(writer).has_value());
    const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
    BinaryReader reader(bytes);
    Diagnostics diagnostics;
    SoftPackageReferenceList parsed;
    std::uint64_t end_offset = 0U;
    const libuasset::Status status =
        parsed.read(reader, 2, static_cast<std::int32_t>(GSectionOffset), NameTable{}, bytes.size(),
                    ParseLimits{}, diagnostics, end_offset);
    CHECK(!status.has_value() && status.error().category == ErrorCategory::malformed_structure);
    CHECK(status.error().section == "name-table");

    BinaryReader negative_reader(bytes);
    const libuasset::Status negative =
        parsed.read(negative_reader, -1, static_cast<std::int32_t>(GSectionOffset), names,
                    bytes.size(), ParseLimits{}, diagnostics, end_offset);
    CHECK(!negative.has_value() &&
          negative.error().message == "SoftPackageReferencesCount is negative");
}

void test_import_type_hierarchy_roundtrip_and_bounds() {
    ImportTypeHierarchySection section;
    section.present = true;
    ImportTypeHierarchyEntry entry;
    entry.package_index = -1;
    TypeResource resource;
    resource.type_name = NameRef{1, 0};
    resource.package_name = NameRef{2, 0};
    resource.class_name = NameRef{3, 0};
    resource.class_package_name = NameRef{4, 0};
    entry.super_types.push_back(resource);
    section.entries.push_back(entry);
    const NameTable names = make_names();

    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        CHECK(section.write(writer).has_value());
        std::vector<std::uint8_t> expected;
        append_i32(expected, 1, swapped);
        append_i32(expected, -1, swapped);
        append_i32(expected, 1, swapped);
        append_name_ref(expected, 1, 0, swapped);
        append_name_ref(expected, 2, 0, swapped);
        append_name_ref(expected, 3, 0, swapped);
        append_name_ref(expected, 4, 0, swapped);
        CHECK(writer.bytes() == expected);

        const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
        BinaryReader reader(bytes, swapped);
        Diagnostics diagnostics;
        ImportTypeHierarchySection parsed;
        CHECK(parsed
                  .read(reader, static_cast<std::int32_t>(GSectionOffset), 1, 1, 1, names,
                        bytes.size(), ParseLimits{}, diagnostics)
                  .has_value());
        CHECK(parsed.present && parsed.offset == GSectionOffset &&
              parsed.end_offset == bytes.size());
        CHECK(parsed.entries.size() == 1U);
        if (parsed.entries.size() == 1U) {
            CHECK(parsed.entries[0].package_index == -1);
            CHECK(parsed.entries[0].super_types.size() == 1U);
            if (parsed.entries[0].super_types.size() == 1U) {
                CHECK(parsed.entries[0].super_types[0].type_name == resource.type_name);
                CHECK(parsed.entries[0].super_types[0].class_package_name ==
                      resource.class_package_name);
            }
        }
    }

    BinaryWriter writer(false);
    CHECK(section.write(writer).has_value());
    const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
    {
        BinaryReader reader(bytes);
        Diagnostics diagnostics;
        ImportTypeHierarchySection parsed;
        const libuasset::Status mismatch =
            parsed.read(reader, static_cast<std::int32_t>(GSectionOffset), 2, 1, 1, names,
                        bytes.size(), ParseLimits{}, diagnostics);
        CHECK(!mismatch.has_value() &&
              mismatch.error().category == ErrorCategory::malformed_structure);
        CHECK(mismatch.error().message.find("does not match summary count") != std::string::npos);
    }
    {
        BinaryReader reader(bytes);
        Diagnostics diagnostics;
        ImportTypeHierarchySection parsed;
        const libuasset::Status invalid_index =
            parsed.read(reader, static_cast<std::int32_t>(GSectionOffset), 1, 0, 0, names,
                        bytes.size(), ParseLimits{}, diagnostics);
        CHECK(!invalid_index.has_value() &&
              invalid_index.error().category == ErrorCategory::malformed_structure);
    }
}

void test_metadata_roundtrip_gate_and_preservation() {
    SoftObjectPath path;
    path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
    path.legacy_asset_path = NameRef{1, 0};
    path.legacy_sub_path = FString::from_ascii("Sub");
    MetadataSection section;
    section.present = true;
    MetadataObjectEntry object;
    object.object_path = path;
    object.tags.push_back(MetadataTag{NameRef{2, 0}, FString::from_ascii("TV")});
    section.object_entries.push_back(object);
    MetadataRootEntry root;
    root.key = NameRef{1, 0};
    root.value = FString::from_ascii("RV");
    section.root_entries.push_back(root);
    const NameTable names = make_names();

    // Below the soft object path list gate the path is serialized inline.
    {
        const PackageFileVersion files = make_versions(522, 1006);
        CustomVersionContainer custom;
        const VersionView view(files, custom);
        for (const bool swapped : {false, true}) {
            BinaryWriter writer(swapped);
            CHECK(section.write(writer, view, SoftObjectPathTable{}).has_value());
            const std::vector<std::uint8_t> blob = writer.bytes();
            const std::vector<std::uint8_t> bytes = embed_at_section_offset(blob);
            BinaryReader reader(bytes, swapped);
            Diagnostics diagnostics;
            MetadataSection parsed;
            CHECK(parsed
                      .read(reader, static_cast<std::int32_t>(GSectionOffset), view, names,
                            SoftObjectPathTable{}, bytes.size(), ParseLimits{}, diagnostics)
                      .has_value());
            CHECK(parsed.present && parsed.offset == GSectionOffset &&
                  parsed.end_offset == bytes.size());
            CHECK(parsed.root_entries.size() == 1U);
            if (parsed.root_entries.size() == 1U) {
                CHECK(parsed.root_entries[0].key == root.key);
                CHECK(parsed.root_entries[0].value == root.value);
            }
            CHECK(parsed.object_entries.size() == 1U);
            if (parsed.object_entries.size() == 1U) {
                CHECK(parsed.object_entries[0].object_path == path);
                CHECK(parsed.object_entries[0].soft_object_path_index == -1);
                CHECK(parsed.object_entries[0].tags.size() == 1U);
                if (parsed.object_entries[0].tags.size() == 1U) {
                    CHECK(parsed.object_entries[0].tags[0].key == object.tags[0].key);
                    CHECK(parsed.object_entries[0].tags[0].value == object.tags[0].value);
                }
            }
            BinaryWriter rewriter(swapped);
            CHECK(parsed.write(rewriter, view, SoftObjectPathTable{}).has_value());
            CHECK(rewriter.bytes() == blob);
        }
    }

    // At the gate with a populated table the path is indexed.
    {
        const PackageFileVersion files = make_versions(522, 1008);
        CustomVersionContainer custom;
        const VersionView view(files, custom);
        SoftObjectPathTable paths;
        paths.entries.push_back(path);
        for (const bool swapped : {false, true}) {
            BinaryWriter writer(swapped);
            CHECK(section.write(writer, view, paths).has_value());
            std::vector<std::uint8_t> expected;
            append_i32(expected, 1, swapped);
            append_i32(expected, 1, swapped);
            append_i32(expected, 0, swapped);
            append_i32(expected, 1, swapped);
            append_name_ref(expected, 2, 0, swapped);
            append_fstring(expected, "TV", swapped);
            append_name_ref(expected, 1, 0, swapped);
            append_fstring(expected, "RV", swapped);
            CHECK(writer.bytes() == expected);

            const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
            BinaryReader reader(bytes, swapped);
            Diagnostics diagnostics;
            MetadataSection parsed;
            CHECK(parsed
                      .read(reader, static_cast<std::int32_t>(GSectionOffset), view, names, paths,
                            bytes.size(), ParseLimits{}, diagnostics)
                      .has_value());
            CHECK(parsed.object_entries.size() == 1U);
            if (parsed.object_entries.size() == 1U) {
                CHECK(parsed.object_entries[0].soft_object_path_index == 0);
                CHECK(parsed.object_entries[0].object_path == path);
            }
        }
        SoftObjectPathTable other_paths;
        SoftObjectPath other_path = path;
        other_path.legacy_asset_path = NameRef{2, 0};
        other_paths.entries.push_back(other_path);
        BinaryWriter missing_writer(false);
        const libuasset::Status missing = section.write(missing_writer, view, other_paths);
        CHECK(!missing.has_value() && missing.error().category == ErrorCategory::preservation);
        CHECK(missing_writer.bytes().size() == 8U);
    }
}

void test_gatherable_text_roundtrip_and_metadata_budget() {
    GatherableTextSection section;
    section.present = true;
    GatherableTextData entry;
    entry.namespace_name = FString::from_ascii("NS");
    entry.source_string = FString::from_ascii("Source");
    LocMetadataObject::Entry bool_entry;
    bool_entry.key = FString::from_ascii("BoolKey");
    bool_entry.type = 1;
    bool_entry.bool_value = true;
    entry.source_metadata.entries.push_back(bool_entry);
    LocMetadataObject::Entry array_entry;
    array_entry.key = FString::from_ascii("ArrayKey");
    array_entry.type = 3;
    LocMetadataValue string_value;
    string_value.type = 2;
    string_value.string_value = FString::from_ascii("Value");
    LocMetadataValue nested_value;
    nested_value.type = 4;
    nested_value.object_value = std::make_shared<LocMetadataObject>();
    LocMetadataObject::Entry nested_bool;
    nested_bool.key = FString::from_ascii("Nested");
    nested_bool.type = 1;
    nested_bool.bool_value = false;
    nested_value.object_value->entries.push_back(nested_bool);
    array_entry.array_values.push_back(string_value);
    array_entry.array_values.push_back(nested_value);
    entry.source_metadata.entries.push_back(array_entry);
    TextSourceSiteContext context;
    context.key_name = FString::from_ascii("Ctx");
    context.site_description = FString::from_ascii("Desc");
    context.is_editor_only = true;
    context.is_optional = false;
    context.has_dev_notes = true;
    context.dev_notes = FString::from_ascii("DevNotes");
    entry.contexts.push_back(context);
    section.entries.push_back(entry);

    {
        const PackageFileVersion files = make_versions(522, 1018);
        CustomVersionContainer custom;
        custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
                   libuasset::custom_version::kFortniteMainAddDevNotesToFText);
        const VersionView view(files, custom);
        for (const bool swapped : {false, true}) {
            BinaryWriter writer(swapped);
            CHECK(section.write(writer, view, false).has_value());
            const std::vector<std::uint8_t> blob = writer.bytes();
            const std::vector<std::uint8_t> bytes = embed_at_section_offset(blob);
            BinaryReader reader(bytes, swapped);
            Diagnostics diagnostics;
            GatherableTextSection parsed;
            CHECK(parsed
                      .read(reader, 1, static_cast<std::int32_t>(GSectionOffset), view,
                            bytes.size(), ParseLimits{}, diagnostics, false)
                      .has_value());
            CHECK(parsed.present && parsed.offset == GSectionOffset &&
                  parsed.end_offset == bytes.size());
            CHECK(parsed.entries.size() == 1U);
            if (parsed.entries.size() == 1U) {
                CHECK(parsed.entries[0].namespace_name == entry.namespace_name);
                CHECK(parsed.entries[0].contexts.size() == 1U);
                if (parsed.entries[0].contexts.size() == 1U) {
                    CHECK(parsed.entries[0].contexts[0].has_dev_notes);
                    CHECK(parsed.entries[0].contexts[0].dev_notes == context.dev_notes);
                }
            }
            BinaryWriter rewriter(swapped);
            CHECK(parsed.write(rewriter, view, false).has_value());
            CHECK(rewriter.bytes() == blob);
        }
    }

    // Filtered packages omit the DevNotes field and leave has_dev_notes false.
    {
        const PackageFileVersion files = make_versions(522, 1018);
        CustomVersionContainer custom;
        custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
                   libuasset::custom_version::kFortniteMainAddDevNotesToFText);
        const VersionView view(files, custom);
        BinaryWriter writer(false);
        CHECK(section.write(writer, view, true).has_value());
        const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
        BinaryReader reader(bytes);
        Diagnostics diagnostics;
        GatherableTextSection parsed;
        CHECK(parsed
                  .read(reader, 1, static_cast<std::int32_t>(GSectionOffset), view, bytes.size(),
                        ParseLimits{}, diagnostics, true)
                  .has_value());
        CHECK(parsed.entries.size() == 1U);
        if (parsed.entries.size() == 1U && parsed.entries[0].contexts.size() == 1U) {
            CHECK(!parsed.entries[0].contexts[0].has_dev_notes);
        }
    }

    // Metadata entry budget rejects oversized object metadata before reserve.
    {
        const PackageFileVersion files = make_versions(522, 1018);
        CustomVersionContainer custom;
        const VersionView view(files, custom);
        BinaryWriter writer(false);
        CHECK(section.write(writer, view, true).has_value());
        const std::vector<std::uint8_t> bytes = embed_at_section_offset(writer.bytes());
        BinaryReader reader(bytes);
        Diagnostics diagnostics;
        ParseLimits tight;
        tight.max_metadata_entries = 1U;
        GatherableTextSection parsed;
        const libuasset::Status status =
            parsed.read(reader, 1, static_cast<std::int32_t>(GSectionOffset), view, bytes.size(),
                        tight, diagnostics, true);
        CHECK(!status.has_value() && status.error().category == ErrorCategory::malformed_structure);
        CHECK(status.error().message == "Collection count 2 exceeds limit 1 in loc-metadata");
    }
}

void test_world_tile_roundtrip_and_gate_boundaries() {
    WorldTileInfoSection section;
    section.present = true;
    section.info.position_x = 1;
    section.info.position_y = -2;
    section.info.position_z = 3;
    section.info.bounds = {-1.0F, -2.0F, -3.5F, 4.5F, 5.5F, 6.5F};
    section.info.layer.name = FString::from_ascii("Layer");
    section.info.layer.reserved0 = 11;
    section.info.layer.reserved1_x = 22;
    section.info.layer.reserved1_y = 33;
    section.info.layer.streaming_distance = 44;
    section.info.layer.distance_streaming_enabled = true;
    section.info.hide_in_tile_view = false;
    section.info.parent_tile_package_name = FString::from_ascii("Parent");
    WorldTileLodInfo lod;
    lod.relative_streaming_distance = 55;
    lod.reserved0 = 0.5F;
    lod.reserved1 = -0.25F;
    lod.reserved2 = 66;
    lod.reserved3 = 77;
    section.info.lod_info.push_back(lod);
    section.info.z_order = 88;
    const PackageFileVersion versions = make_versions(522, 1018);

    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        CHECK(section.write(writer, versions, ParseLimits{}).has_value());
        const std::vector<std::uint8_t> blob = writer.bytes();
        const std::vector<std::uint8_t> bytes = embed_at_section_offset(blob);
        BinaryReader reader(bytes, swapped);
        Diagnostics diagnostics;
        WorldTileInfoSection parsed;
        CHECK(parsed
                  .read(reader, static_cast<std::int32_t>(GSectionOffset), versions, bytes.size(),
                        ParseLimits{}, diagnostics)
                  .has_value());
        CHECK(parsed.present && parsed.offset == GSectionOffset &&
              parsed.end_offset == bytes.size());
        CHECK(parsed.info.position_y == -2 && parsed.info.bounds == section.info.bounds);
        CHECK(parsed.info.layer.name == section.info.layer.name &&
              parsed.info.parent_tile_package_name == section.info.parent_tile_package_name);
        CHECK(parsed.info.lod_info.size() == 1U && parsed.info.z_order == 88);
        BinaryWriter rewriter(swapped);
        CHECK(parsed.write(rewriter, versions, ParseLimits{}).has_value());
        CHECK(rewriter.bytes() == blob);
    }

    BinaryWriter writer(false);
    const PackageFileVersion older = make_versions(521, 1018);
    const libuasset::Status older_status = section.write(writer, older, ParseLimits{});
    CHECK(!older_status.has_value() &&
          older_status.error().category == ErrorCategory::unsupported_operation &&
          older_status.error().path == "WorldTileInfoDataOffset" && writer.bytes().empty());

    const PackageFileVersion newer = make_versions(523, 1018);
    const libuasset::Status newer_status = section.write(writer, newer, ParseLimits{});
    CHECK(!newer_status.has_value() &&
          newer_status.error().category == ErrorCategory::unsupported_version);
    CHECK(writer.bytes().empty());

    // Truncated stream leaves the destination untouched.
    BinaryWriter valid_writer(false);
    CHECK(section.write(valid_writer, versions, ParseLimits{}).has_value());
    std::vector<std::uint8_t> truncated = valid_writer.bytes();
    truncated.resize(truncated.size() - 1U);
    const std::vector<std::uint8_t> bytes = embed_at_section_offset(truncated);
    BinaryReader reader(bytes);
    Diagnostics diagnostics;
    WorldTileInfoSection preserved;
    preserved.present = true;
    preserved.info.position_x = 123;
    const libuasset::Status truncated_status =
        preserved.read(reader, static_cast<std::int32_t>(GSectionOffset), versions, bytes.size(),
                       ParseLimits{}, diagnostics);
    CHECK(!truncated_status.has_value());
    CHECK(preserved.info.position_x == 123);
}

void test_thumbnail_roundtrip_and_negative_height() {
    ThumbnailSection section;
    section.present = true;
    ThumbnailTableEntry entry;
    entry.object_class_name = FString::from_ascii("Class");
    entry.object_path_without_package_name = FString::from_ascii("Obj");
    entry.thumbnail.width = 4;
    entry.thumbnail.height = 5;
    entry.thumbnail.is_jpeg = true;
    entry.thumbnail.compressed_data = {1U, 2U, 3U};
    section.entries.push_back(entry);

    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        const std::uint64_t section_file_offset = GSectionOffset;
        CHECK(section.write(writer, section_file_offset).has_value());
        const std::vector<std::uint8_t> blob = writer.bytes();
        // Payload: width, encoded height, data size, three bytes.
        const std::uint64_t payload_size = 15U;
        const std::uint64_t table_offset = GSectionOffset + payload_size;
        std::vector<std::uint8_t> bytes(GSectionOffset, 0U);
        bytes.insert(bytes.end(), blob.begin(), blob.end());
        BinaryReader reader(bytes, swapped);
        Diagnostics diagnostics;
        ThumbnailSection parsed;
        CHECK(parsed
                  .read(reader, static_cast<std::int32_t>(table_offset), bytes.size(),
                        ParseLimits{}, diagnostics)
                  .has_value());
        CHECK(parsed.present && parsed.offset == table_offset && parsed.end_offset == bytes.size());
        CHECK(parsed.entries.size() == 1U);
        if (parsed.entries.size() == 1U) {
            CHECK(parsed.entries[0].original_file_offset == GSectionOffset);
            CHECK(parsed.entries[0].original_payload_offset == GSectionOffset);
            CHECK(parsed.entries[0].original_payload_size == payload_size);
            CHECK(parsed.entries[0].thumbnail.is_jpeg);
            CHECK(parsed.entries[0].thumbnail.height == 5);
            CHECK(parsed.entries[0].thumbnail.compressed_data == entry.thumbnail.compressed_data);
        }
        BinaryWriter rewriter(swapped);
        CHECK(parsed.write(rewriter, section_file_offset).has_value());
        CHECK(rewriter.bytes() == blob);
    }

    // Malformed negative width reports the legacy payload error.
    std::vector<std::uint8_t> bad_payload;
    append_i32(bad_payload, -1, false);
    append_i32(bad_payload, 2, false);
    append_i32(bad_payload, 0, false);
    std::vector<std::uint8_t> bad_table;
    append_i32(bad_table, 1, false);
    append_fstring(bad_table, "C", false);
    append_fstring(bad_table, "O", false);
    append_i32(bad_table, static_cast<std::int32_t>(GSectionOffset), false);
    std::vector<std::uint8_t> bytes(GSectionOffset, 0U);
    bytes.insert(bytes.end(), bad_payload.begin(), bad_payload.end());
    const std::uint64_t table_offset = bytes.size();
    bytes.insert(bytes.end(), bad_table.begin(), bad_table.end());
    BinaryReader reader(bytes);
    Diagnostics diagnostics;
    ThumbnailSection parsed;
    const libuasset::Status status = parsed.read(reader, static_cast<std::int32_t>(table_offset),
                                                 bytes.size(), ParseLimits{}, diagnostics);
    CHECK(!status.has_value() && status.error().category == ErrorCategory::malformed_structure);
    CHECK(status.error().message == "Thumbnail width is negative");
}

void test_metadata_invalid_object_index_before_root_allocation() {
    libuasset::Status small_root_status;
    const long small_root_attempts = read_invalid_metadata_index(0, small_root_status);
    libuasset::Status large_root_status;
    const long large_root_attempts = read_invalid_metadata_index(10000, large_root_status);
    CHECK(!small_root_status.has_value() && !large_root_status.has_value());
    if (!small_root_status.has_value() && !large_root_status.has_value()) {
        CHECK(large_root_status.error().category == ErrorCategory::malformed_structure);
        CHECK(large_root_status.error().section == "package-metadata");
        CHECK(large_root_status.error().has_offset && large_root_status.error().offset == 16U);
        CHECK(large_root_status.error().message == small_root_status.error().message);
        CHECK(large_root_status.error().message.find("soft object path index 99") !=
              std::string::npos);
    }
    CHECK(large_root_attempts == small_root_attempts);
}

} // namespace

int main() {
    test_searchable_names_roundtrip_both_byte_orders();
    test_soft_package_references_roundtrip_and_diagnostics();
    test_import_type_hierarchy_roundtrip_and_bounds();
    test_metadata_roundtrip_gate_and_preservation();
    test_metadata_invalid_object_index_before_root_allocation();
    test_gatherable_text_roundtrip_and_metadata_budget();
    test_world_tile_roundtrip_and_gate_boundaries();
    test_thumbnail_roundtrip_and_negative_height();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.serialization_archive_package_sections\n");
        return 0;
    }
    std::fprintf(stderr, "%d serialization archive package sections check(s) failed\n", GFailures);
    return 1;
}

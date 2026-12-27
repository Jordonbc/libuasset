// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_section_validation.h"
#include "package/package_sections.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint64_t kSectionOffset = 4U;
constexpr std::uint32_t kLowByteMask = 0xFFU;
constexpr std::int32_t kCurrentUe4 = 522;
constexpr std::int32_t kCurrentUe5 = 1018;
constexpr std::uint64_t kOffsetTableHeaderSize = 16U;
constexpr std::uint64_t kOffsetTableRowSize = 16U;
constexpr std::uint64_t kOffsetTableBlockSize = 64U;
constexpr std::uint64_t kOverflowOffset = 72U;
constexpr std::uint64_t kZeroCountOffset = 0U;
constexpr std::size_t kDefaultSectionEntries = 1U << 24;
constexpr std::uint64_t kDefaultMetadataEntries = 1U << 20;

/** Appends a 32-bit word in the selected byte order. */
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kLowByteMask));
    }
}

/** Appends a signed 32-bit value in the selected byte order. */
void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends an FName reference with number zero. */
void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_u32(out, index, swapped);
    put_u32(out, kZeroCountOffset, swapped);
}

/** Appends an ANSI FString in the selected byte order. */
void put_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    put_i32(out, static_cast<std::int32_t>(length == 0U ? 0U : length + 1U), swapped);
    if (length != 0U) {
        out.insert(out.end(), text, text + length + 1U);
    }
}

/** Writes a 32-bit value at an absolute byte offset. */
void write_u32_at(std::vector<std::uint8_t>& bytes, std::uint64_t offset, std::uint32_t value,
                  bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        bytes[static_cast<std::size_t>(offset + index)] =
            static_cast<std::uint8_t>((value >> shift) & kLowByteMask);
    }
}

/** Writes an offset-table header with one fixed entry slot at offset. */
void write_offset_header(std::vector<std::uint8_t>& bytes, std::uint64_t offset,
                         std::uint32_t overflow_low, std::uint32_t size_low, bool swapped) {
    bytes[static_cast<std::size_t>(offset + 0U)] = static_cast<std::uint8_t>('S');
    bytes[static_cast<std::size_t>(offset + 1U)] = static_cast<std::uint8_t>('P');
    bytes[static_cast<std::size_t>(offset + 2U)] = static_cast<std::uint8_t>('O');
    bytes[static_cast<std::size_t>(offset + 3U)] = static_cast<std::uint8_t>('T');
    bytes[static_cast<std::size_t>(offset + 4U)] = 1U;
    bytes[static_cast<std::size_t>(offset + 5U)] =
        static_cast<std::uint8_t>(kOffsetTableHeaderSize);
    bytes[static_cast<std::size_t>(offset + 6U)] = 0U;
    bytes[static_cast<std::size_t>(offset + 7U)] = 0U;
    write_u32_at(bytes, offset + 8U, overflow_low, swapped);
    write_u32_at(bytes, offset + 12U, size_low, swapped);
}

/** Returns a valid single-entry None name table. */
libuasset::NameTable make_names() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("None");
    names.entries().push_back(std::move(entry));
    return names;
}

/** Returns a one-entry soft object path table. */
libuasset::SoftObjectPathTable make_soft_paths() {
    libuasset::SoftObjectPathTable paths;
    libuasset::SoftObjectPath path;
    path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    paths.entries.push_back(std::move(path));
    return paths;
}

/** Builds the current version view used by metadata and gatherable readers. */
libuasset::VersionView make_versions(libuasset::PackageFileVersion& files,
                                     libuasset::CustomVersionContainer& custom) {
    files.ue4 = kCurrentUe4;
    files.ue5 = kCurrentUe5;
    custom = {};
    return libuasset::VersionView(files, custom);
}

/** Appends one gatherable entry with optional DevNotes string bytes. */
void put_gatherable_entry(std::vector<std::uint8_t>& out, bool swapped, bool include_dev_notes,
                          const char* dev_notes) {
    put_fstring(out, "", swapped); /* namespace */
    put_fstring(out, "", swapped); /* source */
    put_i32(out, 0, swapped);      /* source metadata entry count */
    put_i32(out, 1, swapped);      /* context count */
    put_fstring(out, "", swapped); /* context key */
    put_fstring(out, "", swapped); /* site description */
    put_u32(out, 0U, swapped);     /* IsEditorOnly */
    put_u32(out, 0U, swapped);     /* IsOptional */
    if (include_dev_notes) {
        put_fstring(out, dev_notes, swapped);
    }
    put_i32(out, 0, swapped); /* InfoMetaData entry count */
    put_i32(out, 0, swapped); /* KeyMetaData entry count */
}

/** Checks for a structured malformed error with expected section/path/limit. */
void check_section_error(const libuasset::Status& status, const char* section, const char* path,
                         const char* message_fragment, bool expect_path) {
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    CHECK(status.error().section == section);
    if (message_fragment != nullptr) {
        CHECK(status.error().message.find(message_fragment) != std::string::npos);
    }
    if (expect_path) {
        CHECK(status.error().path == path);
        CHECK(!status.error().limit.empty());
    }
}

/** Verifies C-string FileOffset path diagnostics for a section error. */
void check_file_offset_error(const libuasset::Status& status) {
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    CHECK(status.error().section == "thumbnails");
    CHECK(status.error().path == "Thumbnails[0].FileOffset");
    CHECK(!status.error().limit.empty());
}

/** Verifies searchable-name bounds and transactional failures in one byte order. */
void test_searchable_bounds(bool swapped) {
    const libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(32U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status = section.read(reader, static_cast<std::uint64_t>(-1), 1, 0,
                                                      names, 16U, limits, diagnostics);
        check_section_error(status, "searchable-names", "SearchableNamesOffset", "negative", true);
        CHECK(section.entries.empty() && !section.present);
    }
    {
        std::vector<std::uint8_t> bytes(64U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status =
            section.read(reader, 48U, 1, 0, names, 16U, limits, diagnostics);
        check_section_error(status, "searchable-names", "SearchableNamesOffset", "outside", true);
        CHECK(section.entries.empty() && !section.present);
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, -1, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status =
            section.read(reader, kSectionOffset, 1, 0, names, bytes.size(), limits, diagnostics);
        check_section_error(status, "searchable-names", nullptr, "Negative collection count",
                            false);
        CHECK(section.entries.empty());
    }
    {
        limits.max_section_entries = 1U;
        std::vector<std::uint8_t> content;
        put_i32(content, 2, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status =
            section.read(reader, kSectionOffset, 1, 0, names, bytes.size(), limits, diagnostics);
        check_section_error(status, "searchable-names", nullptr, "exceeds limit", false);
        CHECK(section.entries.empty());
        limits.max_section_entries = kDefaultSectionEntries;
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, 2, swapped); /* map count */
        put_i32(content, 1, swapped); /* first package index */
        put_i32(content, 1, swapped); /* first name count */
        put_name(content, 0U, swapped);
        put_i32(content, 1, swapped); /* second package index */
        put_i32(content, 1, swapped); /* second name count, missing ref */
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status =
            section.read(reader, kSectionOffset, 1, 0, names, bytes.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(status.error().section == "searchable-names");
        }
        CHECK(section.entries.empty() && !section.present);
    }
}

/** Verifies metadata bounds and transactional failures in one byte order. */
void test_metadata_bounds(bool swapped) {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView versions = make_versions(files, custom);
    const libuasset::NameTable names = make_names();
    const libuasset::SoftObjectPathTable soft_paths = make_soft_paths();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(32U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::MetadataSection section;
        const libuasset::Status status =
            section.read(reader, -1, versions, names, soft_paths, 16U, limits, diagnostics);
        check_section_error(status, "package-metadata", "MetaDataOffset", "negative", true);
        CHECK(section.object_entries.empty() && section.root_entries.empty() && !section.present);
    }
    {
        std::vector<std::uint8_t> bytes(64U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::MetadataSection section;
        const libuasset::Status status =
            section.read(reader, 48, versions, names, soft_paths, 16U, limits, diagnostics);
        check_section_error(status, "package-metadata", "MetaDataOffset", "outside", true);
        CHECK(section.object_entries.empty() && section.root_entries.empty());
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, -1, swapped);
        put_i32(content, 0, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::MetadataSection section;
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, names,
                         soft_paths, bytes.size(), limits, diagnostics);
        check_section_error(status, "package-metadata", nullptr, "Negative collection count",
                            false);
        CHECK(section.object_entries.empty() && section.root_entries.empty());
    }
    {
        limits.max_section_entries = 1U;
        std::vector<std::uint8_t> content;
        put_i32(content, 0, swapped);
        put_i32(content, 2, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::MetadataSection section;
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, names,
                         soft_paths, bytes.size(), limits, diagnostics);
        check_section_error(status, "package-metadata", nullptr, "exceeds limit", false);
        CHECK(section.object_entries.empty() && section.root_entries.empty());
        limits.max_section_entries = kDefaultSectionEntries;
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, 2, swapped); /* object count */
        put_i32(content, 0, swapped); /* root count */
        put_i32(content, 0, swapped); /* first soft path index */
        put_i32(content, 1, swapped); /* first tag count */
        put_name(content, 0U, swapped);
        put_fstring(content, "A", swapped);
        put_i32(content, 0, swapped); /* second soft path index */
        put_i32(content, 1, swapped); /* second tag count, missing key/value */
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::MetadataSection section;
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, names,
                         soft_paths, bytes.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(status.error().section == "package-metadata");
        }
        CHECK(section.object_entries.empty() && section.root_entries.empty());
    }
}

/** Verifies gatherable text bounds, metadata budget and transactional failures. */
void test_gatherable_bounds(bool swapped) {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView versions = make_versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(32U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 0, -1, versions, 16U, limits, diagnostics);
        check_section_error(status, "gatherable-text", "GatherableTextDataOffset", "negative",
                            true);
        CHECK(section.entries.empty() && !section.present);
    }
    {
        std::vector<std::uint8_t> bytes(64U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, 48, versions, 16U, limits, diagnostics);
        check_section_error(status, "gatherable-text", "GatherableTextDataOffset", "outside", true);
        CHECK(section.entries.empty());
    }
    {
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, -1, static_cast<std::int32_t>(kSectionOffset), versions,
                         kSectionOffset, limits, diagnostics);
        check_section_error(status, "gatherable-text", "GatherableTextDataCount", "negative", true);
        CHECK(section.entries.empty());
    }
    {
        limits.max_section_entries = 1U;
        std::vector<std::uint8_t> bytes(64U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 2, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        check_section_error(status, "gatherable-text", "GatherableTextDataCount", "exceeds", true);
        CHECK(section.entries.empty());
        limits.max_section_entries = kDefaultSectionEntries;
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, 0, swapped); /* namespace */
        put_i32(content, 0, swapped); /* source */
        put_i32(content, 0, swapped); /* source metadata count */
        put_i32(content, 0, swapped); /* context count */
        put_i32(content, 0, swapped); /* truncated second entry namespace only */
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 2, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(status.error().section == "gatherable-text");
        }
        CHECK(section.entries.empty() && !section.present);
    }
    {
        limits.max_metadata_entries = 2U;
        std::vector<std::uint8_t> content;
        put_i32(content, 0, swapped); /* namespace */
        put_i32(content, 0, swapped); /* source */
        put_i32(content, 1, swapped); /* source metadata entry count */
        put_i32(content, 0, swapped); /* metadata key */
        put_i32(content, 4, swapped); /* object metadata type */
        put_i32(content, 2, swapped); /* nested object count exceeds remaining budget */
        content.insert(content.end(), 24U, 0U);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        check_section_error(status, "loc-metadata", nullptr, "exceeds limit", false);
        CHECK(section.entries.empty() && !section.present);
        limits.max_metadata_entries = kDefaultMetadataEntries;
    }
}

/** Verifies DevNotes gating by AddDevNotesToFText and editor-only filtering. */
void test_gatherable_dev_notes_gate(bool swapped) {
    libuasset::PackageFileVersion files;
    files.ue4 = kCurrentUe4;
    files.ue5 = kCurrentUe5;
    libuasset::CustomVersionContainer custom;
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               libuasset::custom_version::kFortniteMainAddDevNotesToFText);
    const libuasset::VersionView versions(files, custom);
    CHECK(versions.add_dev_notes_to_ftext());
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    constexpr const char* kDevNotes = "Notes";

    std::vector<std::uint8_t> unfiltered_content;
    put_gatherable_entry(unfiltered_content, swapped, true, kDevNotes);
    std::vector<std::uint8_t> unfiltered_bytes(kSectionOffset, 0U);
    unfiltered_bytes.insert(unfiltered_bytes.end(), unfiltered_content.begin(),
                            unfiltered_content.end());

    std::vector<std::uint8_t> filtered_content;
    put_gatherable_entry(filtered_content, swapped, false, kDevNotes);
    std::vector<std::uint8_t> filtered_bytes(kSectionOffset, 0U);
    filtered_bytes.insert(filtered_bytes.end(), filtered_content.begin(), filtered_content.end());

    {
        libuasset::BinaryReader reader(unfiltered_bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         unfiltered_bytes.size(), limits, diagnostics, false);
        CHECK(status.has_value());
        CHECK(section.entries.size() == 1U);
        if (section.entries.size() == 1U && section.entries[0].contexts.size() == 1U) {
            const libuasset::TextSourceSiteContext& context = section.entries[0].contexts[0];
            CHECK(context.has_dev_notes);
            CHECK(context.dev_notes.to_utf8() == kDevNotes);
        }
        CHECK(section.end_offset == unfiltered_bytes.size());
    }
    {
        libuasset::BinaryReader reader(filtered_bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         filtered_bytes.size(), limits, diagnostics, true);
        CHECK(status.has_value());
        CHECK(section.entries.size() == 1U);
        if (section.entries.size() == 1U && section.entries[0].contexts.size() == 1U) {
            const libuasset::TextSourceSiteContext& context = section.entries[0].contexts[0];
            CHECK(!context.has_dev_notes && context.dev_notes.to_utf8().empty());
        }
        CHECK(section.end_offset == filtered_bytes.size());
    }
    {
        /* Filtered reads must not consume unfiltered DevNotes bytes. */
        libuasset::BinaryReader reader(unfiltered_bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         unfiltered_bytes.size(), limits, diagnostics, true);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(section.entries.empty() && !section.present);
    }
    {
        /* Unfiltered reads require the DevNotes field to be present. */
        libuasset::BinaryReader reader(filtered_bytes, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         filtered_bytes.size(), limits, diagnostics, false);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(section.entries.empty() && !section.present);
    }
    {
        /* Truncated DevNotes bytes remain malformed when unfiltered. */
        std::vector<std::uint8_t> truncated = unfiltered_bytes;
        truncated.resize(truncated.size() - 8U);
        libuasset::BinaryReader reader(truncated, swapped);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         truncated.size(), limits, diagnostics, false);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(section.entries.empty() && !section.present);
    }
    {
        libuasset::GatherableTextSection section;
        libuasset::GatherableTextData entry;
        libuasset::TextSourceSiteContext context;
        context.has_dev_notes = true;
        context.dev_notes = libuasset::FString::from_ascii(kDevNotes);
        entry.contexts.push_back(std::move(context));
        section.entries.push_back(std::move(entry));

        libuasset::BinaryWriter unfiltered_writer(swapped);
        CHECK(section.write(unfiltered_writer, versions, false).has_value());
        CHECK(unfiltered_writer.take_bytes() == unfiltered_content);

        libuasset::BinaryWriter filtered_writer(swapped);
        CHECK(section.write(filtered_writer, versions, true).has_value());
        CHECK(filtered_writer.take_bytes() == filtered_content);
    }
}

/** Verifies thumbnail bounds and transactional failures in one byte order. */
void test_thumbnail_bounds(bool swapped) {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(32U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(reader, -1, 16U, limits, diagnostics);
        check_section_error(status, "thumbnails", "ThumbnailTableOffset", "negative", true);
        CHECK(section.entries.empty() && !section.present);
    }
    {
        std::vector<std::uint8_t> bytes(64U, 0U);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(reader, 48, 16U, limits, diagnostics);
        check_section_error(status, "thumbnails", "ThumbnailTableOffset", "outside", true);
        CHECK(section.entries.empty());
    }
    {
        std::vector<std::uint8_t> content;
        put_i32(content, -1, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(
            reader, static_cast<std::int32_t>(kSectionOffset), bytes.size(), limits, diagnostics);
        check_section_error(status, "thumbnails", nullptr, "Negative collection count", false);
        CHECK(section.entries.empty());
    }
    {
        limits.max_section_entries = 1U;
        std::vector<std::uint8_t> content;
        put_i32(content, 2, swapped);
        std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
        bytes.insert(bytes.end(), content.begin(), content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(
            reader, static_cast<std::int32_t>(kSectionOffset), bytes.size(), limits, diagnostics);
        check_section_error(status, "thumbnails", nullptr, "exceeds limit", false);
        CHECK(section.entries.empty());
        limits.max_section_entries = kDefaultSectionEntries;
    }
    {
        std::vector<std::uint8_t> bytes(128U, 0U);
        std::vector<std::uint8_t> content;
        put_i32(content, 1, swapped);
        put_fstring(content, "A", swapped);
        put_fstring(content, "P", swapped);
        put_i32(content, 72, swapped); /* payload header crosses header_limit=80 */
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(kSectionOffset), content.begin(),
                     content.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(
            reader, static_cast<std::int32_t>(kSectionOffset), 80U, limits, diagnostics);
        check_file_offset_error(status);
        CHECK(section.entries.empty() && !section.present);
    }
    {
        constexpr std::uint64_t kPayloadOffset = 20U;
        constexpr std::uint64_t kTableOffset = 60U;
        constexpr std::uint64_t kHeaderLimit = 80U;
        std::vector<std::uint8_t> bytes(96U, 0U);
        write_u32_at(bytes, kPayloadOffset, 1U, swapped);
        write_u32_at(bytes, kPayloadOffset + 4U, 1U, swapped);
        write_u32_at(bytes, kPayloadOffset + 8U, 0U, swapped);
        std::vector<std::uint8_t> table;
        put_i32(table, 2, swapped);
        put_fstring(table, "", swapped);
        put_fstring(table, "", swapped);
        put_i32(table, static_cast<std::int32_t>(kPayloadOffset), swapped);
        put_i32(table, 100, swapped); /* truncated second entry class name */
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(kTableOffset), table.begin(),
                     table.end());
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::ThumbnailSection section;
        const libuasset::Status status = section.read(
            reader, static_cast<std::int32_t>(kTableOffset), kHeaderLimit, limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(status.error().section == "thumbnails");
        }
        CHECK(section.entries.empty() && !section.present);
    }
}

/** Verifies offset-table header spans and transactional failures in one byte order. */
void test_offset_table_bounds(bool swapped) {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(128U, 0U);
        write_offset_header(bytes, 64U, 0U, 32U, swapped);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        const libuasset::Status status = table.read(reader, 64U, 32U, limits, diagnostics);
        check_section_error(status, "offset-table", "OffsetTableOffset", "exceeds", true);
        CHECK(table.rows.empty() && table.table_offsets.empty() && !table.present);
    }
    {
        std::vector<std::uint8_t> bytes(64U, 0U);
        write_offset_header(bytes, 24U, 0U, 32U, swapped);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        const libuasset::Status status = table.read(reader, 24U, 32U, limits, diagnostics);
        check_section_error(status, "offset-table", "OffsetTableOffset", "exceeds", true);
        CHECK(table.rows.empty() && table.table_offsets.empty());
    }
    {
        std::vector<std::uint8_t> bytes(128U, 0U);
        write_offset_header(bytes, kSectionOffset, 0U,
                            static_cast<std::uint32_t>(kOffsetTableBlockSize), swapped);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, kSectionOffset, 32U, limits, diagnostics);
        check_section_error(status, "offset-table", "OffsetTableOffset", "exceeds", true);
        CHECK(table.rows.empty() && table.table_offsets.empty());
    }
    {
        limits.max_section_entries = 1U;
        std::vector<std::uint8_t> bytes(128U, 0U);
        write_offset_header(bytes, kSectionOffset, 0U, 48U, swapped);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, kSectionOffset, 64U, limits, diagnostics);
        check_section_error(status, "offset-table", nullptr, "row count exceeds limit", false);
        CHECK(table.rows.empty() && table.table_offsets.empty());
        limits.max_section_entries = kDefaultSectionEntries;
    }
    {
        std::vector<std::uint8_t> bytes(80U, 0U);
        write_offset_header(bytes, kSectionOffset, static_cast<std::uint32_t>(kOverflowOffset), 32U,
                            swapped);
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, kSectionOffset, 48U, limits, diagnostics);
        check_section_error(status, "offset-table", "OverflowOffset", "exceeds", true);
        CHECK(table.rows.empty() && table.table_offsets.empty() && !table.present);
    }
    {
        std::vector<std::uint8_t> bytes(48U, 0U);
        write_offset_header(bytes, kSectionOffset, 0U, 32U, swapped);
        bytes[static_cast<std::size_t>(kOffsetTableRowSize + kSectionOffset)] = 0U;
        libuasset::BinaryReader reader(bytes, swapped);
        libuasset::OffsetTable table;
        table.rows.push_back(libuasset::OffsetTableRow{});
        CHECK(table.read(reader, 0U, 32U, limits, diagnostics).has_value());
        CHECK(!table.present && table.rows.empty() && table.end_offset == 0U);
    }
}

} // namespace

int main() {
    const bool modes[2] = {false, true};
    for (std::size_t index = 0U; index < 2U; ++index) {
        test_searchable_bounds(modes[index]);
        test_metadata_bounds(modes[index]);
        test_gatherable_bounds(modes[index]);
        test_gatherable_dev_notes_gate(modes[index]);
        test_thumbnail_bounds(modes[index]);
        test_offset_table_bounds(modes[index]);
    }
    return GFailures == 0 ? 0 : 1;
}

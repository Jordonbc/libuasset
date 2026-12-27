// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/package/thumbnail.h>
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/advanced/validation/semantic_validation.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "core/blake3.h"
#include "support/package/metadata_fixture.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint32_t kPackageTag = 0x9E2A83C1U;
constexpr std::int32_t kTrailerVersionV2 = 2;
constexpr std::uint32_t kTrailerHeaderFixedSize = 28U;
constexpr std::uint32_t kTrailerEntryV2Size = 49U;
constexpr std::uint32_t kTrailerFooterSize = 20U;
constexpr std::uint64_t kTrailerPayloadOffset = 0U;
constexpr std::uint16_t kTrailerEntryFilterFlags = 1U;
constexpr std::uint8_t kTrailerEntryAccessModeLocal = 0U;
constexpr std::uint8_t kTrailerIdentifierSeed = 0x31U;
constexpr std::size_t kBulkRecordSize = 20U;
constexpr std::size_t kEditorBulkPrefixSize = 56U;
constexpr std::uint32_t kBulkElementCount = 4U;
constexpr std::uint32_t kBulkSizeOnDisk = 16U;
constexpr std::uint64_t kBulkOffset = 40U;
constexpr std::int64_t kEditorBulkPayloadSize = 10;
constexpr std::int64_t kEditorBulkOffset = 100;
constexpr std::uint32_t kPayloadIdSize = 20U;
constexpr std::uint32_t kEditorBulkIdWord0 = 0x11111111U;
constexpr std::uint32_t kEditorBulkIdWord1 = 0x22222222U;
constexpr std::uint32_t kEditorBulkIdWord2 = 0x33333333U;
constexpr std::uint32_t kEditorBulkIdWord3 = 0x44444444U;
constexpr std::size_t kBulkFramingSize = 4U;
constexpr std::size_t kSummarySearchLimit = 512U;
constexpr std::size_t kTrailerFooterLengthOffsetFromEnd = 12U;
constexpr std::size_t kSavedHashFieldOffset = 24U;
constexpr std::size_t kSavedHashFieldSize = 20U;
constexpr std::size_t kTrailerFooterMinimumSize = 20U;
constexpr std::size_t kCustomVersionCountFieldOffset = 48U;
constexpr std::size_t kCustomVersionEntrySize = 20U;
constexpr std::size_t kCustomVersionGuidWords = 4U;

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>(value >> 8U));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value >> 8U));
    }
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (unsigned int index = 0U; index < 4U; ++index) {
        const unsigned int shift = (swapped ? 3U - index : index) * static_cast<unsigned int>(8U);
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        const unsigned int shift = (swapped ? 7U - index : index) * static_cast<unsigned int>(8U);
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    append_u64(out, static_cast<std::uint64_t>(value), swapped);
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset, bool swapped) {
    std::uint32_t value = 0U;
    for (unsigned int index = 0U; index < 4U; ++index) {
        const unsigned int byte_index = swapped ? 3U - index : index;
        value |= static_cast<std::uint32_t>(bytes[offset + byte_index]) << (index * 8U);
    }
    return value;
}

std::uint64_t read_u64(const std::vector<std::uint8_t>& bytes, std::size_t offset, bool swapped) {
    std::uint64_t value = 0U;
    for (unsigned int index = 0U; index < 8U; ++index) {
        const unsigned int byte_index = swapped ? 7U - index : index;
        value |= static_cast<std::uint64_t>(bytes[offset + byte_index]) << (index * 8U);
    }
    return value;
}

void patch_u64(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint64_t value,
               bool swapped) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        const unsigned int byte_index = swapped ? 7U - index : index;
        bytes[offset + byte_index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

std::vector<std::uint8_t> build_local_trailer(bool swapped,
                                              const std::vector<std::uint8_t>& stored_payload,
                                              std::uint64_t raw_size) {
    const std::uint32_t header_length = kTrailerHeaderFixedSize + kTrailerEntryV2Size;
    const std::uint64_t trailer_length =
        static_cast<std::uint64_t>(header_length) + stored_payload.size() + kTrailerFooterSize;
    std::vector<std::uint8_t> trailer;
    append_u64(trailer, kTrailerHeaderMagic, swapped);
    append_i32(trailer, kTrailerVersionV2, swapped);
    append_u32(trailer, header_length, swapped);
    append_u64(trailer, static_cast<std::uint64_t>(stored_payload.size()), swapped);
    append_i32(trailer, 1, swapped);
    for (std::uint32_t index = 0U; index < kPayloadIdSize; ++index) {
        trailer.push_back(static_cast<std::uint8_t>(kTrailerIdentifierSeed + index));
    }
    append_i64(trailer, static_cast<std::int64_t>(kTrailerPayloadOffset), swapped);
    append_u64(trailer, static_cast<std::uint64_t>(stored_payload.size()), swapped);
    append_u64(trailer, raw_size, swapped);
    append_u16(trailer, 0U, swapped);
    append_u16(trailer, kTrailerEntryFilterFlags, swapped);
    trailer.push_back(kTrailerEntryAccessModeLocal);
    trailer.insert(trailer.end(), stored_payload.begin(), stored_payload.end());
    append_u64(trailer, kTrailerFooterMagic, swapped);
    append_u64(trailer, trailer_length, swapped);
    append_u32(trailer, kPackageTag, swapped);
    return trailer;
}

std::size_t find_summary_u64_field(const std::vector<std::uint8_t>& bytes, std::uint64_t value,
                                   bool swapped) {
    const std::size_t limit =
        bytes.size() < kSummarySearchLimit ? bytes.size() : kSummarySearchLimit;
    for (std::size_t offset = 0U; offset + 8U <= limit; ++offset) {
        if (read_u64(bytes, offset, swapped) == value) {
            return offset;
        }
    }
    return 0U;
}

void normalize_custom_version_order(std::vector<std::uint8_t>& bytes, bool swapped) {
    const std::uint32_t count = read_u32(bytes, kCustomVersionCountFieldOffset, swapped);
    CHECK(count <= kSummarySearchLimit);
    const std::size_t entries_offset = kCustomVersionCountFieldOffset + 4U;
    if (count > kSummarySearchLimit ||
        entries_offset + static_cast<std::size_t>(count) * kCustomVersionEntrySize > bytes.size()) {
        return;
    }
    std::vector<std::array<std::uint8_t, kCustomVersionEntrySize>> entries;
    entries.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::array<std::uint8_t, kCustomVersionEntrySize> entry{};
        const std::size_t start = entries_offset + index * kCustomVersionEntrySize;
        for (std::size_t byte = 0U; byte < kCustomVersionEntrySize; ++byte) {
            entry[byte] = bytes[start + byte];
        }
        entries.push_back(entry);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [swapped](const std::array<std::uint8_t, kCustomVersionEntrySize>& left,
                               const std::array<std::uint8_t, kCustomVersionEntrySize>& right) {
                         for (std::size_t word = 0U; word < kCustomVersionGuidWords; ++word) {
                             const std::size_t offset = word * 4U;
                             std::uint32_t left_word = 0U;
                             std::uint32_t right_word = 0U;
                             for (unsigned int byte = 0U; byte < 4U; ++byte) {
                                 const unsigned int byte_index = swapped ? 3U - byte : byte;
                                 left_word |= static_cast<std::uint32_t>(left[offset + byte_index])
                                              << (byte * 8U);
                                 right_word |=
                                     static_cast<std::uint32_t>(right[offset + byte_index])
                                     << (byte * 8U);
                             }
                             if (left_word != right_word) {
                                 return left_word < right_word;
                             }
                         }
                         return false;
                     });
    for (std::uint32_t index = 0U; index < count; ++index) {
        const std::size_t start = entries_offset + index * kCustomVersionEntrySize;
        for (std::size_t byte = 0U; byte < kCustomVersionEntrySize; ++byte) {
            bytes[start + byte] = entries[index][byte];
        }
    }
}

void update_saved_hash(std::vector<std::uint8_t>& bytes, std::size_t hash_end) {
    CHECK(hash_end <= bytes.size());
    if (hash_end > bytes.size() || hash_end < kSavedHashFieldOffset + kSavedHashFieldSize) {
        return;
    }
    for (std::size_t index = 0U; index < kSavedHashFieldSize; ++index) {
        bytes[kSavedHashFieldOffset + index] = 0U;
    }
    const std::array<std::uint8_t, kSavedHashFieldSize> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(bytes.data(), hash_end));
    for (std::size_t index = 0U; index < kSavedHashFieldSize; ++index) {
        bytes[kSavedHashFieldOffset + index] = digest[index];
    }
}

std::size_t trailer_offset_from_footer(const std::vector<std::uint8_t>& bytes, bool swapped) {
    CHECK(bytes.size() >= kTrailerFooterMinimumSize);
    if (bytes.size() < kTrailerFooterMinimumSize) {
        return 0U;
    }
    const std::uint64_t trailer_length =
        read_u64(bytes, bytes.size() - kTrailerFooterLengthOffsetFromEnd, swapped);
    CHECK(trailer_length > 0U && trailer_length <= bytes.size());
    if (trailer_length == 0U || trailer_length > bytes.size()) {
        return 0U;
    }
    return bytes.size() - static_cast<std::size_t>(trailer_length);
}

bool valid_saved_hash_fixture(std::vector<std::uint8_t>& package, bool swapped) {
    normalize_custom_version_order(package, swapped);
    const std::size_t trailer_offset = trailer_offset_from_footer(package, swapped);
    if (trailer_offset == 0U) {
        return false;
    }
    update_saved_hash(package, trailer_offset);
    return true;
}

std::vector<std::uint8_t> replace_trailer_with_local_payload(std::vector<std::uint8_t> package,
                                                             bool swapped,
                                                             const std::vector<std::uint8_t>& raw) {
    normalize_custom_version_order(package, swapped);
    const std::size_t old_trailer_offset = trailer_offset_from_footer(package, swapped);
    CHECK(old_trailer_offset > 0U && old_trailer_offset <= package.size());
    const std::size_t toc_field =
        find_summary_u64_field(package, static_cast<std::uint64_t>(old_trailer_offset), swapped);
    CHECK(toc_field > 0U && toc_field < old_trailer_offset);
    if (old_trailer_offset == 0U || old_trailer_offset > package.size() || toc_field == 0U) {
        return package;
    }
    package.resize(old_trailer_offset);
    const std::vector<std::uint8_t> stored = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::vector<std::uint8_t> trailer =
        build_local_trailer(swapped, stored, static_cast<std::uint64_t>(raw.size()));
    const std::size_t new_trailer_offset = package.size();
    package.insert(package.end(), trailer.begin(), trailer.end());
    patch_u64(package, toc_field, new_trailer_offset, swapped);
    update_saved_hash(package, new_trailer_offset);
    return package;
}

void release_string(uasset_string& value) {
    uasset_string_release(&value);
}

void check_written_bytes_equal(const std::uint8_t* written, std::size_t written_size,
                               const std::vector<std::uint8_t>& expected, const char* label) {
    if (written == nullptr || written_size != expected.size()) {
        CHECK(written != nullptr);
        CHECK(written_size == expected.size());
        return;
    }
    if (std::memcmp(written, expected.data(), expected.size()) != 0) {
        std::fprintf(stderr, "%s differs from the original bytes\n", label);
        ++GFailures;
    }
}

void exercise_readonly_sections_and_assets(const std::vector<std::uint8_t>& source,
                                           bool expected_swapped) {
    const std::vector<std::uint8_t> untouched_source = source;
    std::vector<std::uint8_t> package_bytes = source;
    CHECK(valid_saved_hash_fixture(package_bytes, expected_swapped));
    const std::vector<std::uint8_t> original = package_bytes;
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(package_bytes.data(), package_bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(package_bytes == original);
    CHECK(source == untouched_source);

    uasset_package_info info{};
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.byte_swapped == (expected_swapped ? 1U : 0U));
    uasset_package_details details{};
    CHECK(uasset_package_get_details(package, &details, &error) == UASSET_OK);

    uasset_string text{};
    CHECK(uasset_package_get_package_name(package, &text, &error) == UASSET_OK);
    release_string(text);
    CHECK(uasset_package_describe_flags(package, info.effective_package_flags, &text, &error) ==
          UASSET_OK);
    release_string(text);
    uasset_engine_version_info version{};
    CHECK(uasset_package_get_engine_version(package, UASSET_ENGINE_VERSION_SAVED, &version, &text,
                                            &error) == UASSET_OK);
    release_string(text);
    uasset_guid_info guid{};
    uasset_string guid_text{};
    CHECK(uasset_package_get_guid(package, UASSET_GUID_PERSISTENT, &guid, &guid_text, &error) ==
          UASSET_OK);
    release_string(guid_text);

    const std::uint32_t section_count = uasset_package_section_count(package);
    CHECK(section_count > 0U);
    for (std::uint32_t index = 0U; index < section_count; ++index) {
        uasset_section_info section{};
        CHECK(uasset_package_get_section(package, index, &text, &section, &error) == UASSET_OK);
        release_string(text);
    }

    const std::uint8_t* payload_before = nullptr;
    std::size_t payload_before_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload_before, &payload_before_size,
                                            &error) == UASSET_OK);
    std::vector<std::uint8_t> payload_bytes;
    if (payload_before != nullptr && payload_before_size > 0U) {
        payload_bytes.assign(payload_before, payload_before + payload_before_size);
    }

    uasset_export_metadata export_metadata{};
    uasset_string parent_class{};
    uasset_string generated_class{};
    CHECK(uasset_package_get_export_metadata(package, 0U, &export_metadata, &parent_class,
                                             &generated_class, &error) == UASSET_OK);
    release_string(parent_class);
    release_string(generated_class);

    uasset_asset_export_inspection asset_inspection{};
    CHECK(uasset_package_inspect_asset_export(package, 0U, &asset_inspection, &error) == UASSET_OK);
    CHECK(asset_inspection.struct_size == static_cast<std::uint32_t>(sizeof(asset_inspection)));
    CHECK(uasset_asset_export_validate_layout(&asset_inspection, &error) == UASSET_OK);

    const std::uint32_t metadata_objects = uasset_package_metadata_object_count(package);
    for (std::uint32_t index = 0U; index < metadata_objects; ++index) {
        std::uint32_t tag_count = 0U;
        CHECK(uasset_package_get_metadata_object(package, index, &text, &tag_count, &error) ==
              UASSET_OK);
        release_string(text);
        for (std::uint32_t tag = 0U; tag < tag_count; ++tag) {
            uasset_string key{};
            uasset_string value{};
            CHECK(uasset_package_get_metadata_object_tag(package, index, tag, &key, &value,
                                                         &error) == UASSET_OK);
            release_string(key);
            release_string(value);
        }
    }
    const std::uint32_t metadata_roots = uasset_package_metadata_root_count(package);
    for (std::uint32_t index = 0U; index < metadata_roots; ++index) {
        uasset_string key{};
        uasset_string value{};
        CHECK(uasset_package_get_metadata_root(package, index, &key, &value, &error) == UASSET_OK);
        release_string(key);
        release_string(value);
    }

    const std::uint32_t searchable_entries = uasset_package_searchable_name_entry_count(package);
    for (std::uint32_t entry = 0U; entry < searchable_entries; ++entry) {
        std::int32_t package_index = 0;
        std::uint32_t name_count = 0U;
        CHECK(uasset_package_get_searchable_name_entry(package, entry, &package_index, &name_count,
                                                       &error) == UASSET_OK);
        for (std::uint32_t name = 0U; name < name_count; ++name) {
            CHECK(uasset_package_get_searchable_name(package, entry, name, &text, &error) ==
                  UASSET_OK);
            release_string(text);
        }
    }

    const std::uint32_t gatherable_count = uasset_package_gatherable_text_count(package);
    for (std::uint32_t index = 0U; index < gatherable_count; ++index) {
        uasset_gatherable_text_info entry_info{};
        uasset_string source_string{};
        CHECK(uasset_package_get_gatherable_text_entry(package, index, &entry_info, &text,
                                                       &source_string, &error) == UASSET_OK);
        release_string(text);
        release_string(source_string);
        for (std::uint32_t context = 0U; context < entry_info.context_count; ++context) {
            uasset_gatherable_text_context_info context_info{};
            uasset_string site_description{};
            uasset_string dev_notes{};
            CHECK(uasset_package_get_gatherable_text_context(package, index, context, &context_info,
                                                             &text, &site_description, &dev_notes,
                                                             &error) == UASSET_OK);
            release_string(text);
            release_string(site_description);
            release_string(dev_notes);
        }
    }

    const std::uint32_t thumbnails = uasset_package_thumbnail_count(package);
    for (std::uint32_t index = 0U; index < thumbnails; ++index) {
        uasset_thumbnail_info thumbnail{};
        uasset_string object_class{};
        CHECK(uasset_package_get_thumbnail(package, index, &thumbnail, &object_class, &text,
                                           &error) == UASSET_OK);
        release_string(object_class);
        release_string(text);
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_get_thumbnail_payload(package, index, &data, &size, &error) ==
              UASSET_OK);
    }

    uasset_world_tile_info tile{};
    uasset_string layer_name{};
    uasset_string parent_tile{};
    CHECK(uasset_package_get_world_tile_info(package, &tile, &layer_name, &parent_tile, &error) ==
          UASSET_OK);
    release_string(layer_name);
    release_string(parent_tile);
    for (std::uint32_t index = 0U; index < tile.lod_count; ++index) {
        uasset_world_tile_lod_info lod{};
        CHECK(uasset_package_get_world_tile_lod(package, index, &lod, &error) == UASSET_OK);
    }

    const std::uint32_t hierarchies = uasset_package_import_type_hierarchy_count(package);
    for (std::uint32_t entry = 0U; entry < hierarchies; ++entry) {
        std::int32_t package_index = 0;
        std::uint32_t resource_count = 0U;
        CHECK(uasset_package_get_import_type_hierarchy_entry(package, entry, &package_index,
                                                             &resource_count, &error) == UASSET_OK);
        for (std::uint32_t resource = 0U; resource < resource_count; ++resource) {
            uasset_string type_name{};
            uasset_string package_name{};
            uasset_string class_name{};
            uasset_string class_package{};
            CHECK(uasset_package_get_import_type_resource(package, entry, resource, &type_name,
                                                          &package_name, &class_name,
                                                          &class_package, &error) == UASSET_OK);
            release_string(type_name);
            release_string(package_name);
            release_string(class_name);
            release_string(class_package);
        }
    }

    for (std::uint32_t index = 0U; index < uasset_package_preload_dependency_count(package);
         ++index) {
        std::int32_t dependency = 0;
        CHECK(uasset_package_get_preload_dependency(package, index, &dependency, &error) ==
              UASSET_OK);
    }

    for (std::uint32_t index = 0U; index < uasset_package_asset_registry_object_count(package);
         ++index) {
        std::uint32_t tag_count = 0U;
        uasset_string class_name{};
        CHECK(uasset_package_get_asset_registry_object(package, index, &text, &class_name,
                                                       &tag_count, &error) == UASSET_OK);
        release_string(text);
        release_string(class_name);
        for (std::uint32_t tag = 0U; tag < tag_count; ++tag) {
            uasset_string key{};
            uasset_string value{};
            CHECK(uasset_package_get_asset_registry_tag(package, index, tag, &key, &value,
                                                        &error) == UASSET_OK);
            release_string(key);
            release_string(value);
        }
    }
    CHECK(uasset_package_asset_registry_extra_dependency_count(package) > 0U);
    for (std::uint32_t index = 0U;
         index < uasset_package_asset_registry_extra_dependency_count(package); ++index) {
        uasset_name_ref name{};
        std::uint32_t flags = 0U;
        CHECK(uasset_package_get_asset_registry_extra_dependency(package, index, &name, &flags,
                                                                 &error) == UASSET_OK);
    }
    for (std::uint32_t word = 0U;
         word < uasset_package_asset_registry_bitset_word_count(
                    package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME);
         ++word) {
        std::uint32_t value = 0U;
        CHECK(uasset_package_get_asset_registry_bitset_word(
                  package, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, word, &value,
                  &error) == UASSET_OK);
    }

    uasset_trailer_info trailer{};
    CHECK(uasset_package_get_trailer_info(package, &trailer, &error) == UASSET_OK);
    for (std::uint32_t index = 0U; index < trailer.entry_count; ++index) {
        uasset_trailer_entry_info entry{};
        CHECK(uasset_package_get_trailer_entry(package, index, &entry, &text, &error) == UASSET_OK);
        release_string(text);
    }

    const std::uint32_t diagnostic_count = uasset_package_diagnostic_count(package);
    for (std::uint32_t index = 0U; index < diagnostic_count; ++index) {
        uasset_diagnostic_info diagnostic{};
        uasset_string category{};
        uasset_string section{};
        uasset_string message{};
        CHECK(uasset_package_get_diagnostic_detail(package, index, &diagnostic, &category, &section,
                                                   &message, &error) == UASSET_OK);
        release_string(category);
        release_string(section);
        release_string(message);
    }

    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uasset_semantic_validation_report* report = nullptr;
    CHECK(uasset_package_validate_semantic_consistency(package, &report, &error) == UASSET_OK);
    if (report != nullptr) {
        for (std::uint32_t index = 0U; index < uasset_semantic_validation_report_count(report);
             ++index) {
            uasset_severity severity = UASSET_SEVERITY_INFO;
            uasset_string section{};
            uasset_string message{};
            CHECK(uasset_semantic_validation_report_get(report, index, &severity, &section,
                                                        &message, &error) == UASSET_OK);
            release_string(section);
            release_string(message);
        }
        uasset_semantic_validation_report_release(report);
    }

    const std::uint8_t* payload_after = nullptr;
    std::size_t payload_after_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload_after, &payload_after_size,
                                            &error) == UASSET_OK);
    CHECK(payload_after_size == payload_before_size);
    if (payload_after_size == payload_bytes.size() && payload_after_size > 0U) {
        CHECK(std::memcmp(payload_after, payload_bytes.data(), payload_bytes.size()) == 0);
    }
    CHECK(package_bytes == original);
    CHECK(source == untouched_source);

    uasset_write_options write_options{};
    write_options.struct_size = static_cast<std::uint32_t>(sizeof(write_options));
    write_options.verify_after_write = 1U;
    write_options.verify_saved_hash = 0U;
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(uasset_package_write_memory(package, &write_options, &written, &written_size, &error) ==
          UASSET_OK);
    CHECK(written != nullptr && written_size == original.size());
    if (written != nullptr && written_size == original.size()) {
        check_written_bytes_equal(written, written_size, original, "displayed sections write");
    }
    uasset_package_release(package);
    if (written != nullptr) {
        uasset_package* reopened =
            uasset_package_open_memory(written, written_size, nullptr, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            uasset_package_info reopened_info{};
            CHECK(uasset_package_get_info(reopened, &reopened_info, &error) == UASSET_OK);
            CHECK(reopened_info.byte_swapped == (expected_swapped ? 1U : 0U));
            uasset_package_release(reopened);
        }
        uasset_buffer_release(written);
    }

    CHECK(package_bytes == original);
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        package_bytes.data(), package_bytes.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
        CHECK(summary.byte_swapped == (expected_swapped ? 1U : 0U));
        CHECK(uasset_package_inspection_get_package_name(inspection, &text, &error) == UASSET_OK);
        release_string(text);
        const std::uint32_t name_count = uasset_package_inspection_name_count(inspection);
        CHECK(name_count > 0U);
        if (name_count > 0U) {
            CHECK(uasset_package_inspection_get_name(inspection, 0U, &text, &error) == UASSET_OK);
            release_string(text);
        }
        for (std::uint32_t index = 0U; index < uasset_package_inspection_export_count(inspection);
             ++index) {
            uasset_export_info export_info{};
            CHECK(uasset_package_inspection_get_export(inspection, index, &export_info, &error) ==
                  UASSET_OK);
        }
        uasset_trailer_info inspected_trailer{};
        CHECK(uasset_package_inspection_trailer_info(inspection, &inspected_trailer, &error) ==
              UASSET_OK);
        uasset_package_inspection_release(inspection);
    }
    CHECK(package_bytes == original);
    CHECK(source == untouched_source);
}

void exercise_local_trailer_preservation(const std::vector<std::uint8_t>& base, bool swapped) {
    const std::vector<std::uint8_t> raw = {0x11U, 0x22U, 0x33U, 0x44U, 0x55U};
    const std::vector<std::uint8_t> expected_payload =
        test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::vector<std::uint8_t> package_bytes =
        replace_trailer_with_local_payload(base, swapped, raw);
    const std::vector<std::uint8_t> original = package_bytes;
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(package_bytes.data(), package_bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    uasset_trailer_info trailer{};
    CHECK(uasset_package_get_trailer_info(package, &trailer, &error) == UASSET_OK);
    CHECK(trailer.present == 1U && trailer.version == kTrailerVersionV2);
    CHECK(trailer.entry_count == 1U && trailer.num_payloads == 1);
    if (trailer.entry_count == 1U) {
        uasset_trailer_entry_info entry{};
        uasset_string access_mode{};
        CHECK(uasset_package_get_trailer_entry(package, 0U, &entry, &access_mode, &error) ==
              UASSET_OK);
        CHECK(entry.access_mode == kTrailerEntryAccessModeLocal);
        CHECK(entry.compressed_size == expected_payload.size());
        CHECK(entry.raw_size == raw.size());
        release_string(access_mode);
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_get_trailer_local_payload(package, 0U, &data, &size, &error) ==
              UASSET_OK);
        CHECK(size == expected_payload.size());
        if (size == expected_payload.size() && data != nullptr) {
            CHECK(std::memcmp(data, expected_payload.data(), size) == 0);
        }
        CHECK(uasset_package_validate_trailer_local_uncompressed_header(package, 0U, &error) ==
              UASSET_OK);
    }
    CHECK(package_bytes == original);

    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        package_bytes.data(), package_bytes.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        uasset_trailer_info inspected{};
        CHECK(uasset_package_inspection_trailer_info(inspection, &inspected, &error) == UASSET_OK);
        CHECK(inspected.present == 1U && inspected.entry_count == 1U);
        if (inspected.entry_count == 1U) {
            uasset_trailer_entry_info entry{};
            uasset_string access_mode{};
            CHECK(uasset_package_inspection_get_trailer_entry(inspection, 0U, &entry, &access_mode,
                                                              &error) == UASSET_OK);
            CHECK(entry.compressed_size == expected_payload.size());
            release_string(access_mode);
        }
        uasset_package_inspection_release(inspection);
    }

    uasset_write_options write_options{};
    write_options.struct_size = static_cast<std::uint32_t>(sizeof(write_options));
    write_options.verify_after_write = 1U;
    write_options.verify_saved_hash = 0U;
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(uasset_package_write_memory(package, &write_options, &written, &written_size, &error) ==
          UASSET_OK);
    CHECK(written != nullptr && written_size == original.size());
    if (written != nullptr && written_size == original.size()) {
        check_written_bytes_equal(written, written_size, original, "local trailer write");
    }
    uasset_package_release(package);
    if (written != nullptr) {
        uasset_package* reopened =
            uasset_package_open_memory(written, written_size, nullptr, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            uasset_trailer_info reopened_trailer{};
            CHECK(uasset_package_get_trailer_info(reopened, &reopened_trailer, &error) ==
                  UASSET_OK);
            CHECK(reopened_trailer.present == 1U && reopened_trailer.entry_count == 1U);
            uasset_package_release(reopened);
        }
        uasset_buffer_release(written);
    }
    CHECK(package_bytes == original);
}

void exercise_bulk_and_asset_readonly(bool swapped) {
    std::vector<std::uint8_t> bulk_record;
    append_u32(bulk_record, 0U, swapped);
    append_i32(bulk_record, static_cast<std::int32_t>(kBulkElementCount), swapped);
    append_u32(bulk_record, kBulkSizeOnDisk, swapped);
    append_i64(bulk_record, static_cast<std::int64_t>(kBulkOffset), swapped);
    CHECK(bulk_record.size() == kBulkRecordSize);
    const std::vector<std::uint8_t> bulk_original = bulk_record;

    uasset_bulk_record_info record{};
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, bulk_record.data(), bulk_record.size(),
                                    &record, &consumed, &error) == UASSET_OK);
    CHECK(consumed == kBulkRecordSize);
    CHECK(record.flags == 0U);
    CHECK(record.element_count == static_cast<std::int64_t>(kBulkElementCount));
    CHECK(record.size_on_disk == static_cast<std::int64_t>(kBulkSizeOnDisk));
    CHECK(record.offset == static_cast<std::int64_t>(kBulkOffset));
    CHECK(uasset_bulk_record_validate_placement_support(&record, &error) == UASSET_OK);
    CHECK(bulk_record == bulk_original);

    std::vector<std::uint8_t> editor_record;
    append_u32(editor_record, 0U, swapped);
    append_u32(editor_record, kEditorBulkIdWord0, swapped);
    append_u32(editor_record, kEditorBulkIdWord1, swapped);
    append_u32(editor_record, kEditorBulkIdWord2, swapped);
    append_u32(editor_record, kEditorBulkIdWord3, swapped);
    for (std::uint32_t index = 0U; index < kPayloadIdSize; ++index) {
        editor_record.push_back(static_cast<std::uint8_t>(index));
    }
    append_i64(editor_record, kEditorBulkPayloadSize, swapped);
    append_i64(editor_record, kEditorBulkOffset, swapped);
    CHECK(editor_record.size() == kEditorBulkPrefixSize);
    const std::vector<std::uint8_t> editor_original = editor_record;

    uasset_editor_bulk_data_info editor_info{};
    consumed = 0U;
    CHECK(uasset_editor_bulk_data_decode(swapped ? 1U : 0U, editor_record.data(),
                                         editor_record.size(), &editor_info, &consumed,
                                         &error) == UASSET_OK);
    CHECK(consumed == kEditorBulkPrefixSize);
    CHECK(editor_info.payload_size == kEditorBulkPayloadSize);
    CHECK(editor_info.has_offset_in_file == 1U && editor_info.offset_in_file == kEditorBulkOffset);
    uasset_editor_bulk_placement_info placement{};
    consumed = 0U;
    CHECK(uasset_editor_bulk_classify(swapped ? 1U : 0U, editor_record.data(), editor_record.size(),
                                      kEditorBulkPrefixSize, &placement, &consumed,
                                      &error) == UASSET_OK);
    CHECK(consumed == kEditorBulkPrefixSize);
    CHECK(placement.branch == UASSET_EDITOR_BULK_BRANCH_ADDITIONAL_DATA);
    CHECK(placement.offset_in_file == kEditorBulkOffset);
    CHECK(editor_record == editor_original);

    uasset_asset_class_info class_info{};
    CHECK(uasset_asset_classify_class_path("/Script/Engine.StaticMesh", &class_info, &error) ==
          UASSET_OK);
    CHECK(class_info.struct_size == static_cast<std::uint32_t>(sizeof(class_info)));
    const char json[] = "{\"key\":1}";
    const std::size_t json_length = std::strlen(json);
    std::vector<std::uint8_t> json_payload;
    append_u32(json_payload, static_cast<std::uint32_t>(json_length + 1U), swapped);
    json_payload.insert(json_payload.end(), json, json + json_length);
    json_payload.push_back(0U);
    const std::vector<std::uint8_t> json_original = json_payload;
    uasset_string json_text{};
    consumed = 0U;
    CHECK(uasset_asset_import_data_decode(swapped ? 1U : 0U, json_payload.data(),
                                          json_payload.size(), 1U, &json_text, &consumed,
                                          &error) == UASSET_OK);
    CHECK(consumed == json_payload.size());
    CHECK(json_text.data != nullptr &&
          std::string(json_text.data, json_text.length) == std::string(json));
    release_string(json_text);
    CHECK(json_payload == json_original);

    std::array<std::uint8_t, kBulkFramingSize> framing{};
    framing.fill(0U);
    const std::array<std::uint8_t, kBulkFramingSize> framing_original = framing;
    uasset_bulk_compressed_framing_info framing_info{};
    CHECK(uasset_bulk_compressed_framing_decode(swapped ? 1U : 0U, framing.data(), framing.size(),
                                                &framing_info, &error) != UASSET_OK);
    CHECK(framing == framing_original);
}

} // namespace

int main() {
    const std::vector<std::uint8_t> little = test_fixtures::build_metadata_rich_package();
    const std::vector<std::uint8_t> swapped = test_fixtures::build_metadata_rich_package_swapped();
    exercise_readonly_sections_and_assets(little, false);
    exercise_readonly_sections_and_assets(swapped, true);
    exercise_local_trailer_preservation(little, false);
    exercise_local_trailer_preservation(swapped, true);
    exercise_bulk_and_asset_readonly(false);
    exercise_bulk_and_asset_readonly(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.readonly_preservation\n");
        return 0;
    }
    std::fprintf(stderr, "%d read-only preservation check(s) failed\n", GFailures);
    return 1;
}

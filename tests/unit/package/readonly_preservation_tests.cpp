#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/section_inspection.h>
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

void release_string(lu_string& value) {
    lu_string_release(&value);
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
    lu_error error{};
    lu_package* package =
        lu_package_open_memory(package_bytes.data(), package_bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(package_bytes == original);
    CHECK(source == untouched_source);

    lu_package_info info{};
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(info.byte_swapped == (expected_swapped ? 1U : 0U));
    lu_package_details details{};
    CHECK(lu_package_get_details(package, &details, &error) == LU_OK);

    lu_string text{};
    CHECK(lu_package_get_package_name(package, &text, &error) == LU_OK);
    release_string(text);
    CHECK(lu_package_describe_flags(package, info.effective_package_flags, &text, &error) == LU_OK);
    release_string(text);
    lu_engine_version_info version{};
    CHECK(lu_package_get_engine_version(package, LU_ENGINE_VERSION_SAVED, &version, &text,
                                        &error) == LU_OK);
    release_string(text);
    lu_guid_info guid{};
    lu_string guid_text{};
    CHECK(lu_package_get_guid(package, LU_GUID_PERSISTENT, &guid, &guid_text, &error) == LU_OK);
    release_string(guid_text);

    const std::uint32_t section_count = lu_package_section_count(package);
    CHECK(section_count > 0U);
    for (std::uint32_t index = 0U; index < section_count; ++index) {
        lu_section_info section{};
        CHECK(lu_package_get_section(package, index, &text, &section, &error) == LU_OK);
        release_string(text);
    }

    const std::uint8_t* payload_before = nullptr;
    std::size_t payload_before_size = 0U;
    CHECK(lu_package_get_export_payload(package, 0U, &payload_before, &payload_before_size,
                                        &error) == LU_OK);
    std::vector<std::uint8_t> payload_bytes;
    if (payload_before != nullptr && payload_before_size > 0U) {
        payload_bytes.assign(payload_before, payload_before + payload_before_size);
    }

    lu_export_metadata export_metadata{};
    lu_string parent_class{};
    lu_string generated_class{};
    CHECK(lu_package_get_export_metadata(package, 0U, &export_metadata, &parent_class,
                                         &generated_class, &error) == LU_OK);
    release_string(parent_class);
    release_string(generated_class);

    lu_asset_export_inspection asset_inspection{};
    CHECK(lu_package_inspect_asset_export(package, 0U, &asset_inspection, &error) == LU_OK);
    CHECK(asset_inspection.struct_size == static_cast<std::uint32_t>(sizeof(asset_inspection)));
    CHECK(lu_asset_export_validate_layout(&asset_inspection, &error) == LU_OK);

    const std::uint32_t metadata_objects = lu_package_metadata_object_count(package);
    for (std::uint32_t index = 0U; index < metadata_objects; ++index) {
        std::uint32_t tag_count = 0U;
        CHECK(lu_package_get_metadata_object(package, index, &text, &tag_count, &error) == LU_OK);
        release_string(text);
        for (std::uint32_t tag = 0U; tag < tag_count; ++tag) {
            lu_string key{};
            lu_string value{};
            CHECK(lu_package_get_metadata_object_tag(package, index, tag, &key, &value, &error) ==
                  LU_OK);
            release_string(key);
            release_string(value);
        }
    }
    const std::uint32_t metadata_roots = lu_package_metadata_root_count(package);
    for (std::uint32_t index = 0U; index < metadata_roots; ++index) {
        lu_string key{};
        lu_string value{};
        CHECK(lu_package_get_metadata_root(package, index, &key, &value, &error) == LU_OK);
        release_string(key);
        release_string(value);
    }

    const std::uint32_t searchable_entries = lu_package_searchable_name_entry_count(package);
    for (std::uint32_t entry = 0U; entry < searchable_entries; ++entry) {
        std::int32_t package_index = 0;
        std::uint32_t name_count = 0U;
        CHECK(lu_package_get_searchable_name_entry(package, entry, &package_index, &name_count,
                                                   &error) == LU_OK);
        for (std::uint32_t name = 0U; name < name_count; ++name) {
            CHECK(lu_package_get_searchable_name(package, entry, name, &text, &error) == LU_OK);
            release_string(text);
        }
    }

    const std::uint32_t gatherable_count = lu_package_gatherable_text_count(package);
    for (std::uint32_t index = 0U; index < gatherable_count; ++index) {
        lu_gatherable_text_info entry_info{};
        lu_string source_string{};
        CHECK(lu_package_get_gatherable_text_entry(package, index, &entry_info, &text,
                                                   &source_string, &error) == LU_OK);
        release_string(text);
        release_string(source_string);
        for (std::uint32_t context = 0U; context < entry_info.context_count; ++context) {
            lu_gatherable_text_context_info context_info{};
            lu_string site_description{};
            lu_string dev_notes{};
            CHECK(lu_package_get_gatherable_text_context(package, index, context, &context_info,
                                                         &text, &site_description, &dev_notes,
                                                         &error) == LU_OK);
            release_string(text);
            release_string(site_description);
            release_string(dev_notes);
        }
    }

    const std::uint32_t thumbnails = lu_package_thumbnail_count(package);
    for (std::uint32_t index = 0U; index < thumbnails; ++index) {
        lu_thumbnail_info thumbnail{};
        lu_string object_class{};
        CHECK(lu_package_get_thumbnail(package, index, &thumbnail, &object_class, &text, &error) ==
              LU_OK);
        release_string(object_class);
        release_string(text);
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(lu_package_get_thumbnail_payload(package, index, &data, &size, &error) == LU_OK);
    }

    lu_world_tile_info tile{};
    lu_string layer_name{};
    lu_string parent_tile{};
    CHECK(lu_package_get_world_tile_info(package, &tile, &layer_name, &parent_tile, &error) ==
          LU_OK);
    release_string(layer_name);
    release_string(parent_tile);
    for (std::uint32_t index = 0U; index < tile.lod_count; ++index) {
        lu_world_tile_lod_info lod{};
        CHECK(lu_package_get_world_tile_lod(package, index, &lod, &error) == LU_OK);
    }

    const std::uint32_t hierarchies = lu_package_import_type_hierarchy_count(package);
    for (std::uint32_t entry = 0U; entry < hierarchies; ++entry) {
        std::int32_t package_index = 0;
        std::uint32_t resource_count = 0U;
        CHECK(lu_package_get_import_type_hierarchy_entry(package, entry, &package_index,
                                                         &resource_count, &error) == LU_OK);
        for (std::uint32_t resource = 0U; resource < resource_count; ++resource) {
            lu_string type_name{};
            lu_string package_name{};
            lu_string class_name{};
            lu_string class_package{};
            CHECK(lu_package_get_import_type_resource(package, entry, resource, &type_name,
                                                      &package_name, &class_name, &class_package,
                                                      &error) == LU_OK);
            release_string(type_name);
            release_string(package_name);
            release_string(class_name);
            release_string(class_package);
        }
    }

    for (std::uint32_t index = 0U; index < lu_package_preload_dependency_count(package); ++index) {
        std::int32_t dependency = 0;
        CHECK(lu_package_get_preload_dependency(package, index, &dependency, &error) == LU_OK);
    }

    for (std::uint32_t index = 0U; index < lu_package_asset_registry_object_count(package);
         ++index) {
        std::uint32_t tag_count = 0U;
        lu_string class_name{};
        CHECK(lu_package_get_asset_registry_object(package, index, &text, &class_name, &tag_count,
                                                   &error) == LU_OK);
        release_string(text);
        release_string(class_name);
        for (std::uint32_t tag = 0U; tag < tag_count; ++tag) {
            lu_string key{};
            lu_string value{};
            CHECK(lu_package_get_asset_registry_tag(package, index, tag, &key, &value, &error) ==
                  LU_OK);
            release_string(key);
            release_string(value);
        }
    }
    CHECK(lu_package_asset_registry_extra_dependency_count(package) > 0U);
    for (std::uint32_t index = 0U;
         index < lu_package_asset_registry_extra_dependency_count(package); ++index) {
        lu_name_ref name{};
        std::uint32_t flags = 0U;
        CHECK(lu_package_get_asset_registry_extra_dependency(package, index, &name, &flags,
                                                             &error) == LU_OK);
    }
    for (std::uint32_t word = 0U; word < lu_package_asset_registry_bitset_word_count(
                                             package, LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME);
         ++word) {
        std::uint32_t value = 0U;
        CHECK(lu_package_get_asset_registry_bitset_word(
                  package, LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, word, &value, &error) ==
              LU_OK);
    }

    lu_trailer_info trailer{};
    CHECK(lu_package_get_trailer_info(package, &trailer, &error) == LU_OK);
    for (std::uint32_t index = 0U; index < trailer.entry_count; ++index) {
        lu_trailer_entry_info entry{};
        CHECK(lu_package_get_trailer_entry(package, index, &entry, &text, &error) == LU_OK);
        release_string(text);
    }

    const std::uint32_t diagnostic_count = lu_package_diagnostic_count(package);
    for (std::uint32_t index = 0U; index < diagnostic_count; ++index) {
        lu_diagnostic_info diagnostic{};
        lu_string category{};
        lu_string section{};
        lu_string message{};
        CHECK(lu_package_get_diagnostic_detail(package, index, &diagnostic, &category, &section,
                                               &message, &error) == LU_OK);
        release_string(category);
        release_string(section);
        release_string(message);
    }

    CHECK(lu_package_validate(package, 0U, &error) == LU_OK);
    lu_semantic_validation_report* report = nullptr;
    CHECK(lu_package_validate_semantic_consistency(package, &report, &error) == LU_OK);
    if (report != nullptr) {
        for (std::uint32_t index = 0U; index < lu_semantic_validation_report_count(report);
             ++index) {
            lu_severity severity = LU_SEVERITY_INFO;
            lu_string section{};
            lu_string message{};
            CHECK(lu_semantic_validation_report_get(report, index, &severity, &section, &message,
                                                    &error) == LU_OK);
            release_string(section);
            release_string(message);
        }
        lu_semantic_validation_report_release(report);
    }

    const std::uint8_t* payload_after = nullptr;
    std::size_t payload_after_size = 0U;
    CHECK(lu_package_get_export_payload(package, 0U, &payload_after, &payload_after_size, &error) ==
          LU_OK);
    CHECK(payload_after_size == payload_before_size);
    if (payload_after_size == payload_bytes.size() && payload_after_size > 0U) {
        CHECK(std::memcmp(payload_after, payload_bytes.data(), payload_bytes.size()) == 0);
    }
    CHECK(package_bytes == original);
    CHECK(source == untouched_source);

    lu_write_options write_options{};
    write_options.struct_size = static_cast<std::uint32_t>(sizeof(write_options));
    write_options.verify_after_write = 1U;
    write_options.verify_saved_hash = 0U;
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(lu_package_write_memory(package, &write_options, &written, &written_size, &error) ==
          LU_OK);
    CHECK(written != nullptr && written_size == original.size());
    if (written != nullptr && written_size == original.size()) {
        check_written_bytes_equal(written, written_size, original, "displayed sections write");
    }
    lu_package_release(package);
    if (written != nullptr) {
        lu_package* reopened = lu_package_open_memory(written, written_size, nullptr, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            lu_package_info reopened_info{};
            CHECK(lu_package_get_info(reopened, &reopened_info, &error) == LU_OK);
            CHECK(reopened_info.byte_swapped == (expected_swapped ? 1U : 0U));
            lu_package_release(reopened);
        }
        lu_buffer_release(written);
    }

    CHECK(package_bytes == original);
    lu_package_inspection* inspection = lu_package_inspection_open_memory(
        package_bytes.data(), package_bytes.size(), static_cast<std::uint32_t>(LU_INSPECTION_ALL),
        nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        lu_package_inspection_summary summary{};
        CHECK(lu_package_inspection_get_summary(inspection, &summary, &error) == LU_OK);
        CHECK(summary.byte_swapped == (expected_swapped ? 1U : 0U));
        CHECK(lu_package_inspection_get_package_name(inspection, &text, &error) == LU_OK);
        release_string(text);
        const std::uint32_t name_count = lu_package_inspection_name_count(inspection);
        CHECK(name_count > 0U);
        if (name_count > 0U) {
            CHECK(lu_package_inspection_get_name(inspection, 0U, &text, &error) == LU_OK);
            release_string(text);
        }
        for (std::uint32_t index = 0U; index < lu_package_inspection_export_count(inspection);
             ++index) {
            lu_export_info export_info{};
            CHECK(lu_package_inspection_get_export(inspection, index, &export_info, &error) ==
                  LU_OK);
        }
        lu_trailer_info inspected_trailer{};
        CHECK(lu_package_inspection_trailer_info(inspection, &inspected_trailer, &error) == LU_OK);
        lu_package_inspection_release(inspection);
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
    lu_error error{};
    lu_package* package =
        lu_package_open_memory(package_bytes.data(), package_bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    lu_trailer_info trailer{};
    CHECK(lu_package_get_trailer_info(package, &trailer, &error) == LU_OK);
    CHECK(trailer.present == 1U && trailer.version == kTrailerVersionV2);
    CHECK(trailer.entry_count == 1U && trailer.num_payloads == 1);
    if (trailer.entry_count == 1U) {
        lu_trailer_entry_info entry{};
        lu_string access_mode{};
        CHECK(lu_package_get_trailer_entry(package, 0U, &entry, &access_mode, &error) == LU_OK);
        CHECK(entry.access_mode == kTrailerEntryAccessModeLocal);
        CHECK(entry.compressed_size == expected_payload.size());
        CHECK(entry.raw_size == raw.size());
        release_string(access_mode);
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(lu_package_get_trailer_local_payload(package, 0U, &data, &size, &error) == LU_OK);
        CHECK(size == expected_payload.size());
        if (size == expected_payload.size() && data != nullptr) {
            CHECK(std::memcmp(data, expected_payload.data(), size) == 0);
        }
        CHECK(lu_package_validate_trailer_local_uncompressed_header(package, 0U, &error) == LU_OK);
    }
    CHECK(package_bytes == original);

    lu_package_inspection* inspection = lu_package_inspection_open_memory(
        package_bytes.data(), package_bytes.size(),
        static_cast<std::uint32_t>(LU_INSPECTION_TRAILER), nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        lu_trailer_info inspected{};
        CHECK(lu_package_inspection_trailer_info(inspection, &inspected, &error) == LU_OK);
        CHECK(inspected.present == 1U && inspected.entry_count == 1U);
        if (inspected.entry_count == 1U) {
            lu_trailer_entry_info entry{};
            lu_string access_mode{};
            CHECK(lu_package_inspection_get_trailer_entry(inspection, 0U, &entry, &access_mode,
                                                          &error) == LU_OK);
            CHECK(entry.compressed_size == expected_payload.size());
            release_string(access_mode);
        }
        lu_package_inspection_release(inspection);
    }

    lu_write_options write_options{};
    write_options.struct_size = static_cast<std::uint32_t>(sizeof(write_options));
    write_options.verify_after_write = 1U;
    write_options.verify_saved_hash = 0U;
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(lu_package_write_memory(package, &write_options, &written, &written_size, &error) ==
          LU_OK);
    CHECK(written != nullptr && written_size == original.size());
    if (written != nullptr && written_size == original.size()) {
        check_written_bytes_equal(written, written_size, original, "local trailer write");
    }
    lu_package_release(package);
    if (written != nullptr) {
        lu_package* reopened = lu_package_open_memory(written, written_size, nullptr, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            lu_trailer_info reopened_trailer{};
            CHECK(lu_package_get_trailer_info(reopened, &reopened_trailer, &error) == LU_OK);
            CHECK(reopened_trailer.present == 1U && reopened_trailer.entry_count == 1U);
            lu_package_release(reopened);
        }
        lu_buffer_release(written);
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

    lu_bulk_record_info record{};
    std::size_t consumed = 0U;
    lu_error error{};
    CHECK(lu_bulk_record_decode(swapped ? 1U : 0U, bulk_record.data(), bulk_record.size(), &record,
                                &consumed, &error) == LU_OK);
    CHECK(consumed == kBulkRecordSize);
    CHECK(record.flags == 0U);
    CHECK(record.element_count == static_cast<std::int64_t>(kBulkElementCount));
    CHECK(record.size_on_disk == static_cast<std::int64_t>(kBulkSizeOnDisk));
    CHECK(record.offset == static_cast<std::int64_t>(kBulkOffset));
    CHECK(lu_bulk_record_validate_placement_support(&record, &error) == LU_OK);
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

    lu_editor_bulk_data_info editor_info{};
    consumed = 0U;
    CHECK(lu_editor_bulk_data_decode(swapped ? 1U : 0U, editor_record.data(), editor_record.size(),
                                     &editor_info, &consumed, &error) == LU_OK);
    CHECK(consumed == kEditorBulkPrefixSize);
    CHECK(editor_info.payload_size == kEditorBulkPayloadSize);
    CHECK(editor_info.has_offset_in_file == 1U && editor_info.offset_in_file == kEditorBulkOffset);
    lu_editor_bulk_placement_info placement{};
    consumed = 0U;
    CHECK(lu_editor_bulk_classify(swapped ? 1U : 0U, editor_record.data(), editor_record.size(),
                                  kEditorBulkPrefixSize, &placement, &consumed, &error) == LU_OK);
    CHECK(consumed == kEditorBulkPrefixSize);
    CHECK(placement.branch == LU_EDITOR_BULK_BRANCH_ADDITIONAL_DATA);
    CHECK(placement.offset_in_file == kEditorBulkOffset);
    CHECK(editor_record == editor_original);

    lu_asset_class_info class_info{};
    CHECK(lu_asset_classify_class_path("/Script/Engine.StaticMesh", &class_info, &error) == LU_OK);
    CHECK(class_info.struct_size == static_cast<std::uint32_t>(sizeof(class_info)));
    const char json[] = "{\"key\":1}";
    const std::size_t json_length = std::strlen(json);
    std::vector<std::uint8_t> json_payload;
    append_u32(json_payload, static_cast<std::uint32_t>(json_length + 1U), swapped);
    json_payload.insert(json_payload.end(), json, json + json_length);
    json_payload.push_back(0U);
    const std::vector<std::uint8_t> json_original = json_payload;
    lu_string json_text{};
    consumed = 0U;
    CHECK(lu_asset_import_data_decode(swapped ? 1U : 0U, json_payload.data(), json_payload.size(),
                                      1U, &json_text, &consumed, &error) == LU_OK);
    CHECK(consumed == json_payload.size());
    CHECK(json_text.data != nullptr &&
          std::string(json_text.data, json_text.length) == std::string(json));
    release_string(json_text);
    CHECK(json_payload == json_original);

    std::array<std::uint8_t, kBulkFramingSize> framing{};
    framing.fill(0U);
    const std::array<std::uint8_t, kBulkFramingSize> framing_original = framing;
    lu_bulk_compressed_framing_info framing_info{};
    CHECK(lu_bulk_compressed_framing_decode(swapped ? 1U : 0U, framing.data(), framing.size(),
                                            &framing_info, &error) != LU_OK);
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

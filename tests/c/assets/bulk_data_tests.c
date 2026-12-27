// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void le32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void le64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void be32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (24U - 8U * i));
}
static void be64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (56U - 8U * i));
}

static void test_bulk_record_vectors(void) {
    const uint8_t tv13[20] = {0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x10, 0x00,
                              0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    uasset_bulk_record_info info;
    memset(&info, 0x5A, sizeof(info));
    size_t consumed = 99U;
    CHECK(uasset_bulk_record_decode(0U, tv13, sizeof(tv13), &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 20U && info.struct_size == sizeof(info) && info.flags == 0U);
    CHECK(info.element_count == 4 && info.size_on_disk == 16 && info.offset == 40);
    CHECK(info.has_bad_data_version == 0U && info.has_duplicate == 0U);
    CHECK(info.placement == UASSET_BULK_PLACEMENT_NONE && info.is_compressed == 0U &&
          info.has_unknown_flags == 0U);

    uint8_t swapped[20] = {0};
    be32(swapped, 0U);
    be32(swapped + 4, 4U);
    be32(swapped + 8, 16U);
    be64(swapped + 12, 40U);
    uasset_bulk_record_info swapped_info;
    memset(&swapped_info, 0, sizeof(swapped_info));
    consumed = 0U;
    CHECK(uasset_bulk_record_decode(1U, swapped, sizeof(swapped), &swapped_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 20U && swapped_info.element_count == 4 && swapped_info.size_on_disk == 16 &&
          swapped_info.offset == 40);

    uint8_t extended[46] = {0};
    const uint32_t flags = UASSET_BULK_FLAG_SIZE_64BIT | UASSET_BULK_FLAG_BAD_DATA_VERSION |
                           UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD |
                           UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    size_t pos = 0U;
    le32(extended + pos, flags);
    pos += 4U;
    le64(extended + pos, 2U);
    pos += 8U;
    le64(extended + pos, 100U);
    pos += 8U;
    le64(extended + pos, 0x100000000ULL);
    pos += 8U;
    extended[pos] = 0x34U;
    extended[pos + 1U] = 0x12U;
    pos += 2U;
    le32(extended + pos, 0x5678U);
    pos += 4U;
    le32(extended + pos, 7U);
    pos += 4U;
    le64(extended + pos, 9U);
    pos += 8U;
    CHECK(pos == sizeof(extended));
    uasset_bulk_record_info extended_info;
    memset(&extended_info, 0, sizeof(extended_info));
    consumed = 0U;
    CHECK(uasset_bulk_record_decode(0U, extended, sizeof(extended), &extended_info, &consumed,
                                    NULL) == UASSET_OK);
    CHECK(consumed == sizeof(extended) && extended_info.element_count == 2 &&
          extended_info.size_on_disk == 100 && extended_info.offset == 0x100000000LL);
    CHECK(extended_info.has_bad_data_version == 1U && extended_info.bad_data_version == 0x1234U);
    CHECK(extended_info.has_duplicate == 1U && extended_info.duplicate_flags == 0x5678U &&
          extended_info.duplicate_size_on_disk == 7 && extended_info.duplicate_offset == 9);
    CHECK(extended_info.placement == UASSET_BULK_PLACEMENT_END_OF_PACKAGE);

    const uint32_t placement_flags[] = {
        UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD, UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE,
        UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD, UASSET_BULK_FLAG_LAZY_LOADABLE};
    const uint32_t placement_expected[] = {
        UASSET_BULK_PLACEMENT_INLINE, UASSET_BULK_PLACEMENT_SEPARATE_FILE,
        UASSET_BULK_PLACEMENT_WORKSPACE_DOMAIN, UASSET_BULK_PLACEMENT_UNKNOWN};
    for (size_t i = 0U; i < 4U; ++i) {
        uint8_t one[20] = {0};
        le32(one, placement_flags[i]);
        uasset_bulk_record_info placed;
        memset(&placed, 0, sizeof(placed));
        CHECK(uasset_bulk_record_decode(0U, one, sizeof(one), &placed, &consumed, NULL) ==
              UASSET_OK);
        CHECK(placed.placement == placement_expected[i]);
    }

    uint8_t compressed[20] = {0};
    le32(compressed, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD |
                         UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB | 0x80000000U);
    uasset_bulk_record_info compressed_info;
    memset(&compressed_info, 0, sizeof(compressed_info));
    CHECK(uasset_bulk_record_decode(0U, compressed, sizeof(compressed), &compressed_info, &consumed,
                                    NULL) == UASSET_OK);
    CHECK(compressed_info.is_compressed == 1U && compressed_info.has_unknown_flags == 1U);
    CHECK(uasset_bulk_record_validate_payload_support(&compressed_info, NULL) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    compressed_info.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    compressed_info.is_compressed = 0U;
    CHECK(uasset_bulk_record_validate_payload_support(&compressed_info, NULL) == UASSET_OK);
    CHECK(uasset_bulk_record_validate_payload_support(NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_bulk_record_rejections(void) {
    uint8_t negative[20] = {0};
    le32(negative + 4, 0xFFFFFFFFU);
    uasset_bulk_record_info sentinel;
    memset(&sentinel, 0x77, sizeof(sentinel));
    uasset_bulk_record_info unchanged = sentinel;
    size_t consumed = 777U;
    CHECK(uasset_bulk_record_decode(0U, negative, sizeof(negative), &sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 777U);
    CHECK(memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);

    uint8_t truncated[19] = {0};
    le32(truncated, 0U);
    sentinel = unchanged;
    CHECK(uasset_bulk_record_decode(0U, truncated, sizeof(truncated), &sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 777U);
    CHECK(memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    CHECK(uasset_bulk_record_decode(0U, NULL, 0U, &sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          sentinel.struct_size == unchanged.struct_size);
    CHECK(uasset_bulk_record_decode(0U, truncated, sizeof(truncated), NULL, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_bulk_record_decode(0U, truncated, sizeof(truncated), &sentinel, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_editor_bulk(void) {
    uint8_t record[56] = {0};
    size_t pos = 0U;
    le32(record + pos, 0U);
    pos += 4U;
    le32(record + pos, 1U);
    pos += 4U;
    le32(record + pos, 2U);
    pos += 4U;
    le32(record + pos, 3U);
    pos += 4U;
    le32(record + pos, 4U);
    pos += 4U;
    for (uint8_t i = 0U; i < 20U; ++i)
        record[pos++] = i;
    le64(record + pos, 10U);
    pos += 8U;
    le64(record + pos, 1234U);
    pos += 8U;
    CHECK(pos == sizeof(record));
    uasset_editor_bulk_data_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_editor_bulk_data_decode(0U, record, sizeof(record), &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 56U && info.struct_size == sizeof(info) && info.flags == 0U);
    CHECK(info.bulk_data_id_words[0] == 1U && info.bulk_data_id_words[3] == 4U);
    CHECK(info.payload_content_id[0] == 0U && info.payload_content_id[19] == 19U);
    CHECK(info.payload_size == 10 && info.has_offset_in_file == 1U && info.offset_in_file == 1234);
    CHECK(info.has_unknown_flags == 0U && info.is_transient_flags_present == 0U);
    CHECK(info.is_virtualized == 0U && info.has_payload_sidecar_file == 0U &&
          info.references_legacy_file == 0U && info.legacy_file_is_compressed == 0U &&
          info.disable_payload_compression == 0U && info.legacy_key_was_guid_derived == 0U &&
          info.has_registered == 0U && info.is_torn_off == 0U &&
          info.references_workspace_domain == 0U && info.stored_in_package_trailer == 0U &&
          info.is_cooked == 0U && info.was_detached == 0U);

    uint8_t virtualized[48] = {0};
    const uint32_t vflags = UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED |
                            UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER |
                            UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED;
    le32(virtualized, vflags);
    le32(virtualized + 4, 0x11111111U);
    le64(virtualized + 40, 0U);
    memset(&info, 0, sizeof(info));
    consumed = 0U;
    CHECK(uasset_editor_bulk_data_decode(0U, virtualized, sizeof(virtualized), &info, &consumed,
                                         NULL) == UASSET_OK);
    CHECK(consumed == 48U && info.has_offset_in_file == 0U &&
          info.is_transient_flags_present == 1U && info.bulk_data_id_words[0] == 0x11111111U);
    CHECK(info.is_virtualized == 1U && info.stored_in_package_trailer == 1U &&
          info.has_registered == 1U && info.is_cooked == 0U && info.was_detached == 0U);

    uint8_t all_editor_flags[48] = {0};
    const uint32_t all_flags =
        UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED | UASSET_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE |
        UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
        UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED |
        UASSET_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION |
        UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED |
        UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED | UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF |
        UASSET_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN |
        UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER | UASSET_EDITOR_BULK_FLAG_IS_COOKED |
        UASSET_EDITOR_BULK_FLAG_WAS_DETACHED;
    le32(all_editor_flags, all_flags);
    le64(all_editor_flags + 40U, 5U);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_data_decode(0U, all_editor_flags, sizeof(all_editor_flags), &info,
                                         &consumed, NULL) == UASSET_OK);
    CHECK(info.is_virtualized == 1U && info.has_payload_sidecar_file == 1U &&
          info.references_legacy_file == 1U && info.legacy_file_is_compressed == 1U &&
          info.disable_payload_compression == 1U && info.legacy_key_was_guid_derived == 1U &&
          info.has_registered == 1U && info.is_torn_off == 1U &&
          info.references_workspace_domain == 1U && info.stored_in_package_trailer == 1U &&
          info.is_cooked == 1U && info.was_detached == 1U);

    uint8_t swapped[48] = {0};
    be32(swapped, UASSET_EDITOR_BULK_FLAG_IS_COOKED | UASSET_EDITOR_BULK_FLAG_WAS_DETACHED);
    be32(swapped + 4, 7U);
    be64(swapped + 40, 3U);
    memset(&info, 0, sizeof(info));
    consumed = 0U;
    CHECK(uasset_editor_bulk_data_decode(1U, swapped, sizeof(swapped), &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 48U && info.bulk_data_id_words[0] == 7U && info.payload_size == 3 &&
          info.has_offset_in_file == 0U);
    CHECK(info.is_cooked == 1U && info.was_detached == 1U && info.is_virtualized == 0U &&
          info.stored_in_package_trailer == 0U);

    uint8_t negative[48] = {0};
    le32(negative, 0U);
    le64(negative + 40, (uint64_t)-1);
    memset(&info, 0, sizeof(info));
    consumed = 9U;
    CHECK(uasset_editor_bulk_data_decode(0U, negative, sizeof(negative), &info, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 9U && info.struct_size == 0U);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_data_decode(0U, record, 47U, &info, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          info.struct_size == 0U);
    CHECK(uasset_editor_bulk_data_decode(0U, NULL, 0U, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_resolution_errors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    uasset_bulk_record_info record;
    memset(&record, 0, sizeof(record));
    uint64_t offset = 99U;
    record.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          offset == 99U);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    record.flags = UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    record.flags = UASSET_BULK_FLAG_SIZE_64BIT;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.offset = -1;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          offset == 99U);
    record.offset = 5;
    record.size_on_disk = -1;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, &error) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          offset == 99U);
    CHECK(strcmp(error.path, "BulkRecord.SizeOnDisk") == 0);
    CHECK(strcmp(error.limit, "minimum=0") == 0);
    record.size_on_disk = 0;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          offset == 99U);
    CHECK(uasset_package_resolve_bulk_payload_offset(NULL, &record, &offset, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_bulk_payload_offset(package, NULL, &offset, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

static void test_compressed_framing(void) {
    const uint64_t package_tag = 0x9E2A83C1ULL;
    const uint64_t package_tag_swapped = 0xC1832A9EULL;
    const uint64_t archive_v2_tag = 0x222222229E2A83C1ULL;
    const uint64_t default_legacy_chunk = 131072ULL;
    const uint64_t v2_header_size = 40ULL;
    const uint64_t v1_header_size = 16ULL;

    /* Version 1 little-endian header plus opaque tail. */
    uint8_t v1[20] = {0};
    le64(v1, package_tag);
    le64(v1 + 8, 65536ULL);
    v1[16] = 0xAAU;
    v1[17] = 0xBBU;
    v1[18] = 0xCCU;
    v1[19] = 0xDDU;
    uasset_bulk_compressed_framing_info info;
    memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_bulk_compressed_framing_decode(0U, v1, sizeof(v1), &info, NULL) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.format == UASSET_BULK_COMPRESSED_FORMAT_LEGACY_V1 && info.chunk_size == 65536 &&
          info.has_compressor_name == 0U);
    CHECK(info.summary_compressed_size == 0 && info.summary_uncompressed_size == 0);
    CHECK(info.opaque_tail_offset == v1_header_size &&
          info.opaque_tail_size == sizeof(v1) - v1_header_size);
    CHECK(info.compressor_name.index == 0 && info.compressor_name.number == 0);

    /* Version 1 swapped tag and chunk-size sentinel fallback. */
    uint8_t v1_swapped[16] = {0};
    be64(v1_swapped, package_tag_swapped);
    be64(v1_swapped + 8, package_tag_swapped);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_bulk_compressed_framing_decode(1U, v1_swapped, sizeof(v1_swapped), &info, NULL) ==
          UASSET_OK);
    CHECK(info.format == UASSET_BULK_COMPRESSED_FORMAT_LEGACY_V1 &&
          info.chunk_size == default_legacy_chunk && info.has_compressor_name == 0U &&
          info.opaque_tail_offset == v1_header_size && info.opaque_tail_size == 0U);

    /* Version 2 little-endian header, compressor FName and summary. */
    uint8_t v2[43] = {0};
    le64(v2, archive_v2_tag);
    le64(v2 + 8, 65536ULL);
    le32(v2 + 16, 5U);
    le32(v2 + 20, 0U);
    le64(v2 + 24, 100ULL);
    le64(v2 + 32, 12345ULL);
    v2[40] = 1U;
    v2[41] = 2U;
    v2[42] = 3U;
    memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_bulk_compressed_framing_decode(0U, v2, sizeof(v2), &info, NULL) == UASSET_OK);
    CHECK(info.format == UASSET_BULK_COMPRESSED_FORMAT_V2 && info.chunk_size == 65536);
    CHECK(info.has_compressor_name == 1U && info.compressor_name.index == 5 &&
          info.compressor_name.number == 0);
    CHECK(info.summary_compressed_size == 100 && info.summary_uncompressed_size == 12345);
    CHECK(info.opaque_tail_offset == v2_header_size &&
          info.opaque_tail_size == sizeof(v2) - v2_header_size);

    /* Version 2 swapped encoding with no trailing data. */
    uint8_t v2_swapped[40] = {0};
    be64(v2_swapped, archive_v2_tag);
    be64(v2_swapped + 8, 32768ULL);
    be32(v2_swapped + 16, 7U);
    be32(v2_swapped + 20, 1U);
    be64(v2_swapped + 24, 50ULL);
    be64(v2_swapped + 32, 999ULL);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_bulk_compressed_framing_decode(1U, v2_swapped, sizeof(v2_swapped), &info, NULL) ==
          UASSET_OK);
    CHECK(info.format == UASSET_BULK_COMPRESSED_FORMAT_V2 && info.chunk_size == 32768 &&
          info.has_compressor_name == 1U && info.compressor_name.index == 7 &&
          info.compressor_name.number == 1);
    CHECK(info.summary_compressed_size == 50 && info.summary_uncompressed_size == 999);
    CHECK(info.opaque_tail_offset == v2_header_size && info.opaque_tail_size == 0U);

    /* Failures leave the output untouched. */
    uasset_bulk_compressed_framing_info sentinel;
    memset(&sentinel, 0x6B, sizeof(sentinel));
    uasset_bulk_compressed_framing_info unchanged = sentinel;
    uint8_t short_header[15] = {0};
    CHECK(uasset_bulk_compressed_framing_decode(0U, short_header, sizeof(short_header), &sentinel,
                                                NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    uint8_t bad_tag[16] = {0};
    le64(bad_tag, 0x12345678ULL);
    le64(bad_tag + 8, 65536ULL);
    CHECK(uasset_bulk_compressed_framing_decode(0U, bad_tag, sizeof(bad_tag), &sentinel, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    uint8_t zero_chunk[16] = {0};
    le64(zero_chunk, package_tag);
    CHECK(uasset_bulk_compressed_framing_decode(0U, zero_chunk, sizeof(zero_chunk), &sentinel,
                                                NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t v2_short_name[20] = {0};
    le64(v2_short_name, archive_v2_tag);
    le64(v2_short_name + 8, 65536ULL);
    CHECK(uasset_bulk_compressed_framing_decode(0U, v2_short_name, sizeof(v2_short_name), &sentinel,
                                                NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t v2_short_summary[32] = {0};
    le64(v2_short_summary, archive_v2_tag);
    le64(v2_short_summary + 8, 65536ULL);
    CHECK(uasset_bulk_compressed_framing_decode(0U, v2_short_summary, sizeof(v2_short_summary),
                                                &sentinel,
                                                NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t v2_negative_summary[40] = {0};
    le64(v2_negative_summary, archive_v2_tag);
    le64(v2_negative_summary + 8, 65536ULL);
    le64(v2_negative_summary + 24, (uint64_t)-1);
    CHECK(uasset_bulk_compressed_framing_decode(0U, v2_negative_summary,
                                                sizeof(v2_negative_summary), &sentinel,
                                                NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_bulk_compressed_framing_decode(0U, v1, sizeof(v1), NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_bulk_compressed_framing_decode(0U, NULL, sizeof(v1), &info, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_runtime_only_flags(void) {
    const uint32_t runtime_flags[4] = {0x80000000U, 0x40000000U, 0x20000000U, 0x10000000U};
    for (uint32_t endian = 0U; endian < 2U; ++endian) {
        for (size_t index = 0U; index < 4U; ++index) {
            uint8_t bytes[20] = {0};
            const uint32_t flags = runtime_flags[index] | UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
            if (endian != 0U) {
                be32(bytes, flags);
                be32(bytes + 4, 2U);
                be32(bytes + 8, 4U);
                be64(bytes + 12, 20U);
            } else {
                le32(bytes, flags);
                le32(bytes + 4, 2U);
                le32(bytes + 8, 4U);
                le64(bytes + 12, 20U);
            }
            uasset_bulk_record_info info;
            memset(&info, 0, sizeof(info));
            size_t consumed = 0U;
            CHECK(uasset_bulk_record_decode(endian != 0U ? 1U : 0U, bytes, sizeof(bytes), &info,
                                            &consumed, NULL) == UASSET_OK);
            CHECK(consumed == sizeof(bytes) && info.flags == flags && info.is_compressed == 0U &&
                  info.has_unknown_flags == 1U);
            uasset_error error;
            memset(&error, 0, sizeof(error));
            CHECK(uasset_bulk_record_validate_payload_support(&info, &error) ==
                  UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(strcmp(error.category, "malformed-structure") == 0);
            CHECK(strcmp(error.section, "bulk-data") == 0);
            CHECK(strcmp(error.path, "BulkRecord.Flags") == 0);
            CHECK(strcmp(error.limit, "runtime-only=0") == 0);
            CHECK(strstr(error.message, "runtime-only") != NULL);
            CHECK(error.no_output == 1U);
            CHECK(uasset_bulk_record_validate_placement_support(&info, &error) ==
                  UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(strcmp(error.section, "bulk-editor") == 0);
            CHECK(strcmp(error.path, "BulkRecord.Flags") == 0);
            CHECK(strcmp(error.limit, "runtime-only=0") == 0);
        }
    }

    uint8_t truncated[12] = {0};
    le32(truncated, 0x80000000U);
    le32(truncated + 4, 2U);
    le32(truncated + 8, 4U);
    uasset_bulk_record_info truncated_info;
    memset(&truncated_info, 0, sizeof(truncated_info));
    size_t consumed = 0U;
    CHECK(uasset_bulk_record_decode(0U, truncated, sizeof(truncated), &truncated_info, &consumed,
                                    NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_bulk_record_vectors();
    test_bulk_record_rejections();
    test_runtime_only_flags();
    test_editor_bulk();
    test_resolution_errors();
    test_compressed_framing();
    return GFailures == 0 ? 0 : 1;
}
